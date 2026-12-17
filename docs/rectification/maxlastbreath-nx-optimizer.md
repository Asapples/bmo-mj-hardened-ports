# Security Rectification Report: MaxLastBreath/nx-optimizer

- **Upstream Repository:** `https://github.com/MaxLastBreath/nx-optimizer.git`
- **Pinned Commit SHA:** `bd98bb3c9ee7eb16c2dd3c51a8c6ecf168330cf3`
- **Target Directory:** `tools/nx-optimizer`
- **Audit Input:** `docs/audits/maxlastbreath-nx-optimizer/summary.json` (47 findings across `builtin-trojan-prompt`, `semgrep`, and `trivy`; 0 allowlisted)
- **License Preservation:** `tools/nx-optimizer/LICENSE.md` preserved intact.

## 1. Real Issues Fixed

1. **`src/compile-nuitka.py:41` (`semgrep: sg-python-subprocess-shell`)**
   - Replaced `subprocess.run(command, shell=True)` with `subprocess.run(command, check=True)` and invoked Nuitka via `[sys.executable, "-m", "nuitka", ...]` (adding `import sys`), eliminating shell invocation while keeping Windows execution reliable.
2. **`src/compile.py:32` (`semgrep: sg-python-subprocess-shell`)**
   - Replaced `subprocess.run(command, shell=True)` with `subprocess.run(command, check=True)` to match the Linux and macOS branches.
3. **`src/compile.py:72-80` (unverified remote binary download-and-execute)**
   - Removed automatic `urllib.request.urlretrieve` and `os.chmod(..., 0o755)` of the floating `continuous` `appimagetool-{arch}.AppImage` binary from GitHub releases (and removed unused `import urllib.request`). Replaced with a check for `APPIMAGETOOL_PATH` or `shutil.which("appimagetool")` that raises a clear `RuntimeError` with manual download and SHA-256 verification instructions if absent.
4. **`src/compile_onedir.py:56` (`semgrep: sg-python-subprocess-shell`)**
   - Replaced `subprocess.run(command, shell=True)` with `subprocess.run(command, check=True)` to match the Linux and macOS branches.
5. **`src/modules/GameManager/LaunchManager.py:12-13` (OS command injection via `shell=True`)**
   - Replaced `'tasklist /fi "imagename eq {}"'.format(process_name)` executed with `subprocess.check_output(cmd, shell=True)` with argument-list execution `subprocess.check_output(["tasklist", "/fi", f"imagename eq {process_name}"]).decode(errors="replace")`.
6. **`src/modules/download.py:35-38` (Zip Slip path traversal in `download_unzip`)**
   - Added path-containment validation (`os.path.commonpath([target_abs, member_abs]) != target_abs`) for every ZIP archive member before calling `zip_ref.extractall(target_abs)`.
7. **`src/requirements.txt:2,6,11,18,20,23` (30 `trivy` dependency CVEs)**
   - Bumped all 6 vulnerable pinned packages to fixed versions reported by Trivy:
     - `certifi==2023.11.17` -> `certifi==2024.7.4` (fixes `CVE-2024-39689`)
     - `idna==3.6` -> `idna==3.15` (fixes `CVE-2024-3651`, `CVE-2026-45409`)
     - `Pillow==10.1.0` -> `Pillow==12.3.0` (fixes 16 CVEs including CRITICAL `CVE-2023-50447`, HIGH `CVE-2024-28219`, `CVE-2026-54058`, `CVE-2026-54059`, `CVE-2026-54060`, `CVE-2026-55379`, `CVE-2026-55380`, `CVE-2026-59197`, `CVE-2026-59199`, `CVE-2026-59200`, `CVE-2026-59204`, `CVE-2026-59205`, and MEDIUM `CVE-2026-42308`, `CVE-2026-42310`, `CVE-2026-55798`, `CVE-2026-59198`)
     - `requests==2.31.0` -> `requests==2.33.0` (fixes `CVE-2024-35195`, `CVE-2024-47081`, `CVE-2026-25645`)
     - `setuptools==70.2.0` -> `setuptools==83.0.0` (fixes `CVE-2025-47273`, `CVE-2026-59890`)
     - `urllib3==2.1.0` -> `urllib3==2.7.0` (fixes `CVE-2024-37891`, `CVE-2025-50181`, `CVE-2025-66418`, `CVE-2025-66471`, `CVE-2026-21441`, `CVE-2026-44431`)

