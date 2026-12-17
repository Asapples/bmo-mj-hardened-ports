"""Retired command lists are freed by their use, and every reader counts as a use (#206)."""
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'toolchain'))
import list_graveyard
from host import prepare_host_sources


class ListGraveyardTests(unittest.TestCase):
    def test_graveyard_frees_by_use_and_every_reader_reports(self):
        with tempfile.TemporaryDirectory() as folder:
            runtime = prepare_host_sources(ROOT/'upstream/smm2recomp/recomp', Path(folder)/'host')
            commands = (runtime/'nvn/cmdbuf.c').read_text(encoding='utf-8')
            execute = (runtime/'nvn/vulkan/exec.c').read_text(encoding='utf-8')
            objects = (runtime/'nvn/objects.c').read_text(encoding='utf-8')
        # buried lists are remembered with their retirement, forgotten when freed
        self.assertIn(list_graveyard.BURY_NEW, commands)
        self.assertIn('    mk8_grave_forget(mem);  // MK8 (toolchain/list_graveyard.py)\n', commands)
        self.assertIn(list_graveyard.CLOCK_NEW, commands)
        # the drain frees idle lists, keeps read ones and waits for the translation queue
        self.assertIn(list_graveyard.DRAIN_NEW, commands)
        self.assertNotIn('list_clock - graveyard[grave_tail % NGRAVE].at > GRAVE_DELAY', commands)
        self.assertIn('#define GRAVE_IDLE 5000', commands)
        self.assertIn('if (mk8_grave_async() && mk8_q_done_ticket() < ticket) return 1;', commands)
        # cross-file calls are weak, so a file compiled alone (as tests do) still links
        self.assertIn('extern uint64_t mk8_q_issued_ticket(void) __attribute__((weak));', commands)
        # the tickets live in the queue's own section, right after its counters, not at the end of the file
        queue = objects.index(list_graveyard.QUEUE)
        self.assertEqual(objects.index(list_graveyard.TICKETS), objects.index('\n', queue) + 1)
        self.assertLess(objects.index(list_graveyard.TICKETS), objects.index('NvnTexture *mk8_texture_retain('))
        # the translation, the prefetch scan, CopyCommands and the fence scan all count as reads
        self.assertEqual(execute.count(list_graveyard.TOUCH), 2)
        self.assertIn(list_graveyard.COPY_NEW, commands)
        self.assertIn(list_graveyard.FENCES_NEW, objects)
        self.assertIn('uint64_t mk8_q_done_ticket(void) { return __atomic_load_n(&mk8_q_done, __ATOMIC_ACQUIRE); }', objects)
        # read ages only in the traced report
        self.assertIn('mk8_list_touch_report();', commands)

    def test_changed_boundaries_are_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            nvn = Path(folder)/'nvn'
            (nvn/'vulkan').mkdir(parents=True)
            for name in ('cmdbuf.c', 'objects.c', 'vulkan/exec.c'):
                (nvn/name).write_text('int x;\n', encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'boundary changed'):
                list_graveyard.prepare(Path(folder))


if __name__ == '__main__':
    unittest.main()
