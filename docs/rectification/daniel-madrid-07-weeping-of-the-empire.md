# Security Rectification Report: daniel-madrid-07/weeping-of-the-empire

- **Upstream repository:** `https://github.com/daniel-madrid-07/weeping-of-the-empire.git`
- **Pinned commit SHA:** `8c61da913b8a0d905f365d7766c970eee37628c1`
- **Monorepo path:** `tier1-update-gated/weeping-of-the-empire`
- **Audit summary input:** `docs/audits/daniel-madrid-07-weeping-of-the-empire/summary.json` (20 findings total: 4 `builtin-binary-scripts`, 6 `gitleaks`, 10 `semgrep`; 0 `allowlisted`)
- **Upstream LICENSE:** Preserved intact (`tier1-update-gated/weeping-of-the-empire/LICENSE`)

## Removed Binary Blobs

Two unverified precompiled Windows static archive libraries (`.lib`, COFF `!<arch>` magic) committed in `engine/third_party/` were removed and replaced with `REMOVED-BY-SECURITY-RECTIFICATION.txt` notices documenting original SHA-256 hashes and official upstream rebuild/fetch steps. All headers (`include/`), license files (`COPYING`), `README.md`, and `subset.py` remain intact.

| Removed path | Audit rules | Size (bytes) | Original SHA-256 | Replacement note | Reason |
| --- | --- | ---: | --- | --- | --- |
| `engine/third_party/libvpx/lib/vpx.lib` | `binary-extension-disallowed`, `binary-magic-archive` | 2,861,542 | `f0590694c544349ba1a1a191e575eb2eb9b69ec0eab51ddb4eabab6772674dbe` | `engine/third_party/libvpx/lib/REMOVED-BY-SECURITY-RECTIFICATION.txt` | Unverified precompiled Windows `.lib` archive in source tree; reproducible from vcpkg `libvpx:x64-windows-static-md` (1.16.0) via `engine/third_party/libvpx/subset.py`, or built from official libvpx v1.16.0 source tarball. |
| `engine/third_party/opus/lib/opus.lib` | `binary-extension-disallowed`, `binary-magic-archive` | 1,153,942 | `34405d6f5fe7be284e6a2faccd3db7b952a87c4af3a2a9ba385e2ce83e8335df` | `engine/third_party/opus/lib/REMOVED-BY-SECURITY-RECTIFICATION.txt` | Unverified precompiled Windows `.lib` archive in source tree; reproducible from vcpkg `opus:x64-windows-static-md` (1.6.1) or built from official Xiph libopus 1.6.1 source tarball. |

## Real Issues Fixed

