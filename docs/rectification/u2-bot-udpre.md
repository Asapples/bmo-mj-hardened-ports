# Security Rectification Report: u2-bot/uDPRE

- **Upstream repository:** `https://github.com/u2-bot/uDPRE.git`
- **Pinned commit SHA:** `debfeb601b0795d1bfab50b7074f1fcfdc4051c2`
- **Target directory:** `tier1-update-gated/udpre`
- **Audit input:** `docs/audits/u2-bot-udpre/summary.json` (3 findings, 0 allowlisted)
- **Upstream LICENSE:** Preserved intact (`tier1-update-gated/udpre/LICENSE`)

## Real Issues Fixed

All three audit findings (`yara:security_gate_obfuscated_powershell_or_download_exec` and two `script-powershell-encoded-command` detections) originated in `converter/udpre/lan.py`, which invoked Windows PowerShell using Base64 UTF-16LE `-EncodedCommand`, `-ExecutionPolicy Bypass`, and `-WindowStyle Hidden` for Windows Firewall inspection and UAC-elevated rule updates.

1. **`converter/udpre/lan.py:392-456` (formerly `392-453`), `yara:security_gate_obfuscated_powershell_or_download_exec` and `script-powershell-encoded-command` (originally line 450):**
   - Removed `_ps_encoded()` (Base64 UTF-16LE PowerShell encoder).
   - Converted `_FW_READ` and `_FW_ALLOW` to single-line plaintext PowerShell scripts without double quotes or newlines.
   - Rewrote `_elevated_cmd()` to pass the plaintext PowerShell script via `-Command` instead of `-EncodedCommand`, and removed `-ExecutionPolicy Bypass` and `-WindowStyle Hidden` from both the outer and elevated `Start-Process -Verb RunAs` invocations.
   - Hardened `_ps_quote()` to reject double quotes, newlines, carriage returns, and null bytes (`"`, `\r`, `\n`, `\x00`) and to double PowerShell's ASCII and Unicode single-quote variants (`'`, `\u2018`, `\u2019`, `\u201a`, `\u201b`).

2. **`converter/udpre/lan.py:472-478` (formerly `468-474`), `script-powershell-encoded-command` (originally line 472):**
   - Updated `read_firewall()` to execute `['powershell', '-NoProfile', '-NonInteractive', '-Command', _FW_READ]` directly in plaintext, removing `-ExecutionPolicy Bypass` and `-EncodedCommand`.

3. **`converter/udpre/lan.py:566-580` (formerly `562-572`):**
   - Updated `allow_firewall()` to pass the plaintext script to `_elevated_cmd()` without Base64 encoding and to return `False` cleanly if `_ps_quote()` rejects an invalid path character.

## Removed Binary Blobs

None. Repository inventory confirmed 92 text files (`.py`, `.md`, `.txt`, `.gitignore`, `.gitattributes`, `LICENSE`) and zero committed precompiled binaries or archives.

## Verified False Positives and Benign Build Hooks

None. All 3 scanner findings in `summary.json` were real PowerShell obfuscation/execution-policy-bypass hygiene defects in `converter/udpre/lan.py` and were remediated directly.

## Remaining Residual Risks

- **Windows Firewall UAC elevation (`converter/udpre/lan.py:448-456`, `566-587`):** `allow_firewall()` still invokes `Start-Process -FilePath powershell -Verb RunAs` when a user explicitly clicks "Allow LAN play..." or runs `uDPRE.exe lan firewall` to add inbound firewall rules for `Dpr.exe` and `uDPRE World Host.exe` across Private, Public, and Domain profiles (`0x7FFFFFFF`). The elevated command is now transparent plaintext with strict single-quote escaping and requires interactive UAC approval.
- **Update-gated signed catalog relay (`converter/udpre/online.py`):** Automatic update checks are enabled by default in configuration (`online_auto: True`), but no default external relay URL is committed in source (`relay_url()` returns empty unless configured in `udpre/release.json`, `config.json`, or `UDPRE_RELAY`). Downloaded packages are verified via hardcoded Ed25519 public key and SHA-256 tree digests, and self-update executes a generated `apply_update.cmd` batch helper (`online.py:500-545`).
- **Windows runtime verification:** Python syntax and mocked unit behavior for `read_firewall()`, `allow_firewall()`, `_ps_quote()`, and `_elevated_cmd()` were verified locally on macOS; live Windows UAC and `HNetCfg.FwPolicy2` execution was not run in this environment.
