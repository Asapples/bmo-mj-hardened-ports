"""(#207) The RecompLauncher manifest shipped with each release."""
import json
from pathlib import Path
import re
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import recomplauncher  # noqa: E402


class RecompLauncherManifestTests(unittest.TestCase):
    def test_manifest_prepares_from_the_players_files_and_backs_up_small_user_files(self):
        manifest = recomplauncher.manifest("1.2.3")
        self.assertEqual(manifest["format"], 1)
        self.assertEqual(manifest["repo"], "Vnnc1/MK8-online")
        programs = ["Launcher.exe", "MK8-online-1.2.3-linux-x86_64.AppImage", "AppRun"]
        self.assertEqual(manifest["start"], {"program": programs, "args": ["--data-dir", "{data}"]})
        prepare = manifest["prepare"]
        self.assertEqual(prepare["program"], programs)
        self.assertEqual(prepare["args"][:3], ["--prepare", "--data-dir", "{data}"])
        inputs = {item["id"]: item for item in manifest["inputs"]}
        self.assertEqual(set(inputs), {"game", "update", "prod_keys", "dlc1"})
        self.assertEqual(inputs["prod_keys"]["shared"], "switch.prod-keys")
        self.assertTrue(inputs["dlc1"]["optional"])
        # Every input reaches the step as one --flag={input:id} argument the launcher parses.
        for flag, input_id in (("--base", "game"), ("--update", "update"), ("--keys", "prod_keys"), ("--dlc", "dlc1")):
            self.assertIn(f"{flag}={{input:{input_id}}}", prepare["args"])
        self.assertEqual(prepare["done"], ["{data}/candidate.json"])
        self.assertTrue(prepare["keeps_copy"])
        for path in manifest["saves"]:
            self.assertTrue(path.startswith("{data}/"), path)
            # Saves, settings and Mii profiles only: never imports, builds, tools or keys.
            self.assertFalse(re.search(r"imports|builds|native-tools|prod\.keys|game-data", path), path)
        self.assertIn("{data}/user*/save", manifest["saves"])
        self.assertEqual(manifest["exit_codes"], {"0": "ok"})
        allowed = {"$schema", "format", "name", "repo", "inputs", "start", "prepare", "config", "settings", "groups",
                   "folders", "saves", "games", "actions", "exit_codes", "looks", "mods", "system"}
        self.assertFalse(set(manifest) - allowed)

    def test_launcher_parses_the_prepare_arguments(self):
        main = (ROOT / "apps/launcher/src/main.rs").read_text(encoding="utf-8")
        for flag in ("--base", "--update", "--keys", "--dlc"):
            self.assertIn(f'file_argument(args, "{flag}")', main)

    def test_write_places_the_file_at_the_package_root(self):
        with tempfile.TemporaryDirectory() as folder:
            path = recomplauncher.write(folder, "1.2.3")
            self.assertEqual(path, Path(folder) / "recomplauncher.json")
            self.assertEqual(json.loads(path.read_text(encoding="utf-8")), recomplauncher.manifest("1.2.3"))
            self.assertLess(path.stat().st_size, 1024 * 1024)

    def test_packagers_ship_the_manifest(self):
        windows = (ROOT / "scripts/package-launcher.py").read_text(encoding="utf-8")
        self.assertIn("archive.writestr(RECOMPLAUNCHER", windows)
        linux = (ROOT / "scripts/release-linux.py").read_text(encoding="utf-8")
        self.assertIn("write_recomplauncher(app, version)", linux)
        # RecompLauncher chooses each system's download by the words in its file name.
        release = (ROOT / "scripts/release.py").read_text(encoding="utf-8")
        self.assertIn('f"MK8-online-{version}-windows-x64-portable.zip"', release)


if __name__ == "__main__":
    unittest.main()
