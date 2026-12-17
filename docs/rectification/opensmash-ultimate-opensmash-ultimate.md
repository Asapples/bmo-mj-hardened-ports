# Security Rectification Report: OpenSmash-Ultimate/OpenSmash-Ultimate

- **Upstream repository:** `https://github.com/OpenSmash-Ultimate/OpenSmash-Ultimate.git` (`OpenSmash-Ultimate/OpenSmash-Ultimate`)
- **Pinned commit SHA:** `c1929eb5e7eb48ed4e1ec6b887e9906e188f6862`
- **Audited tree SHA-256:** `e79681dc5394e8b7ace558d7c1e07be738cb3cfaaf6a71768e8847ccc3f3d3d4`
- **Target directory:** `tier1-update-gated/opensmash-ultimate`
- **Audit input:** `docs/audits/opensmash-ultimate-opensmash-ultimate/summary.json` (19 findings, 0 allowlisted)
- **License status:** Upstream `LICENSE` and `ssbu-recomp/LICENSE` (GPL-3.0-or-later, 35149 bytes each) preserved intact.

## Real Issues Fixed

1. **`OpenSmash.Core/Notices.cs:98` (Audit finding: `builtin-trojan-prompt` / `unicode-bidi-control`)**
   - **Defect:** `Clean()` embedded raw invisible Unicode BiDi control characters (`U+202A`, `U+202E`, `U+2066`, `U+2069`) directly inside C# character literals (`(c >= '...' && c <= '...')`).
   - **Fix:** Replaced the raw literal characters with C# `\u` escape sequences (`'\u202a'`, `'\u202e'`, `'\u2066'`, `'\u2069'`), preserving the exact runtime BiDi-stripping behavior while removing all literal BiDi control bytes from source text.

2. **`runtime/gpu_news.c:21-26,621-652` (Audit finding: `semgrep` / `sg-c-system-call`, originally line 624)**
   - **Defect:** On POSIX targets (`#ifndef _WIN32`), `news_open_url()` formatted a shell command string (`open '%s' >/dev/null 2>&1 &` or `xdg-open '%s' >/dev/null 2>&1 &`) and passed it to `system(cmd)`.
   - **Fix:** Replaced `system(cmd)` with a double-fork + `execvp()` sequence invoking `open` (macOS) or `xdg-open` (Linux) with `url` passed directly as `argv[1]`, stdio redirected to `/dev/null`, and `waitpid()` reaping the intermediate child. Eliminates `/bin/sh -c` invocation completely.

3. **`ssbu-recomp/runtime/nnapplet.c:63-68,261-334` (Audit findings: 3x `semgrep` / `sg-c-system-call` at originally lines 274, 274, 278)**
   - **Defect:** On POSIX targets (`#ifndef _WIN32`), `kbd_run_dialog()` invoked `system("command -v kdialog >/dev/null 2>&1")`, `system("command -v zenity >/dev/null 2>&1")`, manual single-quote shell escaping, and `popen(cmd, "r")` to show the software keyboard prompt.
   - **Fix:** Added pure-C `have_program()` (`PATH` traversal with `stat` regular-file and `access(..., X_OK)` checks) and `run_prompt_argv()` (`pipe()` + `fork()` + `execvp()` + `EINTR`-safe `read()` + `waitpid()`), eliminating both `system()` calls, `popen()`, and shell escaping.

4. **`ssbu-recomp/runtime/nnro.c:33-37,444-483` (Audit finding: `semgrep` / `sg-c-system-call`, originally line 446)**
   - **Defect:** When `SSBU_NRO_AUTOBUILD` was set, `attach_dll()` formatted `python`, `build.py`, and `m->info->name` into a command string and executed `system(cmd)` without shell-escaping or validating `m->info->name`.
   - **Fix:** Validated `m->info->name` against `[A-Za-z0-9_.-]+`, rejected embedded quotes, and replaced `system(cmd)` with `CreateProcessA()` + `WaitForSingleObject()` on Windows (`_WIN32`) and `fork()` + `execvp()` + `waitpid()` on POSIX.

