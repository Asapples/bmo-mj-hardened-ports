# Rejected Upstream Repositories

## Planethac/BOTW-Multiplayer-Installer

- **Pinned SHA audited:** `5d7c2d433464235fac15ce26c3b62c59ffd9b54c`
- **Verdict:** HARD FAIL (excluded from monorepo source tree)
- **Reasons:**
  1. 10 unverified `WebClient.DownloadFile` calls with zero SHA-256 or Authenticode verification.
  2. Arbitrary remote `python3.exe` execution from `autorun.json`.
  3. Unverified Discord CDN zip extracted directly via `ZipFile.ExtractToDirectory` without Zip-Slip protection.
  4. Non-compiling abandoned C# code targeting obsolete Cemu 1.26.2 + BCML.
- **Audit evidence:** `docs/audits/planethac-botw-multiplayer-installer/summary.json`
