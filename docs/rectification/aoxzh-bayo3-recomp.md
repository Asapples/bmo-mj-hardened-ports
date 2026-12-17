# Security Rectification Report: aoxzh/bayo3-recomp

- **Upstream repository:** `https://github.com/aoxzh/bayo3-recomp.git` (`aoxzh/bayo3-recomp`)
- **Pinned commit SHA:** `ae66f1fdb7518d0eeac6bb830867185266991724`
- **Audited tree SHA-256:** `e6012dd4b213b924c23d3d0ae411a196f5ba0f722cb81602a0cc3c4594fe13c2`
- **Target directory:** `tier1-update-gated/bayo3-recomp`
- **Audit input:** `docs/audits/aoxzh-bayo3-recomp/summary.json` (9 findings, 0 allowlisted)
- **License status:** Upstream `LICENSE` (GPL-3.0-or-later), `LICENSE-MIT`, and `NOTICE` preserved intact.

## Real Issues Fixed

1. **`runtime/src/movie.cpp:386-434` (Audit finding: `semgrep` / `sg-c-system-call`, originally line 392)**
   - **Defect:** `probe()` interpolated `host.c_str()` directly into a single-quoted shell command string (`std::snprintf(cmd, 512, "... '%s' 2>/dev/null", host.c_str())`) and executed it through `popen(cmd, "r")` (`/bin/sh -c`). Any path containing a single quote `'` causes OS command injection (CWE-78), and long paths truncate `cmd` at 512 bytes.
   - **Fix:** Replaced `popen(cmd, "r")` with `pipe()` + `posix_spawnp()` invoking `ffprobe` directly via an `argv` array (with explicit `-i <host>`, stdin and stderr redirected to `/dev/null`, `FD_CLOEXEC` set on pipe descriptors, `EINTR`-safe `read()` loop, and `waitpid()`). Eliminates shell invocation and command truncation completely. Verified with `clang++ -fsyntax-only -std=c++20 -Wall -Wextra` (zero warnings, zero errors).

2. **`runtime/src/nvn/nvn_pipeline.cpp:78-86,183-202` (Additional defect missed by Semgrep due to C++ parse error at line 399)**
   - **Defect:** Production release builds unconditionally compiled a developer diagnostic block that executes `std::system(cmd.c_str())` whenever `NX_SPIRV_OPT` or `NX_SPIRV_TOOL` is set in the environment, writes predictable temp files under world-writable `/tmp/nx_spv_<pid>_<n>.spv` (CWE-377 symlink risk), and interpolates environment values and `s->hash` into a shell command string (CWE-78).
   - **Fix:** Gated `process_id()` and the `NX_SPIRV_OPT` / `NX_SPIRV_TOOL` `std::system()` block behind `#ifdef NX_ENABLE_SPIRV_DIAG_HOOK` (default OFF). Production builds can no longer invoke `std::system()` via environment variables, while developers can still opt in at compile time if needed.

3. **`tools/b3_launcher_config.py:146` and `config/b3.conf.example:56` (Default-on outbound update check)**
   - **Defect:** `check_updates` defaulted to `1`, causing release installs of the launcher to contact `https://api.github.com/repos/aoxzh/bayo3-recomp/releases/latest` automatically at startup without opt-in.
   - **Fix:** Changed the default for `check_updates` from `1` to `0` in `tools/b3_launcher_config.py:146` and `config/b3.conf.example:56` so the launcher stays offline by default unless the user explicitly enables update checks. Kept translation strings unchanged so `tests/test_launcher_i18n.py` continues to pass.

4. **`tools/b3_update.py:22,190-199,225-236` (Shell quoting in POSIX update apply helper)**
   - **Defect:** `SH_HELPER` substituted `{new}`, `{root}`, `{log}`, and `{stage}` inside double quotes (`"{new}/."`, `"{root}/"`). Paths containing `$`, backticks, or double quotes would be expanded by `/bin/sh` when running `apply.sh` (CWE-78).
   - **Fix:** Quoted all interpolated path arguments in `apply_and_restart()` using `shlex.quote()` and removed the surrounding double quotes in `SH_HELPER`.

5. **`tools/build_opus_android.sh:17-19,38,58-79` and `tools/build_opus_win.sh:19-21,38,59-80` (Unverified source archive download)**
   - **Defect:** Both helper scripts downloaded `https://downloads.xiph.org/releases/opus/opus-$version.tar.gz` via `curl` and extracted/built it without verifying its SHA-256 digest, despite `tools/b3_win.py:79-80` already pinning the official SHA-256 for `opus-1.5.2.tar.gz`.
   - **Fix:** Added `verify_sha256()` checking the downloaded and cached tarball against the pinned SHA-256 (`65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1` for `1.5.2`, and requiring explicit `--sha256 <hex>` if `--version` is overridden).

## Removed Binary Blobs

None. Full repository inspection confirmed zero committed precompiled executable/library blobs (`.dll`, `.lib`, `.exe`, `.elf`, `.so`, `.dylib`, `.a`, `.zip`, `.7z`, `.nro`, `.nso`, `.apk`), zero committed scanner ignore/override files (`.gitleaks*`, `.semgrepignore`, `.trivyignore*`), zero Dockerfiles, and zero invisible Unicode BiDi/Tag characters in any source or documentation text file.

## Verified False Positives and Benign Build Hooks

