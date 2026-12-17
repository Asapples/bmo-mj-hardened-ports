# Public Share Safety Gate Audit

Date: 2026-12-17
Repository: `Asapples/bmo-mj-hardened-ports`

## Automated Gate Verdicts

1. **Bisected 26-Repo Catalog & Privacy Validator (`node tools/validate-port-index.mjs`):**
   - Result: `PASS: validated 26 ports (18384 files scanned, 306 docs/tools files privacy-checked, 0 errors)`
   - Unit tests (`node --test tools/validate-port-index.test.mjs`): `8/8 PASS`
   - Paired red-then-green tester (`node tools/validate-port-index.test.tester.mjs`): `broken: test failed as expected` -> `restored: test passed`
2. **Zero Copyrighted ROMs, Console Updates, or Keys:**
   - Verified 0 `.nsp`, `.xci`, `.nsz`, `.xcz`, `prod.keys`, or `title.keys` files anywhere in the working tree or git history.
3. **Zero Nested Git Metadata:**
   - Verified 0 nested `.git` directories inside any of the 26 bisected subdirectories.
4. **Zero Personal PII, Private Host Configs, or Secrets:**
   - Scrubbed all maintainer machine paths across `docs/` and `tools/`.
   - Verified 0 personal Tailscale IPs, LAN IPs, emails, hostnames, SSH keys, or 1Password credentials exist in `docs/` or `tools/` (personal host adapters remain strictly in private `Asapples/bmo-mj-stack`).
   - All 19 per-repo security rectification agents removed unverified precompiled binary blobs (`.dll`, `.lib`, `.zip` mod bundles, orphaned Rust ELF target artifacts), disabled default external telemetry/crash-report endpoints, replaced unsafe `system()` / `eval()` / `curl | sh` sinks, neutralized invisible BiDi Unicode literals, and verified zero real secrets.
5. **Clean Squashed Public History:**
   - Pre-rectification binary blobs removed during hardening were purged via clean squashed root commit so no removed `.dll`, `.lib`, or unrectified script exists in git history.
   - Largest file check (`> 25 MB`): 0 files exceed 25 MB (total working tree ~562 MB).
6. **Rejected Upstream Repositories:**
   - `Planethac/BOTW-Multiplayer-Installer` (`5d7c2d433464`) was hard-rejected by `SecurityGate` and excluded from the source tree. See [REJECTED-REPOS.md](./REJECTED-REPOS.md).
