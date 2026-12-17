"""Switch NSO and AArch64 ELF readers, and an NSO writer."""
import hashlib
import struct
from pathlib import Path

PAGE = 0x1000


def page_up(value):
    return (value + PAGE - 1) & ~(PAGE - 1)


class Nso:
    """An NSO module. Segments are (address, bytearray) for text, rodata, data."""

    def __init__(self, path, headers_only=False):
        raw = Path(path).read_bytes()
        if raw[:4] != b'NSO0' or len(raw) < 0x100:
            raise ValueError(f'Not an NSO: {path}')
        self.path = Path(path)
        self.header = bytearray(raw[:0x100])
        self.build_id = raw[0x40:0x60].hex()
        self.sha256 = hashlib.sha256(raw).hexdigest()
        self.bss = struct.unpack_from('<I', raw, 0x3c)[0]
        flags = struct.unpack_from('<I', raw, 12)[0]
        if flags & 0xc0:
            raise ValueError(f'{path}: Switch 2 segment compression is not supported')
        self.layout = []
        self.segments = []
        for i in range(3):
            offset, address, size = struct.unpack_from('<III', raw, 0x10 + i * 16)
            self.layout.append((address, size))
            if headers_only:
                continue
            compressed = flags & (1 << i)
            stored = struct.unpack_from('<I', raw, 0x60 + i * 4)[0] if compressed else size
            data = raw[offset:offset + stored]
            if compressed:
                import lz4.block
                data = lz4.block.decompress(data, uncompressed_size=size)
            if len(data) != size:
                raise ValueError(f'Truncated NSO segment in {path}')
            if flags & (1 << (i + 3)) and hashlib.sha256(data).digest() != raw[0xa0 + i * 32:0xc0 + i * 32]:
                raise ValueError(f'Invalid NSO segment hash in {path}')
            self.segments.append((address, bytearray(data)))

    def regions(self):
        """The page ranges a loader maps: (text, rodata, data+bss) as (offset, size)."""
        (text, text_size), (rodata, rodata_size), (data, data_size) = self.layout
        return ((text, page_up(text_size)), (rodata, page_up(rodata_size)),
                (data, page_up(data + data_size + self.bss) - data))

    def segment_of(self, address, size=1):
        for index, (start, data) in enumerate(self.segments):
            if start <= address and address + size <= start + len(data):
                return index
        return None

    def read(self, address, size):
        index = self.segment_of(address, size)
        if index is None:
            raise ValueError(f'Read outside initialized segments: {address:#x}')
        start, data = self.segments[index]
        return bytes(data[address - start:address - start + size])

    def word(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def patch(self, address, data):
        index = self.segment_of(address, len(data))
        if index is None:
            raise ValueError(f'Patch outside initialized segments: {address:#x}')
        start, segment = self.segments[index]
        segment[address - start:address - start + len(data)] = data

    def write(self, path):
        """Writes the module with fresh segment hashes; the build ID is kept.

        Segments are LZ4-compressed when the lz4 package is installed, else stored.
        """
        try:
            from lz4.block import compress
        except ImportError:
            compress = None
        header = self.header.copy()
        flags = struct.unpack_from('<I', header, 12)[0] & ~0x3f
        struct.pack_into('<I', header, 12, flags | (0x3f if compress else 0x38))
        output = bytearray(header)
        for i, (address, data) in enumerate(self.segments):
            output.extend(bytes((-len(output)) % 16))
            stored = compress(bytes(data), store_size=False) if compress else bytes(data)
            struct.pack_into('<I', output, 0x10 + i * 16, len(output))
            struct.pack_into('<I', output, 0x60 + i * 4, len(stored))
            output[0xa0 + i * 32:0xc0 + i * 32] = hashlib.sha256(data).digest()
            output.extend(stored)
        Path(path).write_bytes(output)


SHT_SYMTAB, SHT_RELA, SHT_NOBITS = 2, 4, 8
STT_FUNC = 2
R_AARCH64_RELATIVE = 1027


class Elf:
    """A little-endian AArch64 ELF64: sections, symbols and dynamic relocations."""

    def __init__(self, path):
        self.raw = Path(path).read_bytes()
        if self.raw[:6] != b'\x7fELF\x02\x01' or struct.unpack_from('<H', self.raw, 18)[0] != 183:
            raise ValueError(f'Expected a little-endian AArch64 ELF64: {path}')
        offset = struct.unpack_from('<Q', self.raw, 40)[0]
        stride, count, names = struct.unpack_from('<HHH', self.raw, 58)
        # (name, type, flags, address, offset, size, link, info, align, entsize)
        headers = [struct.unpack_from('<IIQQQQIIQQ', self.raw, offset + i * stride) for i in range(count)]
        strings = self._bytes(headers[names])
        self.sections = {self._string(strings, h[0]): h for h in headers}
        self.symbols = {}
        self.functions = set()
        self.relocated = set()
        for header in headers:
            if header[1] == SHT_RELA:
                for at in range(header[4], header[4] + header[5], header[9]):
                    self.relocated.add(struct.unpack_from('<Q', self.raw, at)[0])
            elif header[1] == SHT_SYMTAB:
                names = self._bytes(headers[header[6]])
                for at in range(header[4], header[4] + header[5], header[9]):
                    name, info, _, index, value, size = struct.unpack_from('<IBBHQQ', self.raw, at)
                    if not index:
                        continue
                    symbol = self._string(names, name)
                    if symbol:
                        self.symbols[symbol] = value
                    if info & 0xf == STT_FUNC:
                        self.functions.add(value)

    def _bytes(self, header):
        return self.raw[header[4]:header[4] + header[5]]

    @staticmethod
    def _string(table, offset):
        return table[offset:table.find(b'\0', offset)].decode('utf-8')

    def section(self, name):
        """The contents of a section, or empty bytes when the ELF has none."""
        header = self.sections.get(name)
        return b'' if header is None or header[1] == SHT_NOBITS else self._bytes(header)

    def section_range(self, name):
        header = self.sections.get(name)
        return (header[3], header[3] + header[5]) if header else (0, 0)
