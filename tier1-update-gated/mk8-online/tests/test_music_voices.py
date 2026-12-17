import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'toolchain'))
from music_voices import prepare


def word(buf, offset, value):
    struct.pack_into('<I', buf, offset, value)


def stream(key):
    buf = bytearray(256)
    buf[:6] = b'FSTM\xff\xfe'
    word(buf, 24, 48)
    buf[48:52] = b'INFO'
    word(buf, 60, 40)
    buf[96] = 2
    word(buf, 76, 72)
    word(buf, 128, 1)
    word(buf, 136, 24)
    word(buf, 156, 24)
    buf[176:208] = key
    return buf


def bank(event, key):
    buf = bytearray(384)
    buf[:4] = b'BARS'
    word(buf, 12, 1)
    word(buf, 20, 32)
    word(buf, 24, 128)
    buf[32:36] = b'AMTA'
    word(buf, 56, 48)
    buf[80:84] = b'STRG'
    buf[88:88+len(event)] = event
    buf[128:132] = b'FWAV'
    word(buf, 152, 48)
    buf[176:180] = b'INFO'
    buf[184] = 2
    word(buf, 204, 1)
    word(buf, 212, 24)
    word(buf, 240, 32)
    buf[260:292] = key
    return buf


class MusicVoicesTests(unittest.TestCase):
    def test_star_voices_and_coefficients_shared_with_non_star_audio(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            audio = root/'Audio'
            audio.mkdir()
            track, player, opponent = (bytes([n])*32 for n in range(1, 4))
            (audio/'pBGM_COURSE.bfstm').write_bytes(stream(track))
            (audio/'BGM.bars').write_bytes(bank(b'BGM_ITM_STAR_STATE_PL', player))
            (audio/'StaticKart.bars').write_bytes(bank(b'BGM_ITM_STAR_STATE_EN', opponent))
            course = root/'Course'
            course.mkdir()
            index = prepare(root, root)
            self.assertEqual(index.read_bytes(), b'MK8STAR1'+player+opponent)
            (course/'Course.bars').write_bytes(bank(b'SE_COURSE', opponent))
            (audio/'Other.bfstm').write_bytes(stream(player))
            self.assertEqual(prepare(root, root).read_bytes(), b'MK8STAR1')
            (audio/'Other.bfstm').unlink()
            self.assertEqual(prepare(root, root).read_bytes(), b'MK8STAR1'+player)
            (course/'Unknown.bars').write_bytes(b'BARS')
            self.assertEqual(prepare(root, root).read_bytes(), b'MK8STAR1')
