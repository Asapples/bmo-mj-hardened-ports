"""The recomp build's __extenddftf2 (backends/switch/recomp/extenddftf2.s) in
Unicorn: exact long doubles for normal, subnormal, zero, infinite and NaN
doubles, the high half written without FMOV Vd.D[1]. Needs devkitA64."""
import math
import os
import random
import struct
import subprocess
import sys
import tempfile
import unittest
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'build' / 'test-deps'))
SOURCE = ROOT / 'backends' / 'switch' / 'recomp' / 'extenddftf2.s'


def tools():
    for root in (os.environ.get('DEVKITPRO', ''), 'C:/devkitPro', '/opt/devkitpro'):
        for suffix in ('.exe', ''):
            bin_dir = Path(root) / 'devkitA64' / 'bin'
            if root and (bin_dir / f'aarch64-none-elf-as{suffix}').exists():
                return bin_dir / f'aarch64-none-elf-as{suffix}', bin_dir / f'aarch64-none-elf-objcopy{suffix}'
    return Path('aarch64-none-elf-as'), Path('aarch64-none-elf-objcopy')


AS, OBJCOPY = tools()
try:
    from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM
    from unicorn import arm64_const as a
except ImportError:  # pragma: no cover
    Uc = None


def quad(value):
    """The IEEE binary128 bits of a double, as (high, low)."""
    bits = struct.unpack('<Q', struct.pack('<d', value))[0]
    sign = bits >> 63 << 127
    if math.isnan(value):
        return divmod(sign | 0x7fff << 112 | 1 << 111 | (bits & (1 << 52) - 1) << 60, 1 << 64)
    if math.isinf(value):
        return divmod(sign | 0x7fff << 112, 1 << 64)
    if value == 0:
        return divmod(sign, 1 << 64)
    mantissa, exponent = math.frexp(abs(value))  # value = mantissa * 2**exponent, mantissa in [0.5, 1)
    fraction = (Fraction(mantissa) * 2 - 1) * (1 << 112)
    assert fraction.denominator == 1
    return divmod(sign | (exponent - 1 + 16383) << 112 | int(fraction), 1 << 64)


@unittest.skipIf(Uc is None or not AS.exists(), 'needs Unicorn and devkitA64')
class ExtendDoubleToQuad(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as folder:
            obj, raw = Path(folder) / 'f.o', Path(folder) / 'f.bin'
            subprocess.run([str(AS), str(SOURCE), '-o', str(obj)], check=True)
            subprocess.run([str(OBJCOPY), '-O', 'binary', '-j', '.text.__extenddftf2', str(obj), str(raw)],
                           check=True)
            cls.code = raw.read_bytes()

    def test_no_fmov_to_the_high_half(self):
        words = struct.unpack(f'<{len(self.code) // 4}I', self.code)
        self.assertFalse([w for w in words if w & 0xffffffe0 == 0x9eaf0000], 'FMOV Vd.D[1], Xn')

    def test_values(self):
        vm = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        vm.mem_map(0x10000, 0x1000)
        vm.mem_write(0x10000, self.code)
        vm.reg_write(a.UC_ARM64_REG_CPACR_EL1, 3 << 20)
        stop = 0x10000 + len(self.code)
        rng = random.Random(1)
        values = [0.0, -0.0, 1.0, -2.5, math.pi, 1e308, -1e-308, 5e-324, -5e-324, 2.2250738585072009e-308,
                  2.2250738585072014e-308, math.inf, -math.inf, math.nan, -math.nan,
                  struct.unpack('<d', struct.pack('<Q', 0x7ff0000000000001))[0]]
        values += [struct.unpack('<d', struct.pack('<Q', rng.getrandbits(64)))[0] for _ in range(2000)]
        values += [struct.unpack('<d', struct.pack('<Q', rng.getrandbits(52) | rng.getrandbits(1) << 63))[0]
                   for _ in range(500)]  # subnormals
        for value in values:
            bits = struct.unpack('<Q', struct.pack('<d', value))[0]
            vm.reg_write(a.UC_ARM64_REG_Q0, bits)
            vm.reg_write(a.UC_ARM64_REG_LR, stop)
            vm.emu_start(0x10000, stop)
            result = vm.reg_read(a.UC_ARM64_REG_Q0)
            self.assertEqual(divmod(result, 1 << 64), quad(value), f'{value!r} ({bits:#018x})')


if __name__ == '__main__':
    unittest.main()
