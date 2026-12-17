"""Switch static hooks: building a patch from a module, applying it to a game's main.

The module keeps one 128-byte slot per hook, filled with BRK until the patch
is applied:

    +0x00 head   function: if the hook's flag is clear, run the original, else
                 branch to the callback. inline: save LR and call the
                 register-saving entry with the callback offset at +0x10.
    +0x20 orig   the displaced main instructions, moved, then a branch back to
                 the next main instruction. A function hook's Orig() calls it.
    +0x70        the displaced main instructions as found in main (3 words,
                 unused ones zero), then the hooked main offset (low 32 bits).

A hook on a function main imports (an SDK function) names its symbol instead
of a site: its site is main's PLT stub for it, through which main calls it.
Its flag is raised from the start and the module calls the function through
main's GOT entry, whose offset the toolkit writes into the module: a far
branch back into the stub would overwrite x17, the stub's target.

main branches to the slot: one B when the module is within 128 MiB, else
adrp/add/br x17 over three instructions, as exlaunch does at run time. Only the
distance between main and the module depends on the recompiler, so the patch
stores module offsets and the recompiler supplies the module bases when it
applies it.
"""
import shutil
import struct
from pathlib import Path

from . import arm64, patchfile
from .formats import Elf, Nso

SLOT_SIZE = 0x80
ORIG = 0x20
ORIGINALS = 0x70
FAR_WORDS = 3
KINDS = ('function', 'inline', 'inline-float')
RECORD = struct.Struct('<5Q')  # site, kind, slot, callback, flag
IMPORT = struct.Struct('<4Q')  # slot, callback, flag, GOT word, then the symbol (NUL-terminated, padded to 8 bytes)
NO_GOT = (1 << 64) - 1
LAYOUT_MAGIC = int.from_bytes(b'MRLAYOUT', 'little')
LAYOUT_VERSION = 1
# The module order of exlaunch's ModuleIndex.
MODULES = ('rtld', 'main', *(f'subsdk{i}' for i in range(10)), 'sdk')
LAYOUT_HEADER = struct.Struct('<QII')
LAYOUT_ENTRY = struct.Struct('<qQQQQQ')  # start (from the mod), text, rodata at/size, data at/size
LAYOUT_SIZE = LAYOUT_HEADER.size + LAYOUT_ENTRY.size * len(MODULES)
SYMBOLS = dict(init='exl_module_init', layout='modrelay_recomp_layout',
               slots_start='__modrelay_slots_start', slots_end='__modrelay_slots_end',
               inline_entry='modrelay_recomp_inline_entry',
               inline_float_entry='modrelay_recomp_inline_float_entry')
