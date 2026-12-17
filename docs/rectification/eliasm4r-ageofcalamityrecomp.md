# Security Rectification Report: eliasm4r/AgeOfCalamityRecomp

- **Upstream Repository**: `https://github.com/eliasm4r/AgeOfCalamityRecomp.git`
- **Pinned Commit SHA**: `dde5b8a34864fa19af8b45ac1ede1399cb3805ea`
- **Hardened Path**: `tier1-update-gated/age-of-calamity-recomp`
- **Audit Input**: `docs/audits/eliasm4r-ageofcalamityrecomp/summary.json` (verdict: `FAIL`, 2 scanner findings, 0 allowlisted)
- **Verification**: `clang -Wall -fsyntax-only` passed with zero warnings on edited C files (`runtime/census.c`, `runtime/cfg.c`); `python3 -m unittest discover -s tests -v` passed (56 ok, 3 skipped due to optional local crypto/zstd packages). Upstream `LICENSE` preserved intact.

## Real Issues Fixed

1. **Default-on external telemetry endpoint disabled (`runtime/census.c:1-3`, `runtime/census.c:26-29`, `runtime/census.c:41-44`, `runtime/census.c:90-93`, `runtime/census.c:160-169`)**
   - **Finding**: On every normal launch (`runtime/boot.c:330`), `census_start()` spawned a background thread that POSTed session telemetry (random session ID, OS/Steam Deck platform, port version, average FPS, output resolution, and render scale) every 5 minutes to `https://ageofcalamity-census.save-sync.workers.dev/v1/hello` via dynamically loaded `winhttp.dll` (Windows) or `libcurl.so.4` (Linux), where Cloudflare also derived the user's country from their IP address.
   - **Fix**: Replaced `#define CENSUS_HOST "ageofcalamity-census.save-sync.workers.dev"` with `#ifndef CENSUS_HOST` / `#define CENSUS_HOST ""` / `#endif`. Added early-return guards in both the Win32 and POSIX `post()` functions when `CENSUS_HOST` is empty (preventing `winhttp.dll` / `libcurl` loading and network calls), and added an early return in `census_start()` so no telemetry thread is spawned when `CENSUS_HOST` is empty. Updated the header comment accordingly.

2. **Telemetry setting default switched to OFF (`runtime/cfg.c:179-180`)**
   - **Finding**: `ACR_SHARE_INFO` (`SHARE_INFO` in `metas[]`) defaulted to `"1"` (opt-out telemetry).
   - **Fix**: Changed `{"SHARE_INFO", "1", "0|1", LIVE}` to `{"SHARE_INFO", "0", "0|1", LIVE}` and updated the inline comment. The in-game `F1 > Advanced > Share info` menu entry and `settings.ini` parsing remain intact without breaking compatibility.

## Removed Binary Blobs

None. Full tree inspection confirmed zero unverified precompiled executables, DLLs, static libraries, ELF binaries, or compressed archives committed in the repository (only legitimate visual/font assets `assets/icon.ico`, `assets/icon.png`, `assets/key-art.jpg`, and `runtime/ui/fonts/Roboto-Medium.ttf`).

## Verified False Positives and Benign Build Hooks

### Audit Scanner Findings (Verified Benign False Positives)

1. **`semgrep` / `sg-c-winexec-shellexecute` at `runtime/platform/win32.c:1397`**
   - **Code**: `ShellExecuteW(NULL, L"open", arg, NULL, NULL, SW_SHOWNORMAL);` inside `open_folder_main()` (`runtime/platform/win32.c:1396-1412`).
   - **Justification**: Invoked exclusively by `plat_open_folder()`, which validates `GetFileAttributesW(w)` and rejects any path that does not exist or lacks `FILE_ATTRIBUTE_DIRECTORY` before spawning the worker thread. All callers are UI "open folder" actions (`runtime/ui/menu.cpp:1140` logs folder, `runtime/ui/menu.cpp:1252` mods folder, `runtime/ui/cheats_tab.cpp:63` cheats folder). Left intact.

2. **`gitleaks` / `generic-api-key` at `runtime/third_party/imgui/imgui.cpp:4162`**
   - **Code**: `if ((key >= ImGuiKey_0 && key <= ImGuiKey_9) || (key >= ImGuiKey_A && key <= ImGuiKey_Z) || (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9)` (columns 103-126 match `key >= ImGuiKey_Keypad0`).
   - **Justification**: Standard upstream Dear ImGui v1.91.9 keyboard enum range check falsely matched by Gitleaks generic API key regex. No secret or credential is present. Left intact.

### Benign Build Hooks and Platform Integrations Inspected

- **`tools/build.py:255-280` (`VMA_FETCH`) and `tools/build.py:475-506` (`SNIPER_TAR`)**: Downloads VulkanMemoryAllocator v3.4.0 header and Valve Steam Runtime 3 Sniper sysroot, each strictly verified against a pinned SHA-256 hash before use.
- **`tools/make_build.py:64-65` (`MSYS2_SFX`) and `tools/make_build.py:1085-1119` (`DLSS_URL`)**: Optional Windows build/installer fetches for MSYS2 base archive and official NVIDIA DLSS `nvngx_dlss.dll` v310.9.1, both verified against pinned SHA-256 hashes.
- **`tools/make_release.py:49-53` (`PY_EMBED`, `TCLTK`)**: Release-packaging downloads for Python 3.13.17 embeddable archive and Tcl/Tk MSI, both verified against pinned SHA-256 hashes.
- **`tools/fetch_refs.sh:25-31`**: Optional developer script fetching reference repositories by full 40-character pinned git commit SHAs.
- **`setup/setup.py:1036-1040` (`offer_wsl`)**: Prompts the user with a confirmation dialog before invoking `ShellExecuteW(..., "runas", "wsl.exe", "--install --no-distribution", ...)` to install WSL when requested.
- **`runtime/discord.c:1-208`**: Discord Rich Presence communicates strictly over local IPC pipes/Unix sockets (`discord-ipc-0..9`) with a locally running Discord client and performs no direct network calls (`ACR_DISCORD` toggleable in `F1 > Advanced`).

## Remaining Residual Risks

- **Build-time package managers and unpinned Python minimums**: `tools/setup_wsl.sh`, `tools/make_build.py` (MSYS2 `pacman`), `tools/requirements.txt`, and `tools/requirements-forge.txt` install build/extraction dependencies (`cryptography>=42`, `lz4>=4.3`, `numpy>=1.26`, `zstandard>=0.22`) from upstream repositories/PyPI during setup. Users should run setup in an updated environment so patched package versions are resolved (Trivy reported 0 dependency vulnerabilities).
- **Developer-only census backend and monitor**: `server/census/` (Cloudflare Worker) and `tools/monitor/monitor.cpp` (Windows GDI+ dashboard requiring an unshipped `monitor_key.txt`) remain in the repository for upstream completeness; neither is compiled into or invoked by the game runtime.
- **Semgrep parser timeouts/syntax warnings**: During the initial audit, Semgrep reported syntax errors on Win32/SDL calling-convention macros (`WINAPI`, `CALLBACK`, `SDLCALL`) and rule timeouts on several large C/C++ files (`runtime/audio_mixer.c`, `runtime/fs_host.c`, `runtime/kernel.c`, `runtime/platform/linux.c`, `runtime/platform/win32.c`, `runtime/ui/menu.cpp`, `runtime/vk_memory.c`, `runtime/vk_texture.c`). Manual grep verification across `runtime/` confirmed no `system()`, `popen()`, `WinExec()`, or additional `ShellExecute*()` calls in those files.
