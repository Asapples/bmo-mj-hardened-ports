# Security Rectification Report: Drommedhar/mgs-reintegral

## Metadata

- **Upstream Repository:** `https://github.com/Drommedhar/mgs-reintegral.git` (`Drommedhar/mgs-reintegral`)
- **Pinned Commit SHA:** `ac805023e390e0eefde3785ace725700ce06e16b`
- **Audit Tree SHA-256:** `6fb3af73cd97322c49d76b2b60017e109ee9a161553e1b5c78121f2ab50ed2d2`
- **Target Directory:** `tier2-coop/mgs-reintegral`
- **Audit Input:** `docs/audits/drommedhar-mgs-reintegral/summary.json` (audit verdict: `FAIL` due to 29 `builtin-build-hooks` findings and 3 `gitleaks` findings; 0 findings across `builtin-binary-scripts`, `builtin-trojan-prompt`, `semgrep`, `stage1-git`, `trivy`, and `yara-x`; 0 allowlisted findings)
- **Rectification Outcome:** Clean after verification (0 real defects found, 0 source files modified, 0 binary blobs removed; upstream `LICENSE` preserved intact)

## Real Issues Fixed

None. Primary-source inspection of all 32 scanner findings and a repository-wide hygiene review found no real security, privacy, malware, or supply-chain defects in `tier2-coop/mgs-reintegral`.

## Removed Binary Blobs

None. No precompiled executables, shared libraries, static libraries, or binary archives (`.dll`, `.lib`, `.exe`, `.elf`, `.so`, `.dylib`, `.zip`, `.7z`) are committed in the repository. The only binary assets in the tree are four PNG images (`assets/branding/re-integral-logo.png`, `renderers/godot/project/interface-font.png`, `renderers/godot/project/loading-snake.png`, `renderers/godot/project/re-integral-logo.png`) and two open-licensed font files (`assets/fonts/mgs1-codec-gleeson.ttf`, `renderers/godot/project/texgyreheros-regular.otf`), both tracked with SHA-256 checksums and provenance notices in `sources.lock.json` and `licenses/fonts/NOTICE.txt`.

## Verified False Positives and Benign Build Hooks

### Gitleaks Findings (3 verified false positives)

1. **`renderers/godot/native/transport.c:95`** (`gitleaks` / `generic-api-key`, severity: `error`, columns 50-80)
   - **Code inspected:**
     ```c
     if (!token || strlen(token) != 32 || strspn(token, "0123456789abcdefABCDEF") != 32) {
     ```
   - **Justification:** Verified false positive. The matched literal `"0123456789abcdefABCDEF"` is the hexadecimal alphabet passed to `strspn()` to validate the format of the runtime `MGS_GODOT_SESSION_TOKEN` environment variable. No credential or secret is embedded. Functional source left intact.

2. **`renderers/godot/project/tests/legacy_runtime_test.gd:38`** (`gitleaks` / `generic-api-key`, severity: `error`, columns 23-82)
   - **Code inspected:**
     ```gdscript
     OS.set_environment("MGS_GODOT_SESSION_TOKEN", "0123456789abcdef0123456789abcdef")
     ```
   - **Justification:** Verified false positive. `"0123456789abcdef0123456789abcdef"` is a deterministic sequential hex test fixture used exclusively inside a local loopback (`127.0.0.1`) Godot runtime unit test. No live secret is present. Functional test left intact.

3. **`renderers/godot/project/tests/session_gate_test.gd:5`** (`gitleaks` / `generic-api-key`, severity: `error`, columns 8-49)
   - **Code inspected:**
     ```gdscript
     const TOKEN = "0123456789abcdef0123456789abcdef"
     ```
   - **Justification:** Verified false positive. Same deterministic sequential hex placeholder used solely in unit tests for `session_gate.gd` protocol negotiation and token rejection checks. Functional test left intact.

### Builtin Build Hooks Findings (29 verified benign essential build hooks)

All 29 `builtin-build-hooks` (`cmake-execute-process`, severity: `error`) findings are in the root `CMakeLists.txt` and invoke local Python scripts via `"${Python3_EXECUTABLE}"`. AST inspection across all 58 scripts (`tools/generate_sources.py`, `tools/native_encoding.py`, `tools/native_overlay.py`, and all 55 `tests/prepare_*.py` helpers) verified that their complete union of imports is strictly `argparse`, `hashlib`, `jinja2`, `json`, `pathlib`, `re`, `sys`, and sibling repo helper modules, with zero `os`, `subprocess`, `socket`, `urllib`, `requests`, `eval`, or `exec` usage.