5. **`ssbu-recomp/tools/net/oci_lobby_cloudshell.sh:4-8,92-100` (Audit findings: `yara-x` / `yara:security_gate_obfuscated_powershell_or_download_exec` at line 1, 2x `builtin-binary-scripts` / `script-curl-pipe-shell` and 2x `semgrep` / `sg-shell-curl-pipe-sh` at lines 5 and 91)**
   - **Defect:** Header documentation instructed users to run `curl -fsSL ... | bash`, line 91 carried a `"curl | bash"` comment, and line 93 downloaded `ssbu_lobby.py` and `deploy_lobby.sh` from `$REPO_RAW` (`main` branch) and executed `sudo bash deploy_lobby.sh $PORT` on the remote VM without checksum verification or numeric `PORT` validation.
   - **Fix:** Replaced the `curl | bash` documentation snippet with download, inspect (`less`), and run steps; updated the line 91 comment; added strict validation for `PORT` (`^[0-9]+$`) and SHA-256 hex digests; and updated the remote deployment command to verify `ssbu_lobby.py` (`6b7e83cfc49829e1ddfe40f5273756b259c6ccb167d4b4d6c93712e808215be9`) and `deploy_lobby.sh` (`4114a0009cabc618c8025c47ba74d71449975dd49783a4614e37fbffb9d53cfc`) with `sha256sum -c -` before executing `sudo bash deploy_lobby.sh`.

6. **`tools/dev/glslangtest.c:118-133` (Audit finding: `semgrep` / `sg-c-system-call`, originally line 121)**
   - **Defect:** Invoked `spirv-val.exe` via `system(cmd)` (`cmd.exe /c`) when `-val` was passed.
   - **Fix:** Replaced `system(cmd)` with `CreateProcessA()` + `WaitForSingleObject()` + `GetExitCodeProcess()`, rejecting embedded quotes in `val` or `path` and avoiding shell invocation.

7. **`tools/dev/spirvtest.c:156-187` (Audit finding: `semgrep` / `sg-c-system-call`, originally line 159)**
   - **Defect:** Invoked `spirv-val.exe` via `_popen(cmd, "r")` (`cmd.exe /c ... 2>&1`) when `-val` was passed.
   - **Fix:** Replaced `_popen(cmd, "r")` with `CreatePipe()` + `CreateProcessA()` (redirecting stdout and stderr to the pipe write handle) + `ReadFile()` + `WaitForSingleObject()` + `GetExitCodeProcess()`.

8. **Additional proactive hardening beyond the 19 SARIF findings:**
   - **`runtime/gpu_menu.c:26-31,2374-2401`:** Replaced `system(cmd)` for opening `controllers.ini` (`R_PADS_FILE`) on POSIX with double-fork + `execvp()` invoking `open -t` (macOS) or `xdg-open` (Linux) directly, preventing shell breakage on paths containing single quotes.
   - **`ssbu-recomp/runtime/menu.cpp:37-44,303-377`:** Replaced `shq()`, `system("command -v ...")`, and `popen(cmd, "r")` in `text_prompt()` with `menu_have_program()` + `menu_run_prompt_argv()` (`pipe()` + `fork()` + `execvp()` for `osascript`, `kdialog`, and `zenity`).
   - **`docs/MACOS.md:94-101`:** Replaced the `curl -fL ... | tar -xz ... && bash ...` one-liner with separate download, extract, inspect (`less`), and execute steps.

## Removed Binary Blobs

None. No precompiled executables or library blobs were modified or removed; `tests/desktop/References/*.png` are valid test reference images.

## Verified False Positives and Informational Items

1. **`OpenSmash.Core/account_service.json:3` (`gitleaks` / `generic-api-key`)**
   - **Inspected value:** `"publishable_key": "sb_publishable_v5DkzLiVBpTnDMy6BdpI7A_rqZSSQWz"` paired with `"url": "https://gnufjvqwynxmudpgrded.supabase.co"`.
   - **Assessment:** Public Supabase client publishable key (`sb_publishable_...`), not a private `sb_secret_` or `service_role` credential. As documented in `OpenSmash.Core/Account.cs:13` and `tools/release/make_release.py:184-205`, access control is enforced server-side by Supabase Row Level Security, and `tests/test_make_release.py:159-162` explicitly requires `OpenSmash.Core/account_service.json` to contain an `https://` URL and `sb_publishable_` key. Left intact.

2. **`tests/core/SetupReportChecks.cs:142` (`gitleaks` / `jwt`)**
   - **Inspected code:** `"Authorization: Bearer abcdefghijklmnop.qrstuvwxyz\ntoken=eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0NTY3ODkwIn0.c2lnbmF0dXJlLXZhbHVl\n"`.
   - **Assessment:** Verified false positive. Synthetic HS256 test fixture (`{"alg":"HS256"}.{"sub":"1234567890"}` with signature bytes decoding to `"signature-value"`) used solely to verify that `SetupReport.Scrub()` redacts tokens and JWTs. Left intact.

