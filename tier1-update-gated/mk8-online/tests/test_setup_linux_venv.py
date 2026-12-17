"""Linux tool venv (issue #152): created with links to its base interpreter (no --copies, which python-build-standalone
builds such as uv's cannot survive), reused only when it starts, and recreated when a failed run left it broken."""
from pathlib import Path
import importlib.util
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'scripts'))
spec = importlib.util.spec_from_file_location('setup_linux', ROOT/'scripts/setup-linux.py')
setup_linux = importlib.util.module_from_spec(spec)
spec.loader.exec_module(setup_linux)

VERSION = tuple(sys.version_info[:2])


class VenvSourceTests(unittest.TestCase):
    def test_no_copied_interpreter(self):
        text = (ROOT/'scripts/setup-linux.py').read_text(encoding='utf-8')
        self.assertNotIn('"--copies"', text)
        self.assertIn('python = ensure_venv(ROOT / "local/python")', text)


class VenvCommandTests(unittest.TestCase):
    """The commands ensure_venv runs, with the interpreter probe and venv creation faked."""
    def run_with(self, states, exists):
        calls, probes = [], iter(states)
        original_run, original_works = setup_linux.subprocess.run, setup_linux.venv_works
        setup_linux.subprocess.run = lambda command, **kw: calls.append([str(c) for c in command])
        setup_linux.venv_works = lambda python, version=(3, 12): next(probes)
        try:
            with tempfile.TemporaryDirectory() as folder:
                env = Path(folder)/'python'
                if exists:
                    env.mkdir()
                setup_linux.ensure_venv(env, base='/opt/uv/python3.12')
        finally:
            setup_linux.subprocess.run, setup_linux.venv_works = original_run, original_works
        return calls

    def test_new_venv_links(self):
        [command] = self.run_with([False, True], exists=False)
        self.assertEqual(command[:4], ['/opt/uv/python3.12', '-I', '-m', 'venv'])
        self.assertNotIn('--copies', command)
        self.assertNotIn('--clear', command)

    def test_broken_venv_is_replaced_with_linked_interpreter(self):
        [command] = self.run_with([False, True], exists=True)
        self.assertIn('--symlinks', command)
        self.assertNotIn('--copies', command)

    def test_working_venv_is_left_alone(self):
        self.assertEqual(self.run_with([True], exists=True), [])

    def test_venv_that_still_fails_is_reported(self):
        with self.assertRaises(ValueError):
            self.run_with([False, False], exists=False)


@unittest.skipUnless(sys.platform == 'linux' and importlib.util.find_spec('ensurepip'),
                     'Linux venv layout with ensurepip (python3-venv)')
class VenvTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='mk8-venv-')
        self.env = Path(self.temp.name)/'python'

    def tearDown(self):
        self.temp.cleanup()

    def test_fresh_venv_links_to_its_base(self):
        python = setup_linux.ensure_venv(self.env, version=VERSION)
        self.assertTrue(setup_linux.venv_works(python, VERSION))
        self.assertTrue(any(p.is_symlink() for p in (self.env/'bin').glob('python*')))

    def test_broken_leftover_is_recreated(self):
        (self.env/'bin').mkdir(parents=True)
        broken = self.env/'bin/python'
        broken.write_text('#!/bin/sh\necho "No module named encodings" >&2\nexit 1\n')
        broken.chmod(0o755)
        self.assertFalse(setup_linux.venv_works(broken, VERSION))
        python = setup_linux.ensure_venv(self.env, version=VERSION)
        self.assertTrue(setup_linux.venv_works(python, VERSION))

    def test_working_venv_is_reused(self):
        python = setup_linux.ensure_venv(self.env, version=VERSION)
        marker = self.env/'marker'
        marker.write_text('kept')
        self.assertEqual(setup_linux.ensure_venv(self.env, version=VERSION), python)
        self.assertEqual(marker.read_text(), 'kept')

    def test_wrong_version_is_reported(self):
        with self.assertRaises(ValueError):
            setup_linux.ensure_venv(self.env, version=(2, 7))


if __name__ == '__main__':
    unittest.main()
