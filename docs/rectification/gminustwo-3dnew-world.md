# Security Rectification Report: gminustwo/3dnew-world

- **Upstream repository:** `https://github.com/gminustwo/3dnew-world.git`
- **Pinned commit SHA:** `75ee1e0d9c45c911234dfc501f85c9e1bc7c8738`
- **Audit tree SHA-256:** `85f3cbe84ac772173f3d46bd0c305bb7dc89f89035f873492d41b6decb929fae`
- **Target directory:** `tier1-ready/3dnew-world`
- **Audit findings reviewed:** 15 total (7 fixed across 4 files, 8 verified false positives)
- **Upstream `LICENSE`:** Preserved intact

## Real Issues Fixed

1. **`runtime/hle/pl.c:152` (`semgrep` / `sg-c-system-call`)**
   - **Finding:** Called `popen("env -u LD_LIBRARY_PATH -u LD_PRELOAD fc-match -s -f '%{file}\\n' 'sans-serif:fontformat=TrueType' 2>/dev/null", "r")`, spawning `/bin/sh -c`.
   - **Fix:** Replaced `popen()` on Linux (`#if defined(__linux__) && !defined(__ANDROID__)`) with `pipe()` and `posix_spawnp("env", ...)` using a fixed `argv[]` array and `posix_spawn_file_actions_t` (redirecting stdout to the pipe write end and stderr to `/dev/null`), reading via `fdopen()`, closing cleanly, and reaping the child with `waitpid()`. Eliminates shell invocation while preserving identical fontconfig fallback behavior.
   - **Verification:** `clang -fsyntax-only -Wall -Wextra` passed with zero warnings on both macOS and `-D__linux__`.

2. **`tools/linux/Containerfile:1` (`trivy` / `DS-0002`, `DS-0026`)**
   - **Finding:** Build container ran as root (`DS-0002`, HIGH) and lacked a `HEALTHCHECK` instruction (`DS-0026`, LOW).
   - **Fix:** Created a dedicated non-root user (`useradd -m -s /bin/bash builder`), added `HEALTHCHECK NONE` (appropriate for an ephemeral build image), and added `USER builder`.
   - **Verification:** `trivy config` reports 0 misconfigurations on `tools/linux/Containerfile`.

## Removed Precompiled Binary Blobs

1. **`third_party/imgui/examples/libs/glfw/lib-vc2010-32/glfw3.lib`** (`builtin-binary-scripts` / `binary-extension-disallowed`, `binary-magic-archive`)
   - **Original SHA-256:** `2e00d21cfb87d1a390d8e31237b1cc7dd6aeb00ff7eaade82640412496259b9c`
   - **Reason:** Unverified precompiled 32-bit Windows static archive bundled in Dear ImGui's standalone examples directory. `3dnew-world` builds with SDL3 and Vulkan and never compiles `third_party/imgui/examples/` or links GLFW.
   - **Replacement:** Added `third_party/imgui/examples/libs/glfw/lib-vc2010-32/REMOVED-BY-SECURITY-RECTIFICATION.txt` recording the original filename, SHA-256, reason, and official GLFW download links.

2. **`third_party/imgui/examples/libs/glfw/lib-vc2010-64/glfw3.lib`** (`builtin-binary-scripts` / `binary-extension-disallowed`, `binary-magic-archive`)
   - **Original SHA-256:** `aa4f5523a503e1c2aee397f9c252cb78d1c5c85be39e325d5723bd8969152e7b`
   - **Reason:** Unverified precompiled 64-bit Windows static archive bundled in Dear ImGui's standalone examples directory, unused by `3dnew-world`.
   - **Replacement:** Added `third_party/imgui/examples/libs/glfw/lib-vc2010-64/REMOVED-BY-SECURITY-RECTIFICATION.txt` recording the original filename, SHA-256, reason, and official GLFW download links.

## Verified False Positives (Left Intact)

1. **`docs/icon/icon.icns:1538` (`builtin-trojan-prompt` / `unicode-bidi-control`)**
   - Binary macOS `.icns` icon archive embedding the compressed 1024x1024 PNG icon. The UTF-8 byte sequence `E2 80 8F` (`U+200F`) appears coincidentally inside compressed image bytes; modifying it would corrupt the icon.

2. **`docs/icon/icon_1024.png:194` (`builtin-trojan-prompt` / `unicode-bidi-control`)**
   - Binary 1024x1024 RGBA PNG image. Same compressed pixel-data byte-sequence false positive for `E2 80 8F` (`U+200F`). A separate sweep across all text, source, and documentation files confirmed zero invisible Unicode BiDi or Tag characters.

3. **`runtime/sysinfo.c:269` (`builtin-trojan-prompt` / `llm-prompt-injection`)**
   - C startup log call `LOG("[system] %s%s%s, CPU %s, %d threads%s, RAM %.1f GB (%.1f GB free)\n", ...)`. The literal `[system]` log prefix triggered the `hidden-system-tag` rule. Benign runtime hardware logging.

4. **`runtime/nvn/vulkan/exec.c:1756` (`gitleaks` / `generic-api-key`)**
   - Standard 64-bit FNV-1a hash offset basis (`uint64_t key = 0xcbf29ce484222325ull;`, paired with prime `0x100000001B3ull` on line 1757) for Vulkan clear-pipeline lookup caching. Not a credential or API key.

5. **`third_party/imgui/docs/CHANGELOG.txt:1645` (`gitleaks` / `generic-api-key`)**
   - Upstream Dear ImGui changelog prose referencing keyboard enum additions (`ImGuiKey_F13` to `ImGuiKey_F24`).

6. **`third_party/imgui/imgui.cpp:4162` (`gitleaks` / `generic-api-key`)**
   - Upstream Dear ImGui keyboard enum range check (`key >= ImGuiKey_0 && key <= ImGuiKey_9 ...`).

7. **`third_party/zstd/common/xxhash.h:4913` (`gitleaks` / `generic-api-key`)**
   - Upstream xxHash3 AVX-512 SIMD intrinsic (`__m512i const data_key_lo = _mm512_srli_epi64 (data_key, 32);`).

8. **`third_party/zstd/common/xxhash.h:4962` (`gitleaks` / `generic-api-key`)**
   - Upstream xxHash3 AVX-512 SIMD intrinsic (`__m512i const data_key_hi = _mm512_srli_epi64 (data_key, 32);`).

## Remaining Residual Risks

- **`tools/linux/Containerfile:18`:** Downloads `https://apt.llvm.org/llvm-snapshot.gpg.key` over HTTPS without verifying a pinned GPG fingerprint during Linux AppImage container creation, and `tools/linux/appimage.sh` runs container builds mounting the host checkout (`-v "$PWD:/src"`), so rootless Podman callers may want `--userns=keep-id` when building as the non-root `builder` user.
- **`runtime/hle/pl.c:160`:** Linux fallback font lookup still resolves `env` and `fc-match` via the user's `PATH` (only reached if none of the hardcoded system font paths exist).
- **`tools/linux/build_deps.sh:100`:** `shaderc`'s `utils/git-sync-deps` fetches pinned sub-commits from upstream GitHub repositories during container dependency builds. (All direct downloads in `tools/fetch_zig.sh`, `tools/fetch_ffx.sh`, `tools/linux/build_deps.sh`, and `tools/linux/package.sh` verify pinned SHA-256 digests.)
