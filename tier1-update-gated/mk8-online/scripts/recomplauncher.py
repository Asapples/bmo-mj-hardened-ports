"""(#207) recomplauncher.json for each release: RecompLauncher (https://recomplauncher.com/sdk) starts the
launcher, backs up the saves and leaves updates to itself (apps/launcher/src/update.rs RECOMPLAUNCHER=1).

Easy Setup: RecompLauncher checks the player's base game, update, prod.keys and optional DLC, then runs
`Launcher --prepare` (apps/launcher/src/server.rs prepare_headless) without a window.
Packaging writes the file beside Launcher.exe in the Windows zip (scripts/package-launcher.py) and at the
AppDir root of the Linux AppImage and tarball (scripts/release-linux.py).
"""
import json
from pathlib import Path
import sys

SCHEMA = "https://recomplauncher.com/schema/recomplauncher.json"
REPO = "Vnnc1/MK8-online"
NAME = "recomplauncher.json"
# Account saves, game settings and Mii profiles; small files only (tools, imports and builds stay out).
KEEP = ("user*/save", "user*/mk8d.ini", "mii-profile.json", "profiles")
PACKAGE = [{"type": "file", "extensions": ["nsp", "nsz"], "requires": ["prod_keys"]}]


def manifest(version):
    programs = ["Launcher.exe", f"MK8-online-{version}-linux-x86_64.AppImage", "AppRun"]
    # One data folder for setup and play on both systems (an explicit --data-dir also wins over portable/).
    data = ["--data-dir", "{data}"]
    return {
        "$schema": SCHEMA,
        "format": 1,
        "name": "MK8-online",
        "repo": REPO,
        "inputs": [
            {"id": "game", "label": "Mario Kart 8 Deluxe (base game NSP/NSZ)", "role": "game", "formats": PACKAGE},
            {"id": "update", "label": "Update 4.0.1 (NSP/NSZ)", "role": "update", "formats": PACKAGE},
            {"id": "prod_keys", "label": "prod.keys from your console", "role": "key", "shared": "switch.prod-keys"},
            {"id": "dlc1", "label": "Booster Course Pass (optional NSP/NSZ)", "role": "dlc", "optional": True,
             "formats": PACKAGE},
        ],
        # apps/launcher/src/server.rs prepare_headless: tools, import, build and the optional DLC, with
        # `progress` lines. The import is kept, so later runs (each new release) need no copy.
        "prepare": {
            "program": programs,
            "args": ["--prepare", *data, "--base={input:game}", "--update={input:update}",
                     "--keys={input:prod_keys}", "--dlc={input:dlc1}"],
            "label": "Importing your game and building MK8-online",
            "done": ["{data}/candidate.json"],
            "keeps_copy": True,
        },
        "start": {"program": programs, "args": data},
        "saves": [f"{{data}}/{path}" for path in KEEP],
        "exit_codes": {"0": "ok"},
        # Vulkan 1.3: upstream runtime/nvn/vulkan/device.c skips older devices. Linux builds on Ubuntu 24.04.
        "system": {"windows": {"version": "10", "graphics": {"vulkan": "1.3"}},
                   "linux": {"glibc": "2.39", "graphics": {"vulkan": "1.3"}}},
    }


def write(folder, version):
    path = Path(folder) / NAME
    path.write_text(json.dumps(manifest(version), indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return path


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: recomplauncher.py <folder> <version>")
    print(write(sys.argv[1], sys.argv[2]))
