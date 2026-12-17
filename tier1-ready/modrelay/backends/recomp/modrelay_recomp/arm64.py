"""AArch64 encodings for hook branches, slot heads and moved instructions."""
import struct

BRK = 0xd4200000
X16, X30 = 16, 30


class ArmError(ValueError):
    pass


def _signed(value, bits):
    return value - (1 << bits) if value & (1 << (bits - 1)) else value


def _offset(source, target, bits, name):
    delta = target - source
    if delta % 4 or not -(1 << (bits + 1)) <= delta < 1 << (bits + 1):
        raise ArmError(f'{name} out of range: {source:#x} -> {target:#x}')
    return (delta >> 2) & ((1 << bits) - 1)


def b(source, target):
    return 0x14000000 | _offset(source, target, 26, 'B')


def bl(source, target):
    return 0x94000000 | _offset(source, target, 26, 'BL')


def branch_target(word, address):
    """The target of an unconditional B at `address`, or None."""
    if word & 0xfc000000 != 0x14000000:
        return None
    return address + _signed(word & 0x3ffffff, 26) * 4


def adrp(register, source, target):
    delta = (target >> 12) - (source >> 12)
    if not -(1 << 20) <= delta < 1 << 20:
        raise ArmError(f'ADRP out of range: {source:#x} -> {target:#x}')
    delta &= (1 << 21) - 1
    return 0x90000000 | (delta & 3) << 29 | (delta >> 2) << 5 | register


def add_low12(register, target):
    return 0x91000000 | (target & 0xfff) << 10 | register << 5 | register


def ldr_w_low12(destination, base, target):
    if target & 3:
        raise ArmError(f'Unaligned 32-bit flag: {target:#x}')
    return 0xb9400000 | ((target & 0xfff) >> 2) << 10 | base << 5 | destination


def cbz_w(register, source, target):
    return 0x34000000 | _offset(source, target, 19, 'CBZ') << 5 | register


STUR_LR = 0xf81f03fe  # stur x30, [sp, #-0x10]
LDUR_LR = 0xf85f03fe  # ldur x30, [sp, #-0x10]


FAR_REGISTER = 17
BR_X17, BLR_X17 = 0xd61f0000 | FAR_REGISTER << 5, 0xd63f0000 | FAR_REGISTER << 5


def far_branch(source, target, link=False):
    """adrp/add/br x17: a 3-instruction branch to +-4 GiB, x17 as scratch like exlaunch."""
    return [adrp(FAR_REGISTER, source, target), add_low12(FAR_REGISTER, target),
            BLR_X17 if link else BR_X17]


def jump(source, target, link=False):
    """B or BL when the target is within 128 MiB, else a far branch."""
    try:
        return [bl(source, target) if link else b(source, target)]
    except ArmError:
        return far_branch(source, target, link)


def far_target(words, address):
    """The target of a far_branch at `address`, or None."""
    first, second, third = words
    if first & 0x9f00001f != 0x90000000 | FAR_REGISTER or third != BR_X17 or \
            second & 0xffc003ff != 0x91000000 | FAR_REGISTER << 5 | FAR_REGISTER:
        return None
    page = _signed(((first >> 5) & 0x7ffff) << 2 | (first >> 29) & 3, 21)
    return (address & ~0xfff) + (page << 12) + ((second >> 10) & 0xfff)


def relocate(word, source, destination, resume=None):
    """Words that execute the instruction found at `source` from `destination`.

    Execution then continues at `resume` (normally source + 4), or falls
    through to the next word when resume is None. Every PC-relative form is
    rewritten for its new address; a branch out of range becomes a far branch
    through x17. Otherwise the sequence only uses the instruction's own
    destination register as scratch.
    """
    out = []

    def here():
        return destination + 4 * len(out)

    def back():
        if resume is not None:
            out.extend(jump(here(), resume))

    top = word & 0xfc000000
    if top in (0x14000000, 0x94000000):  # B / BL
        target = source + _signed(word & 0x3ffffff, 26) * 4
        out.extend(jump(here(), target, link=top == 0x94000000))
        if top == 0x94000000:
            back()
        return out
    conditional = None
    if word & 0xff000010 == 0x54000000:  # B.cond
        conditional = (5, 19)
    elif word & 0x7e000000 in (0x34000000, 0x36000000):  # CBZ/CBNZ, TBZ/TBNZ
        conditional = (5, 19) if word & 0x7e000000 == 0x34000000 else (5, 14)
    if conditional:
        shift, bits = conditional
        mask = ((1 << bits) - 1) << shift
        target = source + _signed((word & mask) >> shift, bits) * 4
        # Taken: skip the not-taken branch, to a branch to the target.
        if resume is None:
            taken = jump(here() + 8, target)
            not_taken = [b(here() + 4, here() + 8 + 4 * len(taken))]
        else:
            not_taken = jump(here() + 4, resume)
            taken = jump(here() + 4 + 4 * len(not_taken), target)
        out.append((word & ~mask) | (1 + len(not_taken)) << shift)
        out += not_taken + taken
        return out
    if word & 0x9f000000 == 0x10000000:  # ADR
        register = word & 31
        immediate = _signed(((word >> 5) & 0x7ffff) << 2 | (word >> 29) & 3, 21)
        target = source + immediate
        out += [adrp(register, here(), target), add_low12(register, target)]
        back()
        return out
    if word & 0x9f000000 == 0x90000000:  # ADRP
        register = word & 31
        immediate = _signed(((word >> 5) & 0x7ffff) << 2 | (word >> 29) & 3, 21)
        target = (source & ~0xfff) + (immediate << 12)
        out.append(adrp(register, here(), target))
        back()
        return out
    if word & 0x3b000000 == 0x18000000:  # LDR (literal)
        if word & 0x04000000:
            raise ArmError(f'SIMD literal load at {source:#x} cannot be moved: {word:08x}')
        opc, register = word >> 30, word & 31
        target = source + _signed((word >> 5) & 0x7ffff, 19) * 4
        if opc == 3:  # PRFM: a hint, safe to drop.
            back()
            return out
        load = {0: 0xb9400000, 1: 0xf9400000, 2: 0xb9800000}[opc]
        out += [adrp(register, here(), target), add_low12(register, target),
                load | register << 5 | register]
        back()
        return out
    out.append(word)
    back()
    return out


def pack(words):
    return struct.pack(f'<{len(words)}I', *words)
