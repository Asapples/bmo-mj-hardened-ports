# Security Rectification Report: fabioschmidt01/PokeL-ARecomp

## Metadata

- **Upstream Repository:** `https://github.com/fabioschmidt01/PokeL-ARecomp.git` (`fabioschmidt01/PokeL-ARecomp`)
- **Pinned Commit SHA:** `77283ea721d0435c6e2df89fad5a4ca240ab900e`
- **Audit Tree SHA-256:** `9aa2f39fd09dcf8a92a7edf5b79efda82e5a90b4d4cf50a8298b1b575e8e8e39`
- **Target Directory:** `tier1-update-gated/pokel-arecomp`
- **Audit Input:** `docs/audits/fabioschmidt01-pokel-arecomp/summary.json` (audit verdict: `FAIL`; 89 scanner findings across `builtin-binary-scripts`: 12, `builtin-trojan-prompt`: 25, `gitleaks`: 35, `semgrep`: 15, `trivy`: 2; 0 findings across `builtin-build-hooks`, `stage1-git`, and `yara-x`; 0 allowlisted)
- **Rectification Outcome:** Hardened and verified (6 `.lib` binary archives removed with provenance placeholders, 13 Python `eval()` sites replaced with recursive-descent condition parsers, `Containerfile` and CI workflows hardened for non-root execution and HTTPS APT transport, startup update check gated to opt-in; all 74 remaining scanner hits verified as benign false positives or developer-only test harnesses; upstream `LICENSE` preserved intact)

## Real Issues Fixed

1. **Dynamic Python `eval()` / `compile(..., 'eval')` replaced with deterministic recursive-descent condition parsers (13 `semgrep` / `sg-python-dynamic-eval` findings):**
   - `third_party/LAS-Randomizer/RandomizerCore/shuffler.py:316-334` (7 `eval()` calls at lines 319, 321, 325, 331, 332, 333, 334): Added `ItemShuffler.compileCondition()` and `ItemShuffler.evalCondition()` (`shuffler.py:337-422`) to tokenize and parse boolean expressions (`|`, `&`, `!`, `(`, `)`, and `item[:count]` atoms) into cached Python callables without `eval()`.
   - `tools/rando/las_headless.py:405-443` (4 `eval()` calls at lines 425, 427, 434, 439): Replaced the `compile(_parse(cond), '<logic>', 'eval')` wrapper with `compiled = sh.compileCondition` and direct callable invocation `compiled(...)(access)`.
   - `tools/rando/entrance_logic.py:314-394` (1 `eval()` call at line 320): Replaced `compile(..., '<c>', 'eval')` and `eval(c, ...)` with an inline recursive-descent `compile_cond()` helper returning cached callables.
   - `tools/rando/seed_sweep.py:173-262` (1 `eval()` call at line 188): Replaced `compile(..., '<logic>', 'eval')` and `eval(c, {}, {'a': a})` in `_compile()` and `playthrough()` with a recursive-descent parser returning cached callables.
   - Verification: `python3 -m py_compile` succeeded on all four modified Python files, and `seed_sweep._compile()` successfully parsed all 593 `condition-*` expressions across `third_party/LAS-Randomizer/RandomizerCore/Data/{logic,locations,enemies}.yml`.

2. **Containerfile root user, missing healthcheck, and plaintext APT repository (2 `trivy` findings: `DS-0002`, `DS-0026`):**
   - `tools/linux/Containerfile:25, 38-41`: Upgraded the LLVM APT repository line from `http://apt.llvm.org/jammy/` to `https://apt.llvm.org/jammy/`, created an unprivileged `builder` user (`useradd -m -s /bin/bash builder`), switched the image default to `USER builder`, and added `HEALTHCHECK NONE` (`DS-0026` is a low-severity informational note for build containers).
   - `.github/workflows/build-all.yml:134` and `.github/workflows/linux-appimage.yml:24`: Updated `docker run --rm` invocations to pass `--user root` explicitly so CI AppImage packaging steps that run `apt-get install` continue working against the non-root default container image.

