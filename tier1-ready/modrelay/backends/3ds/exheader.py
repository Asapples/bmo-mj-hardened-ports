"""ExHeader edits for injected 3DS game modules.

Each edit keeps the title's existing entries and changes both copies of the
access control info (the application's and the one checked by the kernel).
"""

import struct

CODE_BASE = 0x100000
SERVICE_TABLES = (0x250, 0x650)
SVC_TABLES = (0x370, 0x770)
SVC_DESCRIPTORS = 28
MEMORY_MODE_OFFSET = 0x20E


def allow_service(header, name):
    """Add a service to the access lists, in a free slot."""
    service = name.encode().ljust(8, b"\0")
    if len(service) != 8:
        raise ValueError(f"Invalid service name: {name}")
    for start in SERVICE_TABLES:
        services = [bytes(header[i:i + 8]) for i in range(start, start + 0x100, 8)]
        if service in services:
            continue
        slot = next((i for i, value in enumerate(services) if value == bytes(8)), None)
        if slot is None:
            raise SystemExit(f"No free service ACL slot for {name}")
        header[start + slot * 8:start + slot * 8 + 8] = service


def allow_svc(header, number):
    """Allow one more system call, keeping the existing descriptors."""
    group, bit = divmod(number, 24)
    descriptor = 0xF0000000 | (group << 24)
    for start in SVC_TABLES:
        slots = range(start, start + SVC_DESCRIPTORS * 4, 4)
        slot = next((i for i in slots if struct.unpack_from("<I", header, i)[0] >> 24 == descriptor >> 24), None)
        if slot is None:
            slot = next((i for i in slots if struct.unpack_from("<I", header, i)[0] == 0xFFFFFFFF), None)
            if slot is None:
                raise SystemExit(f"No ExHeader descriptor available for svc {number:#x}")
            struct.pack_into("<I", header, slot, descriptor)
        current, = struct.unpack_from("<I", header, slot)
        struct.pack_into("<I", header, slot, current | (1 << bit))


def set_application_memory_mode(header, mode):
    """Request an Old 3DS application memory mode (0: 64 MiB, 3: 80 MiB)."""
    flags = header[MEMORY_MODE_OFFSET]
    if flags >> 4:
        raise SystemExit("Unexpected source application memory mode")
    header[MEMORY_MODE_OFFSET] = (flags & 0x0F) | (mode << 4)


def configure_luma(header, patch_end):
    """Prepare a code.ips + exheader.bin pair for Luma3DS game patching.

    Luma bounds IPS records by the file-backed segment sizes: extend .data
    through the last record and leave the remaining zero pages in BSS, so the
    mapped size is unchanged. Allow svcControlProcessMemory, which the module
    uses to make its own code ranges executable.
    Returns (data address, end of file-backed data, end of the mapped range).
    """
    data_address, _, old_data_size, old_bss_size = struct.unpack_from("<4I", header, 0x30)
    data_end = (CODE_BASE + patch_end + 0xFFF) & ~0xFFF
    address_limit = (data_address + old_data_size + old_bss_size + 0xFFF) & ~0xFFF
    if not data_address < data_end <= address_limit:
        raise SystemExit("The IPS records exceed the module's mapped range")
    data_size = data_end - data_address
    struct.pack_into("<3I", header, 0x34, data_size >> 12, data_size, address_limit - data_end)
    allow_svc(header, 0x70)
    return data_address, data_end, address_limit


def fingerprint(words):
    """FNV-1a over 32-bit words, as checked by the module at runtime."""
    value = 2166136261
    for word in words:
        value = ((value ^ word) * 16777619) & 0xFFFFFFFF
    return value
