"""3DS patches: the IPS and ExHeader the emulator build ships, described for a recompiler."""
import shutil
import struct
from pathlib import Path

from . import patchfile

CODE_BASE = 0x100000
hexa = patchfile.hexa


def read_ips(patch):
    # Same reader as backends/3ds/patch.py: recompilers vendor this folder alone.
    if not patch.startswith(b'PATCH'):
        raise ValueError('Invalid IPS header')
    records, cursor = [], 5
    while patch[cursor:cursor + 3] != b'EOF':
        if cursor + 5 > len(patch):
            raise ValueError('Truncated IPS record')
        offset = int.from_bytes(patch[cursor:cursor + 3], 'big')
        size = int.from_bytes(patch[cursor + 3:cursor + 5], 'big')
        cursor += 5
        if not size or cursor + size > len(patch):
            raise ValueError('Invalid IPS record')
        records.append((offset, patch[cursor:cursor + size]))
        cursor += size
    if cursor + 3 != len(patch):
        raise ValueError('Invalid IPS trailer')
    return records


def elf_functions(path):
    """Addresses of the function symbols of an ARM ELF32 (Thumb ones with bit 0 set)."""
    raw = Path(path).read_bytes()
    if raw[:5] != b'\x7fELF\x01' or struct.unpack_from('<H', raw, 18)[0] != 40:
        raise ValueError(f'Expected an ARM ELF32: {path}')
    offset, = struct.unpack_from('<I', raw, 0x20)
    size, count = struct.unpack_from('<HH', raw, 0x2e)
    sections = [struct.unpack_from('<10I', raw, offset + i * size) for i in range(count)]
    functions = set()
    for section in sections:
        if section[1] == 2:  # SHT_SYMTAB
            for at in range(section[4], section[4] + section[5], section[9]):
                _, value, _, info, _, index = struct.unpack_from('<IIIBBH', raw, at)
                if info & 0xf == 2 and index:  # STT_FUNC, defined
                    functions.add(value)
    return sorted(functions)


def make_patch(out_dir, *, code_ips, exheader, code_sha256, mod, title_id, game_version=None,
               elf=None, seeds=()):
    """Copies the emulator patch to out_dir and describes it.

    The mod's function symbols (from elf) and the given seeds become entry
    points; Thumb ones have bit 0 set.
    """
    out_dir = Path(out_dir)
    shutil.rmtree(out_dir, ignore_errors=True)
    out_dir.mkdir(parents=True)
    files = []
    for source, target, kind in ((code_ips, 'code.bin', 'ips'), (exheader, 'exheader.bin', 'replace')):
        shutil.copyfile(source, out_dir / Path(source).name)
        files.append(dict(file=Path(source).name, format=kind, target=target,
                          sha256=patchfile.digest(out_dir / Path(source).name)))
    game = dict(title_id=title_id.upper(), **({'version': game_version} if game_version else {}))
    entries = set(seeds) | set(elf_functions(elf) if elf else ())
    description = dict(platform='3ds', mod=mod, game=game,
                       requires={'code.bin': dict(sha256=code_sha256)}, files=files,
                       seeds={'code': [hexa(a) for a in sorted(entries)]})
    return patchfile.write(out_dir, description)


def apply(description, patch_dir, game_dir, out_dir):
    """Writes the patched code.bin and exheader.bin to out_dir.

    The IPS writes past the end of code.bin into what the original ExHeader
    declares as BSS; the patched code.bin grows to cover those bytes, as an
    emulator's code vector does once it includes the BSS pages.
    """
    patch_dir, game_dir, out_dir = Path(patch_dir), Path(game_dir), Path(out_dir)
    code = bytearray((game_dir / 'code.bin').read_bytes())
    expected = description['requires']['code.bin']['sha256']
    if patchfile.digest(game_dir / 'code.bin') != expected:
        raise ValueError(f'This patch is for the code.bin with SHA-256 {expected}')
    out_dir.mkdir(parents=True, exist_ok=True)
    for item in description['files']:
        data = (patch_dir / item['file']).read_bytes()
        if item['format'] == 'ips' and item['target'] == 'code.bin':
            for offset, chunk in read_ips(data):
                if len(code) < offset + len(chunk):
                    code.extend(bytes(offset + len(chunk) - len(code)))
                code[offset:offset + len(chunk)] = chunk
        elif item['format'] == 'replace':
            (out_dir / item['target']).write_bytes(data)
        else:
            raise ValueError(f'Unsupported 3DS patch file {item}')
    (out_dir / 'code.bin').write_bytes(code)
    return dict(format='modrelay-integration', version=1, platform='3ds', mod=description['mod'],
                modules={'code': hexa(CODE_BASE)}, init=[], seeds=description['seeds'],
                files={name: patchfile.digest(out_dir / name) for name in ('code.bin', 'exheader.bin')
                       if (out_dir / name).is_file()})
