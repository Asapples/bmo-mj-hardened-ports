# Security Rectification Report: Buguinha0202/SuperstarsRecomp

- **Upstream repository:** `https://github.com/Buguinha0202/SuperstarsRecomp.git`
- **Pinned commit SHA:** `12976d7f580c9b9e47a18d90085fda0eb7a6f822`
- **Target directory:** `tier1-ready/superstars-recomp`
- **Audit summary:** 29 total findings (0 allowlisted) -> 12 fixed, 17 verified false positives / essential benign build hooks.
- **License status:** Upstream `LICENSE` preserved intact.

## Real Issues Fixed

1. **Default external crash/bug report telemetry endpoint disabled (`CMakeLists.txt:593`, now line 601)**
   - **Audit finding:** `builtin-build-hooks / build-external-url` (`https://superstarsrecomp.vercel.app/api/report`).
   - **Change:** Changed `set(NX_REPORT_ENDPOINT "https://superstarsrecomp.vercel.app/api/report" ...)` to `set(NX_REPORT_ENDPOINT "" CACHE STRING "HTTPS endpoint URL for 1-click Discord bug/crash report bridge (empty: disabled by default)")`. `runtime/src/crash_recovery.cpp:945-949` already handles an empty URL gracefully and keeps local report saving/copying functional.

2. **Containerfile hardened with non-root user and explicit healthcheck (`tools/linux/Containerfile:1`, edits at lines 22-27)**
   - **Audit findings:** `trivy / DS-0002` (HIGH: missing non-root `USER`), `trivy / DS-0026` (LOW: missing `HEALTHCHECK`).
   - **Change:** Added `useradd -m -s /bin/bash builder`, `USER builder`, and `HEALTHCHECK NONE` (ephemeral build-only container image; `tools/linux/package.sh` writes only inside `$PWD/build` and `/tmp`).

3. **Build and packaging scripts updated for optional DLSS and RenHDrum binaries (`CMakeLists.txt:384-393`, `CMakeLists.txt:549-569`, `tools/pack_release.py:528-529`)**
   - **Change:**
     - `CMakeLists.txt`: Selected `NX_HAVE_DLSS=1` only when `MSVC AND EXISTS "${CMAKE_SOURCE_DIR}/third_party/dlss/lib/nvsdk_ngx_d.lib"`, otherwise `NX_HAVE_DLSS_DYN=1` (dynamic `_nvngx.dll` loading via `LoadLibraryW` / `GetProcAddress`, which compiles against `third_party/dlss/include/` without a static `.lib`).
     - `CMakeLists.txt`: Guarded the Windows `POST_BUILD` copies of `renhdrum.dll` and `nvngx_dlss.dll` and the MSVC `target_link_libraries` reference to `nvsdk_ngx_d.lib` with `if(EXISTS ...)` so builds succeed cleanly when the removed blobs are absent and still work automatically if a user fetches official upstream copies.
     - `tools/pack_release.py`: Moved `renhdrum.dll` from `required` to `optional` on Windows since `runtime/src/dualsense_haptics.cpp` falls back to plain rumble when absent.

## Removed Binary Blobs

All three precompiled binary blobs were removed and replaced with `REMOVED-BY-SECURITY-RECTIFICATION.txt` notes documenting original filenames, SHA-256 digests, and official upstream fetch instructions. All third-party headers (`third_party/dlss/include/`) and license files (`third_party/renhdrum/LICENSE-*`, `NOTICE`, `README.md`) remain intact.

1. **`third_party/dlss/bin/nvngx_dlss.dll`** (58,956,912 bytes; SHA-256: `d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e`)
   - **Findings resolved (4):** `builtin-binary-scripts / binary-extension-disallowed`, `builtin-binary-scripts / binary-magic-pe`, `builtin-trojan-prompt / file-exceeds-scan-limit`, `yara-x / yara:security_gate_pe_executable_magic`.
   - **Reason:** Unverified proprietary 58.9 MB precompiled Windows PE DLL not required for compilation; runtime falls back to FSR 3 / Temporal AA or dynamically loads `_nvngx.dll` from the installed NVIDIA driver.
   - **Replacement notice:** `third_party/dlss/bin/REMOVED-BY-SECURITY-RECTIFICATION.txt`.

2. **`third_party/dlss/lib/nvsdk_ngx_d.lib`** (4,090,658 bytes; SHA-256: `bc43df9ec032004fde681d3e3afd01cde239e03a0125b822e88674c84287f99c`)
   - **Findings resolved (2):** `builtin-binary-scripts / binary-extension-disallowed`, `builtin-binary-scripts / binary-magic-archive`.
   - **Reason:** Unverified proprietary 4.09 MB precompiled Windows static archive (`!<arch>`) not required for compilation because `runtime/src/nvn/nvn_temporal.cpp` supports `NX_HAVE_DLSS_DYN=1`.
   - **Replacement notice:** `third_party/dlss/lib/REMOVED-BY-SECURITY-RECTIFICATION.txt`.

