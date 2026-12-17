from pathlib import Path
import sys
import tempfile
import unittest
from zipfile import ZIP_DEFLATED, ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "toolchain"))
import import_mod


class ModZipTests(unittest.TestCase):
    def test_romfs_wrapper_and_loose_asset_folders(self):
        for root in ("Release/romfs/", "Release/", ""):
            with self.subTest(root=root), tempfile.TemporaryDirectory() as folder:
                path = Path(folder)
                archive = path / "test.zip"
                with ZipFile(archive, "w", ZIP_DEFLATED) as package:
                    package.writestr(root + "Driver/test.bin", b"driver")
                    package.writestr(root + "Audio/test.bin", b"audio")
                    package.writestr("Manual.txt", b"instructions")
                target = path / "Test Mod"
                import_mod.install(archive, target)
                self.assertEqual((target / "romfs/Driver/test.bin").read_bytes(), b"driver")
                self.assertEqual((target / "romfs/Audio/test.bin").read_bytes(), b"audio")
                self.assertFalse((target / "romfs/Manual.txt").exists())
                with self.assertRaises(ValueError):
                    import_mod.install(archive, target)
                self.assertEqual((target / "romfs/Driver/test.bin").read_bytes(), b"driver")

    def test_rejects_invalid_members_and_ambiguous_archives(self):
        for members in (["../Driver/a"], ["readme.md"], ["A/romfs/Driver/a", "B/romfs/Driver/b"],
                        ["romfs/Driver/a", "romfs/driver/A"]):
            with self.subTest(members=members), tempfile.TemporaryDirectory() as folder:
                path = Path(folder)
                archive = path / "test.zip"
                with ZipFile(archive, "w") as package:
                    for name in members:
                        package.writestr(name, b"synthetic test entry")
                target = path / "Rejected"
                with self.assertRaises(ValueError):
                    import_mod.install(archive, target)
                self.assertEqual(list(path.iterdir()), [archive])
