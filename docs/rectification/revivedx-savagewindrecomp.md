# Security Rectification Report: Revivedx/SavageWindRecomp

- **Upstream repository:** `https://github.com/Revivedx/SavageWindRecomp.git`
- **Pinned upstream commit SHA:** `2e40abc5497fac3239592e7412a964d42472c3e6`
- **Target directory:** `tier1-update-gated/savage-wind-recomp`
- **Audit input:** `docs/audits/revivedx-savagewindrecomp/summary.json` (32 findings, 0 allowlisted)
- **Upstream LICENSE preserved:** Yes (`LICENSE` untouched)

## Real Issues Fixed

1. **`runtime/ui/launcher.mm:1439, 1630-1651, 1738-1754`** (`yara:security_gate_obfuscated_powershell_or_download_exec`, `script-powershell-download-exec`, `script-curl-pipe-shell`)
   - **Defect:** `swmm_install_start()` executed unverified remote install scripts via PowerShell (`powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "irm '...install.ps1' | iex"`) on Windows and via `/bin/sh -c` (`curl ... | sh` / `wget ... | sh`) on Linux, and also executed arbitrary shell commands from the `SAVAGEWIND_SWMM_INSTALL` environment variable.
   - **Fix:** Removed `#define SWMM_LATEST` and replaced `swmm_install_start()` with a safe non-executing implementation that logs that remote script installation is disabled, opens `SWMM_RELEASES_URL` (`https://github.com/Revivedx/SWMMPlus/releases`) via `SDL_OpenURL()`, and returns `false`. Updated `swmm_install_ask()` to open `SWMM_RELEASES_URL` on all platforms (matching existing macOS behavior) and updated `swmm_install_dialog()` to close cleanly after opening the releases page.

2. **`runtime/ui/i18n/he.inc:954, 968, 1082, 1100, 1101`** (5x `unicode-bidi-control`, non-allowlistable)
   - **Defect:** Five Hebrew localization strings contained literal invisible `U+200F` (RIGHT-TO-LEFT MARK) BiDi control characters. Primary-source inspection of `runtime/ui/i18n.mm` confirmed that `bidi_class()` classifies `0x200F` as neutral (`BIDI_N`), so the control characters had no functional rendering effect.
   - **Fix:** Removed all 5 literal `U+200F` characters from `runtime/ui/i18n/he.inc`. Re-scanned the entire repository and verified 0 BiDi or Unicode Tag control characters remain.

3. **`tools/linux/Containerfile:1`** (`trivy` `DS-0002` HIGH, `DS-0026` LOW)
   - **Defect:** Container build image ran as `root` with no `USER` instruction and had no `HEALTHCHECK` instruction.
   - **Fix:** Added a non-root build user (`RUN useradd -m -u 1000 builder`, `USER builder`) and `HEALTHCHECK NONE` at the end of `tools/linux/Containerfile`.

4. **`tools/test_shaders.c:24`** (`semgrep` `sg-c-system-call`)
   - **Defect:** Passed unquoted `argv[i]` into `system(cmd)` invoking `/bin/sh` (`xcrun -sdk macosx metal -c %s -o /tmp/x.air 2> %s.err`), creating shell command injection and predictable `/tmp/x.air` usage.
   - **Fix:** Replaced `system(cmd)` with a `compile_metal()` helper using direct `fork()`, `dup2()` to `<out>.err`, `execvp("xcrun", ...)`, and `waitpid()`, writing temporary output to `<out>.air` and unlinking it after compilation. Added `fopen` NULL checks.

5. **`runtime/hle/pl.c:132`** (`semgrep` `sg-c-system-call`)
   - **Defect:** Linux fontconfig fallback `load_fc()` invoked `popen(cmd, "r")` through `/bin/sh` (even though all call sites passed hardcoded literals `NULL`, `"zh-cn"`, and `"ko"`).
   - **Fix:** Replaced `popen()`/`pclose()` inside `#ifdef __linux__` with direct `pipe()`, `fork()`, `dup2()` (stdout to pipe, stderr to `/dev/null`), `execvp("fc-list" | "fc-match", ...)`, `fdopen()`, and `waitpid()`. Zero shell invocation remains.

## Removed Binary Blobs

1. **`third_party/imgui/examples/libs/glfw/lib-vc2010-32/glfw3.lib`** (`binary-extension-disallowed`, `binary-magic-archive`)
   - **Original SHA-256:** `2e00d21cfb87d1a390d8e31237b1cc7dd6aeb00ff7eaade82640412496259b9c` (187,376 bytes)
   - **Reason:** Unverified precompiled VS2010 static `.lib` archive bundled in Dear ImGui standalone examples and unused by SavageWindRecomp (which builds with SDL3).
   - **Replacement:** `third_party/imgui/examples/libs/glfw/lib-vc2010-32/REMOVED-BY-SECURITY-RECTIFICATION.txt` with original metadata and official GLFW upstream fetch instructions.

2. **`third_party/imgui/examples/libs/glfw/lib-vc2010-64/glfw3.lib`** (`binary-extension-disallowed`, `binary-magic-archive`)
   - **Original SHA-256:** `aa4f5523a503e1c2aee397f9c252cb78d1c5c85be39e325d5723bd8969152e7b` (291,120 bytes)
   - **Reason:** Unverified precompiled VS2010 static `.lib` archive bundled in Dear ImGui standalone examples and unused by SavageWindRecomp (which builds with SDL3).
   - **Replacement:** `third_party/imgui/examples/libs/glfw/lib-vc2010-64/REMOVED-BY-SECURITY-RECTIFICATION.txt` with original metadata and official GLFW upstream fetch instructions.

