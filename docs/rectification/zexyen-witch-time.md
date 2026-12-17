# Security Rectification Report: Zexyen/Witch-Time

- **Upstream repository:** `https://github.com/Zexyen/Witch-Time.git`
- **Pinned commit SHA:** `61390d29a07931c96e5119e503530ebd71a1a3bb`
- **Target directory:** `tier1-update-gated/witch-time`
- **Audit input:** `docs/audits/zexyen-witch-time/summary.json` (6 findings, 0 allowlisted)
- **Upstream LICENSE preserved:** Yes (`LICENSE`, GPL-3.0-only, unmodified)

## Real Issues Fixed

1. **`runtime/nnpl.c:116` (`semgrep` / `sg-c-system-call`)**:
   - **Defect:** Linux fallback shared-font lookup used `popen(cmd, "r")` to invoke `fc-match` via `/bin/sh -c`. Although the interpolated language code came from a bounded static table (`k_lang[FONT_TYPES]`), spawning a shell via `popen()` is unnecessary shell attack surface and fails the `sg-c-system-call` gate.
   - **Fix:** Replaced `popen()` with a direct POSIX `query_fontconfig()` helper (`runtime/nnpl.c:74-119`, called at `runtime/nnpl.c:167`) using `pipe()`, `fork()`, `execvp("fc-match", argv)`, `/dev/null` stderr redirection, bounded pipe read, and `waitpid()`. Verified clean syntax compilation on both macOS and Linux code paths with `clang -Wall -Wextra -fsyntax-only`.

2. **`.mcp.json` and `.claude/` (5 files removed; proactive supply-chain and agent-hygiene fix)**:
   - **Defect:** Upstream dev configuration committed `.mcp.json` (pointing at hosted third-party HTTP MCP server `https://better-design.com/api/mcp` with bearer token forwarding `${BETTER_DESIGN_API_KEY}`) and `.claude/settings.json` (adding external GitHub plugin marketplace `DietrichGebert/ponytail` and enabling `ponytail@ponytail`, which runs Node.js lifecycle hooks when an agent trusts repository settings). Upstream itself strips these paths from release archives (`.github/workflows/release.yml:54`, `launcher/src/update.cpp:176`), and no build, test, or runtime target reads them.
   - **Fix:** Removed `.mcp.json`, `.claude/settings.json`, `.claude/skills/README.md`, `.claude/skills/better-design/SKILL.md`, and `.claude/skills/better-design/LICENSE`.

3. **`launcher/src/update.cpp:22,136,186,192` (proactive release-updater transport and URL hardening)**:
   - **Defect:** In release builds (when built with `-DWT_VERSION=vX.Y.Z`; inactive in default `"dev build"` builds), `update::check()` and `run_update()` invoked `curl -sSfL` without enforcing HTTPS-only transport/redirects (`--proto =https --proto-redir =https`) and matched `browser_download_url` only by suffix (`ends_with(u, ASSET)`).
   - **Fix:** Added `"--proto", "=https", "--proto-redir", "=https"` to both `curl` calls (matching `tools/wtbuild/src/runtimes.rs:240-243`) and validated that `browser_download_url` starts with `"https://github.com/Zexyen/Witch-Time/releases/download/"` and contains no `".."` path segment before downloading. Verified clean compilation with `clang++ -std=c++17 -fsyntax-only`.

## Removed Binary Blobs

- None. Primary-source inspection confirmed zero precompiled `.dll`, `.lib`, `.exe`, `.so`, `.dylib`, `.a`, `.elf`, `.zip`, `.7z`, or `.tar*` binary blobs in `tier1-update-gated/witch-time`.
- `runtime/third_party/renhdrum/` contains C source and license files only (no prebuilt DLL/SO).
- `tools/wtbuild/testdata/fake_main/main.nso` and `tools/wtbuild/testdata/fake_main/sdk.nso` are synthetic AArch64 Switch NSO fixtures built from the adjacent `fake.cpp`, `fake_nvn.s`, and `mod0.s` sources for `wtbuild` golden lift unit tests; they are not host executables, were not flagged by any scanner, and are retained so tests remain intact.
- Non-source files removed were strictly the 5 text/JSON agent configuration files listed above (`.mcp.json` and `.claude/**`).

