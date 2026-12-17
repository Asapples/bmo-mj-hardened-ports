"""A 3DS patch: the IPS applied past the end of code.bin, the ExHeader replaced."""
import hashlib
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from modrelay_recomp import apply, ctr  # noqa: E402


class Ctr(unittest.TestCase):
    def test_apply(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            game, built, patch = root / 'game', root / 'built', root / 'patch'
            for path in (game, built):
                path.mkdir()
            code = bytes(range(16)) * 4
            (game / 'code.bin').write_bytes(code)
            (game / 'exheader.bin').write_bytes(b'old')
            # One record inside code.bin, one in what was BSS.
            ips = b'PATCH' + (4).to_bytes(3, 'big') + (2).to_bytes(2, 'big') + b'\xaa\xbb' + \
                  (0x50).to_bytes(3, 'big') + (1).to_bytes(2, 'big') + b'\xcc' + b'EOF'
            (built / 'code.ips').write_bytes(ips)
            (built / 'exheader.bin').write_bytes(b'new')
            ctr.make_patch(patch, code_ips=built / 'code.ips', exheader=built / 'exheader.bin',
                           code_sha256=hashlib.sha256(code).hexdigest(), mod=dict(name='Test', version='1'),
                           title_id='0004000000000000', game_version='1.0', seeds=[0x100001, 0x100040])
            report = apply(patch, game, root / 'out')
            patched = (root / 'out' / 'code.bin').read_bytes()
            self.assertEqual(patched[4:6], b'\xaa\xbb')
            self.assertEqual(len(patched), 0x51)
            self.assertEqual(patched[0x40:0x50], bytes(16))
            self.assertEqual(patched[0x50], 0xcc)
            self.assertEqual((root / 'out' / 'exheader.bin').read_bytes(), b'new')
            self.assertEqual(report['seeds'], {'code': ['0x100001', '0x100040']})
            (game / 'code.bin').write_bytes(bytes(64))
            with self.assertRaisesRegex(ValueError, 'SHA-256'):
                apply(patch, game, root / 'again')


if __name__ == '__main__':
    unittest.main()