3. **`tests/test_nex_c.py:157` (`gitleaks` / `generic-api-key`)**
   - **Inspected code:** `b'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n...'` paired on line 158 with `ACCEPT = b's3pPLMBiTxaQ9kYGzzhZRbK+xOo='   # (RFC 6455's example)`.
   - **Assessment:** Verified false positive. Standard RFC 6455 Section 1.3 WebSocket handshake example (`dGhlIHNhbXBsZSBub25jZQ==` decodes to `"the sample nonce"`). Left intact.

4. **`tools/shaderaot.c:240` (`gitleaks` / `generic-api-key`)**
   - **Inspected code:** `static u64 slot_key(u64 key) { return key ? key : 0x9E3779B97F4A7C15ull; }`.
   - **Assessment:** Verified false positive. Standard 64-bit golden-ratio hash constant (`floor(2^64 / phi)`) used as a non-zero sentinel for an open-addressed hash table. Left intact.

5. **`tests/desktop/References/marketplace-heading.png:8182` (`builtin-trojan-prompt` / `unicode-bidi-control`)**
   - **Assessment:** Verified binary false positive. Valid 1440x810 PNG image (`IHDR`, `sBIT`, 45 `IDAT` chunks, `IEND`; zero text/metadata chunks; zlib `IDAT` stream decompresses to 3500010 bytes). Byte sequence `e2 80 ac` (`U+202C`) occurs inside compressed pixel data. Left intact.

6. **`tests/desktop/References/mods.png:5330` (`builtin-trojan-prompt` / `unicode-bidi-control`)**
   - **Assessment:** Verified binary false positive. Valid 1440x810 PNG image (`IHDR`, `sBIT`, 44 `IDAT` chunks, `IEND`; zero text/metadata chunks; zlib `IDAT` stream decompresses to 3500010 bytes). Byte sequence `e2 81 a7` (`U+2067`) occurs inside compressed pixel data. Left intact.

## Verification

- `clang -fsyntax-only -Wall -Wextra -Iruntime/macos/include -Iruntime/linux/include -Iruntime runtime/gpu_news.c`: passed (0 warnings, 0 errors).
- `clang -fsyntax-only -Iruntime/macos/include -Iruntime/linux/include -Iruntime runtime/gpu_menu.c`: passed (0 errors; 19 pre-existing format-security/comment warnings in untouched lines).
- `clang -fsyntax-only -Wall -Wextra -Issbu-recomp/runtime/plat -Issbu-recomp/runtime ssbu-recomp/runtime/nnapplet.c`: passed (0 warnings, 0 errors).
- `clang -fsyntax-only -Wall -Wextra -Issbu-recomp/runtime/plat -Issbu-recomp/runtime -Issbu-recomp ssbu-recomp/runtime/nnro.c`: passed (0 warnings, 0 errors).
- `bash -n ssbu-recomp/tools/net/oci_lobby_cloudshell.sh`: passed (0 errors).
- `python3 -m unittest tests/test_make_release.py tests/test_credential_hardening.py`: passed (19/19 tests OK).
- `python3 -m unittest tests/test_runtime_compile_check.py`: passed (23/23 tests OK).
- Full-repo text scan for invisible Unicode BiDi (`U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`) and Tag (`U+E0000`-`U+E007F`) characters across all edited files: 0 occurrences.
- Note on uncompiled targets on macOS: `tools/dev/glslangtest.c` and `tools/dev/spirvtest.c` require Windows (`<windows.h>`, `<d3dcompiler.h>`), `ssbu-recomp/runtime/menu.cpp` requires out-of-tree `imgui.h`, and `OpenSmash.Core/Notices.cs` requires the .NET SDK (`dotnet` not installed locally), so those four files were verified by inspection only.

## Remaining Residual Risks

- **Upstream Supabase configuration (`OpenSmash.Core/account_service.json`):** Launcher builds compiled from source embed the upstream public Supabase URL and publishable key unless overridden at build time or via `config/account_service.json` / `OPENSMASH_SUPABASE_URL` / `OPENSMASH_SUPABASE_KEY`.
- **Caddy APT GPG key import in `ssbu-recomp/tools/net/deploy_lobby.sh:100`:** When optional `DOMAIN` is supplied to publish the status endpoint via Caddy, `deploy_lobby.sh` fetches Caddy's GPG key from `https://dl.cloudsmith.io/public/caddy/stable/gpg.key` and pipes it to `gpg --dearmor` without a pinned fingerprint.
- **macOS test harness (`tools/mac/shimtest.c:1585,1612`):** Developer-only macOS test binary uses `system(cmd)` on its temporary `mkdtemp` directory (`mkdir -p`/`cp`/`touch` and `rm -rf`). Not shipped in runtime builds.
