# Security Rectification Report: Zexyen/Moon-River

- **Upstream Repository:** `https://github.com/Zexyen/Moon-River.git` (`Zexyen/Moon-River`)
- **Pinned Commit SHA:** `dd05ee04bf95083926b94a176e8e5b80aef6d955`
- **Hardened Monorepo Path:** `tier1-ready/moon-river`
- **Audit Summary Input:** `docs/audits/zexyen-moon-river/summary.json` (53 findings, 0 allowlisted, initial verdict `FAIL`)
- **Upstream LICENSE:** Preserved intact (`LICENSE`, `runtime/LICENSE`, `.claude/skills/better-design/LICENSE`)

## Summary of Disposition

- **45 of 53** audit findings (35 `builtin-binary-scripts` + 10 `yara-x`) were caused by an orphaned, accidentally committed Rust/Cargo release cache at `tools/wtbuild/target/`. The entire directory (313 files, ~62 MB) was removed and replaced with `tools/wtbuild/REMOVED-BY-SECURITY-RECTIFICATION.txt`.
- **1 of 53** audit findings (`semgrep`: `sg-c-system-call` in `runtime/nnpl.c:116`) was hardened by replacing `popen()` with direct shell-free POSIX `pipe()`/`fork()`/`execvp()`/`waitpid()`.
- **7 of 53** audit findings were verified as benign false positives or essential pinned build hooks and left intact:
  - 2 `builtin-trojan-prompt` findings (`launcher/ui/img/logo.png:645`, `:11498`): binary PNG `IDAT` byte-sequence false positives.
  - 1 `gitleaks` finding (`runtime/nvn_vk_draw.c:5585`): 64-bit FNV-1a hash offset basis false positive.
  - 4 `builtin-build-hooks` findings (`launcher/CMakeLists.txt:31`, `:33`, `:35`): essential pinned RmlUi `FetchContent` build hook (with offline `-DRMLUI_SOURCE_DIR` override).
- **2 proactive supply-chain hygiene removals** (outside scanner findings): removed `.mcp.json` and `.claude/settings.json`, which registered an external hosted HTTP MCP server and an auto-enabled third-party GitHub plugin with Node.js lifecycle hooks.

## Real Issues Fixed

### 1. Removed Orphaned Precompiled Rust/Cargo Build Cache (`tools/wtbuild/target/`)
- **Findings Resolved:** 35 `builtin-binary-scripts` (`binary-magic-elf` x10, `binary-magic-archive` x25) and 10 `yara-x` (`yara:security_gate_elf_binary_magic` x10).
- **Location:** `tools/wtbuild/target/` (313 files, ~62 MB).
- **Root Cause:** `tools/wtbuild/` contained no `Cargo.toml` and no source files; it was an orphaned Cargo release build directory left over from the predecessor crate name (`wtbuild`, renamed to `tools/mrbuild`). Nothing in the build system, launcher, runtime, or CI workflows executes or reads `tools/wtbuild/target/`.
- **Exact Change:** Deleted `tools/wtbuild/target/` in its entirety and added `tools/wtbuild/REMOVED-BY-SECURITY-RECTIFICATION.txt` recording the original path, byte size, and SHA-256 of every removed ELF binary and `.rlib` archive, along with the official build-from-source command (`cargo build --release --locked --manifest-path tools/mrbuild/Cargo.toml`).

### 2. Eliminated Shell Invocation via `popen()` in Linux Fontconfig Fallback
- **Finding Resolved:** `semgrep` `sg-c-system-call` at `runtime/nnpl.c:116` (`FILE *fc = popen(cmd, "r");`).
- **Location:** `runtime/nnpl.c:17-22` and `runtime/nnpl.c:117-162`.
- **Root Cause:** Although `k_lang[type]` is bounds-checked (`type < FONT_TYPES`) and drawn from a compile-time constant table, `popen()` unnecessarily spawned `/bin/sh -c`.
- **Exact Change:** Added `#if !defined(_WIN32) && !defined(__APPLE__)` includes (`<errno.h>`, `<fcntl.h>`, `<sys/wait.h>`, `<unistd.h>`) and replaced `popen()`/`pclose()` with direct `pipe()` + `fork()` + `execvp("fc-match", argv)` + `waitpid()`, redirecting child `stderr` to `/dev/null`, handling `EINTR` on `read()` and `waitpid()`, stripping trailing newlines, and clearing `path` on non-zero exit status. Verified syntax and zero new warnings with `clang -fsyntax-only -Wall -Wextra` on both macOS and Linux code paths.

