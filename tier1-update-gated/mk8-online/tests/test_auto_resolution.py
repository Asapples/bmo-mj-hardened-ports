"""Integrated GPUs start with dynamic resolution until the player chooses one (toolchain/auto_resolution.py)."""
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'toolchain'))
import auto_resolution  # noqa: E402
from host import prepare_host_sources  # noqa: E402


class AutoResolutionTests(unittest.TestCase):
    def test_prepared_runtime_keeps_a_chosen_resolution(self):
        with tempfile.TemporaryDirectory() as folder:
            runtime = prepare_host_sources(ROOT/'upstream/smm2recomp/recomp', Path(folder)/'host')
            settings = (runtime/'settings.c').read_text(encoding='utf-8')
            device = (runtime/'nvn/vulkan/device.c').read_text(encoding='utf-8')
        # any "resolution" line in mk8d.ini, Match display included, is a choice
        self.assertTrue(settings.startswith(auto_resolution.FLAG))
        self.assertIn(auto_resolution.CHOSEN_NEW, settings)
        # only an integrated GPU, only while nothing was chosen, only from Match display
        self.assertIn(auto_resolution.DEVICE_NEW, device)
        self.assertIn('if (!chosen && g_settings.res_mode == RES_MATCH &&', device)
        # before the "[vk] using" line, which vulkan_driver_log.py keeps followed by its driver report
        self.assertLess(device.index('toolchain/auto_resolution.py'), device.index('LOG("[vk] using %s'))
        self.assertIn('g_vk.props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU', device)

    def test_changed_boundaries_are_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            runtime = Path(folder)
            (runtime/'nvn/vulkan').mkdir(parents=True)
            (runtime/'settings.c').write_text('int x;\n', encoding='utf-8')
            (runtime/'nvn/vulkan/device.c').write_text('int y;\n', encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'boundary changed'):
                auto_resolution.prepare(runtime)


if __name__ == '__main__':
    unittest.main()
