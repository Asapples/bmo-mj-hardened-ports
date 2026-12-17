# Security Rectification Report: vfjoo888/Super3D

- **Upstream repository:** `https://github.com/vfjoo888/Super3D.git`
- **Pinned commit SHA:** `f4e36cbbcd9f75177e7a9d75c41de45c57232e61`
- **Target directory:** `tier1-ready/super3d`
- **Audit input:** `docs/audits/vfjoo888-super3d/summary.json` (21 total findings, 0 allowlisted)
- **Upstream LICENSE:** Preserved intact (`tier1-ready/super3d/LICENSE`)

## 1. Real Issues Fixed

1. **Invisible Unicode BiDi control character (`builtin-trojan-prompt` / `unicode-bidi-control`)**
   - **Location:** `runtime/src/launcher/launcher.cpp:2283`
   - **Finding:** Raw UTF-8 `U+200F RIGHT-TO-LEFT MARK` embedded in the Arabic localization string between `Wii U ` and `(PlayerConstOld)`.
   - **Change:** Removed the invisible `U+200F` character from line 2283 while preserving the Arabic text and meaning (`Wii U (PlayerConstOld)`). Verified zero remaining BiDi (`U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`) or Unicode Tag (`U+E0000`-`U+E007F`) characters across the repository.

2. **Unverified precompiled PE DLL removed and build/packaging guarded (`builtin-binary-scripts` `binary-extension-disallowed`, `binary-magic-pe`; `yara-x` `yara:security_gate_pe_executable_magic`)**
   - **Locations:**
     - `third_party/renhdrum/renhdrum.dll` (removed)
     - `third_party/renhdrum/REMOVED-BY-SECURITY-RECTIFICATION.txt` (added)
     - `CMakeLists.txt:528-534` (modified)
     - `tools/pack_release.py:559-560` (modified)
   - **Change:** Removed `third_party/renhdrum/renhdrum.dll` and added `third_party/renhdrum/REMOVED-BY-SECURITY-RECTIFICATION.txt` documenting original filename, size, SHA-256, and official upstream fetch/verification instructions (preserving `LICENSE-APACHE`, `LICENSE-MIT`, and `NOTICE`). Wrapped the Windows `POST_BUILD` copy in `CMakeLists.txt` with `if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/renhdrum/renhdrum.dll")` and guarded `runtime_dlls.append("renhdrum.dll")` in `tools/pack_release.py` with `if os.path.isfile(os.path.join(a.build, "renhdrum.dll")):` so Windows builds and release packaging succeed cleanly without the optional DLL (`runtime/src/dualsense_haptics.cpp` already falls back to plain DualSense rumble when absent).

3. **Containerfile root user and missing HEALTHCHECK (`trivy` `DS-0002` HIGH, `DS-0026` LOW)**
   - **Location:** `tools/linux/Containerfile:23-27`
   - **Finding:** Image ran as `root` (no `USER` instruction) and defined no `HEALTHCHECK` instruction.
   - **Change:** Added a dedicated non-root `builder` user (`useradd --create-home --shell /bin/bash builder`), switched execution with `USER builder`, and added `HEALTHCHECK NONE` (appropriate for an ephemeral build container invoked by `tools/linux/appimage.sh`). Verified with `trivy config` (0 misconfigurations).

## 2. Removed Binary Blobs

| Path | Size (bytes) | Original SHA-256 | Reason |
|---|---|---|---|
| `third_party/renhdrum/renhdrum.dll` | 823808 | `c6859c17ad0f9f689ffa00028ab0066454d199c25a98e3fb68f136d1d0049669` | Unverified precompiled Windows PE `.dll` committed into `third_party/`; not required for compilation and optional at runtime (`runtime/src/dualsense_haptics.cpp` falls back to plain rumble). Replaced with `third_party/renhdrum/REMOVED-BY-SECURITY-RECTIFICATION.txt` containing official upstream fetch instructions (`https://github.com/trzz1214/RenHDrum/releases`). |

## 3. Verified False Positives and Benign Build Hooks

1. **`CMakeLists.txt:103` (`builtin-build-hooks` / `cmake-execute-process`)**
   - **Justification:** Gated behind `option(NX_TESTS ... OFF)`. Runs `execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import fontTools" ...)` purely to probe whether local Python has `fontTools` installed before registering the optional `overlay_font_coverage` unit test. No network access or untrusted input.