3. **`third_party/renhdrum/renhdrum.dll`** (823,808 bytes; SHA-256: `c6859c17ad0f9f689ffa00028ab0066454d199c25a98e3fb68f136d1d0049669`)
   - **Findings resolved (3):** `builtin-binary-scripts / binary-extension-disallowed`, `builtin-binary-scripts / binary-magic-pe`, `yara-x / yara:security_gate_pe_executable_magic`.
   - **Reason:** Precompiled Windows PE DLL not required for compilation; `runtime/src/dualsense_haptics.cpp` loads `renhdrum.dll` dynamically at runtime and gracefully falls back to plain rumble when absent.
   - **Replacement notice:** `third_party/renhdrum/REMOVED-BY-SECURITY-RECTIFICATION.txt`.

## Verified False Positives and Essential Benign Build Hooks

1. **`CMakeLists.txt:116`** (`builtin-build-hooks / cmake-execute-process`)
   - `execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import fontTools" ...)` guarded by `option(NX_TESTS ... OFF)`. Benign configure-time availability check for an optional Python unit test.

2. **`CMakeLists.txt:454, 455, 458`** (3 findings: `cmake-fetchcontent`, `build-external-url`, `cmake-fetchcontent`)
   - Official `libsdl-org/SDL` `SDL3-3.4.18.tar.gz` release archive pinned with `URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3`, behind `option(NX_SDL_BUNDLED ... OFF)` on Linux.

3. **`CMakeLists.txt:471, 472, 475`** (3 findings: `cmake-fetchcontent`, `build-external-url`, `cmake-fetchcontent`)
   - Official `KhronosGroup/Vulkan-Headers.git` pinned to `GIT_TAG v1.4.357` (`GIT_SHALLOW TRUE`), used on Linux only when `VULKAN_SDK` is unset.

4. **`CMakeLists.txt:502, 503, 506`** (3 findings: `cmake-fetchcontent`, `build-external-url`, `cmake-fetchcontent`)
   - Official `libsdl-org/SDL` `SDL3-3.4.18.tar.gz` release archive pinned with `URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3` on Windows (with local offline source override via `FETCHCONTENT_SOURCE_DIR_SDL3`).

5. **`runtime/src/nextendo_client.cpp:300`** (`semgrep / sg-c-winexec-shellexecute`)
   - `ShellExecuteA(nullptr, "open", url.c_str(), ...)` inside `open_browser_url()`, invoked solely at line 664 with a constructed `"https://" + api_base_host() + "/oauth/authorize?..."` URL when the user initiates opt-in Nextendo OAuth 2.0 PKCE login (`g_enabled` defaults to `false`).

6. **`runtime/src/platform_win.cpp:2479` and `runtime/src/platform_win.cpp:2495`** (2 findings: `semgrep / sg-c-winexec-shellexecute`)
   - Benign Win32 UI helpers: `open_folder()` opens a user-requested folder or URL, and `reveal_file()` invokes `explorer.exe /select,"<path>"` to highlight a saved/log file in Explorer.

7. **`screenshots/pt-br-in-game.png:30594`** (`builtin-trojan-prompt / unicode-bidi-control`)
   - Binary PNG image (`1328 x 768, 8-bit/color RGBA`, valid `89504e470d0a1a0a` header and `IEND` chunk) whose compressed image stream coincidentally contains the 3-byte sequence `0xe2 0x80 0xac` at byte offset `1135883` (UTF-8 for `U+202C`). Left untouched to avoid corrupting the image.

8. **`third_party/imgui/imgui.cpp:4163`** (`gitleaks / generic-api-key`)
   - Upstream Dear ImGui 1.91.9b `ImGuiKey` enum comparison (`ImGuiKey_0` through `ImGuiKey_Keypad9`). Verified false positive; no secret or credential exists.

9. **`tools/maxwell/spirv_harness/translator/Ryujinx.Graphics.Shader.csproj:46`** (2 findings reported at line 46; actual lines `46-47` and `54-55`, `builtin-build-hooks / msbuild-exec-task`)
   - Applies two verified local unified diffs (`spirv-else-if.patch` and `spirv-fmz.patch`) into the intermediate `$(PatchedDir)` directory using system `patch` on Unix or `tools/maxwell/apply_patch.py` (audited 120-line pure-Python diff applier with no network or shell execution) on Windows. Essential local build hook.

## Remaining Residual Risks

- `CMakeLists.txt:471-474` fetches `KhronosGroup/Vulkan-Headers.git` via mutable Git tag `v1.4.357` rather than an immutable commit SHA or SHA-256-verified archive when `VULKAN_SDK` is unset on Linux. Setting `VULKAN_SDK` in the build environment bypasses this fetch completely.
- `.github/workflows/release.yml` (upstream CI workflow, not executed locally) downloads third-party build tools (`llvm-mingw`, `Vulkan-Headers`, `glslang`, `Ryubing`, `nstool`) by tag/rev without SHA-256 verification.
- Optional online features (`runtime/src/nextendo_client.cpp`, disabled by default with `g_enabled = false`, and `runtime/src/launcher/updates.cpp` GitHub release checks) remain available for users who explicitly opt in; `NEXTENDO_API` env var can override the OAuth host passed to `open_browser_url()`.
- `third_party/dlss/include/` headers carry NVIDIA's proprietary SDK license (`LicenseRef-NvidiaProprietary`); kept intact to preserve compilation of `runtime/src/nvn/nvn_temporal.cpp`.