## 2. Removed Binary Blobs

All 11 legacy precompiled binary blobs and `.zip` archives under `scripts/DFPS/` and `scripts/Mods/` were removed because `src/` does not bundle or read `scripts/` at build time or runtime (packaging scripts only include `GUI`, `Localization`, and `PatchInfo`). Replacement provenance notes were written to `scripts/DFPS/REMOVED-BY-SECURITY-RECTIFICATION.txt` and `scripts/Mods/REMOVED-BY-SECURITY-RECTIFICATION.txt`.

| Removed Path | SHA-256 | Reason |
| --- | --- | --- |
| `scripts/DFPS/main.npdm` | `16f19dbc86690344f8cc7fefdb1a51a9c1ee31cfe061f2f241c9d97e7cfbb3d9` | Unverified legacy Switch NPDM binary not used by `src/` |
| `scripts/DFPS/subsdk9` | `c61b159919ede9a50a929d61b13e63a4b8b91deef6b07a2f5006d1c95d9a6730` | Unverified precompiled Switch NSO executable not used by `src/` |
| `scripts/Mods/DFPS/DFPS 1.2.0.zip` | `faab6a1b0f253637c3fc1e042c3c4801b8a500700fe37f104af90a7eb124f4cf` | Legacy bundled ZIP archive not used by `src/` |
| `scripts/Mods/DFPS/DFPS 1.3.0.zip` | `30d0b0e51bd80995521d177cd5f0dffbd6bfbfe7ae1841cfc087d305e2a592a4` | Legacy bundled ZIP archive not used by `src/` |
| `scripts/Mods/DFPS/DFPS 1.3.1.zip` | `82064443e626d60aac120ddb520516fc0ef5fdf329e1bd9813a07a4bb744d389` | Legacy bundled ZIP archive not used by `src/` |
| `scripts/Mods/DFPS/DFPS 1.5.4.zip` | `a4c5ed846a373261a401cc2630a9ddcbb2f1d8590a30511486caf0c35baf303d` | Legacy bundled ZIP with precompiled Switch NSO binary (`subsdk9`); also flagged by `builtin-trojan-prompt` at line 11932 |
| `scripts/Mods/DFPS/DFPS 1.5.5 (Beta 1).zip` | `94f92bbb54e05dc1ca134723ffd41547c897716d2c102566fe8a88a86e1a9f85` | Legacy bundled ZIP with precompiled Switch NSO binary (`subsdk9`) |
| `scripts/Mods/DFPS/DFPS 1.5.5 (Beta 3).zip` | `79af828c1d0747db622fa5e199bcab169e60fcd965d39d290eea05a4b81ce1df` | Legacy bundled ZIP with precompiled Switch NSO binary (`subsdk9`); also flagged by `builtin-trojan-prompt` at line 10622 |
| `scripts/Mods/Max DFPS/Max DFPS++.zip` | `1c8807be2474780cf860b24c791e8b656c444a8c0a908eb9aa506fade4e4021c` | Legacy bundled ZIP with precompiled Switch NSO binary (`subsdk9`) |
| `scripts/Mods/UltraCam/UltraCam.zip` | `d80eb4d8224bb62f9627ab2ab29966eb1491dcb0a41fd314512b9201aa3238d4` | Legacy bundled ZIP with precompiled Switch NSO binary (`subsdk3`) |
| `scripts/Mods/UltraCam/UltraCamBeyond.zip` | `69166ea16caf3bebcf2e451beecb92579060f9f5021a5d7c889f78dc88f2f15f` | Legacy bundled ZIP with precompiled Switch NSO binary (`subsdk3`) |

## 3. Verified False Positives (Left Intact)