3. **Startup outbound update check gated to opt-in (`runtime/ui/launcher.mm:2601-2606`):**
   - Upstream `launcher_run()` initiated an outbound GitHub Releases API check (`https://api.github.com/repos/fabioschmidt01/PokeL-ARecomp/releases?per_page=100` in `update_thread`) on every launch unless `LARECOMP_NO_UPDATE_CHECK` or `RECOMPLAUNCHER=1` was set.
   - Hardened the launch guard so `update_thread` is only spawned when `LARECOMP_ENABLE_UPDATE_CHECK=1` or the offline test variable `LARECOMP_UPDATE_TAGS` is explicitly set (while preserving `LARECOMP_NO_UPDATE_CHECK` and `RECOMPLAUNCHER=1` opt-outs).

## Removed Binary Blobs

All 6 precompiled Windows `.lib` static archives flagged by `builtin-binary-scripts` (12 findings: 6 `binary-extension-disallowed` and 6 `binary-magic-archive` `!<arch>` headers) were removed and replaced with `REMOVED-BY-SECURITY-RECTIFICATION.txt` provenance and official fetch instructions in each directory:

1. `third_party/imgui/examples/libs/glfw/lib-vc2010-32/glfw3.lib`
   - Replaced by `third_party/imgui/examples/libs/glfw/lib-vc2010-32/REMOVED-BY-SECURITY-RECTIFICATION.txt` (SHA-256 recorded: `2e00d21cfb87d1a390d8e31237b1cc7dd6aeb00ff7eaade82640412496259b9c`; unused Dear ImGui Win32 example library).
2. `third_party/imgui/examples/libs/glfw/lib-vc2010-64/glfw3.lib`
   - Replaced by `third_party/imgui/examples/libs/glfw/lib-vc2010-64/REMOVED-BY-SECURITY-RECTIFICATION.txt` (SHA-256 recorded: `aa4f5523a503e1c2aee397f9c252cb78d1c5c85be39e325d5723bd8969152e7b`; unused Dear ImGui Win64 example library).
3. `third_party/xess/lib/libxell.lib`, `third_party/xess/lib/libxess.lib`, `third_party/xess/lib/libxess_dx11.lib`, `third_party/xess/lib/libxess_fg.lib`
   - Replaced by `third_party/xess/lib/REMOVED-BY-SECURITY-RECTIFICATION.txt` (SHA-256 hashes recorded: `6c7f7578b12b5710cd09fb730ded190c13e98d712a7cf7ff71e17233ec4cd3a4`, `5e16bf3745358b54ecfb52f04bc4327536409f981a317819005075f57e0be813`, `7628b8b706dde4eca8e23f774ab05bee283fe945b83d0dcdd3dc7c625068b730`, `f41aa9ca6c31b2fc1a6dc96182b4e7d19e9642ba0e0b01df044c56687480f414`; `runtime/nvn/vulkan/xess.cpp` loads `libxess.dll` / `libxess.so` dynamically at runtime).

## Verified False Positives and Benign Build Hooks

1. **Unicode BiDi and Tag characters (20 `builtin-trojan-prompt` findings: 19 `unicode-bidi-control`, 1 `unicode-tag-invisible`):**
   - All 20 findings occur at random compressed byte offsets inside legitimate binary icon/image assets (`docs/icon/icon.icns` with `icns` magic, `docs/icon/icon_1024.png` with PNG magic, `docs/start_screen.jpg` and `docs/ultrawide.jpg` with JPEG/JFIF magic) and Switch prompt texture archives (`SARC` archives `wazaremember_00.arc` and `wazaremember_01.arc`, and `GFLXPACK` archives `ai.gfpak` [2 BiDi + 1 Tag], `battle_menu.gfpak`, `battle_resident.gfpak`, `map.gfpak`, `poke_dex.gfpak`, and `resident_hud_arc01_sch.gfpak` under `textures/prompts/playstation/romfs/bin/` and `textures/prompts/xbox/romfs/bin/`).
   - Direct scan of all 910 clean UTF-8 text files in `tier1-update-gated/pokel-arecomp` confirmed zero occurrences of `U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`, or `U+E0000`-`U+E007F`. Binary assets left intact.

2. **LLM prompt-injection tags (5 `builtin-trojan-prompt` / `llm-prompt-injection` findings):**
   - `runtime/crash_report.c:56`, `runtime/main.c:66`, `runtime/nvn/vulkan/device.c:267`, and `runtime/platform/windows.c:1107, 1125` match the literal log prefix `"[system]"` used to print hardware/session diagnostics into local log files. No LLM prompt directives exist. Left intact.

