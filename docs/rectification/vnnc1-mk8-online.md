# Security Rectification Report: Vnnc1/MK8-online

- **Upstream repository:** `https://github.com/Vnnc1/MK8-online.git` (`Vnnc1/MK8-online`)
- **Pinned commit SHA:** `f172e90574ca645b6b8182b13addd86fcb48dbec`
- **Tree SHA-256:** `2c50739a936292e7bfe28e5211ca5e32046abd0c25da15316159204bb04b0196`
- **Target path:** `tier1-update-gated/mk8-online`
- **Audit summary:** 24 findings (0 allowlisted): 18 `gitleaks`, 4 `builtin-trojan-prompt`, 1 `builtin-build-hooks`, 1 `trivy`
- **Rectification result:** 0 files modified, 0 files removed (22 verified false positives, 1 verified benign build hook, 1 upstream transitive MEDIUM Rust crate advisory retained as residual risk)

## Real Issues Fixed

None. Primary-source inspection of all 24 audit findings plus a repository-wide check for invisible Unicode BiDi/Tag characters in text files, malicious prompt-injection directives, unverified precompiled native binaries, untrusted scanner ignore files (`.gitleaks*`, `.semgrepignore`, `.trivyignore*`), Dockerfiles, default external telemetry/crash-report endpoints, and unsafe `curl | sh` or PowerShell download-and-execute scripts found zero actionable in-tree defects to patch.

Supplementary checks confirmed:
- `apps/launcher/src/report.rs` generates local-only diagnostic ZIP archives (`local/reports/mk8-report-<time>.zip`) with home-path and username redaction and never uploads data automatically.
- `apps/launcher/src/update.rs` is disabled by default in source builds (`MK8_UPDATE_REPO` is unset) and enforces HTTPS-only transfers (`--proto =https --proto-redir =https`) plus mandatory SHA-256 verification when configured.
- All download/bootstrap scripts (`scripts/setup-python.ps1`, `scripts/setup-tools.ps1`, `scripts/build-ffmpeg.sh`, `scripts/fetch-upstream.py`, `scripts/downloads.py`, `tools/fetch_vendor_sdk.py`) enforce SHA-256 verification (and `--require-hashes` for `pip`).
- Upstream `LICENSE` is preserved intact.

## Removed Binary Blobs

None. No unverified precompiled native binaries (`.dll`, `.lib`, `.exe`, `.so`, `.dylib`, `.elf`, `.zip`, `.7z`) are committed in the repository.

Note on checked-in binary assets retained intact:
- `apps/launcher/web/vendor/ffl/ffl-emscripten.wasm`: 86,439-byte WebAssembly module pinned by upstream commit (`https://github.com/ariankordi/FFL.js`, revision `4b62d7e6bb7b5ba3932b5236a2c05a2ef1b02fec`) and verified against its recorded SHA-256 (`40cb0e8a164a5df79e51c84104d9c1f76ed7b83fb333aaf45645d9fd7b114f5d`) in `apps/launcher/web/vendor/ffl/manifest.json`. It is embedded at compile time via `include_bytes!("../web/vendor/ffl/ffl-emscripten.wasm")` in `apps/launcher/src/server.rs:2891` for the launcher Mii preview/editor; removing it would break compilation.

## Verified False Positives and Benign Build Hooks

### 1. Binary Byte-Sequence False Positives (`builtin-trojan-prompt` / `unicode-bidi-control`)

All 4 findings are compressed binary assets whose raw bytes coincidentally contain UTF-8 sequences matching Unicode BiDi control characters when scanned as text. None were modified so the assets remain uncorrupted.

- `apps/launcher/web/menu-themes/glacier.webp:591`: Valid RIFF/WebP VP8 image (`1280x720`). Raw compressed stream contains byte sequence matching `U+202B`.
- `apps/launcher/web/service-icons/infinity.png:2074`: Valid PNG RGBA image (`512x512`). Raw compressed stream contains byte sequence matching `U+202B`.
- `docs/tag-ratone-tend.png:397`: Valid PNG RGBA image (`1376x768`). Raw compressed stream contains byte sequence matching `U+2066`.
- `games/mk8d/profiles/4.0.1-files.sha256.gz:7447`: Valid gzip-compressed SHA-256 file profile list (775,174 bytes decompressed, 6,618 ASCII lines). Decompressed plaintext was directly inspected and confirmed to contain zero BiDi (`U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`) and zero Tag (`U+E0000`-`U+E007F`) characters; the match occurs only in the raw compressed deflate stream (`U+202C`).

### 2. Secret Scanner False Positives (`gitleaks` / `generic-api-key`)

All 18 findings were verified against the exact source lines and SARIF column spans and contain zero credentials, API keys, or tokens:

- `docs/en/reports/RADV-MLFI-CRASH.md:342`: Shell comment `# lavapipe: VkResult=-13` (`lavapipe` substring `api` paired with `VkResult=-13`).
- `tools/radv-mlfi/README.md:39`: Identical shell comment `# lavapipe: VkResult=-13`.
- `runtime/mk8/support/hang_snapshot.h:58`: C hex-digit validation `if (strspn(token, "0123456789abcdef") != n || strcmp(last, token) == 0) continue;` for local hang-snapshot request nonces read from `MK8_HANG_REPORT_SIGNAL`.
- `runtime/mk8/ui/settings_controls.inc:33`: C bitmask reset `mk8_keys=mk8_test_pad=mk8_test_axes=0;` (`keys=` matched generic-api-key).
- `runtime/mk8/ui/settings_controls.inc:35`: C bitmask reset `mk8_keys=mk8_test_pad=mk8_test_axes=mk8_pad=0;`.
- `runtime/mk8/ui/settings_controls.inc:49`: C bitmask reset `mk8_keys=mk8_test_pad=mk8_test_axes=mk8_pad=0;`.
- `runtime/mk8/ui/settings_controls.inc:53`: C bitmask reset `mk8_keys=mk8_test_pad=mk8_test_axes=mk8_pad=0;`.
- `runtime/mk8/ui/settings_controls.inc:58`: C bitmask reset `mk8_keys=mk8_test_pad=mk8_test_axes=mk8_pad=0;`.
- `runtime/mk8/ui/settings_controls.inc:61`: C bitmask reset `mk8_keys=mk8_test_pad=mk8_test_axes=mk8_pad=0;`.
- `tools/fsr4-linux/third_party/fsr4-vk/third_party/zstd/zstddeclib.c:12349`: Upstream Zstandard XXH3 AVX-512 SIMD intrinsic `__m512i const data_key_lo = _mm512_srli_epi64 (data_key, 32);`.
- `tools/fsr4-linux/third_party/fsr4-vk/third_party/zstd/zstddeclib.c:12398`: Upstream Zstandard XXH3 AVX-512 SIMD intrinsic `__m512i const data_key_hi = _mm512_srli_epi64 (data_key, 32);`.
- `upstream/manifests/smm2recomp.json:152`: Upstream source integrity SHA-256 hash for `recomp/runtime/net/token.c` (`token` in file path paired with 64-hex digest).
- `upstream/manifests/smm2recomp.json:153`: Upstream source integrity SHA-256 hash for `recomp/runtime/net/token.h`.
- `upstream/manifests/smm2recomp.json:331`: Upstream source integrity SHA-256 hash for `recomp/third_party/mbedtls/include/mbedtls/private_access.h`.
- `upstream/manifests/smm2recomp.json:358`: Upstream source integrity SHA-256 hash for `recomp/third_party/mbedtls/include/psa/crypto_builtin_key_derivation.h`.
- `upstream/manifests/smm2recomp.json:364`: Upstream source integrity SHA-256 hash for `recomp/third_party/mbedtls/include/psa/crypto_driver_contexts_key_derivation.h`.
- `upstream/manifests/smm2recomp.json:531`: Upstream source integrity SHA-256 hash for `recomp/third_party/mbedtls/library/ssl_tls13_keys.c`.
- `upstream/manifests/smm2recomp.json:532`: Upstream source integrity SHA-256 hash for `recomp/third_party/mbedtls/library/ssl_tls13_keys.h`.

### 3. Benign Build Hook (`builtin-build-hooks` / `cmake-execute-process`)

- `tools/fsr4-linux/third_party/fsr4-vk/CMakeLists.txt:106`:
  `execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/assets/${asset_generator}" "${FSR4_ASSET_ROOT}" "${FSR4_GENERATED}" ${asset_generator_args} RESULT_VARIABLE asset_result)`
  Primary-source review of `tools/fsr4-linux/third_party/fsr4-vk/tools/assets/embed.py`, `catalog.py`, and `storage.py` confirms this configure-time invocation is strictly local and offline (zero network access, zero shell execution). It verifies SHA-256 hashes of locally extracted FSR4 assets against `manifest.json`, rejects absolute paths and `..` path traversal, optionally compresses shader payloads with zstd, and generates `asset-index.hpp`, `embedded-storage.json`, `assets.rc`, and ELF `.incbin` wrappers needed to build `fsr4_assets`.

## Remaining Residual Risks

- **`Cargo.lock:1163` (`trivy` / `GHSA-wrw7-89jp-8q8g`, MEDIUM):** `glib` `0.18.5` has unsound `Iterator` / `DoubleEndedIterator` implementations for `glib::VariantStrIter` (fixed in `glib 0.20.0`, CVSS 4.0 score 6.9).
  - **Why not bumped in-tree:** `glib 0.18.5` is a transitive Linux-only dependency pulled in by `tauri 2.12.5`, `wry 0.57.1`, `tao 0.37.2`, and `webkit2gtk 2.0.2` through the `gtk3-rs` 0.18 crate stack (`gtk 0.18.2`, `gio 0.18.4`, `gdk 0.18.2`, `gdk-pixbuf 0.18.5`, `pango 0.18.3`, `cairo-rs 0.18.5`, `atk 0.18.2`, `soup3 0.5.0`, `javascriptcore-rs 1.1.2`, `libappindicator 0.9.0`). Those crates require semver-incompatible `glib ^0.18`; upgrading to `glib 0.20.0` is not possible without upstream `tauri`/`wry`/`tao` migrating away from `gtk3-rs` (GTK3) to GTK4.
  - **Exposure assessment:** Full workspace search confirmed that `MK8-online` never imports `glib` directly and never calls `glib::VariantStrIter` (Linux launcher code only imports `webkit2gtk::{SettingsExt, WebProcessTerminationReason, WebViewExt}` at `apps/launcher/src/main.rs:127`). Windows and macOS builds do not compile `glib`. Track upstream Tauri/Wry GTK4 migration for resolution.