BLANK = arm64.pack([arm64.BRK] * (SLOT_SIZE // 4))
hexa, number = patchfile.hexa, patchfile.number


def svc_numbers(module):
    """SVC numbers the module's code may call."""
    _, text = module.segments[0]
    words = struct.unpack(f'<{len(text) // 4}I', bytes(text[:len(text) // 4 * 4]))
    return sorted({(w >> 5) & 0xffff for w in words if w & 0xffe0001f == 0xd4000001})


def import_stubs(nso):
    """{symbol: (offset of main's PLT stub, offset of its GOT entry)} for the functions an NSO imports.

    A stub is adrp x16; ldr x17, [x16, #got]; add x16, x16, #got; br x17,
    whose GOT entry takes a JUMP_SLOT or GLOB_DAT relocation to the symbol.
    """
    image = bytearray(sum(nso.regions()[2]))
    for address, data in nso.segments:
        image[address:address + len(data)] = data
    u32 = lambda at: struct.unpack_from('<I', image, at)[0]
    u64 = lambda at: struct.unpack_from('<Q', image, at)[0]
    mod0 = u32(4)
    if image[mod0:mod0 + 4] != b'MOD0':
        raise ValueError('main has no MOD0 header')
    dynamic, tags = mod0 + struct.unpack_from('<i', image, mod0 + 4)[0], {}
    while dynamic + 16 <= len(image) and u64(dynamic):
        tags.setdefault(u64(dynamic), u64(dynamic + 8))
        dynamic += 16
    strings, symbols = tags.get(5), tags.get(6)
    if strings is None or symbols is None:
        return {}

    def name(index):
        start = strings + u32(symbols + index * 24)
        return image[start:image.index(0, start)].decode('utf-8', 'replace')
    got = {}
    for base, size in ((tags.get(23), tags.get(2)), (tags.get(7), tags.get(8))):  # JMPREL, RELA
        for at in range(base or 0, (base or 0) + (size or 0) - 23, 24):
            offset, info = u64(at), u64(at + 8)
            if info & 0xffffffff in (1025, 1026) and info >> 32:  # GLOB_DAT, JUMP_SLOT
                got[offset] = name(info >> 32)
    stubs = {}
    _, text = nso.segments[0]
    for at in range(0, len(text) - 15, 4):
        first, load, last = u32(at), u32(at + 4), u32(at + 12)
        if first & 0x9f00001f != 0x90000010 or load & 0xffc003ff != 0xf9400211 or last != 0xd61f0220:
            continue
        page = ((first >> 29) & 3 | ((first >> 5) & 0x7ffff) << 2) << 12
        page = (at & ~0xfff) + (page - (1 << 33) if page & (1 << 32) else page)
        entry = page + ((load >> 10) & 0xfff) * 8
        if entry in got:
            stubs.setdefault(got[entry], (at, entry))
    return stubs


def import_records(raw):
    """(symbol, slot, callback, flag, GOT word) of each record of the module's .modrelay.imports."""
    records, at = [], 0
    while at + IMPORT.size < len(raw):
        slot, callback, flag, word = IMPORT.unpack_from(raw, at)
        end = raw.index(0, at + IMPORT.size)
        records.append((raw[at + IMPORT.size:end].decode('utf-8'), slot, callback, flag, word))
        at = (end + 8) & ~7
    return records


def make_patch(elf_path, nso_path, main_path, out_dir, *, mod, title_id, game_version,
               module_name='subsdk9'):
    """Writes out_dir/exefs/<module> and its modrelay-patch.json from a recomp build."""
    elf, module, main = Elf(elf_path), Nso(nso_path), Nso(main_path)
    missing = [name for key, name in SYMBOLS.items() if 'inline' not in key and name not in elf.symbols]
    if missing:
        raise ValueError(f'Not a ModRelay recomp build (missing {", ".join(missing)})')
    symbol = {key: elf.symbols.get(name) for key, name in SYMBOLS.items()}
    slots = (symbol['slots_start'], symbol['slots_end'])
    text_start, text = module.segments[0]
    data_start, data_size = module.layout[2]
    writable = (data_start, data_start + data_size + module.bss)
    if module.segment_of(symbol['layout'], LAYOUT_SIZE) != 2:
        raise ValueError('The layout block must be initialized data')
    for start, end in (slots, (symbol['layout'], symbol['layout'] + LAYOUT_SIZE)):
        if any(start - 8 < address < end for address in elf.relocated):
            raise ValueError(f'A dynamic relocation targets {start:#x}-{end:#x}')

    raw = elf.section('.modrelay.hooks')
    records = [RECORD.unpack_from(raw, at) for at in range(0, len(raw) - len(raw) % RECORD.size, RECORD.size)]
    # A function main does not import is never called through main: its hook is left out.
    imports = import_records(elf.section('.modrelay.imports'))
    stubs = import_stubs(main) if imports else {}
    records += [(stubs[name][0], 0, slot, callback, flag) for name, slot, callback, flag, _ in imports
                if name in stubs]
    for name, _, _, _, word in imports:
        if word % 8 or module.segment_of(word, 8) != 2 or struct.unpack('<Q', module.read(word, 8))[0] != NO_GOT:
            raise ValueError(f'The GOT word of {name} is not blank module data')
        if name in stubs:
            module.patch(word, struct.pack('<Q', stubs[name][1]))
    hooks = {}
    for site, kind, slot, callback, flag in records:
        if kind >= len(KINDS):
            raise ValueError(f'Unknown hook kind {kind} at main+{site:#x}')
        hook = dict(site=hexa(site), kind=KINDS[kind], slot=hexa(slot), callback=hexa(callback), flag=hexa(flag))
        if hooks.setdefault(site, hook) != hook:
            raise ValueError(f'Two different hooks at main+{site:#x}')
        if site % 4 or main.segment_of(site, 4) != 0:
            raise ValueError(f'main+{site:#x} is not main code')
        if slot % 16 or not slots[0] <= slot <= slots[1] - SLOT_SIZE:
            raise ValueError(f'Hook slot {slot:#x} is outside the slot area')
        if module.read(slot, SLOT_SIZE) != BLANK:
            raise ValueError(f'Hook slot {slot:#x} is not blank')
        if not text_start <= callback < text_start + len(text):
            raise ValueError(f'Hook callback {callback:#x} is not module code')
        if flag % 4 or not writable[0] <= flag < writable[1]:
            raise ValueError(f'Hook flag {flag:#x} is not module data')
        if kind and symbol['inline_entry' if kind == 1 else 'inline_float_entry'] is None:
            raise ValueError('The inline hook entry is missing from the module')
        arm64.relocate(main.word(site), site, site, site + 4)  # Rejects instructions that cannot move.
        # The next words too, should the recompiler need a far branch here.
        words = [main.word(site + 4 * i) for i in range(FAR_WORDS)] if main.segment_of(site, 4 * FAR_WORDS) == 0 \
            else [main.word(site)]
        try:
            for i, word in enumerate(words[1:], 1):
                arm64.relocate(word, site + 4 * i, site, None)
        except arm64.ArmError:
            words = words[:1]
        hook['original'] = [f'{word:08x}' for word in words]
    for site, hook in hooks.items():
        if any(0 < site - other < 4 * FAR_WORDS for other in hooks):
            hook['original'] = hook['original'][:1]  # Another hook follows closely: near only.
    if len({hook['slot'] for hook in hooks.values()}) != len(hooks):
        raise ValueError('Two hooks share one slot')
    if not hooks:
        raise ValueError('The module declares no hook')

    raw = elf.section('.modrelay.seeds')
    declared = {struct.unpack_from('<Q', raw, at)[0] for at in range(0, len(raw) - len(raw) % 8, 8)}
    for offset in declared:
        if offset % 4 or main.segment_of(offset, 4) != 0:
            raise ValueError(f'Declared main entry main+{offset:#x} is not main code')
    functions = {a for a in elf.functions if text_start <= a < text_start + len(text)}
    functions |= {number(h['slot']) + extra for h in hooks.values() for extra in (0, ORIG)}
    functions.add(symbol['init'])
    # A far branch returns after its third word.
    resumes = {s + 4 * n for s, h in hooks.items() for n in (1, len(h['original']))}

    out_dir = Path(out_dir)
    shutil.rmtree(out_dir, ignore_errors=True)
    (out_dir / 'exefs').mkdir(parents=True)
    shipped = out_dir / 'exefs' / module_name
    if imports:
        module.write(shipped)
    else:
        shutil.copyfile(nso_path, shipped)
    entries = {key: hexa(symbol[key]) for key in ('inline_entry', 'inline_float_entry') if symbol[key] is not None}
    description = dict(
        platform='switch', mod=mod, game=dict(title_id=title_id.upper(), version=game_version),
        requires=dict(main=dict(build_id=main.build_id)),
        module=dict(name=module_name, file=f'exefs/{module_name}', sha256=patchfile.digest(shipped),
                    init=hexa(symbol['init']), layout=hexa(symbol['layout']), **entries),
        hooks=[hooks[site] for site in sorted(hooks)],
        seeds={'main': [hexa(o) for o in sorted(resumes | declared)],
               module_name: [hexa(o) for o in sorted(functions)]},
        svcs=[hexa(n) for n in svc_numbers(module)])
    patchfile.write(out_dir, description)
    # Rehearse the application on the developer's main, the module after main's BSS.
    main_end = sum(main.regions()[2])
    base = 0x8000000
    prepare(patchfile.load(out_dir), out_dir, {'main': main_path},
            {'main': base, module_name: base + ((main_end + 0x1fffff) & ~0x1fffff)})
    return description


def layout_block(exefs, bases, module_name):
    """The module table the recomp runtime reads in place of svcQueryMemory."""
    block = bytearray(LAYOUT_HEADER.pack(LAYOUT_MAGIC, LAYOUT_VERSION, len(MODULES)))
    self_base = bases[module_name]
    for name in MODULES:
        path = exefs.get(name)
        if name not in bases or path is None:
            block += LAYOUT_ENTRY.pack(0, 0, 0, 0, 0, 0)
            continue
        (_, text), (rodata, rodata_size), (data, data_size) = Nso(path, headers_only=True).regions()
        block += LAYOUT_ENTRY.pack(bases[name] - self_base, text, rodata, rodata_size, data, data_size)
    return bytes(block)


def entry_words(hook, main_base, mod_base):
    """The words main gets at the hook's site: a near or a far branch to its slot."""
    source, slot = main_base + number(hook['site']), mod_base + number(hook['slot'])
    try:
        return [arm64.b(source, slot)]
    except arm64.ArmError:
        if len(hook['original']) < FAR_WORDS:
            raise arm64.ArmError(f'main+{hook["site"]}: the module is too far for a branch and the '
                                 'following instructions cannot be replaced') from None
        return arm64.far_branch(source, slot)


def slot_words(hook, module, main_base, mod_base, displaced):
    kind, site, slot = hook['kind'], number(hook['site']), number(hook['slot'])
    source, at = main_base + site, mod_base + slot
    callback = mod_base + number(hook['callback'])
    if kind == 'function':
        flag = mod_base + number(hook['flag'])
        head = [arm64.adrp(arm64.X16, at, flag), arm64.ldr_w_low12(arm64.X16, arm64.X16, flag),
                arm64.cbz_w(arm64.X16, at + 8, at + ORIG), arm64.b(at + 12, callback)]
    else:
        entry = mod_base + number(module['inline_entry' if kind == 'inline' else 'inline_float_entry'])
        relative = (callback - (at + 8)) & (1 << 64) - 1
        head = [arm64.STUR_LR, arm64.bl(at + 4, entry), arm64.LDUR_LR, arm64.b(at + 12, at + ORIG),
                relative & 0xffffffff, relative >> 32]
    originals = [int(word, 16) for word in hook['original'][:displaced]]
    moved = []
    for index, word in enumerate(originals):
        last = index == len(originals) - 1
        moved += arm64.relocate(word, source + 4 * index, at + ORIG + 4 * len(moved),
                                source + 4 * len(originals) if last else None)
    if len(moved) > (ORIGINALS - ORIG) // 4:
        raise arm64.ArmError(f'Moved instructions too long for the slot at main+{site:#x}')
    pad = lambda words, size: words + [arm64.BRK] * (size // 4 - len(words))
    originals += [0] * (FAR_WORDS - len(originals))
    return pad(head, ORIG) + pad(moved, ORIGINALS - ORIG) + originals + [site & 0xffffffff]


def prepare(description, patch_dir, exefs, bases):
    """Patched main and module, plus the integration report. Nothing is written.

    exefs maps module names to the game's files; bases maps module names to the
    load addresses the recompiler gives them (main and the mod's module at least).
    """
    module = description['module']
    name = module['name']
    if name in exefs:
        raise ValueError(f'The game already has a {name}; the mod needs that module slot')
    for required in ('main', name):
        if required not in bases:
            raise ValueError(f'The layout has no base for {required}')
    for key, base in bases.items():
        if base % 0x1000:
            raise ValueError(f'{key} base {base:#x} is not page aligned')
    main = Nso(exefs['main'])
    if main.build_id != description['requires']['main']['build_id']:
        raise ValueError(f'This patch is for main {description["requires"]["main"]["build_id"]}, '
                         f'found {main.build_id}')
    mod = Nso(Path(patch_dir) / module['file'])
    main_base, mod_base = bases['main'], bases[name]
    far = 0
    for hook in description['hooks']:
        site, slot = number(hook['site']), number(hook['slot'])
        entry = entry_words(hook, main_base, mod_base)
        for index in range(len(entry)):
            found, expected = main.word(site + 4 * index), int(hook['original'][index], 16)
            if found != expected:
                raise ValueError(f'main+{site + 4 * index:#x} holds {found:08x}, expected {expected:08x} '
                                 '(another patch changed it?)')
        if mod.read(slot, SLOT_SIZE) != BLANK:
            raise ValueError(f'Slot {slot:#x} is already filled')
        main.patch(site, arm64.pack(entry))
        mod.patch(slot, arm64.pack(slot_words(hook, module, main_base, mod_base, len(entry))))
        far += len(entry) > 1
    mod.patch(number(module['layout']), layout_block({**exefs, name: Path(patch_dir) / module['file']},
                                                   bases, name))
    integration = dict(
        format='modrelay-integration', version=1, platform='switch', mod=description['mod'],
        modules={key: hexa(bases[key]) for key in sorted(bases)},
        init=[dict(module=name, address=hexa(mod_base + number(module['init'])))],
        seeds={key: [hexa(bases[key] + number(offset)) for offset in offsets]
               for key, offsets in description['seeds'].items()},
        svcs=description['svcs'], hooks=len(description['hooks']), far_hooks=far)
    return main, mod, integration


def apply(description, patch_dir, exefs_dir, bases, out_dir):
    """Writes the patched exefs to out_dir and returns the integration report."""
    exefs_dir, out_dir = Path(exefs_dir), Path(out_dir)
    exefs = {name: exefs_dir / name for name in MODULES if (exefs_dir / name).is_file()}
    main, mod, integration = prepare(description, patch_dir, exefs, bases)
    out_dir.mkdir(parents=True, exist_ok=True)
    if out_dir.resolve() != exefs_dir.resolve():
        for path in exefs_dir.iterdir():
            if path.is_file():
                shutil.copyfile(path, out_dir / path.name)
    name = description['module']['name']
    main.write(out_dir / 'main')
    mod.write(out_dir / name)
    integration['files'] = {key: patchfile.digest(out_dir / key) for key in ('main', name)}
    return integration