3. **Secret scanner false positives (35 `gitleaks` / `generic-api-key` findings):**
   - **32 Zelda dungeon/key identifiers (`KeyCavern` / `SMALL_KEY_ROOMS`):** `runtime/hle/escape.c:36` (`Lv03KeyCavern`), `runtime/ui/warp_data.h:288, 290, 291, 293, 294, 295, 296, 297` (`Lv03KeyCavern`), `third_party/LAS-Randomizer/RandomizerCore/Randomizers/data.py:250` (`SMALL_KEY_ROOMS` / `Lv03KeyCavern_08G`), `tools/linux/smoketest.sh:95`, `tools/rando/dungeon_gen.py:837`, `tools/rando/loading_zones.json:3024`, `tools/rando/room_catalog.json` (18 lines: `3647, 3744, 3848, 3930, 4038, 4129, 4131, 4221, 4223, 4318, 4320, 4405, 4507, 4509, 4613, 4615, 4833, 5218`), and `tools/rando/rooms.py:34`.
   - **2 Dear ImGui key enum names:** `third_party/imgui/docs/CHANGELOG.txt:1645` (`ImGuiKey_F13` to `ImGuiKey_F24`) and `third_party/imgui/imgui.cpp:4162` (`ImGuiKey_0`..`ImGuiKey_Keypad9` range check).
   - **1 FNV-1a hash constant:** `runtime/nvn/vulkan/exec.c:1970` (`uint64_t key = 0xcbf29ce484222325ull;`, standard 64-bit FNV-1a offset basis used for `clear_pipeline` cache lookup).
   - Zero credentials, tokens, or private keys are present. Left intact.

4. **C `system()` calls in standalone developer test tools (2 `semgrep` / `sg-c-system-call` findings):**
   - `tools/test_delete_guard.c:54` runs `cmd /c mklink /J` inside a caller-supplied empty scratch directory on Windows to test symlink/junction delete guards; `tools/test_shaders.c:24` runs `xcrun -sdk macosx metal -c` on test shader dumps. Neither file is compiled into the game runtime. Left intact.

## Additional Verification Performed

- **Crash reporting (`runtime/crash_report.c:108-217`):** Verified `rt_crash_report()` performs no silent or automatic upload; it copies local logs into `logs/report-<timestamp>/` and opens the folder plus a pre-filled GitHub issue URL via `SDL_OpenURL` only when the user explicitly clicks "Report on GitHub" in `rt_crash_dialog()`.
- **Remaining Python `eval`/`exec` and binary checks:** Verified zero remaining `eval(` or `exec(` invocations across all `.py` files in `tier1-update-gated/pokel-arecomp`, and zero remaining `.lib`, `.dll`, `.exe`, `.so`, `.dylib`, `.a`, `.node`, `.jar`, `.class`, or `.pyc` artifacts.
- **License:** Upstream `LICENSE` (1,275 bytes) is intact and unmodified.

## Remaining Residual Risks

- **Build-time dependency downloads (`tools/linux/Containerfile`, `tools/build_deps_macos.sh`, `tools/build_deps_windows.sh`, `tools/fetch_zig.sh`, `tools/linux/build_deps.sh`, `tools/linux/package.sh`, `tools/za/dist.sh`, `tools/za/dist-linux.sh`):** Build and packaging scripts fetch compiler toolchains (`apt.llvm.org`, `python-build-standalone`, Zig) and third-party build dependencies over HTTPS at build time (with SHA-256 verification in `Containerfile`); run builds in trusted environments or pre-populate the dependency caches offline.
- **Optional opt-in launcher update check (`runtime/ui/launcher.mm:123-315, 2601-2612`):** Disabled by default, but if a user explicitly sets `LARECOMP_ENABLE_UPDATE_CHECK=1`, the launcher invokes system `curl` against `api.github.com` and can download/apply Windows release archives when triggered from the UI.
- **CI Docker privilege flag (`.github/workflows/build-all.yml:134`, `.github/workflows/linux-appimage.yml:24`):** CI workflows pass `--user root` when launching the `za-linux-build` container so `apt-get install` succeeds on GitHub-hosted runners.