## Verified False Positives and Benign Build Hooks

1. **`runtime/nvn_vk_draw.c:5575` (`gitleaks` / `generic-api-key`)**:
   - **Line:** `uint64_t key = 0xcbf29ce484222325ULL;`
   - **Classification:** Verified benign false positive. `0xcbf29ce484222325ULL` is the standard 64-bit FNV-1a hash offset basis assigned to a local Vulkan texture descriptor-set cache lookup variable named `key`. Left intact.

2. **`launcher/CMakeLists.txt:31,33,35` (`builtin-build-hooks` / `cmake-fetchcontent` x3, `build-external-url` x1)**:
   - **Lines:**
     - `launcher/CMakeLists.txt:31`: `FetchContent_Declare(rmlui SOURCE_DIR "${RMLUI_SOURCE_DIR}")`
     - `launcher/CMakeLists.txt:33`: `FetchContent_Declare(rmlui GIT_REPOSITORY https://github.com/mikke89/RmlUi.git GIT_TAG ${RMLUI_TAG} GIT_SHALLOW TRUE)`
     - `launcher/CMakeLists.txt:35`: `FetchContent_MakeAvailable(rmlui)`
   - **Classification:** Essential pinned build hook. Fetches the official upstream RmlUi UI library (`https://github.com/mikke89/RmlUi.git`) at release tag `6.3` (`launcher/CMakeLists.txt:23`) and already supports offline builds via `-DRMLUI_SOURCE_DIR=<folder>`. Left intact.

## Additional Hygiene Checks Performed

- **Unicode BiDi / Tag characters:** Scanned all text files; zero invisible BiDi (`U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`) or Tag (`U+E0000`-`U+E007F`) code points found.
- **Scanner bypass configs / Dockerfiles:** None present (`.gitleaks*`, `.semgrep*`, `.trivy*`, `Dockerfile*`, `Containerfile*`).
- **Telemetry / crash reporting:** Confirmed `runtime/hostrt.c` (`report_and_exit`) logs locally to `stdout`/`g_trace` only, and `runtime/achievements.c` + `runtime/third_party/rl_achievements/src/rl_achievements.c` communicate only over a local `AF_UNIX` socket or named pipe when `RL_SESSION` is explicitly provided by RecompLauncher.
- **Dependency CVEs:** Trivy reported 0 findings across `tools/wtbuild/Cargo.lock` and `tools/lifter-check/Cargo.lock`.

## Remaining Residual Risks

- **`launcher/CMakeLists.txt:23,33`:** `RMLUI_TAG` is pinned to mutable git tag `6.3` rather than an immutable 40-character commit SHA. Mitigated in hardened/offline builds by supplying a verified local checkout via `-DRMLUI_SOURCE_DIR=<path>`.
- **Upstream CI / Android build scripts (`.github/workflows/release.yml`, `android/build_deps.sh`):** `.github/workflows/release.yml` downloads several release/toolchain archives (such as LLVM, llvm-mingw, RenHDrum, AppImage tools) without explicit SHA-256 verification, and `android/build_deps.sh` clones upstream dependency tags by branch name (while verifying Turnip zip via `TURNIP_SHA256`). Nested workflow files are not executed by GitHub Actions in this monorepo, and these scripts are developer/CI packaging helpers only.
- **Release-build auto-updater (`launcher/src/update.cpp`):** Inactive in default source builds (`WT_VERSION="dev build"`). If someone explicitly compiles with `-DWT_VERSION=vX.Y.Z`, the launcher queries `https://api.github.com/repos/Zexyen/Witch-Time/releases/latest` and verifies the downloaded release archive's SHA-256 against the digest returned in the same GitHub API JSON payload (now restricted to HTTPS-only redirects and the official repository download prefix).
- **Optional vendor upscaler downloader (`tools/wtbuild/src/runtimes.rs`):** Strictly opt-in (`--accept-licenses nvidia,amd,intel`), enforces HTTPS-only `curl`, pins exact vendor GitHub commit SHAs, and verifies SHA-256 digests of every downloaded DLL/SO before moving it into place.
