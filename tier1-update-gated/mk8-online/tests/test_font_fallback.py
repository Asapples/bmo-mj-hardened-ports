"""Linux system font through fontconfig (issue #155): with no DejaVu Sans at the fixed paths the prepared pl.c asks
fc-match / fc-list for a TrueType file before giving up, and the fatal message says what to install. The helper is
compiled against fake fontconfig tools so CFF, variable and missing files are refused deterministically."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'toolchain'))
from host import prepare_host_sources

COMPILER = shutil.which('clang') or shutil.which('cc')
UPSTREAM = ROOT/'upstream/smm2recomp/recomp'

HARNESS = r'''
#include "font_fallback.inc"
int main(void) {
    char found[1024];
    if (!mk8_fontconfig_truetype(found, sizeof found)) { puts("none"); return 0; }
    printf("font=%s\n", found);
    return 0;
}
'''


@unittest.skipUnless((UPSTREAM/'runtime/hle/pl.c').is_file(), 'upstream checkout required')
class PreparedFontTests(unittest.TestCase):
    def test_fontconfig_runs_before_the_fatal_message(self):
        with tempfile.TemporaryDirectory() as folder:
            runtime = prepare_host_sources(UPSTREAM, Path(folder)/'host')
            text = (runtime/'hle/pl.c').read_text(encoding='utf-8')
        start = text.index('static void load_fonts(void) {')
        self.assertLess(text.index('static int mk8_fontconfig_truetype('), start)
        fallback = text.index('mk8_fontconfig_truetype(found, sizeof found)', start)
        fatal = text.index('Install DejaVu Sans in the environment', start)
        self.assertLess(fallback, fatal)


@unittest.skipUnless(sys.platform == 'linux' and COMPILER, 'Linux with a C compiler')
class FontconfigTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory(prefix='mk8-fonts-')
        cls.addClassCleanup(cls.temp.cleanup)
        cls.work = Path(cls.temp.name)
        (cls.work/'harness.c').write_text(HARNESS, encoding='utf-8')
        cls.exe = cls.work/'harness'
        subprocess.run([COMPILER, '-std=gnu11', '-Wall', '-Werror', '-I', str(ROOT/'runtime/mk8/services'),
                        str(cls.work/'harness.c'), '-o', str(cls.exe)], check=True, capture_output=True)

    def run_with(self, match, listing):
        bin_dir = self.work/'bin'
        shutil.rmtree(bin_dir, ignore_errors=True)
        bin_dir.mkdir()
        for name, lines in (('fc-match', match), ('fc-list', listing)):
            script = bin_dir/name
            script.write_text('#!/bin/sh\nprintf "%s"\n' % ''.join(line + '\\n' for line in lines))
            script.chmod(0o755)
        env = dict(os.environ, PATH=str(bin_dir) + ':/usr/bin:/bin')
        return subprocess.run([str(self.exe)], capture_output=True, text=True, env=env, timeout=30).stdout.strip()

    def font(self, name):
        path = self.work/name
        path.write_bytes(b'\0\1\0\0')
        return str(path)

    def test_fc_match_truetype_is_used(self):
        sans = self.font('Sans.ttf')
        self.assertEqual(self.run_with([f'TrueType\t{sans}'], []), f'font={sans}')

    def test_cff_and_missing_files_fall_through_to_fc_list(self):
        cff, ttc = self.font('Noto.otf'), self.font('Collection.ttc')
        result = self.run_with([f'CFF\t{cff}'], [f'TrueType\t{self.work}/gone.ttf', f'TrueType\t{cff}',
                                                 f'TrueType\t{ttc}'])
        self.assertEqual(result, f'font={ttc}')

    def test_nothing_usable(self):
        self.assertEqual(self.run_with([], ['CFF\t/x.otf']), 'none')

    def test_without_fontconfig_tools(self):
        env = dict(os.environ, PATH=str(self.work/'empty'))
        out = subprocess.run([str(self.exe)], capture_output=True, text=True, env=env, timeout=30).stdout.strip()
        self.assertEqual(out, 'none')

    @unittest.skipUnless(shutil.which('fc-match'), 'system fontconfig')
    def test_system_fontconfig_gives_an_existing_truetype_file(self):
        out = subprocess.run([str(self.exe)], capture_output=True, text=True, timeout=30).stdout.strip()
        if out != 'none':
            path = out.removeprefix('font=')
            self.assertTrue(Path(path).is_file())
            self.assertIn(Path(path).suffix.lower(), ('.ttf', '.ttc'))


if __name__ == '__main__':
    unittest.main()