### 3. Removed Active External MCP and Third-Party Agent Plugin Hooks
- **Finding Basis:** Proactive supply-chain hygiene inspection (not required to compile or run Moon River; `.github/workflows/release.yml:49` already strips both from release packages).
- **Locations Removed:**
  - `.mcp.json` (lines 1-12): configured external hosted HTTP MCP endpoint `https://better-design.com/api/mcp` with `Authorization: Bearer ${BETTER_DESIGN_API_KEY}`.
  - `.claude/settings.json` (lines 1-14): registered external GitHub marketplace `DietrichGebert/ponytail` and set `"ponytail@ponytail": true`, auto-enabling third-party Node.js lifecycle hooks on trusted sessions.
- **Exact Change:** Removed `.mcp.json` and `.claude/settings.json`. Passive documentation and license files under `.claude/skills/` were left untouched.

## Removed Binary Blobs

All 35 removed binary blobs resided inside the orphaned `tools/wtbuild/target/` directory (alongside 278 Cargo `.rmeta`, `.d`, fingerprint, and lock files). Reason for all 35: unverified precompiled Rust/Cargo build artifacts with no source in `tools/wtbuild/` and no build/runtime dependency. Full manifest also recorded in `tools/wtbuild/REMOVED-BY-SECURITY-RECTIFICATION.txt`.

