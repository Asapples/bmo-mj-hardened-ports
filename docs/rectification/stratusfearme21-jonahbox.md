# Security Rectification Report: StratusFearMe21/jonahbox

## Metadata

- **Upstream Repository:** `https://github.com/StratusFearMe21/jonahbox.git` (`StratusFearMe21/jonahbox`)
- **Pinned Commit SHA:** `765605084fc3e85f3c4e0e523b827c46fe053dc9`
- **Audit Tree SHA-256:** `4e3807f3906ad6abf2d1596d5dd08bbd6db0c1beee2fa17b2dfe06751094b0aa`
- **Target Directory:** `tier2-coop/jonahbox`
- **Audit Input:** `docs/audits/stratusfearme21-jonahbox/summary.json` and `docs/audits/stratusfearme21-jonahbox/audit/trivy.sarif` (audit verdict: `PASS`; 0 unallowlisted findings; 2 allowlisted Trivy findings in `Cargo.lock`; 0 findings across `builtin-binary-scripts`, `builtin-build-hooks`, `builtin-trojan-prompt`, `gitleaks`, `semgrep`, `stage1-git`, and `yara-x`)
- **Rectification Outcome:** Clean after verification (0 real high/critical or hygiene defects found, 0 repository files modified, 0 binary blobs removed; upstream AGPL-3.0 `LICENSE` preserved intact)

## Real Issues Fixed

None. No unallowlisted defects, high/critical dependency CVEs, secrets, telemetry endpoints, unsafe installer scripts, invisible Unicode characters, or unverified binary blobs were present in `tier2-coop/jonahbox`. Both allowlisted Rust crate advisories in `Cargo.lock` are LOW/MEDIUM transitive advisories that are unreachable or non-exploitable in `jonahbox` and require online crates.io resolution to regenerate verified lockfile checksums cleanly (exact commands documented under Remaining Residual Risks).

## Removed Binary Blobs

None. All 31 files in `tier2-coop/jonahbox` were verified to be valid UTF-8 source, configuration, documentation, license, or shell script files. Zero precompiled executables, shared libraries, static libraries, or binary archives exist in the repository.

## Verified False Positives, Allowlisted Advisories, and Benign Build Hooks

