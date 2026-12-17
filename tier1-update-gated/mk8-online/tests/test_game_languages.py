"""Portuguese game language (issue #139): the prepared settings list "pt" / "Portuguese" as the last entry, keeps
the earlier codes in place (saved settings name the code) and maps a Portuguese host locale under Auto."""
from pathlib import Path
import re
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'toolchain'))
from host import prepare_host_sources
import desired_language

UPSTREAM = ROOT/'upstream/smm2recomp/recomp'


def array(text, name):
    body = re.search(r'const char \*const ' + name + r'\[N_LANGUAGES\] = \{(.*?)\};', text, re.S).group(1)
    return re.findall(r'"([^"]*)"', body)


@unittest.skipUnless((UPSTREAM/'runtime/settings.c').is_file(), 'upstream checkout required')
class GameLanguageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        runtime = prepare_host_sources(UPSTREAM, Path(cls.temp.name)/'host')
        cls.settings = (runtime/'settings.c').read_text(encoding='utf-8')
        cls.header = (runtime/'settings.h').read_text(encoding='utf-8')
        cls.original = (UPSTREAM/'runtime/settings.c').read_text(encoding='utf-8')

    def test_portuguese_is_appended(self):
        self.assertIn('N_LANGUAGES = 14', self.header)
        codes, names = array(self.settings, 'g_language_codes'), array(self.settings, 'g_language_names')
        self.assertEqual(len(codes), 14)
        self.assertEqual(len(names), 14)
        self.assertEqual((codes[-1], names[-1]), ('pt', 'Portuguese (Portugal)'))
        self.assertEqual(codes[:12], array(self.original, 'g_language_codes'))  # (saved codes keep their meaning)

    def test_portuguese_locale_selects_it_under_auto(self):
        self.assertIn('{"pt", "pt"}', self.settings)

    def test_changed_upstream_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            runtime = Path(folder)
            (runtime/'settings.h').write_text('enum { LANG_AUTO = 0, N_LANGUAGES = 14 };\n', encoding='utf-8')
            (runtime/'settings.c').write_text('', encoding='utf-8')
            with self.assertRaises(ValueError):
                desired_language.prepare(runtime)


if __name__ == '__main__':
    unittest.main()