| Kind | Size (bytes) | SHA-256 | Original Path |
| --- | ---: | --- | --- |
| ELF | 2,078,952 | `6da1e228fdb151368e96e14efa766b20977ffac90d62f3a1baeade7084ea60a0` | `tools/wtbuild/target/release/wtbuild` |
| ELF | 2,078,952 | `6da1e228fdb151368e96e14efa766b20977ffac90d62f3a1baeade7084ea60a0` | `tools/wtbuild/target/release/build/wtbuild/5f0ad465ac0c8311/out/wtbuild` |
| ELF | 1,917,880 | `726d618b149f693d5a1b5518e7c6dbe5470a16fa70b42a5b43f5e0313ef59628` | `tools/wtbuild/target/release/build/wtbuild/97ecf255ab1329da/out/wtbuild-97ecf255ab1329da` |
| ELF | 355,920 | `8ac41cf5179257577993886ad54943f3cd42db57a98b830dde59401a3296029d` | `tools/wtbuild/target/release/build/crossbeam-deque/dee634e85a72dcd3/out/build_script_build` |
| ELF | 355,920 | `068cc1e6018daf95ff919f415cc385bbbd384b60e8273e34860572960ff7dbba` | `tools/wtbuild/target/release/build/crossbeam-epoch/6b40ce63b2c6ed52/out/build_script_build` |
| ELF | 371,384 | `f4ab9cb8f605884102eca8f1147888dcc114a595a45a7d87522882577bf57b64` | `tools/wtbuild/target/release/build/crossbeam-utils/7dfb130c1d37ade4/out/build_script_build` |
| ELF | 338,112 | `bf3885c8cd60818d7a40eca478b3053481e4cd4dddc4edf40044e0b175154032` | `tools/wtbuild/target/release/build/rayon-core/7ae0ab60df235b73/out/build_script_build` |
| ELF | 426,192 | `dce66a0bd4227854edadee4b3794e2d3fc0ab17e02e0ee72c7a882a54d2cdd5c` | `tools/wtbuild/target/release/build/serde_core/213c3adecedcf436/out/build_script_build` |
| ELF | 340,928 | `3b6133fdeda47567cd3767c1f46c84f506b4d6feefdc6e63339441f98c1f5129` | `tools/wtbuild/target/release/build/serde_json/7bb00419f4f8e9b1/out/build_script_build` |
| ELF | 410,272 | `6015af2a7bc2bcd40aefe0b1c6a926fb25dea08923f6bc43ab27399796c8604f` | `tools/wtbuild/target/release/build/zmij/5ce20b3a9171ebfa/out/build_script_build` |
| rlib | 128,638 | `6e43ab02d62b9cb9370cd8d6b9d2aad8a26106b350a9e5a4972513c0ab0f9715` | `tools/wtbuild/target/release/build/block-buffer/c3187e1b666a4bc4/out/libblock_buffer-c3187e1b666a4bc4.rlib` |
| rlib | 9,974 | `08a602314c30f8c8fe0468d6b1f041ddd66a0943f2fcb0f2e71029cad0f3ce06` | `tools/wtbuild/target/release/build/cfg-if/afd2352edd22e21e/out/libcfg_if-afd2352edd22e21e.rlib` |
| rlib | 234,394 | `9779ab54ec62ce0d6a70c29b2add4fb5348829ac9e369fe31e6cca0466672944` | `tools/wtbuild/target/release/build/const-oid/950d7de3076e4861/out/libconst_oid-950d7de3076e4861.rlib` |
| rlib | 47,936 | `0299637cf5f47973bb2fcb2b806ea3fb05bdf305a4f2681c93b5faf8a8648157` | `tools/wtbuild/target/release/build/cpufeatures/7e17c1cacc7d5aa0/out/libcpufeatures-7e17c1cacc7d5aa0.rlib` |
| rlib | 238,668 | `69c14f1c06a2eea2fad36784b39299e29b704e945ba2fe0f7e039f778e904e0a` | `tools/wtbuild/target/release/build/crossbeam-deque/291b575044a15cef/out/libcrossbeam_deque-291b575044a15cef.rlib` |
| rlib | 460,490 | `c5df7dfbbbeda41bf94f1b0578a7214c67ead02cae9c30a9ee572a8f3072937b` | `tools/wtbuild/target/release/build/crossbeam-epoch/dd694eb7dd83af7d/out/libcrossbeam_epoch-dd694eb7dd83af7d.rlib` |
| rlib | 869,114 | `1d82ab2fa263d69c47a073f21893f8b4c00879ef3f2556d56ca6e61e5b6ff0da` | `tools/wtbuild/target/release/build/crossbeam-utils/80186e3a052da0f7/out/libcrossbeam_utils-80186e3a052da0f7.rlib` |
| rlib | 692,408 | `f1a2ce61628e3d5c9c11a6fe6cc37b091682c248612e91d17c4ad3176f7335ac` | `tools/wtbuild/target/release/build/crypto-common/c0be75a07e9e85c0/out/libcrypto_common-c0be75a07e9e85c0.rlib` |
| rlib | 251,064 | `4927cc401e09bd376f1a491bb9c1e2b4e4cf9fefe3720cf02b6ae035e9ac2ef7` | `tools/wtbuild/target/release/build/digest/de8660933d741ecc/out/libdigest-de8660933d741ecc.rlib` |
| rlib | 261,742 | `71fcbc401cec263f92b0697e01ee4961da533f136ebcd6958beb4825b86a1c22` | `tools/wtbuild/target/release/build/either/5c30cab558ba2e97/out/libeither-5c30cab558ba2e97.rlib` |
| rlib | 12,750 | `3c2d36393672d7f286af96f46cbcda65c54da0100046709b7777a904a0e36dda` | `tools/wtbuild/target/release/build/equivalent/75fbfd84d32b4f92/out/libequivalent-75fbfd84d32b4f92.rlib` |
| rlib | 111,428 | `9055fbacdac0dcefd5b463ea0c2ee087498f5d1b76aed3ba56505b88958f78d3` | `tools/wtbuild/target/release/build/foldhash/2de8ec0da8dcdba8/out/libfoldhash-2de8ec0da8dcdba8.rlib` |
| rlib | 1,530,752 | `126662f7c7c00eb6dda37491f994f6d85005df83a89711b8dc2d8068ee264022` | `tools/wtbuild/target/release/build/hashbrown/049225664ac41919/out/libhashbrown-049225664ac41919.rlib` |
| rlib | 1,294,558 | `3db9d60bf314e60d70a84e043e32748de1379ba49131933c5db0f9f476e3a9bc` | `tools/wtbuild/target/release/build/hybrid-array/b002acbc50d878e5/out/libhybrid_array-b002acbc50d878e5.rlib` |
| rlib | 1,788,312 | `5f8ab9c9e03cda232602aaa7707796518703eea97a3a7b531d4b5d7d3fe31e66` | `tools/wtbuild/target/release/build/indexmap/411cc6012ba8c28a/out/libindexmap-411cc6012ba8c28a.rlib` |
| rlib | 94,646 | `909806fa645162d1d7725caa07283b612067b77b28248ae26d6a2746e04dbe2f` | `tools/wtbuild/target/release/build/itoa/c63dca2e0ca7524b/out/libitoa-c63dca2e0ca7524b.rlib` |
| rlib | 278,562 | `67c6544177665786f5bd895793260808ca083436ab54a9881309b61304540bac` | `tools/wtbuild/target/release/build/lz4_flex/b722565ae5fc82a1/out/liblz4_flex-b722565ae5fc82a1.rlib` |
| rlib | 1,646,696 | `33a3b61e4de8dc0d42b095a7aaa4cc7d4c300f77ee0823430866a1f48aebee41` | `tools/wtbuild/target/release/build/memchr/98a32f5ea24d0a98/out/libmemchr-98a32f5ea24d0a98.rlib` |
| rlib | 947,770 | `01e3c62c586c12359151e3fe0a7ea80143f26e41dfcd90d0ec9a1f90de210f2b` | `tools/wtbuild/target/release/build/rayon-core/e8315ab293ea008b/out/librayon_core-e8315ab293ea008b.rlib` |
| rlib | 4,667,532 | `3f40f0dcef94a94525ed3cc4a35ced1b9b1cb76d3ce884938b098105a030bd72` | `tools/wtbuild/target/release/build/rayon/04164976e344b628/out/librayon-04164976e344b628.rlib` |
| rlib | 5,541,152 | `a4abf7daa4b57d2eb034dac2abd3e01cd74ad4eed25577490286f8aa6882ed5b` | `tools/wtbuild/target/release/build/serde_core/253d803ef2673997/out/libserde_core-253d803ef2673997.rlib` |
| rlib | 2,214,768 | `90c00aa8aa3b93e9e83158892730e598b2653568db20db36fd86cd36b258737e` | `tools/wtbuild/target/release/build/serde_json/7eab4a12985e7a99/out/libserde_json-7eab4a12985e7a99.rlib` |
| rlib | 933,540 | `36a2723a51d4a46c1251cdb02c7a8741d0120ad4ecee3302d893f0225094fd3b` | `tools/wtbuild/target/release/build/sha2/715bc35f598955d3/out/libsha2-715bc35f598955d3.rlib` |
| rlib | 3,799,096 | `9bf838cf7b259f753818e9ac8dbaec53371ca9eb51f2dedf209c6b1e46591921` | `tools/wtbuild/target/release/build/typenum/8f40553624654c60/out/libtypenum-8f40553624654c60.rlib` |
| rlib | 524,382 | `425b7973a2737eaebe514b3ef6599f22f15cc60bfa9dc6e75cfc4224fc3c8640` | `tools/wtbuild/target/release/build/zmij/076f33ffdb99488e/out/libzmij-076f33ffdb99488e.rlib` |

