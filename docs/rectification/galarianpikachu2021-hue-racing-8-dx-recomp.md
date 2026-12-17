# Security Rectification Report: galarianpikachu2021-hue/Racing-8-DX-Recomp

## Repository Metadata

- **Upstream repository:** `galarianpikachu2021-hue/Racing-8-DX-Recomp` (`https://github.com/galarianpikachu2021-hue/Racing-8-DX-Recomp.git`)
- **Pinned commit SHA:** `2e4d8952fcf845f94b9ed3bc943cb76078b2e33f`
- **Tree SHA-256:** `a1917e75e06c1ff3cf118c4706410a4dc1a486279c575e264390f4421e738967`
- **Target directory:** `tier1-update-gated/racing-8-dx-recomp`
- **Audit input:** `docs/audits/galarianpikachu2021-hue-racing-8-dx-recomp/summary.json` (3 findings, 0 allowlisted, initial verdict `FAIL`)
- **Rectification status:** Clean (no real security defects found; all 3 audit findings verified as benign false positives; 0 files modified, 0 files removed; upstream `LICENSE` preserved intact)

## Real Issues Fixed

None. Primary-source inspection of all 3 audit findings and a full-repository review across all 310 files confirmed:

- Zero invisible Unicode BiDi (`U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`), Tag (`U+E0000`-`U+E007F`), or zero-width characters.
- Zero malicious LLM prompt-injection directives.
- Zero committed secrets, JWTs, or untrusted scanner configuration files (`.gitleaks*`, `.semgrepignore`, `.trivyignore*`).
- Zero external telemetry or crash-report upload endpoints (engine builds set `-DENABLE_WEB_SERVICE=OFF`, emulated Switch `prepo:*` play reports are explicitly dropped locally in `patches/suyu/0002-host-hooks-and-nvn-trace.patch:118751`, Windows crash reporting writes only to local `crash_stack.txt` in `patches/suyu/0001-static-explicit-content-and-dlc.patch:2913-2960`, and log collection scripts archive files locally without network upload).
- Zero unsafe `curl | sh`, `irm | iex`, or PowerShell `-EncodedCommand` / `IEX` / unverified `DownloadFile` execution patterns.
- Zero Dockerfiles/Containerfiles or vulnerable dependency manifests (`requirements.txt`, `pyproject.toml`, `package.json`, `Cargo.lock`).

## Removed Binary Blobs

None. The only binary files in the repository are three legitimate branding image/icon assets (`packaging/kartrecomp.png`, `packaging/logo.png`, `packaging/windows/kartrecomp.ico`). No precompiled executables, libraries (`.dll`, `.lib`, `.exe`, `.elf`, `.so`, `.dylib`), or binary archives are committed.

## Verified False Positives and Benign Build Hooks

### Audit Findings (All Verified False Positives)

1. **`patches/suyu/0001-static-explicit-content-and-dlc.patch:26952`** (`gitleaks` / `generic-api-key`, severity `error`)
   - **Code:** `+        u64 key = 0xcbf29ce484222325ull;`
   - **Justification:** Standard 64-bit FNV-1a hash offset basis (`0xcbf29ce484222325ull`) assigned to a local hash key variable `u64 key`, immediately paired with the FNV-1a prime `0x100000001b3ull` on line 26953 to key the per-frame object-motion-vector cache (`objmv_worlds`). Gitleaks triggered on the `key = <hex>` pattern; it is not a secret or API key. Left intact so the upstream patch applies cleanly.

2. **`tests/test_ini_language_config.cpp:3`** (`builtin-trojan-prompt` / `llm-prompt-injection`, `hidden-system-tag`, severity `error`)
   - **Code:** `// [System] language_index to suyu's sdl2-config.ini (the key that`
   - **Justification:** Standard C++ header comment describing the `[System]` INI section name written to `sdl2-config.ini` in the unit test. Not an LLM prompt-injection directive. Left intact.

3. **`tests/test_ini_language_config.cpp:45`** (`builtin-trojan-prompt` / `llm-prompt-injection`, `hidden-system-tag`, severity `error`)
   - **Code:** `QVERIFY(text.contains("[System]"));`
   - **Justification:** Functional Qt unit test assertion verifying that the saved `sdl2-config.ini` file contains the literal `[System]` INI section header. Not an LLM prompt-injection directive. Left intact.

### Essential Pinned Build Hooks (Verified Benign)

- **`packaging/windows/fetch-fork.sh:8-12`**: Clones the upstream `suyu` fork (`https://github.com/dougchansan/suyu-v0.0.4.git`) pinned to commit SHA `5949cab3ba93233ddd1c319bfc6f010f6cfa910a` before applying `patches/suyu/*.patch`.
- **`packaging/make-toolchain.sh:15-20`**: Downloads LLVM 20.1.8 and Debian 11 glibc 2.31 `.deb` packages with mandatory SHA-256 verification (aborting and deleting on mismatch).
- **`packaging/windows/make-toolchain.ps1:8-15`**: Downloads `llvm-mingw-20261104-ucrt-x86_64.zip` with mandatory SHA-256 verification.
- **`plugins/fsr3/prepare-sdk.sh:17` and `plugins/fsr4/build-windows.ps1:9-12`**: Clone official AMD `GPUOpen-LibrariesAndSDKs/FidelityFX-SDK` at pinned release tags (`v1.1.4` and `v2.4.0`).

## Remaining Residual Risks

- **Startup GitHub release update check (`app/src/main_window.cpp:204`, `app/src/updater.cpp:65-109`)**: Unless `RECOMPLAUNCHER=1` is set in the environment, the Qt launcher checks `https://api.github.com/repos/galarianpikachu2021-hue/Racing-8-DX-Recomp/releases/latest` (or `/releases?per_page=30` on the beta channel) 1.5 seconds after startup, at most once every 24 hours. Updates are never applied silently: the user must explicitly confirm, and AppImage replacement verifies a published `.sha256` checksum before swapping binaries (`app/src/updater.cpp:174-216`). Consumers requiring strictly offline execution can launch with `RECOMPLAUNCHER=1`.
- **Unpinned floating branch/tag fetches in optional local builder and packaging scripts**:
  - `plugins/dlss/install-windows.ps1:56,66`, `plugins/dlss/install-linux.sh:24,28`, and `plugins/dlss/build-windows.ps1:11` download NVIDIA DLSS SDK and Khronos Vulkan-Headers from floating `refs/heads/main` without commit SHA or SHA-256 pinning (only executed when the user explicitly triggers optional local DLSS plugin installation).
  - `packaging/make-appimage.sh:15-17` and `packaging/make-launcher-appimage.sh:14-16` download `linuxdeploy`, `linuxdeploy-plugin-qt`, and `appimagetool` from upstream `continuous` release tags without SHA-256 pinning (maintainer packaging scripts only).
  - `packaging/make-toolchain.sh:17` fetches Debian 11 `.deb` packages over plain HTTP (`http://deb.debian.org/debian/pool/main`), mitigated by strict SHA-256 verification on lines 13 and 18-20.
  - `.github/workflows/windows-engine.yml` (manual `workflow_dispatch` only) installs `vulkan-sdk` via `choco install` without a pinned package version and references third-party GitHub Actions by major version tags (`ilammy/msvc-dev-cmd@v1`, `jurplel/install-qt-action@v4`) rather than commit SHAs.
