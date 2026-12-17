# Security Rectification Report: vfjoo888/SuperWonders

- **Upstream repository:** `https://github.com/vfjoo888/SuperWonders.git`
- **Pinned commit SHA:** `5254c5df69f725d671366240bb4c53878d421796`
- **Target directory:** `tier1-ready/superwonders`
- **Audit input:** `docs/audits/vfjoo888-superwonders/summary.json` (20 findings across 7 scanners; 0 allowlisted)
- **Status:** Rectified (5 findings resolved via code/binary changes; 15 findings verified as benign false positives or essential pinned build hooks)

## 1. Real Issues Fixed

| File & Line | Scanner / Rule | Fix Applied |
| --- | --- | --- |
| `third_party/renhdrum/renhdrum.dll:1` | `builtin-binary-scripts` (`binary-extension-disallowed`, `binary-magic-pe`), `yara-x` (`yara:security_gate_pe_executable_magic`) | Removed the precompiled Windows PE32+ DLL (`1,053,696` bytes, RenHDrum 0.8.0) and added `third_party/renhdrum/REMOVED-BY-SECURITY-RECTIFICATION.txt` with original filename, SHA-256, and official upstream fetch and verification instructions. Retained `LICENSE-APACHE`, `LICENSE-MIT`, `NOTICE`, and `README.md`. |
| `CMakeLists.txt:510-517` | Build compatibility fix for removed binary | Guarded the Windows `POST_BUILD` copy of `third_party/renhdrum/renhdrum.dll` with `if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/renhdrum/renhdrum.dll")` so Windows builds succeed without the optional DLL (runtime falls back to plain rumble in `runtime/src/dualsense_haptics.cpp:73`), while still copying it automatically if a user supplies a verified upstream DLL. |
| `tools/pack_release.py:626-636` | Packaging compatibility fix for removed binary | Made `renhdrum.dll` optional during Windows release packing (copies if present in the build directory, logs a note if absent), matching `tools/pack_pc_portable.py:69-71`. |
| `tools/linux/Containerfile:17,24-27` | `trivy` (`DS-0002`, `DS-0026`) | Upgraded the LLVM apt repository line from `http://apt.llvm.org/jammy/` to `https://apt.llvm.org/jammy/`, created a non-root `builder` account (`RUN useradd --create-home --shell /bin/bash builder`), switched to `USER builder` (`DS-0002`), and added `HEALTHCHECK NONE` for this batch build image (`DS-0026`). |

## 2. Removed Binary Blobs

| Original Path | Size / SHA-256 | Reason |
| --- | --- | --- |
| `third_party/renhdrum/renhdrum.dll` | 1,053,696 bytes / `cbacf4eae2527bda6835b155c5d03da519723dfef4aa0b61d61ac796645c7338` | Unverified precompiled Windows x86-64 PE32+ DLL committed in source tree. Not required for compilation or gameplay; loaded dynamically at runtime on Windows for optional DualSense HD rumble haptics with automatic fallback to standard rumble. Replaced with `third_party/renhdrum/REMOVED-BY-SECURITY-RECTIFICATION.txt`. |

## 3. Verified False Positives and Essential Pinned Build Hooks

All 15 remaining audit findings were inspected directly against primary source files and left intact to preserve build and gameplay functionality:

| File & Line | Scanner / Rule | Classification & Justification |
| --- | --- | --- |
| `screenshots/pt-br-in-game.png:30594` | `builtin-trojan-prompt` (`unicode-bidi-control`) | **Binary false positive.** Valid 1328x768 RGBA PNG image; the scanner decoded compressed DEFLATE/IDAT binary bytes as UTF-8 and matched the byte sequence `E2 80 AC` (`U+202C`). Full-repo scan confirmed zero invisible BiDi or Tag characters in any text/source/docs file. |
| `third_party/imgui/imgui.cpp:4163` | `gitleaks` (`generic-api-key`) | **Benign false positive.** Standard Dear ImGui key-range check (`key >= ImGuiKey_0 && key <= ImGuiKey_9 ...`), not a credential or secret. |
| `runtime/src/nextendo_client.cpp:300` | `semgrep` (`sg-c-winexec-shellexecute`) | **Benign false positive.** `open_browser_url()` uses Win32 `ShellExecuteA(nullptr, "open", url.c_str(), ...)` solely to launch the user's browser for an `https://` Nextendo OAuth 2.0 PKCE authorization URL (`nextendo_client.cpp:660-664`) with all query parameters URL-encoded. Feature is opt-in and disabled by default (`g_enabled = false` at line 52). |
| `CMakeLists.txt:95` | `builtin-build-hooks` (`cmake-execute-process`) | **Benign build hook.** Only runs when `NX_TESTS=ON` (default `OFF`, line 75) and `Python3` is present; executes `python -c "import fontTools"` solely to decide whether to register the `overlay_font_coverage` unit test. |
| `CMakeLists.txt:418,419,422` | `builtin-build-hooks` (`cmake-fetchcontent`, `build-external-url`) | **Essential pinned build hook.** Optional Linux static SDL3 build (`NX_SDL_BUNDLED`, default `OFF`) fetching official `libsdl-org/SDL` 3.4.18 release tarball pinned with `URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3`. |
| `CMakeLists.txt:435,436,439` | `builtin-build-hooks` (`cmake-fetchcontent`, `build-external-url`) | **Essential pinned build hook.** Linux Vulkan headers fallback (only when `VULKAN_SDK` is unset) fetching official `KhronosGroup/Vulkan-Headers.git` pinned at `GIT_TAG v1.4.357` with `GIT_SHALLOW TRUE`. |
| `CMakeLists.txt:466,467,470` | `builtin-build-hooks` (`cmake-fetchcontent`, `build-external-url`) | **Essential pinned build hook.** Windows static SDL3 build; uses local `tools/portable/source/SDL3-3.4.18` when present, otherwise fetches official `libsdl-org/SDL` 3.4.18 release tarball pinned with `URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3`. |
| `tools/maxwell/spirv_harness/translator/Ryujinx.Graphics.Shader.csproj:46` (and line 54) | `builtin-build-hooks` (`msbuild-exec-task`, 2 findings) | **Essential local build hook.** Target `ApplyShaderPatches` applies two audited local unified diffs (`spirv-else-if.patch` and `spirv-fmz.patch`) to build-directory copies of external Ryujinx shader translator sources via system `patch` on non-Windows (line 46) or pure-Python `tools/maxwell/apply_patch.py` on Windows (line 54). |

## 4. Remaining Residual Risks

- **`Vulkan-Headers` tag pin (`CMakeLists.txt:437`):** `GIT_TAG v1.4.357` is a Git tag rather than an immutable 40-character commit SHA. Risk is low because it points to the official `KhronosGroup/Vulkan-Headers` repository and is bypassed whenever `VULKAN_SDK` is set.
- **Rootless Podman bind-mount permissions (`tools/linux/Containerfile`):** Switching the build container to `USER builder` satisfies `DS-0002`; operators invoking `tools/linux/appimage.sh` with rootless Podman may need `--userns=keep-id` if host bind-mount ownership differs from UID 1000.
- **Opt-in Nextendo online client (`runtime/src/nextendo_client.cpp`):** Disabled by default (`g_enabled = false`), but when a user explicitly enables online mode and sets `NEXTENDO_API`, `api_base_host()` accepts an environment-provided hostname without strict hostname-character validation before constructing the `https://` OAuth URL passed to `ShellExecuteA`/`xdg-open` and `curl` (on non-Windows).
- **Build-container third-party apt/PyPI installs (`tools/linux/Containerfile`):** Building the Linux AppImage container pulls packages from Ubuntu `jammy`, `ppa:deadsnakes/ppa`, `apt.llvm.org` (GPG-verified over HTTPS), and PyPI (`cmake==3.31.6` without pip hash pinning).
