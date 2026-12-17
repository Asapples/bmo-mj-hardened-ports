"""A Switch patch applied to a small synthetic game: checks, layout table, hooks."""
import hashlib
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT.parents[1] / 'build' / 'test-deps'))
from modrelay_recomp import apply, arm64, patchfile, switch  # noqa: E402
from modrelay_recomp.formats import Nso  # noqa: E402

try:
    import unicorn  # noqa: F401
    from modrelay_recomp.verify import verify
except ImportError:  # pragma: no cover
    verify = None

BUILD_ID = bytes(range(32))
RET = 0xd65f03c0


def nso(path, text, rodata=b'\0' * 0x1000, data=b'\0' * 0x1000, bss=0x1000, build_id=BUILD_ID):
    """An uncompressed NSO with page-aligned segments."""
    header = bytearray(0x100)
    header[:4] = b'NSO0'
    body, address = bytearray(), 0
    for i, segment in enumerate((text, rodata, data)):
        struct.pack_into('<III', header, 0x10 + i * 16, 0x100 + len(body), address, len(segment))
        header[0xa0 + i * 32:0xc0 + i * 32] = hashlib.sha256(segment).digest()
        body += segment
        address += (len(segment) + 0xfff) & ~0xfff
    struct.pack_into('<I', header, 12, 0x38)  # Segment hashes checked, not compressed.
    struct.pack_into('<I', header, 0x3c, bss)
    header[0x40:0x60] = build_id
    Path(path).write_bytes(bytes(header + body))


