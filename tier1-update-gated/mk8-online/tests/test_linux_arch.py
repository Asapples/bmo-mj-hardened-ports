"""Linux builds the game code for the host's architecture: x86-64 unchanged, AArch64 added (#309)."""
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'toolchain'))
from native import build_target  # noqa: E402


class LinuxArchTests(unittest.TestCase):
    def test_x86_64_linux_is_unchanged(self):
        self.assertEqual(build_target(False, 'x86_64'),
                         ('x86_64-linux-gnu', ['--target=x86_64-linux-gnu', '-march=x86-64-v2'], 'mk8-linux-x86_64-v1',
                          'x86-64-v2', ['-mcmodel=large']))

    def test_aarch64_linux_targets_the_host(self):
        for machine in ('aarch64', 'arm64', 'AArch64'):
            target, flags, abi, level, model = build_target(False, machine)
            self.assertEqual(target, 'aarch64-linux-gnu')
            self.assertEqual(flags, ['--target=aarch64-linux-gnu', '-march=armv8-a'])
            # its own ABI id, so an x86-64 game library is never loaded on ARM (and the reverse)
            self.assertEqual(abi, 'mk8-linux-aarch64-v1')
            self.assertEqual(level, 'armv8-a')
            # clang refuses -mcmodel=large with -fPIC on AArch64; the default model reaches +-4 GB
            self.assertEqual(model, [])

    def test_windows_is_unchanged(self):
        for machine in ('AMD64', 'ARM64'):  # (Windows on ARM runs the x86-64 build under emulation)
            self.assertEqual(build_target(True, machine),
                             ('x86_64-windows-gnu', ['-target', 'x86_64-windows-gnu', '-mcpu=x86_64_v2'], 'dev',
                              'x86-64-v2', []))

    def test_build_paths_use_the_shared_flags(self):
        native_text = (ROOT/'toolchain/native.py').read_text(encoding='utf-8')
        host_text = (ROOT/'toolchain/host.py').read_text(encoding='utf-8')
        setup_text = (ROOT/'scripts/setup-linux.py').read_text(encoding='utf-8')
        self.assertIn("['-fPIC', *LINUX_CODE_MODEL, '-DGAMELIB_ID", native_text)
        self.assertIn("'-fPIC', *LINUX_CODE_MODEL, '-shared'", host_text)
        self.assertIn("write_text(GAME_ABI_ID+' '+CPU_LEVEL+'\\n'", host_text)
        self.assertNotIn('-mcmodel=large', host_text)
        self.assertIn('["--target=aarch64-linux-gnu", "-march=armv8-a"] if arm', setup_text)
        # the generated C keeps the portable FP/SIMD lowering, which the guest patches are written against
        for profile in (ROOT/'games/mk8d/profiles').glob('*.json'):
            self.assertIn('"simd": "c"', profile.read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()


class LinuxWorkersTests(unittest.TestCase):
    """Linux compiles with every thread but two as memory allows, as Windows does (a Steam Deck: 6, not 4)."""

    def workers(self, logical, available):
        import native
        from unittest.mock import patch
        with patch.object(native.os, 'name', 'posix'), patch.object(native.os, 'cpu_count', return_value=logical), \
                patch.dict(native.os.environ, {}, clear=False), \
                patch.object(native, 'linux_available_memory', return_value=available):
            native.os.environ.pop('MK8_NATIVE_JOBS', None)
            return native.default_workers()

    def test_steam_deck_and_desktops(self):
        gib = 1024**3
        self.assertEqual(self.workers(8, 11 * gib), 6)       # Steam Deck: 4 cores / 8 threads, 16 GB shared
        self.assertEqual(self.workers(16, 28 * gib), 14)
        self.assertEqual(self.workers(32, 60 * gib), 16)     # (at most 16)
        self.assertEqual(self.workers(16, 2 * gib), 3)       # little free memory bounds it
        self.assertEqual(self.workers(2, 8 * gib), 1)
        self.assertEqual(self.workers(8, None), 4)           # no /proc/meminfo: the former half

    def test_reads_mem_available(self):
        import native
        import tempfile
        with tempfile.TemporaryDirectory() as folder:
            meminfo = Path(folder) / 'meminfo'
            meminfo.write_text('MemTotal:       16000000 kB\nMemAvailable:   11534336 kB\n', encoding='ascii')
            self.assertEqual(native.linux_available_memory(meminfo), 11534336 * 1024)
            self.assertIsNone(native.linux_available_memory(Path(folder) / 'missing'))
