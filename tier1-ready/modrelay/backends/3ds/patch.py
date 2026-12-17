"""Static ARM IPS packaging for 3DS game projects."""

import struct


def arm_branch(source, target, *, link=False):
    """Encode an ARM B or BL instruction, checking alignment and range."""
    displacement = target - source - 8
    if (source | target) & 3 or not -(1 << 25) <= displacement < (1 << 25):
        raise ValueError(f"Unencodable ARM branch from {source:#x} to {target:#x}")
    opcode = 0xEB000000 if link else 0xEA000000
    return struct.pack("<I", opcode | ((displacement >> 2) & 0xFFFFFF))


def blob_records(address, data, base=0x100000):
    """Split a blob loaded at a virtual address into IPS records."""
    chunk = 0xFFFC  # The largest word-aligned record.
    return [(address - base + start, data[start:start + chunk]) for start in range(0, len(data), chunk)]


def encode_ips(records):
    """Serialize non-overlapping IPS byte records."""
    patch = bytearray(b"PATCH")
    for offset, data in records:
        if not 0 <= offset <= 0xFFFFFF or offset == 0x454F46:
            raise ValueError(f"Invalid IPS record offset: {offset:#x}")
        if not 0 < len(data) <= 0xFFFF:
            raise ValueError(f"Invalid IPS record length at {offset:#x}")
        patch.extend(offset.to_bytes(3, "big"))
        patch.extend(len(data).to_bytes(2, "big"))
        patch.extend(data)
    end = 0
    for offset, data in sorted(records, key=lambda record: record[0]):
        if offset < end:
            raise ValueError(f"Overlapping IPS records at {offset:#x}")
        end = offset + len(data)
    return bytes(patch + b"EOF")


def read_ips(patch):
    """The (offset, bytes) records of an IPS patch, in file order."""
    if not patch.startswith(b"PATCH"):
        raise ValueError("Invalid IPS header")
    records = []
    cursor = 5
    while patch[cursor:cursor + 3] != b"EOF":
        if cursor + 5 > len(patch):
            raise ValueError("Truncated IPS record header")
        offset = int.from_bytes(patch[cursor:cursor + 3], "big")
        size = int.from_bytes(patch[cursor + 3:cursor + 5], "big")
        cursor += 5
        if not size or cursor + size > len(patch):
            raise ValueError("Invalid IPS byte record")
        records.append((offset, patch[cursor:cursor + size]))
        cursor += size
    if cursor + 3 != len(patch):
        raise ValueError("Invalid IPS trailer")
    return records


def apply_ips(code, patch):
    """Read the emitted byte records and apply them to a copy of the input."""
    result = bytearray(code)
    records = read_ips(patch)
    for offset, data in records:
        end = offset + len(data)
        if end > len(result):
            result.extend(bytes(end - len(result)))
        result[offset:end] = data
    return result, records
