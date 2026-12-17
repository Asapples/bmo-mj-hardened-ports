"""Exercise the guest ABI with synthetic IDs and the pinned runtime IPC types."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "toolchain"))
from native import DEFAULT_COMPILER, TARGET_FLAGS, cc, compiler_env


class NativeFriendsTests(unittest.TestCase):
    def test_guest_requests(self):
        runtime = Path(os.environ.get("MK8_TEST_UPSTREAM", ROOT / "upstream/smm2recomp")) / "recomp/runtime"
        if not DEFAULT_COMPILER.is_file() or not (runtime / "ipc.h").is_file():
            self.skipTest("pinned compiler and upstream headers required")
        with tempfile.TemporaryDirectory() as folder:
            exe = Path(folder) / ("friends.exe" if os.name == "nt" else "friends")
            subprocess.run([*cc(), *TARGET_FLAGS, "-std=gnu11", "-I" + str(runtime),
                            ROOT / "tests/native_nextendo_friends.c", "-o", exe],
                           check=True, env=compiler_env())
            subprocess.run([exe], check=True)