def words(*values, size=0x1000):
    return arm64.pack(list(values) + [0xd503201f] * (size // 4 - len(values)))


class Toolkit(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.root = Path(self.folder.name)
        self.game, self.patch = self.root / 'exefs', self.root / 'patch'
        self.game.mkdir()
        (self.patch / 'exefs').mkdir(parents=True)
        # main: a function at 0x100 that adds one to x0.
        text = bytearray(words())
        text[0x100:0x108] = arm64.pack([0x91000400, RET])
        nso(self.game / 'main', bytes(text))
        nso(self.game / 'sdk', words())
        # The mod: a blank slot at 0x40, a callback returning 42 at 0x200, the
        # layout table at data+0x100 and the hook's flag at data+0x800.
        module = bytearray(words())
        module[0x40:0xc0] = arm64.pack([arm64.BRK] * 32)
        module[0x200:0x208] = arm64.pack([0xd2800540, RET])
        nso(self.patch / 'exefs' / 'subsdk9', bytes(module))
        self.description = dict(
            platform='switch', mod=dict(name='Test', id='test', version='1'),
            game=dict(title_id='0100000000000000', version='1.0.0'),
            requires=dict(main=dict(build_id=BUILD_ID.hex())),
            module=dict(name='subsdk9', file='exefs/subsdk9',
                        sha256=patchfile.digest(self.patch / 'exefs' / 'subsdk9'),
                        init='0x200', layout='0x2100'),
            hooks=[dict(site='0x100', kind='function', slot='0x40', callback='0x200', flag='0x2800',
                        original=['91000400', 'd65f03c0', 'd503201f'])],
            seeds={'main': ['0x104'], 'subsdk9': ['0x40', '0x60', '0x200']}, svcs=[])
        patchfile.write(self.patch, self.description)
        self.bases = {'main': 0x8000000, 'sdk': 0x8200000, 'subsdk9': 0x8400000}

    def tearDown(self):
        self.folder.cleanup()

    def test_apply_writes_branch_slot_and_layout(self):
        out = self.root / 'out'
        report = apply(self.patch, self.game, out, self.bases)
        main, module = Nso(out / 'main'), Nso(out / 'subsdk9')
        self.assertEqual(main.build_id, BUILD_ID.hex())
        self.assertEqual(arm64.branch_target(main.word(0x100), 0x8000100), 0x8400040)
        self.assertEqual(module.word(0x40 + switch.ORIGINALS), 0x91000400)
        self.assertEqual(module.word(0x40 + switch.SLOT_SIZE - 4), 0x100)
        magic, version, count = switch.LAYOUT_HEADER.unpack(module.read(0x2100, switch.LAYOUT_HEADER.size))
        self.assertEqual((magic, version, count), (switch.LAYOUT_MAGIC, 1, len(switch.MODULES)))
        entries = module.read(0x2100 + switch.LAYOUT_HEADER.size, switch.LAYOUT_ENTRY.size * count)
        table = dict(zip(switch.MODULES, switch.LAYOUT_ENTRY.iter_unpack(entries)))
        self.assertEqual(table['main'], (-0x400000, 0x1000, 0x1000, 0x1000, 0x2000, 0x2000))
        self.assertEqual(table['sdk'][0], -0x200000)
        self.assertEqual(table['subsdk9'][0], 0)
        self.assertEqual(table['rtld'], (0,) * 6)
        self.assertEqual(report['init'], [dict(module='subsdk9', address='0x8400200')])
        self.assertEqual(report['seeds']['main'], ['0x8000104'])
        self.assertEqual(report['files']['main'], patchfile.digest(out / 'main'))

    @unittest.skipIf(verify is None, 'Unicorn is not installed')
    def test_hooks_run(self):
        self.assertEqual(verify(self.patch, self.game, self.bases), 1)

    @unittest.skipIf(verify is None, 'Unicorn is not installed')
    def test_far_module(self):
        far = {**self.bases, 'subsdk9': 0x8000000 + (1 << 30)}
        main, _, report = switch.prepare(patchfile.load(self.patch), self.patch, {'main': self.game / 'main'}, far)
        self.assertEqual(report['far_hooks'], 1)
        self.assertEqual(arm64.far_target([main.word(0x100 + 4 * i) for i in range(3)], 0x8000100), far['subsdk9'] + 0x40)
        self.assertEqual(verify(self.patch, self.game, far), 1)

    def test_refuses_another_main(self):
        nso(self.game / 'main', words(), build_id=bytes(32))
        with self.assertRaisesRegex(ValueError, 'This patch is for main'):
            apply(self.patch, self.game, self.root / 'out', self.bases)

    def test_refuses_a_changed_instruction(self):
        text = bytearray(words())
        text[0x100:0x104] = arm64.pack([0xd503201f])
        nso(self.game / 'main', bytes(text))
        with self.assertRaisesRegex(ValueError, 'expected 91000400'):
            apply(self.patch, self.game, self.root / 'out', self.bases)

    def test_refuses_an_occupied_module_slot(self):
        nso(self.game / 'subsdk9', words())
        with self.assertRaisesRegex(ValueError, 'already has a subsdk9'):
            apply(self.patch, self.game, self.root / 'out', self.bases)

    def test_needs_both_bases(self):
        with self.assertRaisesRegex(ValueError, 'no base for subsdk9'):
            apply(self.patch, self.game, self.root / 'out', {'main': 0x8000000})

    def test_refuses_a_changed_module(self):
        nso(self.patch / 'exefs' / 'subsdk9', words())
        with self.assertRaisesRegex(ValueError, 'does not match'):
            apply(self.patch, self.game, self.root / 'out', self.bases)

    def stub_main(self):
        """main with a PLT stub at 0x100 for nvnBootstrapLoader, its GOT entry at data+8."""
        text = bytearray(words())
        text[4:8] = struct.pack('<I', 0x10)
        text[0x10:0x18] = b'MOD0' + struct.pack('<i', 0x2100 - 0x10)
        text[0x100:0x110] = arm64.pack([0x90000010 | 2 << 29, 0xf9400211 | 1 << 10, 0x91002210, 0xd61f0220])
        rodata = bytearray(0x1000)
        struct.pack_into('<I', rodata, 24, 1)  # Symbol 1, named at strtab+1.
        rodata[0x101:0x114] = b'nvnBootstrapLoader\0'
        struct.pack_into('<QQq', rodata, 0x200, 0x2008, 1 << 32 | 1026, 0)  # JUMP_SLOT
        data = bytearray(0x1000)
        for i, (tag, value) in enumerate(((5, 0x1100), (6, 0x1000), (23, 0x1200), (2, 24))):
            struct.pack_into('<QQ', data, 0x100 + 16 * i, tag, value)
        nso(self.game / 'main', bytes(text), bytes(rodata), bytes(data))

    def test_finds_import_stubs(self):
        self.stub_main()
        self.assertEqual(switch.import_stubs(Nso(self.game / 'main')), {'nvnBootstrapLoader': (0x100, 0x2008)})

    def test_reads_import_records(self):
        raw = struct.pack('<4Q', 0x40, 0x200, 0x2800, 0x2808) + b'nvnBootstrapLoader\0'
        raw += bytes(-len(raw) % 8) + struct.pack('<4Q', 0xc0, 0x300, 0x2804, 0x2810) + b'f\0' + bytes(6)
        self.assertEqual(switch.import_records(raw),
                         [('nvnBootstrapLoader', 0x40, 0x200, 0x2800, 0x2808), ('f', 0xc0, 0x300, 0x2804, 0x2810)])

    @unittest.skipIf(verify is None, 'Unicorn is not installed')
    def test_hooks_an_import_stub(self):
        self.stub_main()
        main = Nso(self.game / 'main')
        self.description['requires']['main']['build_id'] = main.build_id
        self.description['hooks'][0]['original'] = [f'{main.word(0x100 + 4 * i):08x}' for i in range(3)]
        patchfile.write(self.patch, self.description)
        self.assertEqual(verify(self.patch, self.game, self.bases), 1)
        far = {**self.bases, 'subsdk9': 0x8000000 + (1 << 30)}
        self.assertEqual(verify(self.patch, self.game, far), 1)

    def test_refuses_another_format_version(self):
        with self.assertRaisesRegex(ValueError, 'Unsupported'):
            patchfile.validate({**self.description, 'format': patchfile.FORMAT, 'version': 2})


if __name__ == '__main__':
    unittest.main()