## Verified False Positives and Benign Build Hooks

1. **`launcher/ui/img/logo.png:645` and `launcher/ui/img/logo.png:11498`** (`builtin-trojan-prompt`: `unicode-bidi-control`, `U+2067` and `U+202A`)
   - **Classification:** Verified binary false positive.
   - **Justification:** Valid 1120x520 8-bit RGBA PNG image (492,256 bytes) containing only `IHDR`, 16 `IDAT`, and `IEND` chunks (zero text/metadata chunks). Direct chunk inspection confirmed UTF-8 byte sequences `\xe2\x81\xa7` (offset 26097) and `\xe2\x80\xaa` (offset 430516) occur inside compressed pixel data (`IDAT` bytes 41..32809 and `IDAT` bytes 426181..458949). Image preserved intact.
   - **Additional Verification:** Full-repository scan of all text/source/docs files confirmed zero BiDi (`U+200E`-`U+200F`, `U+202A`-`U+202E`, `U+2066`-`U+2069`) or Unicode Tag (`U+E0000`-`U+E007F`) characters exist anywhere in text files.

2. **`runtime/nvn_vk_draw.c:5585`** (`gitleaks`: `generic-api-key`)
   - **Classification:** Verified benign false positive.
   - **Justification:** Line 5585 is `uint64_t key = 0xcbf29ce484222325ULL;`, the standard 64-bit FNV-1a hash offset basis used as the initial hash value for the Vulkan texture descriptor-set cache lookup. No credential or secret is present. Source preserved intact.