## Verified False Positives and Benign Hooks (Kept Intact)

1. **`.github/workflows/discussion-moderation.yml:1, 48, 49`** (4 findings: `yara:security_gate_obfuscated_powershell_or_download_exec`, 2x `script-powershell-iex`, `script-powershell-download-exec`)
   - **Justification:** Defensive GitHub Actions moderation workflow using `actions/github-script@v9`. Lines 48-49 are JavaScript regular expression literals used to detect and delete spam posts instructing users to run PowerShell or shell download-and-execute commands. No shell or PowerShell command is executed.

2. **`.github/workflows/malware-comments.yml:1, 2, 28, 29`** (6 findings: `yara:security_gate_obfuscated_powershell_or_download_exec`, `script-curl-pipe-shell`, 3x `script-powershell-iex`, `script-powershell-download-exec`)
   - **Justification:** Defensive GitHub Actions moderation workflow for issues and issue comments. Line 2 is a YAML comment describing the spam attacks it blocks, and lines 28-29 are JavaScript regular expression literals matching spam comments. No code from issues or comments is executed.

3. **`runtime/nvn/vulkan/exec.c:2800`** (`gitleaks` `generic-api-key`)
   - **Justification:** `uint64_t key = 0xcbf29ce484222325ull;` is the standard 64-bit FNV-1a hash offset basis constant used for Vulkan clear-pipeline cache lookup, not a credential.

4. **`tests/test_textures_format.c:46`** (`gitleaks` `generic-api-key`)
   - **Justification:** `const char *volatile key = "SAVAGEWIND_BC5_UNORM";` is a unit test/benchmark variable holding an environment variable name, not a secret.

5. **`third_party/imgui/docs/CHANGELOG.txt:1645`** (`gitleaks` `generic-api-key`)
   - **Justification:** Upstream Dear ImGui changelog entry referencing `ImGuiKey_F13` to `ImGuiKey_F24` enum values, not a secret.

6. **`third_party/imgui/imgui.cpp:4163`** (`gitleaks` `generic-api-key`)
   - **Justification:** Upstream Dear ImGui `ImGui::Initialize()` loop comparing `ImGuiKey` enum constants (`ImGuiKey_0`..`ImGuiKey_Keypad9`), not a secret.

7. **`runtime/platform/windows_update.c:1533`** (`semgrep` `sg-c-winexec-shellexecute`)
   - **Justification:** `ShellExecuteW(h, L"open", L"" RELEASES_PAGE, NULL, NULL, SW_SHOWNORMAL)` opens the hardcoded GitHub releases URL (`https://github.com/Revivedx/SavageWindRecomp/releases`) in the user's default browser when clicking the "Download page" (`ID_DOWNLOADS`) UI button.

8. **`runtime/steam_shortcuts.c:326`** (`semgrep` `sg-c-winexec-shellexecute`)
   - **Justification:** `ShellExecuteExW(&s)` in `run_steam()` invokes the local `steam.exe` binary with hardcoded `"-shutdown"` or `""` arguments only when the user explicitly clicks "Add to Steam" to update `shortcuts.vdf`.

## Verification

- Syntax-checked `tools/test_shaders.c` (`clang -std=gnu11 -Wall -Wextra -fsyntax-only`): passed with 0 errors and 0 warnings.
- Syntax-checked `runtime/hle/pl.c` for both macOS and Linux paths (`clang -std=gnu11 -Wall -Wextra -fsyntax-only` and `-D__linux__`): passed with 0 errors and 0 warnings in `pl.c`.
- Syntax-checked `runtime/ui/i18n.mm` and `runtime/ui/launcher.mm` (`clang++ -std=c++17 -fobjc-arc -DSW_METAL=1 -Wall -Wextra -fsyntax-only`): passed with 0 errors and 0 warnings in modified code.
- Re-scanned the entire repository for BiDi (`U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`) and Tag (`U+E0000`-`U+E007F`) codepoints: 0 hits.

## Remaining Residual Risks

- **Upstream self-updater network surface (tier1-update-gated):** `runtime/platform/windows_update.c` and `runtime/update_appimage.c` query `https://api.github.com/repos/Revivedx/SavageWindRecomp/releases` and download release artifacts when the user enables/triggers updates. Both updaters enforce cryptographic Ed25519 signature verification against pinned maintainer public keys (`runtime/platform/sw_update_key.h`), and `runtime/dlss_fetch.c` verifies exact pinned SHA-256 digests when fetching NVIDIA DLSS libraries on user request. Because this repository is classified as `tier1-update-gated`, any monorepo-wide update-gating policy should be enforced at build/release configuration level if fully offline builds are desired.
- **Unpinned apt package versions in `tools/linux/Containerfile`:** The Ubuntu 22.04 build container installs build dependencies via `apt-get` and `apt.llvm.org` without pinning exact package versions (Python 3.12 standalone tarball is SHA-256 pinned). The `podman` build invocation in `tools/linux/appimage.sh` mounts `$PWD:/src`; with `USER builder` (UID 1000), host directories owned by a different UID may require `--userns=keep-id` when running rootless Podman.
- **Static scanner noise on defensive GitHub workflows:** `.github/workflows/discussion-moderation.yml` and `.github/workflows/malware-comments.yml` remain intact and will continue to match regex-based YARA-X / script scanners unless allowlisted in the scanner policy.