2. **`CMakeLists.txt:428`, `:429`, `:432` and `CMakeLists.txt:476`, `:477`, `:480` (`builtin-build-hooks` / `cmake-fetchcontent`, `build-external-url`)**
   - **Justification:** Official `libsdl-org/SDL` 3.4.18 source tarball (`https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz`) pinned with `URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3`. On Linux, only active when `NX_SDL_BUNDLED=ON` (default `OFF`); on Windows, supports offline source override via `tools/portable/source/SDL3-3.4.18`. Essential pinned build dependency.

3. **`CMakeLists.txt:445`, `:446`, `:449` (`builtin-build-hooks` / `cmake-fetchcontent`, `build-external-url`)**
   - **Justification:** Official `KhronosGroup/Vulkan-Headers` repository (`https://github.com/KhronosGroup/Vulkan-Headers.git`) pinned to release tag `v1.4.357` (`GIT_SHALLOW TRUE`), used on Linux only as a fallback when `ENV{VULKAN_SDK}` is unset because distribution Vulkan headers are older than `1.4.357`. Essential build dependency.

4. **`runtime/src/nextendo_client.cpp:300` (`semgrep` / `sg-c-winexec-shellexecute`)**
   - **Justification:** Win32 `ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL)` inside `open_browser_url()`. Called only once (line 678 in `begin_oauth_login()`) with a freshly constructed `https://` OAuth 2.0 PKCE authorization URL whose query parameters are percent-encoded by `url_encode()`. Nextendo online mode is opt-in (`g_enabled = false` by default). Legitimate browser-launch behavior matching `xdg-open` on POSIX (line 490).

5. **`tests/compute_catalog_test.py:17` (`gitleaks` / `generic-api-key`)**
   - **Justification:** `key = "1234567890abcdef"` is a sequential 16-hex-character dummy shader hash used in a unit test for `validate_catalog()`. Not a secret or credential.

6. **`third_party/imgui/imgui.cpp:4163` (`gitleaks` / `generic-api-key`)**
   - **Justification:** Vendored Dear ImGui v1.91.9b keyboard enum range check (`if ((key >= ImGuiKey_0 && key <= ImGuiKey_9) ...)`). Classic regex false positive; not a secret.

7. **`tools/maxwell/spirv_harness/translator/Ryujinx.Graphics.Shader.csproj:46` and `:54` (`builtin-build-hooks` / `msbuild-exec-task`)**
   - **Justification:** Maintainer-side MSBuild target `ApplyShaderPatches` invokes `patch` (non-Windows, line 46-47) or the local pure-Python unified diff applier `tools/maxwell/apply_patch.py` (Windows, line 54-55) to apply two inspected SPIR-V bugfix patches (`spirv-else-if.patch`, `spirv-fmz.patch`) to a copied Ryujinx shader translator checkout under `private/build`. No network access, shell injection, or dynamic code execution.

## 4. Remaining Residual Risks

- **`Vulkan-Headers` pinned by Git tag (`CMakeLists.txt:447`):** `FetchContent_Declare(VulkanHeaders ...)` uses `GIT_TAG v1.4.357` rather than an immutable 40-character commit SHA or SHA-256-verified release archive. Upstream Khronos tags are high-trust, and builds with `VULKAN_SDK` set bypass this fetch entirely; pinning by commit SHA or archive hash is recommended for future hardening.
- **Opt-in Nextendo online client (`runtime/src/nextendo_client.cpp`):** Disabled by default (`g_enabled = false`), but when enabled by the player it communicates with `nextendo.network` (overridable via `NEXTENDO_API` env var without strict hostname validation) and uses `curl` / `openssl` subprocesses on POSIX. In addition, `runtime/src/svc_ssl.cpp` documents manual credential validation for `*.nintendo.net` redirection when online mode is enabled. Players who do not enable Nextendo online mode are unaffected.
- **Containerfile upstream apt repository key (`tools/linux/Containerfile:16`):** Downloads `https://apt.llvm.org/llvm-snapshot.gpg.key` over HTTPS without an embedded key fingerprint check during container image build; acceptable for maintainer-side Linux AppImage builds, though pinning the LLVM GPG key fingerprint is recommended for stricter build-image provenance.
