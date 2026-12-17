# Security Rectification Report: MultiplayerMods/ModRelay

## Metadata

- **Upstream Repository:** `https://github.com/MultiplayerMods/ModRelay.git` (`MultiplayerMods/ModRelay`)
- **Pinned Commit SHA:** `edaf2afd00f49971ad2944c0b6e63a993de702d7`
- **Audit Tree SHA-256:** `cf3be5e7859e39ddab775d39fe2c16845fab073e061748506d15e2a7171e1113`
- **Target Directory:** `tier1-ready/modrelay`
- **Audit Input:** `docs/audits/multiplayermods-modrelay/summary.json` (audit verdict: `FAIL` due to 1 Gitleaks finding; 0 findings across `builtin-binary-scripts`, `builtin-build-hooks`, `builtin-trojan-prompt`, `semgrep`, `stage1-git`, `trivy`, and `yara-x`; 0 allowlisted findings)
- **Rectification Outcome:** Clean after verification (0 real defects found, 0 source files modified, 0 binary blobs removed; upstream `LICENSE` preserved intact)

## Real Issues Fixed

None. No genuine security, hygiene, privacy, or supply-chain defects were found in `tier1-ready/modrelay`.

## Removed Binary Blobs

None. No unverified precompiled executables, shared libraries, static libraries, or binary archives exist in the repository. All vendored dependencies under `host/third_party/` (`imgui`, `json.hpp`, `utf8proc`) and `third_party/` (`libctru`, `nvn`) are source and header files only. The only binary assets in the tree are UI font/image files (`host/assets/Cinzel.ttf`, `host/assets/Manrope.ttf`, `host/assets/Icon.ico`, `host/assets/Steam.png`, `backends/3ds/imgui/Manrope-subset.ttf`) and the pre-baked Manrope triangle glyph atlas (`assets/nameplate_glyphs.bin`, assembled by `assets/nameplate_font.S` and reproducible via `tools/bake_nameplate_font.py`).

## Verified False Positives and Benign Build Hooks

1. **`host/third_party/imgui/imgui.cpp:4531`** (`gitleaks` / `generic-api-key`, severity: `error`, columns 103-126)
   - **Code inspected:**
     ```cpp
     // Build KeysMayBeCharInput[] lookup table (1 bit per named key)
     for (ImGuiKey key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; key = (ImGuiKey)(key + 1))
         if ((key >= ImGuiKey_0 && key <= ImGuiKey_9) || (key >= ImGuiKey_A && key <= ImGuiKey_Z) || (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9)
     ```
   - **Justification:** Verified false positive. Columns 103-126 span `ey >= ImGuiKey_Keypad0 &`, where Gitleaks matched the C++ enum comparison `key >= ImGuiKey_Keypad0` inside vendored Dear ImGui's keyboard lookup table builder as a generic API key assignment. No credential or secret is present. Functional source left intact.

## Additional Verification Performed

Direct inspection of `tier1-ready/modrelay` confirmed:

- **Invisible Unicode (BiDi / Tag characters):** Zero occurrences of `U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`, or `U+E0000`-`U+E007F` in text and source files.
- **Telemetry / crash reporting:** Zero default external telemetry, analytics, or crash-reporting endpoints.
- **Scripts and build hooks:** `CMakeLists.txt`, `host/CMakeLists.txt`, `update-release.bat`, `update-release.sh`, and `backends/switch/check-main.ps1` contain no `curl | sh`, `irm | iex`, `-EncodedCommand`, `DownloadFile`, or network-fetching build steps. `backends/switch/check-main.ps1` only validates local NSO0 Build IDs.
- **Scanner configs / containers / dependency manifests:** No `.gitleaks*`, `.semgrep*`, `.trivy*`, Dockerfiles, or vulnerable package lockfiles are committed.

## Remaining Residual Risks

- **Unencrypted TCP relay protocol (`host/server.cpp`, `host/tcp_link.cpp`):** The optional self-hosted TCP relay server and console/host clients communicate over plaintext TCP (default port 8000) without transport encryption or authentication, by upstream design for lightweight console multiplayer. Users exposing a relay server on untrusted networks should tunnel it (for example, over a VPN) or use the Steam lobby transport.
- **Out-of-tree Steamworks SDK (`host/CMakeLists.txt:80-115`):** Steam lobby support is disabled by default (`STEAMWORKS_SDK` defaults to empty unless the builder manually supplies a local Steamworks SDK). Builders who enable it are responsible for sourcing the official Valve Steamworks SDK redistributables.
- **Host process memory attachment (`host/guest_memory.cpp`, `host/process_linux.cpp`):** By design, the emulator Hub attaches to a user-selected emulator process to read and write the mod's shared memory bus. This is core functionality and requires the user to target a specific process explicitly.