1. **PNG binary byte-sequence false positives (7 findings, `builtin-trojan-prompt`):**
   - `src/GUI/LogoAnimation/Logo_Active_1.png:21151` (`unicode-tag-invisible`)
   - `src/GUI/LogoAnimation/Logo_Active_2.png:7387` (`unicode-bidi-control`, U+202D)
   - `src/GUI/LogoAnimation/Logo_Active_6.png:203` (`unicode-bidi-control`, U+2067)
   - `src/GUI/Ryujinx_BG.png:8340` (`unicode-bidi-control`, U+2067)
   - `src/GUI/browse.png:3689` (`unicode-bidi-control`, U+202A)
   - `src/GUI/optimizer_logo.png:2787` (`unicode-bidi-control`, U+2066)
   - `src/GUI/optimizer_logo_active.png:22170` (`unicode-bidi-control`, U+200F)
   - **Justification:** All 7 files were parsed structurally as PNGs. Every file contains only `IHDR`, `pHYs`, one `IDAT` chunk, and `IEND`, with zero `tEXt`/`iTXt`/`zTXt` metadata chunks. The matches are coincidental byte sequences inside zlib-compressed pixel data decoded as UTF-8.
2. **Yuzu emulator INI `[System]` section header false positives (4 findings, `builtin-trojan-prompt: llm-prompt-injection`):**
   - `scripts/settings/Applied Settings/AMD/0100F2C0115B6000.ini:103`
   - `scripts/settings/Applied Settings/High End Nvidia/0100F2C0115B6000.ini:103`
   - `scripts/settings/Applied Settings/Nvidia/0100F2C0115B6000.ini:103`
   - `scripts/settings/Applied Settings/Steamdeck/0100F2C0115B6000.ini:103`
   - **Justification:** Standard per-game Yuzu emulator INI presets for Nintendo Switch title `0100F2C0115B6000` (Tears of the Kingdom). Line 103 is the `[System]` INI section header followed by `language_index`, `region_index`, `time_zone_index`, `rng_seed_enabled`, `rng_seed`, and `sound_index` keys.
3. **Nintendo Switch NSO binary byte-sequence false positive (1 finding, `builtin-trojan-prompt: unicode-bidi-control`):**
   - `src/PatchInfo/Tears Of The Kingdom OLD/UltraCam/exefs/subsdk3:690` (U+202C)
   - **Justification:** Valid `NSO0` Nintendo Switch AArch64 executable payload (167,243 bytes); the UTF-8 byte sequence `e2 80 ac` occurs at binary offset `0x5eb2` inside compressed executable data. Kept intact so the Tears Of The Kingdom 2.7.1 preset in NX Optimizer remains functional.

## 4. Remaining Residual Risks

1. **Closed-source Nintendo Switch NSO mod payloads under `src/PatchInfo/`:** The 7 game preset directories under `src/PatchInfo/` contain precompiled Nintendo Switch guest executables (`exefs/subsdk3`) and metadata (`exefs/main.npdm`) whose C/C++ source code is not included in this repository. They are copied into Switch emulator / console mod directories at runtime and are not executed on the host OS, but cannot be independently rebuilt from source.
2. **Unpinned dependency installs in `src/dependencies.py`:** `src/dependencies.py` installs unpinned packages and fetches a floating branch archive (`https://github.com/MaxLastBreath/ttkbootstrapFIX/zipball/master`). CI (`.github/workflows/build-multiplatform.yml`) runs `dependencies.py` instead of `src/requirements.txt`; downstream hardened builds should install from the pinned `src/requirements.txt` and pin `ttkbootstrapFIX` to an audited commit SHA.
3. **Unverified interactive self-updater (`src/modules/update.py`):** On non-macOS startup (`src/run.py:40`), `check_for_updates()` queries GitHub Releases and, if the user accepts the confirmation dialog, downloads and launches a release `.exe` or `.AppImage` without cryptographic signature or SHA-256 verification.
4. **Hardcoded shell pipelines in `src/modules/hwinfo.py`:** `src/modules/hwinfo.py` uses `subprocess.getoutput` with static system-inspection commands (`sysctl`, `system_profiler`, `lscpu`, `glxinfo`) for hardware info display. No user-controlled input is interpolated, so risk is low, though migrating to argument lists would further harden the module.