| File and original line | Audit rule | Defect | Exact change applied |
| --- | --- | --- | --- |
| `games/totk/engine/totk_engine.c:775` | `semgrep` (`sg-c-system-call`) | POSIX `build_shape()` interpolated `TOTK_ASPECT_BUILD` and `readlink("/proc/self/exe")` into a shell command buffer and passed it to `system(line)`, creating a shell command injection hazard if the executable directory path contains shell metacharacters (`$`, `` ` ``, `"`, `\`), plus unchecked `snprintf` offset arithmetic. | Replaced `snprintf` + `system(line)` with direct in-process argument tokenization of `TOTK_ASPECT_BUILD` into `argv[]`, appended `--set`, `--exe-dir` (raw `exe` string), and `--pid` as separate `argv` entries with bounds checks, and launched detached via `fork()` + `setsid()` + `execvp()` without invoking `/bin/sh`. Verified with `clang -fsyntax-only -Wall -Wextra -std=c11`. |
| `tools/builder/lock_wheels.py:34` | `semgrep` (`sg-python-dynamic-eval`) | Used `eval()` to parse the literal `VENV_PACKAGES` list extracted from `tools/engine/build.py`. | Imported `ast` and replaced `eval(...)` with `ast.literal_eval(...)`. Verified `lock_wheels.venv_packages()` returns the expected 5-item list. |
| `engine/tools/recomp/gen.py:1212`, `1214` | `semgrep` (`sg-python-dynamic-eval`) | Used two `exec()` loops inside `Emitter` to dynamically generate 18 load/store instruction methods (`i_ldr`..`i_ldursw`, `i_str`..`i_sturh`). | Replaced both `exec()` loops with explicit closure factory helpers (`_make_load`, `_make_store`) assigned to `locals()[f'i_{_m}']` inside `Emitter`, cleaning up temporary names with `del`. Verified all 18 generated methods bind their exact mnemonic and `__name__`. |
| `pipeline/toolchain.py:60` | `semgrep` (`sg-python-subprocess-shell`) | Invoked `vcvars64.bat` via `subprocess.run(..., shell=True)` without validating path metacharacters. | Added a metacharacter check (`&|<>^%!"\r\n`) on `str(vcvars)` and switched to direct `subprocess.run(f'cmd.exe /d /s /c ""{vcvars_s}" >nul && set"', executable=os.environ.get('COMSPEC', 'cmd.exe'), ...)` with `shell=False` and `/d` (disabling AutoRun registry keys). |
| `recomp/toolchain.py:62` | `semgrep` (`sg-python-subprocess-shell`) | Invoked `cmd /s /c ""{bat}" >nul && set"` with `shell=True` (nested shell invocation) and without validating `bat` path metacharacters. | Added a metacharacter check (`&|<>^%!"\r\n`) on `bat` and switched to direct `subprocess.run(f'cmd.exe /d /s /c ""{bat}" >nul && set"', executable=os.environ.get('COMSPEC', 'cmd.exe'), ...)` with `shell=False` and `/d`. |
| `tools/builder/test_tidy.py:124` | `semgrep` (`sg-python-subprocess-shell`) | Windows junction test used `os.system(f'cmd /c mklink /J ...')` with string-interpolated temp paths. | Imported `subprocess` and replaced `os.system(...)` with `subprocess.run(['cmd.exe', '/d', '/c', 'mklink', '/J', ...], stdout=subprocess.DEVNULL, check=False).returncode == 0`. Verified `python3 -I tools/builder/test_tidy.py` passes (`OK 0`). |

## Verified False Positives and Benign Hooks Preserved

All 9 remaining findings were inspected directly at their source lines and confirmed benign; functional code was left intact.

| File and line | Audit rule | Classification and justification |
| --- | --- | --- |
| `engine/runtime/nvn/vulkan/exec.c:5115` | `gitleaks` (`generic-api-key`) | Verified false positive. Standard 64-bit FNV-1a offset basis constant (`uint64_t key = 0xcbf29ce484222325ull;`) used to hash Vulkan clear-pipeline state keys. |
| `engine/third_party/imgui/imgui.cpp:4584` | `gitleaks` (`generic-api-key`) | Verified false positive. Upstream Dear ImGui key enum range check (`key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9`) building `KeysMayBeCharInput[]`. |
| `engine/third_party/zstd/common/xxhash.h:4913` | `gitleaks` (`generic-api-key`) | Verified false positive. Vendored zstd/xxHash AVX-512 SIMD intrinsic (`__m512i const data_key_lo = _mm512_srli_epi64 (data_key, 32);`). |
| `engine/third_party/zstd/common/xxhash.h:4962` | `gitleaks` (`generic-api-key`) | Verified false positive. Vendored zstd/xxHash AVX-512 SIMD intrinsic (`__m512i const data_key_hi = _mm512_srli_epi64 (data_key, 32);`). |
| `tools/builder/builder.py:241` | `gitleaks` (`generic-api-key`) | Verified false positive. Static list of expected Nintendo Switch `prod.keys` entry names (`['header_key', 'key_area_key_application_00', 'titlekek_00']`) used only to validate that a user-supplied keys file contains required names; no key material exists in the repository. |
| `tools/builder/gui/Builder.cs:1260` | `gitleaks` (`generic-api-key`) | Verified false positive. Same static list of expected `prod.keys` entry names in the C# Builder GUI validation check; no secret values present. |
| `engine/runtime/pc_amiibo.cpp:145` | `semgrep` (`sg-c-winexec-shellexecute`) | Verified benign UI hook. Win32 `ShellExecuteW(nullptr, L"open", from_u8(dirs[0]).c_str(), nullptr, nullptr, SW_SHOWNORMAL)` backing the in-game "open amiibo folder" button, targeting a local directory created via `fs::create_directories`. |
| `engine/runtime/pc_mods_ui.cpp:54` | `semgrep` (`sg-c-winexec-shellexecute`) | Verified benign UI hook. Win32 `ShellExecuteW(nullptr, L"open", mods_scan::from_u8(dir).c_str(), nullptr, nullptr, SW_SHOWNORMAL)` backing the in-game "open mods folder" button, targeting a local directory created via `std::filesystem::create_directories`. |
| `engine/tools/test_zstd_fallback.py:31` | `semgrep` (`sg-python-dynamic-eval`) | Verified benign test harness. Developer unit test that slices the module-level zstd helper block from three hardcoded sibling repo files (`rstb_slack.py`, `make_gameover_fix.py`, `make_quickmenu_fix.py`) and executes it via `exec(..., ns)` in an isolated dict to verify `zstandard` vs DLL frame compatibility. Never accepts untrusted input. |

## Residual Risks and Notes

- **Windows rebuild requirement for removed `.lib` blobs:** Windows builds using `engine/tools/recomp/mkninja_win.py` require `engine/third_party/libvpx/lib/vpx.lib` (and `opus.lib` either via `--vcpkg` or in `engine/third_party/opus/lib/opus.lib`). Builders on Windows must regenerate those archives from official upstream sources/vcpkg as documented in the two `REMOVED-BY-SECURITY-RECTIFICATION.txt` files. Linux builds are unaffected because `engine/tools/linux/build_deps.sh` builds both libraries from SHA-256 pinned upstream source tarballs.
- **External release assets in `tools/builder/assets.json`:** The Windows/Linux setup tooling downloads prebuilt toolchain/SDK/upscaler archives from upstream GitHub releases (`daniel-madrid-07/weeping-of-the-empire` and `llvm/llvm-project`), all strictly pinned by tag, byte size, and SHA-256 in `tools/builder/assets.json` and `tools/builder/toolchain.py`, and Python wheels are hash-pinned (`--require-hashes`) in `tools/builder/wheels-setup.txt` and `tools/builder/wheels-venv.txt`. Those external assets were not audited here because they are fetched at user setup time rather than committed to this repository.
- **Windows `vcvars64.bat` invocation:** `pipeline/toolchain.py` and `recomp/toolchain.py` still invoke `cmd.exe /d /s /c` directly (without `shell=True`) because `vcvars64.bat` is a Windows batch script whose exported environment can only be captured via `cmd.exe`. Path metacharacter validation and `/d` mitigate command injection and AutoRun hijacking, though both changes were syntax-checked on macOS and should be smoke-tested on a native Windows host with Visual Studio installed.
