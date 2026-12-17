"""Moved instructions behave as at their original address (Unicorn)."""
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT.parents[1] / 'build' / 'test-deps'))
from modrelay_recomp import arm64  # noqa: E402

try:
    import unicorn
    from unicorn import arm64_const as r
except ImportError:  # pragma: no cover
    unicorn = None

SOURCE, NEAR, FAR = 0x401000, 0x5400000, 0x40000000
LITERAL = SOURCE + 0x100
NOP = 0xd503201f


def machine(words_at):
    uc = unicorn.Uc(unicorn.UC_ARCH_ARM64, unicorn.UC_MODE_ARM)
    for base in (0x400000, NEAR, FAR, 0x7000000):
        uc.mem_map(base, 0x10000)
    uc.mem_write(SOURCE, arm64.pack([NOP] * 0x100))
    uc.mem_write(LITERAL, struct.pack('<QQ', 0x8877665544332211, 0xfedcba9876543210))
    for address, words in words_at.items():
        uc.mem_write(address, arm64.pack(words))
    for i in range(31):
        uc.reg_write(r.UC_ARM64_REG_X0 + i if i < 29 else (r.UC_ARM64_REG_X29, r.UC_ARM64_REG_X30)[i - 29],
                     0x7000000 + i * 0x100)
    uc.reg_write(r.UC_ARM64_REG_SP, 0x7008000)
    uc.reg_write(r.UC_ARM64_REG_CPACR_EL1, 3 << 20)
    return uc


def state(uc):
    registers = [r.UC_ARM64_REG_X0 + i for i in range(29)] + [r.UC_ARM64_REG_X29, r.UC_ARM64_REG_X30,
                                                              r.UC_ARM64_REG_NZCV]
    return [uc.reg_read(x) for x in registers]


@unittest.skipIf(unicorn is None, 'Unicorn is not installed')
class Relocation(unittest.TestCase):
    def check(self, word, setup=lambda uc: None):
        for destination in (NEAR, FAR):
            self.check_at(destination, word, setup)

    def check_at(self, destination, word, setup):
        reference = machine({SOURCE: [word]})
        setup(reference)
        reference.emu_start(SOURCE, 0, count=1)
        expected = reference.reg_read(r.UC_ARM64_REG_PC)
        moved = arm64.relocate(word, SOURCE, destination, SOURCE + 4)
        test = machine({SOURCE: [arm64.BRK], destination: moved})
        setup(test)
        test.emu_start(destination, expected, count=len(moved) + 1)
        self.assertEqual(test.reg_read(r.UC_ARM64_REG_PC), expected, f'{word:08x}')
        found, wanted = state(test), state(reference)
        if word & 0xfc000000 == 0x94000000:  # BL: the return address is in the slot.
            self.assertEqual(found[30], destination + 4 * (1 if destination == NEAR else 3))
            found[30] = wanted[30]
        if destination == FAR:
            found[17] = wanted[17]  # Far branches go through x17.
        self.assertEqual(found, wanted, f'{word:08x}')

    def test_plain(self):
        self.check(0x91000400)  # add x0, x0, #1
        self.check(0xa9bf7bfd)  # stp x29, x30, [sp, #-0x10]!

    def test_pc_relative_addresses(self):
        self.check(0xf0000001)  # adrp x1, +3 pages
        self.check(0x100091a2)  # adr x2, +0x1234

    def test_literal_loads(self):
        self.check(0x58000803)  # ldr x3, +0x100
        self.check(0x18000804)  # ldr w4, +0x100
        self.check(0x98000805)  # ldrsw x5, +0x100
        self.check(0xd8000800)  # prfm pldl1keep, +0x100

    def test_branches(self):
        self.check(0x14000010)  # b +0x40
        self.check(0x94000010)  # bl +0x40

    def test_conditional_branches(self):
        for nzcv in (0x40000000, 0):  # Z set, then clear.
            self.check(0x54000200, lambda uc, v=nzcv: uc.reg_write(r.UC_ARM64_REG_NZCV, v))  # b.eq +0x40
        for value in (0, 1):
            self.check(0xb4000206, lambda uc, v=value: uc.reg_write(r.UC_ARM64_REG_X6, v))  # cbz x6
            self.check(0x36180207, lambda uc, v=value: uc.reg_write(r.UC_ARM64_REG_X7, v << 3))  # tbz w7, #3

    def test_simd_literal_is_refused(self):
        with self.assertRaises(arm64.ArmError):
            arm64.relocate(0x9c000800, SOURCE, NEAR, SOURCE + 4)  # ldr q0, +0x100

    def test_branch_range(self):
        with self.assertRaises(arm64.ArmError):
            arm64.b(0, 1 << 27)
        self.assertEqual(arm64.branch_target(arm64.b(0x1000, 0x800), 0x1000), 0x800)
        self.assertEqual(arm64.far_target(arm64.far_branch(0x401234, FAR + 0x40), 0x401234), FAR + 0x40)

    def test_sequence_falls_through(self):
        # Two moved instructions run one after the other, then resume.
        first = arm64.relocate(0x54000200, SOURCE, FAR)  # b.eq +0x40
        second = arm64.relocate(0x91000400, SOURCE + 4, FAR + 4 * len(first), SOURCE + 8)
        for nzcv, expected in ((0x40000000, SOURCE + 0x40), (0, SOURCE + 8)):
            uc = machine({FAR: first + second})
            uc.reg_write(r.UC_ARM64_REG_NZCV, nzcv)
            uc.emu_start(FAR, expected, count=12)
            self.assertEqual(uc.reg_read(r.UC_ARM64_REG_PC), expected)
            self.assertEqual(uc.reg_read(r.UC_ARM64_REG_X0), 0x7000000 + (expected == SOURCE + 8))


if __name__ == '__main__':
    unittest.main()
