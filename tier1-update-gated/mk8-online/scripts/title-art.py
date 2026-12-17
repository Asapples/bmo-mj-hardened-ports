"""Decode the 4.0.1 title art into the player's launcher data folder."""
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'toolchain'))
from ctgp_pack import bntx_textures, yaz0_decode
from mii_resource_nx import deswizzle
from native import ROOT, TARGET_FLAGS, WINDOWS, cc, compiler_env


BACKGROUND = 'UI/cmn/menu_title/TitleBGDemo_00^u.szs'
BACKGROUND_SHA256 = '7e4d9f3635e9f9e1e0cc4774de745a669db4470cd72aebb56cff74695af30b5a'


def archive(romfs):
    with (romfs / BACKGROUND).open('rb') as stream:
        packed = stream.read(16 * 1024 * 1024 + 1)
    if hashlib.sha256(packed).hexdigest() != BACKGROUND_SHA256:
        raise ValueError('Unsupported 4.0.1 title art')
    return yaz0_decode(packed)


def texture(data, name, expected):
    fmt, width, height, mips, size, layout, start = bntx_textures(data)[name]
    if (fmt, width, height) != expected or mips != 1 or not 0 <= start < start + size <= len(data):
        raise ValueError('Unexpected title texture: ' + name)
    return data[start:start + size], layout


def png(width, height, pixels):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

    stride = width * 4
    rows = b''.join(b'\0' + pixels[i:i + stride] for i in range(0, len(pixels), stride))
    header = struct.pack('>2I5B', width, height, 8, 6, 0, 0, 0)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) + chunk(b'IDAT', zlib.compress(rows, 3)) + chunk(b'IEND', b'')


def extract(romfs, output):
    # This N64 Rainbow Road title texture already includes the logo.
    background, bg_layout = texture(archive(romfs), 'TitleBGDemo_00^u', (0x2006, 1920, 1080))
    output.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output) as temp:
        temp = Path(temp)
        helper = temp / ('decode.exe' if WINDOWS else 'decode')
        headers = ROOT / 'upstream/smm2recomp/recomp/third_party/bcdec'
        subprocess.run([*cc(), *TARGET_FLAGS, '-O2', '-I', headers, ROOT / 'scripts/title-art.c',
                        '-o', helper], check=True, env=compiler_env())
        blocks = deswizzle(background, 480, 270, 16, bg_layout)
        pixels = subprocess.run([helper], input=blocks, stdout=subprocess.PIPE, check=True).stdout
        if len(pixels) != 1920 * 1080 * 4:
            raise ValueError('Incomplete title background')
        path = temp / 'banner.png'
        path.write_bytes(png(1920, 1080, pixels))
        path.replace(output / path.name)


if __name__ == '__main__':
    extract(Path(sys.argv[1]), Path(sys.argv[2]))
