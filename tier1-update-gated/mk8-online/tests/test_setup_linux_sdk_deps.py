"""SDL build prerequisites (issue #153): cmake and at least one window and one audio development package are checked
before the SDL download, with distribution hints, instead of an SDL that builds without a window or sound."""
from pathlib import Path
import importlib.util
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(sys.platform == 'linux', 'the Linux SDK script needs fcntl')
class SdlBuildDependencyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, str(ROOT/'scripts'))
        spec = importlib.util.spec_from_file_location('setup_linux_sdk', ROOT/'scripts/setup-linux-sdk.py')
        cls.sdk = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.sdk)

    def missing(self, tools, packages):
        return self.sdk.missing_build_dependencies(which=lambda name: name in tools,
                                                   exists=lambda name: name in packages)

    def test_complete_environment(self):
        self.assertEqual(self.missing({'cmake', 'pkg-config'}, {'wayland-client', 'libpipewire-0.3'}), [])

    def test_cmake_is_required(self):
        self.assertEqual(self.missing({'pkg-config'}, {'x11', 'alsa'}), ['cmake'])

    def test_window_and_audio_packages(self):
        missing = self.missing({'cmake', 'pkg-config'}, set())
        self.assertEqual(len(missing), 2)
        self.assertIn('x11', missing[0])
        self.assertIn('alsa', missing[1])

    def test_without_pkg_config_only_tools_are_listed(self):
        self.assertEqual(self.missing(set(), set()), ['cmake', 'pkg-config'])

    def test_message_points_immutable_systems_to_distrobox(self):
        self.assertIn('Distrobox', self.sdk.PACKAGE_HINT)
        self.assertIn('cmake', self.sdk.PACKAGE_HINT)


if __name__ == '__main__':
    unittest.main()