1. **`CMakeLists.txt:26`** (core build source generator): Invokes `tools/generate_sources.py --source "${MGS_ROOT}" --output "${CMAKE_CURRENT_BINARY_DIR}/mgs_sources.cmake" --config "${CMAKE_CURRENT_SOURCE_DIR}/config/stages.json"`. Essential build step that resolves recovered MGS translation units from FoxdieTeam's linker template, validates stage IDs and path containment (`path.is_relative_to(project)`), encodes EUC-JP string literals (`tools/native_encoding.py`), and emits COFF overlay section regions (`tools/native_overlay.py`) into the CMake build directory.
2. **`CMakeLists.txt` lines `143`, `158`, `179`, `202`, `226`, `426`, `444`, `463`, `493`, `515`, `584`, `618`, `642`, `674`, `713`, `727`, `823`, `874`, `888`, `933`, `948`, `964`, `975`, `988`, `1000`, `1008`, `1017`, `1044`** (28 test-fixture generators inside `if(BUILD_TESTING)`): Each invokes a local `tests/prepare_*_test.py` script (`prepare_video_config_test.py`, `prepare_video_effects_test.py`, `prepare_wide_environment_test.py`, `prepare_visibility_test.py`, `prepare_footprint_effect_test.py`, `prepare_fog_sort_test.py`, `prepare_fog_visibility_test.py`, `prepare_scene_material_test.py`, `prepare_${fork_fixture}_test.py`, `prepare_widescreen_clip_test.py`, `prepare_${check}_test.py`, `prepare_item_callback_test.py`, `prepare_chaff_test.py`, `prepare_overlay_test.py`, `prepare_environment_test.py`, `prepare_${recovered}_test.py`, `prepare_camera_capture_test.py`, `prepare_claymore_test.py`, `prepare_s03d_commander_test.py`, `prepare_mantis_test.py`, `prepare_ninja_test.py`, `prepare_hind_test.py`, `prepare_tower_demo_test.py`, `prepare_lens_flare_test.py`, `prepare_rappel_test.py`, `prepare_rope_test.py`, `prepare_jeep_packets_test.py`, `prepare_valcan_test.py`) to extract specific C functions from local `vendor/mgs/source/` or `vendor/psyz/` files into `${CMAKE_CURRENT_BINARY_DIR}` `.inc` headers (or `overlay-test/`) for isolated regression tests. All 28 are benign local build/test hooks and are preserved intact.

## Additional Verification Performed

Direct inspection across `tier2-coop/mgs-reintegral` confirmed:

- **Invisible Unicode (BiDi / Tag characters):** Zero occurrences of `U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`, or `U+E0000`-`U+E007F` across all text, patch, source, and documentation files (including a lossy-decoded scan of `PROGRESS.md` and `patches/psyz-movies.patch`, which contain legacy single-byte non-UTF-8 punctuation/accent characters).
- **Prompt injection / agent docs:** Zero prompt-injection directives (`builtin-trojan-prompt`: 0 findings; `AGENTS.md` contains normal repository engineering guidelines).
- **Telemetry and crash reporting:** Zero external telemetry, analytics, or remote crash-reporting endpoints. `src/mgs_crash_win32.c` writes local minidumps under `logs/native-crash-*.dmp` only. All sockets in `renderers/godot/native/transport.c`, `launcher/RendererSession.cs`, and `launcher/SettingsBridge.cs` bind and connect strictly to `127.0.0.1` loopback.
- **PowerShell and helper scripts:** No `curl | sh`, `irm | iex`, `Invoke-Expression`, `-EncodedCommand`, or unverified `DownloadFile` patterns. The only scripts performing downloads (`tools/download-tool.ps1:25` and `tools/toolchain.ps1:23`) enforce pinned SHA-256 verification before extracting archives, and `tools/download-tool.ps1` additionally enforces TLS 1.2, zip-slip containment (`Get-MgsChildPath`), and per-file SHA-256 validation against `sources.lock.json`.
- **GitHub Actions workflows:** `.github/workflows/alpha.yml` and `.github/workflows/godot.yml` pin every third-party action to full 40-character commit SHAs and set `persist-credentials: false`.
- **Dependency manifests, scanner configs, and containers:** `requirements.txt` (`Jinja2==3.1.6`, `MarkupSafe==3.0.4`, `pyinstaller==6.16.0`, `pyinstaller-hooks-contrib==2025.9`) and `requirements-fonts.txt` (`Pillow==12.3.0`, `fonttools==4.61.1`) have 0 Trivy CVE findings. No `.gitleaks*`, `.semgrepignore`, `.trivyignore*`, or Dockerfiles are present.

## Remaining Residual Risks

- **Bootstrap-time upstream fetches (`tools/bootstrap.ps1`, `tools/toolchain.ps1`, `tools/download-tool.ps1`, `sources.lock.json`):** Building from source fetches pinned external Git commits (`FoxdieTeam/mgs_reversing`, `Xeeynamo/psyz`, `libsdl-org/SDL`, `godotengine/godot-cpp`), SHA-256-pinned portable archives (CMake, Ninja, Godot, PowerShell, Python), and pip packages from `requirements.txt`. While Git commits and tool archives are cryptographically pinned, `tools/bootstrap.ps1:97` installs `requirements.txt` via `pip install -r` without `--require-hashes`, leaving Python wheel installation dependent on PyPI integrity.
- **Jinja2 template rendering at configure time (`tools/generate_sources.py:21-25`):** `generate_sources.py` renders `vendor/mgs/build/linker_command_file.txt` using Jinja2 with `autoescape=False` during `cmake` configure. Because `vendor/mgs` is pinned to a fixed commit and patch stack in `sources.lock.json`, this is safe under normal verified bootstrap, but configuring against an untrusted local `vendor/mgs` tree would evaluate untrusted Jinja2 expressions.
- **Local loopback IPC token exposure (`renderers/godot/native/transport.c:93`):** The 128-bit session token authenticating the local `127.0.0.1` renderer socket is passed via the `MGS_GODOT_SESSION_TOKEN` environment variable. This defends against remote/cross-origin connections and local port collisions, not same-user local processes able to inspect process environments.
- **Launcher shell folder opener (`launcher/Launcher.cs:288`):** `OpenFolder(string name)` invokes `Process.Start` with `UseShellExecute = true` on `Path.Combine(dataDirectory, name)` to open local user folders under `%LOCALAPPDATA%\RE-INTEGRAL`. Benign desktop UX; relies on local data directory integrity.