1. **`CMakeLists.txt:232` (`builtin-build-hooks` / `cmake-execute-process`)**
   - Inside the test registration block (`NX_TESTS`), runs `"${Python3_EXECUTABLE}" -c "import PIL"` solely to check whether Pillow is installed before registering the optional `b3_autodrive_synthetic` CTest target. Static command, no network access, no external input. Left intact.

2. **`cmake/NXSanitizers.cmake:66` (`builtin-build-hooks` / `cmake-execute-process`)**
   - Helper `_nx_sanitizer_runtime_dir` runs `"${compiler}" --print-runtime-dir` only when optional `NX_SANITIZE` (default OFF) is enabled, to locate `compiler-rt` libraries for status/error diagnostics. Left intact.

3. **`cmake/NXSanitizers.cmake:107` (`builtin-build-hooks` / `cmake-execute-process`)**
   - Helper `_nx_sanitizer_link_log` compiles a static 1-line `int main() { return 0; }` probe using `${CMAKE_CXX_COMPILER}` and regex-validated sanitizer flags (`^(undefined|address)$`) only when optional `NX_SANITIZE` is enabled and `check_cxx_source_compiles` fails, in order to print the real linker error. Left intact.

4. **`docs/images/android-touch-controls.jpg:1123` (`builtin-trojan-prompt` / `unicode-bidi-control`)**
   - Valid JPEG image (`1600x727`, JFIF 1.01). Binary inspection of JPEG markers confirmed only standard headers (`FFE0`, `FFDB`, `FFC0`, `FFC4`) and compressed scan data (`SOS`); byte sequence `e2 80 aa` (`U+202A`) occurs inside compressed image scan data. Verified binary false positive; left intact.

5. **`docs/images/chapter8-gameplay.png:3151` (`builtin-trojan-prompt` / `unicode-bidi-control`)**
   - Valid PNG image (`1000x562`, RGB). Chunk inspection confirmed only `IHDR`, `IDAT`, and `IEND` (no text/metadata chunks); byte sequence `e2 81 a9` (`U+2069`) occurs inside zlib-compressed `IDAT` pixel data. Verified binary false positive; left intact.

6. **`docs/images/opening-render.png:6611` (`builtin-trojan-prompt` / `unicode-bidi-control`)**
   - Valid PNG image (`766x436`, RGB). Chunk inspection confirmed only `IHDR`, `IDAT`, and `IEND` (no text/metadata chunks); byte sequence `e2 80 ac` (`U+202C`) occurs inside zlib-compressed `IDAT` pixel data. Verified binary false positive; left intact.

7. **`tools/maxwell/spirv_harness/translator/Ryujinx.Graphics.Shader.csproj:46` (`builtin-build-hooks` / `msbuild-exec-task`, non-Windows `patch`)**
   - Applies two repo-committed unified diff patches (`spirv-else-if.patch` and `spirv-fmz.patch`, both audited and clean) to copies of two C# files in `$(PatchedDir)` when building the offline shader translation harness. No network access or external downloads. Left intact.

8. **`tools/maxwell/spirv_harness/translator/Ryujinx.Graphics.Shader.csproj:54` (`builtin-build-hooks` / `msbuild-exec-task`, Windows `apply_patch.py`, reported at line 46 in SARIF)**
   - Windows fallback for the same `ApplyShaderPatches` MSBuild target, invoking the audited 120-line pure-Python diff applier `tools/maxwell/apply_patch.py` on the same two local patches. Left intact.

## Verification

- `clang++ -fsyntax-only -std=c++20 -Wall -Wextra -Iruntime/include -Iruntime/src runtime/src/movie.cpp`: passed (0 errors, 0 warnings).
- `python3 tests/test_b3_update.py`: passed (`b3_update: ok`).
- `python3 tests/test_b3_report.py`: passed (`b3_report: ok`).
- `python3 tests/test_launcher_i18n.py`: passed (4/4 tests OK).
- `python3 tests/test_b3_win.py`: passed (7/7 tests ok).
- `tests/test_b3_launcher_config.py` (all Python model tests; Bash 4+ shell export subtest skipped on macOS system Bash 3.2): passed.
- `bash -n tools/build_opus_android.sh` and `bash -n tools/build_opus_win.sh`: passed.

## Remaining Residual Risks

- **Optional user-initiated updater (`tools/b3_update.py`) and phone helper (`tools/b3_phone.py`):** Automatic startup update checks are now off by default (`check_updates=0`), but if a user explicitly enables updates and clicks "Update now" on a release install, `tools/b3_update.py` downloads and verifies a release archive against its `.sha256` asset from upstream GitHub Releases and overwrites program files. Similarly, `tools/b3_phone.py` downloads Android platform-tools (unpinned `platform-tools-latest-*.zip` from Google) and the release APK without a pinned SHA-256 when invoked manually via `b3_win.py phone`, and `tools/build_toolset.py` / `tools/build_android_toolset.py` download upstream toolchains when invoked manually to build release toolsets (some entries without pinned hashes).
- **Windows batch helper in `tools/b3_update.py` (`WIN_HELPER`):** Uses double-quoted paths in `apply.cmd` (`robocopy "{new}" "{root}"`); paths containing `%` or `"` on Windows could still behave unexpectedly under `cmd.exe` if a user runs the opt-in updater from a directory with unusual characters.
- **Unpinned Python runtime environment for optional tools:** `requirements-bayonetta3.txt` pins `lz4==4.4.4` and `capstone==5.0.6` (Trivy reported 0 CVEs), and no local dependency vulnerabilities were flagged.
