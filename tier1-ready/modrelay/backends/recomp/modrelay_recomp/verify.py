"""Runs every hook of a Switch patch in Unicorn, after applying it to the game.

For each hook, with its flag clear, the hooked instruction must have exactly
the effect of the game's own instruction (registers, flags, memory, next PC).
With the flag raised, execution must reach the hook's callback. Needs Unicorn
(pip install unicorn); the SDK's build/test-deps is searched as well.
"""
import struct
import sys
from pathlib import Path

from . import patchfile, switch
from .formats import Nso

SCRATCH_SIZE, STACK_SIZE = 0x200000, 0x100000


def _unicorn():
    try:
        import unicorn
    except ImportError:
        deps = Path(__file__).resolve().parents[3] / 'build' / 'test-deps'
        sys.path.insert(0, str(deps))
        try:
            import unicorn
        except ImportError:
            raise ValueError('verify needs Unicorn: python -m pip install unicorn') from None
    return unicorn


def _end(base, nso):
    (_, _), (_, _), (data, size) = nso.regions()
    return base + data + size


def default_bases(description, exefs):
    """main at a typical base, the mod's module on the next 2 MiB boundary after it."""
    main = 0x7000000000
    end = _end(main, Nso(exefs['main'], headers_only=True))
    return {'main': main, description['module']['name']: (end + 0x1fffff) & ~0x1fffff}


def _machine(unicorn, modules, scratch):
    from unicorn import arm64_const
    uc = unicorn.Uc(unicorn.UC_ARCH_ARM64, unicorn.UC_MODE_ARM)
    for base, nso in modules:
        uc.mem_map(base, _end(0, nso))
        for address, segment in nso.segments:
            uc.mem_write(base + address, bytes(segment))
    uc.mem_map(scratch, SCRATCH_SIZE + STACK_SIZE)

    def map_zero_page(uc, access, address, size, value, data):
        # Game data the moved instructions read (BSS, heap...): zero pages, alike on both machines.
        try:
            uc.mem_map(address & ~0xfff, 0x1000)
            return True
        except unicorn.UcError:
            return False

    uc.hook_add(unicorn.UC_HOOK_MEM_READ_UNMAPPED | unicorn.UC_HOOK_MEM_WRITE_UNMAPPED, map_zero_page)
    # Floating point and SIMD enabled (CPACR_EL1.FPEN).
    uc.reg_write(arm64_const.UC_ARM64_REG_CPACR_EL1, 3 << 20)
    return uc


def _state(uc):
    from unicorn import arm64_const as r
    registers = [r.UC_ARM64_REG_X0 + i for i in range(29)] + [r.UC_ARM64_REG_X29, r.UC_ARM64_REG_X30,
                                                              r.UC_ARM64_REG_SP, r.UC_ARM64_REG_NZCV]
    return [uc.reg_read(register) for register in registers]


def _reset(uc, scratch):
    """Registers point into a known pattern; the stack pointer is mid-stack."""
    from unicorn import arm64_const as r
    # Unicorn only stops at an `until` address in code it translates afterwards.
    uc.ctl_flush_tb()
    # Each 8-byte word points further into the scratch area, so loaded
    # pointers stay mapped across several moved instructions.
    words = SCRATCH_SIZE // 8
    uc.mem_write(scratch, struct.pack(f'<{words}Q', *(scratch + (i * 8 + 0x1040) % SCRATCH_SIZE
                                                      for i in range(words))))
    uc.mem_write(scratch + SCRATCH_SIZE, bytes(STACK_SIZE))
    for i in range(29):
        uc.reg_write(r.UC_ARM64_REG_X0 + i, scratch + 0x4000 + i * 0x2000)
    uc.reg_write(r.UC_ARM64_REG_X29, scratch + 0x100000)
    uc.reg_write(r.UC_ARM64_REG_X30, scratch + 0x180000)
    uc.reg_write(r.UC_ARM64_REG_SP, scratch + SCRATCH_SIZE + STACK_SIZE // 2)
    uc.reg_write(r.UC_ARM64_REG_NZCV, 0x60000000)


def verify(patch_dir, exefs_dir, bases=None):
    """Checks every hook; returns the number checked, raises ValueError on a mismatch."""
    unicorn = _unicorn()
    from unicorn import arm64_const as r
    description = patchfile.load(patch_dir)
    if description['platform'] != 'switch':
        raise ValueError('verify checks Switch patches')
    exefs = {name: Path(exefs_dir) / name for name in switch.MODULES if (Path(exefs_dir) / name).is_file()}
    bases = bases or default_bases(description, exefs)
    name = description['module']['name']
    main, module, _ = switch.prepare(description, patch_dir, exefs, bases)
    original = Nso(exefs['main'])
    main_base, mod_base = bases['main'], bases[name]
    scratch = (max(_end(main_base, main), _end(mod_base, module)) + 0x1fffff) & ~0x1fffff
    top = scratch + SCRATCH_SIZE + STACK_SIZE
    patched = _machine(unicorn, [(main_base, main), (mod_base, module)], scratch)
    reference = _machine(unicorn, [(main_base, original)], scratch)
    for hook in description['hooks']:
        site = main_base + patchfile.number(hook['site'])
        flag = mod_base + patchfile.number(hook['flag'])
        where = f'main+{hook["site"]}'
        # Flag clear: the game's own instruction, then the game's next instruction.
        for uc in (patched, reference):
            _reset(uc, scratch)
        patched.mem_write(flag, struct.pack('<I', 0))
        # A far entry replaces several instructions: run them, unless one leaves the sequence.
        displaced = len(switch.entry_words(hook, main_base, mod_base))
        expected_pc = site
        for index in range(displaced):
            reference.emu_start(expected_pc, 0, count=1)
            expected_pc = reference.reg_read(r.UC_ARM64_REG_PC)
            if expected_pc != site + 4 * (index + 1):
                break
        try:
            patched.emu_start(site, expected_pc, count=64)
        except unicorn.UcError as error:
            raise ValueError(f'{where}: the hooked path faults with its flag clear ({error})') from None
        if patched.reg_read(r.UC_ARM64_REG_PC) != expected_pc:
            raise ValueError(f'{where}: the hooked path does not return to {expected_pc:#x}')
        found, wanted = _state(patched), _state(reference)
        if hook['kind'] == 'function':
            found[16] = wanted[16]  # The slot head may use x16, as a call veneer does.
        if displaced > 1:
            found[17] = wanted[17]  # The far entry uses x17, as exlaunch does.
        if found != wanted:
            changed = [i for i, (a, b) in enumerate(zip(found, wanted)) if a != b]
            raise ValueError(f'{where}: registers differ from the game ({changed})')
        # Below the stack pointer is free space: an inline entry saves its context there.
        sp = reference.reg_read(r.UC_ARM64_REG_SP)
        if patched.mem_read(scratch, SCRATCH_SIZE) != reference.mem_read(scratch, SCRATCH_SIZE) or \
                patched.mem_read(sp, top - sp) != reference.mem_read(sp, top - sp):
            raise ValueError(f'{where}: memory differs from the game')
        # Flag raised: the callback runs.
        _reset(patched, scratch)
        patched.mem_write(flag, struct.pack('<I', 1))
        callback = mod_base + patchfile.number(hook['callback'])
        try:
            patched.emu_start(site, callback, count=128)
        except unicorn.UcError as error:
            raise ValueError(f'{where}: faults before its callback ({error})') from None
        if patched.reg_read(r.UC_ARM64_REG_PC) != callback:
            raise ValueError(f'{where}: does not reach its callback')
    return len(description['hooks'])