1. **`Cargo.lock:1357-1364`** (`trivy` / `GHSA-rhfx-m35p-ff5j`, severity: `LOW` / SARIF `note`, CVSS 4.0: `2.7`, allowlist ID: `allow-cargo-lock-lru-stacked-borrows`)
   - **Finding:** `lru@0.12.5` (fixed in `0.16.3`) has a Stacked Borrows soundness issue in `IterMut::next` and `IterMut::next_back`.
   - **Primary-source verification:** `Cargo.lock:1791-1808` confirms `lru@0.12.5` is pulled exclusively as a transitive dependency of `ratatui@0.26.3` (`Cargo.toml:36`), which powers the local terminal UI (`src/tui/`). `jonahbox` does not depend on or invoke `lru` directly. Because `0.12.5 -> 0.16.3` is a semver-incompatible upgrade constrained by `ratatui 0.26.3` (and `Cargo.toml:36` enables `ratatui`'s `unstable-rendered-line-info` feature), bumping it offline would risk breaking compilation without crates.io resolution. Left intact and tracked under Remaining Residual Risks.

2. **`Cargo.lock:1486-1498`** (`trivy` / `CVE-2026-45784`, severity: `MEDIUM` / SARIF `warning`, CVSS 4.0: `5.1`, allowlist ID: `allow-cargo-lock-openssl-unused-windows`)
   - **Finding:** `openssl@0.10.79` (fixed in `0.10.80`) has a heap buffer-sizing bug in `CipherCtxRef::cipher_update_inplace` (`openssl/src/cipher_ctx.rs`) when called with AES key-wrap-with-padding ciphers (`EVP_aes_{128,192,256}_wrap_pad`).
   - **Primary-source verification:** `Cargo.lock:1446-1460`, `Cargo.lock:1049-1062`, `Cargo.lock:2444-2451`, and `Cargo.lock:1849-1886` confirm `openssl@0.10.79` is pulled exclusively through `native-tls@0.2.18` via `reqwest@0.12.28` (`Cargo.toml:13`, default `default-tls` feature). `jonahbox` does not import `openssl` directly, `native-tls` only performs TLS handshakes and never invokes `CipherCtxRef::cipher_update_inplace` with `EVP_aes_*_wrap_pad`, and Windows/macOS targets compile `native-tls` against SChannel / Security.framework rather than OpenSSL. Meanwhile, `tokio-tungstenite` (`Cargo.toml:18`) and `axum-server` (`Cargo.toml:45`) already use `rustls`. Left intact offline to avoid breaking lockfile checksums or `reqwest` feature resolution; exact online remediation commands are documented below.

## Additional Verification Performed

Direct inspection of `tier2-coop/jonahbox` confirmed:

- **Invisible Unicode (BiDi / Tag characters):** Zero occurrences of `U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`, or `U+E0000`-`U+E007F` across all 31 files.
- **Prompt injection and secrets:** Zero LLM prompt-injection directives, hardcoded credentials, JWTs, or private keys in `src/`, `README.md`, `config.toml`, or helper scripts. (`Token` in `src/main.rs:57` is a runtime 12-byte session token generated via `OsRng` or deterministic seed.)
- **Telemetry / crash reporting:** Zero default external telemetry, analytics, or crash-reporting endpoints. Network calls target configured Jackbox services (`jackbox.tv`, `ecast.jackboxgames.com`, `blobcast.jackboxgames.com`) as core private-server/cache/proxy functionality.
- **Shell scripts:** All 10 `update_*.sh` scripts are optional manual helpers that either warm the local server's asset cache via `curl ... -o /dev/null` (`update_dodoremi*.sh`, `update_junktopia*.sh`, `update_timejinx*.sh`) or rewrite `jbg.config.jet` hostnames locally via `sed -Ei` (`update_jackbox*.sh`). None pipe remote content into a shell (`curl | sh`) or download/execute binaries.
- **Scanner configs / containers:** No `.gitleaks*`, `.semgrep*`, `.trivy*`, or Dockerfiles/Containerfiles are present. `deny.toml` is a standard `cargo-deny` template with an empty `[advisories].ignore` list (`deny.toml:72-77`).
- **License:** Upstream `LICENSE` (GNU Affero General Public License v3.0, matching `Cargo.toml:5`) is intact and unmodified.

## Remaining Residual Risks

- **Transitive Rust crate advisories in `Cargo.lock` (`GHSA-rhfx-m35p-ff5j` and `CVE-2026-45784`):**
  - When building in an online environment, update `openssl` to the patched release (`cargo update -p openssl --precise 0.10.80`), or drop OpenSSL entirely by switching `Cargo.toml:13` from `reqwest = { version = "0.12.4", features = ["json", "brotli"] }` to `reqwest = { version = "0.12.4", default-features = false, features = ["rustls-tls-native-roots", "charset", "http2", "json", "brotli"] }` and regenerating `Cargo.lock` (matching `tokio-tungstenite` and `axum-server` which already use `rustls`).
  - To clear `GHSA-rhfx-m35p-ff5j`, upgrade `ratatui` in `Cargo.toml:36` to a release compatible with `lru >= 0.16.3` and adjust `src/tui/` for any API changes, then run `cargo update -p lru`.
- **Example config defaults (`config.toml:2, 23, 54, 81-82`):** `config.toml` ships with upstream example values (`accessible_host = "jackbox.nations.lol"`, `cache_mode = "oneshot"`, `tts.op_mode = "proxy"` which forwards `/tts/generate` to `https://blobcast.jackboxgames.com/tts/generate`, and sample TLS cert paths). Operators must edit `config.toml` before running the server, and should switch `tts.op_mode = "native"` and `cache_mode = "offline"` (after pre-caching) for fully isolated Tailnet/LAN operation.
- **Unauthenticated network exposure and input handling (`src/main.rs:511-531`, `src/http_cache.rs:122, 177-187, 226-230`, `src/tts.rs:93-94`, `src/main.rs:87`):**
  - The server binds on `[::]` across HTTPS, Blobcast, and plaintext HTTP ports without authentication and is intended strictly for trusted LAN/Tailnet use.
  - `src/main.rs:419` compiles `jackbox_urls` as an unanchored regex with unescaped dots, which `src/http_cache.rs:122` uses to validate `/@<host>/...` proxy targets; `uri.path()` and upstream `ETag` values are joined onto `cache_path` without path-traversal sanitization (`src/http_cache.rs:177-187, 226-230`).
  - In native TTS mode (`src/tts.rs:93-94`), client-supplied `tts.file_format` is appended to the output filename passed to `ffmpeg` without allowlist validation.
  - `Token::deserialize` (`src/main.rs:87`) calls `unsafe { std::str::from_utf8_unchecked(bi) }` on 2-byte slices of the input string, which is only sound for ASCII input; untrusted non-ASCII input could violate UTF-8 invariants before hex parsing fails.
  - In proxy debug mode (`src/blobcast/ws.rs:871, 941`, `src/ecast/ws.rs:1641, 1706`), `jq` is invoked without calling `.wait()` on the child process handle, which may leave zombie processes if debug tracing is enabled in proxy mode.
- **Helper script quoting (`update_dodoremi*.sh`, `update_junktopia*.sh`, `update_timejinx*.sh`, `update_jackbox*.sh`):** These manual operator scripts pass arguments to GNU `parallel` with minimal quoting and include hardcoded upstream hostnames (`jackbox.nations.lol`, an upstream private LAN IP example); review arguments before running locally.