3. **`launcher/CMakeLists.txt:31`, `:33`, `:35`** (`builtin-build-hooks`: `cmake-fetchcontent` x3 and `build-external-url` x1)
   - **Classification:** Verified essential pinned build hook.
   - **Justification:** Fetches the official upstream RmlUi repository (`https://github.com/mikke89/RmlUi.git`) at pinned release tag `6.3` (`GIT_SHALLOW TRUE`) for building the SDL3 + RmlUi launcher, and already supports fully offline builds via `-DRMLUI_SOURCE_DIR=<folder>` (lines 24, 30-31). Preserved intact.

## Remaining Residual Risks

1. **Tag-pinned `FetchContent` for RmlUi (`launcher/CMakeLists.txt:23,33`):** `RMLUI_TAG` is pinned to mutable git tag `6.3` rather than an immutable 40-character commit SHA. Air-gapped or strictly reproducible builds should pass `-DRMLUI_SOURCE_DIR=<verified-checkout>`.
2. **Release self-updater (`launcher/src/update.cpp:21,129,168`):** Disabled by default in developer builds (`MR_VERSION="dev build"`) and under RecompLauncher (`RECOMPLAUNCHER=1`), and verifies SHA-256 against the GitHub Releases API digest before unpacking. When compiled with a release `MR_VERSION` tag (`vX.Y.Z`), it queries `https://api.github.com/repos/Zexyen/Moon-River/releases/latest` via `curl` and parses the response with string matching; downstream forks that distribute tagged builds should point `UPDATE_REPO` (`launcher/src/platform.h:13`) to their own repository or set it to `""` to disable update checks.
3. **Optional vendor upscaler downloader (`tools/mrbuild/src/runtimes.rs`):** Only runs when the user explicitly opts in via `--accept-licenses` and pins every file from NVIDIA/AMD/Intel GitHub repositories to exact commit SHAs and SHA-256 digests over HTTPS-only `curl` (`--proto =https --proto-redir =https`).
4. **Synthetic NSO test fixtures (`tools/mrbuild/testdata/fake_main/main.nso`, `sdk.nso`):** Retained intact because they are synthetic test binaries built from `fake.cpp`/`mod0.s`/`fake_nvn*.s` in the same folder and required by `tools/mrbuild` regression tests (`cargo test`).
5. **Trivy / dependency status:** Trivy reported 0 CVEs across `tools/mrbuild/Cargo.lock` and `tools/lifter-check/Cargo.lock`.
