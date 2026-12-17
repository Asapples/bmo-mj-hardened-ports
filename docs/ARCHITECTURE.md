# Architecture Guide: bmo-mj-hardened-ports

This document describes the architecture of `bmo-mj-hardened-ports` using strict deep-module vocabulary: **module**, **interface**, **implementation**, **depth**, **deep**, **shallow**, **seam**, **adapter**, **leverage**, and **locality**.

## 1. Design Principles and Vocabulary

A **module** pairs an **interface** (everything a caller or test must know: schema, invariants, error modes, and side-effect rules) with an **implementation** (the body of files and logic hidden behind that interface). **Depth** measures leverage at the interface: how much capability a caller gains per unit of interface learned.

This monorepo consolidates 26 heterogeneous upstream repositories. Without a clean **seam**, every downstream consumer (human contributor, security verifier, or automated Windows `BuildUser` builder) would have to learn 26 bespoke layouts, build tools, and version rules. That would be a **shallow** design with poor **locality**: every layout change or safety rule would spread across callers.

Instead, the monorepo places explicit seams around three concerns:

1. **Bisected source tiers** separating ready ports, update-gated ports, native PC co-op mods, and shared tools.
2. **The `port-index` seam** (`tools/port-index.json` + `tools/validate-port-index.mjs`) providing one machine-readable catalog and one deep validation interface.
3. **The public-vs-private seam** separating clean public source code from private host configurations and legally dumped game inputs.

## 2. Bisected Monorepo Layout

Every accepted repository from `docs/UPSTREAM.json` is vendored as a plain source tree at a pinned upstream commit SHA, with nested `.git` metadata removed. Repositories that fail security review are excluded from the tree and recorded in `docs/REJECTED-REPOS.md` (for example, `Planethac/BOTW-Multiplayer-Installer`).

| Directory Tier | Module Count | Role at the Tier Seam |
| --- | ---: | --- |
| `tier1-ready/` | 11 | Ready static recompilation ports and the `modrelay` multiplayer runtime (`super3d`, `3dnew-world`, `superwonders`, `superstars-recomp`, `b2recomp`, `moon-river`, `botw-native`, `project-dodo`, `totk-pc-recomp`, `totk-pc-recomp-online`, `modrelay`). |
| `tier1-update-gated/` | 10 | Static recompilation ports requiring specific console update dumps (`savage-wind-recomp`, `weeping-of-the-empire`, `age-of-calamity-recomp`, `mk8-online`, `racing-8-dx-recomp`, `opensmash-ultimate`, `pokel-arecomp`, `udpre`, `witch-time`, `bayo3-recomp`). |
| `tier2-coop/` | 4 | Native PC co-op mods, private server, and classic PS1 source port (`hkmp`, `ssmp`, `jonahbox`, `mgs-reintegral`). |
| `tools/` | 1 vendored + root tooling | Vendored optimizer (`tools/nx-optimizer`) alongside monorepo-level catalog and validation modules (`tools/port-index.json`, `tools/validate-port-index.mjs`). |
| `docs/` | Metadata | Provenance manifest (`docs/UPSTREAM.json`), rejection log (`docs/REJECTED-REPOS.md`), immutable `SecurityGate` audit bundles (`docs/audits/`), security rectification records, and this architecture guide. |

Grouping modules by readiness tier gives callers immediate **leverage**: a build runner targeting base-version or native PC builds can filter directly on `category` or `requires_update_version` through the `port-index` interface without inspecting 26 subdirectories.

## 3. The `port-index` Seam

The `port-index` seam consists of two paired files under `tools/`:

- **Catalog interface (`tools/port-index.json`)**: a normalized schema listing all 26 bisected modules with 12 explicit fields per entry: `slug`, `category`, `path`, `upstream_repo`, `pinned_sha`, `build_system`, `language`, `target_game`, `coop_capable`, `requires_update_version`, `license_file`, and `build_entrypoint`.
- **Deep validator module (`tools/validate-port-index.mjs`)**: a zero-dependency Node ESM module exposing a minimal interface:
  - `validatePortIndex(options)` returns a pure result object `{ ok, checkedCount, errors, stats }` with no hidden mutations.
  - `runCli(argv, io)` wraps `validatePortIndex` for command-line and CI callers.

### Why This Module Is Deep

Behind a two-function interface, `tools/validate-port-index.mjs` hides five independent verification passes:

1. **Schema and type checks**: verifies all 12 fields, boolean `coop_capable`, nullable relative `license_file`, and 40-character hex `pinned_sha` values.
2. **Provenance parity**: cross-checks every entry in `tools/port-index.json` against `docs/UPSTREAM.json` (`slug === name`, `category`, `path`, `upstream_repo`, `pinned_sha`, and exact 1-to-1 cardinality).
3. **Filesystem integrity**: verifies every port directory exists inside the monorepo root (rejecting path traversal) and every non-null `license_file` resolves to a real file inside its port directory.
4. **Repository hygiene**: walks the entire tree to assert zero nested `.git` entries and zero forbidden ROM or console key artifacts (`.nsp`, `.xci`, `.nsz`, `.xcz`, `prod.keys`, `title.keys`).
5. **Public-repo privacy enforcement**: scans authored files in `docs/` and `tools/` for RFC 6598 overlay IPs, RFC 1918 LAN IPs, workstation home paths, and personal email addresses without storing any personal literals in source. Callers may also pass `extraBlockedPatterns` at the interface for environment-specific checks.

### Interface as the Test Surface

`tools/validate-port-index.test.mjs` exercises `validatePortIndex` directly against temporary filesystem fixtures (a local-substitutable adapter) plus the live monorepo root. `tools/validate-port-index.test.tester.mjs` enforces red-then-green discipline by swapping in a broken validator stub, asserting the test suite fails, restoring the original implementation, and asserting the suite passes. Because tests cross only the external interface, internal refactors inside `validate-port-index.mjs` do not break tests.

## 4. Public-vs-Private Split Seam

The repository enforces a strict seam between public source code and private host state:

```text
+--------------------------------------------------+
| Public Source Module (bmo-mj-hardened-ports)     |
| - 26 audited, rectified upstream source trees    |
| - Upstream LICENSE files and docs/UPSTREAM.json  |
| - Immutable SecurityGate docs/audits/ bundles    |
| - tools/port-index.json + validator + tests      |
+------------------------+-------------------------+
                         |  Seam: env vars / local config / CLI args
+------------------------v-------------------------+
| Private Host Adapter (out-of-repo, never tracked)|
| - Legally dumped console ExeFS/RomFS & keys      |
| - Machine-specific overlay/LAN network addresses |
| - Personal relay credentials and Steam/store dir |
| - Out-of-tree build caches and generated C/C++   |
+--------------------------------------------------+
```

### Invariants Across the Public-vs-Private Seam

- **Zero copyrighted or dump-derived artifacts** ever enter `bmo-mj-hardened-ports`. Static recompilers generate translated C/C++ sources, shaders, and executables strictly in local out-of-tree directories on the user's machine.
- **Zero private host identities** (overlay IPs, LAN IPs, emails, personal host paths, or credentials) appear in `README.md`, `docs/`, or `tools/`.
- **Public verifiability**: any collaborator can clone `bmo-mj-hardened-ports` and run `node tools/validate-port-index.mjs` with zero private configuration and verify all 26 ports, licenses, and hygiene invariants immediately.

## 5. Build-Adapter Contract for Downstream Windows `BuildUser` Compilation

Downstream compilation on a dedicated, unprivileged Windows `BuildUser` host consumes `tools/port-index.json` as its sole discovery interface and binds each port's `build_system` to a concrete build **adapter**.

### Contract Interface

Each build adapter accepts two inputs:

1. **Port descriptor** (immutable object from `tools/port-index.json`): `slug`, `path`, `build_system`, `requires_update_version`, `build_entrypoint`.
2. **Host build context** (injected private adapter from `BuildUser`):
   - `sourceRoot`: read-only path to the validated `bmo-mj-hardened-ports` checkout.
   - `buildRoot`: writable out-of-tree directory per `slug` (`<buildRoot>/<slug>`).
   - `artifactOut`: writable output directory for built binaries and logs.
   - `toolchainEnv`: pinned paths for MSVC/LLVM-MinGW, CMake, Ninja, Rust/Cargo, .NET SDK, MSYS2 UCRT64, Python/uv, and Vulkan SDK.
   - `dumpInput` (optional, required only when `requires_update_version` is a console version rather than `native-pc-store` or `none-runtime`): local path to verified user-owned game files.

### Concrete Build-System Adapters

Five adapter families cover all 26 modules (multiple real adapters justify the seam):

| `build_system` Value | Adapter Family | Example Modules |
| --- | --- | --- |
| `cmake`, `cmake+cargo`, `cmake+pyproject`, `cmake+python` | CMake + Ninja (or VS2022) adapter | `super3d`, `superwonders`, `superstars-recomp`, `botw-native`, `project-dodo`, `modrelay`, `weeping-of-the-empire`, `racing-8-dx-recomp`, `bayo3-recomp`, `mgs-reintegral` |
| `make` | MSYS2 UCRT64 Make + Clang adapter | `3dnew-world`, `savage-wind-recomp`, `pokel-arecomp` |
| `cargo`, `cargo+cmake` | Rust Cargo workspace + CMake launcher adapter | `moon-river`, `mk8-online`, `witch-time`, `jonahbox` |
| `dotnet`, `dotnet+python` | .NET SDK (`dotnet build`) + optional Python pipeline adapter | `hkmp`, `ssmp`, `opensmash-ultimate` |
| `python-scripts`, `python-scripts+dotnet`, `python-requirements` | Isolated Python venv (`uv` / `pip`) + optional .NET translator adapter | `b2recomp`, `totk-pc-recomp`, `totk-pc-recomp-online`, `age-of-calamity-recomp`, `udpre`, `nx-optimizer` |

### Adapter Invariants

1. **Pre-build gate**: `BuildUser` runs `node tools/validate-port-index.mjs` before invoking any build adapter and aborts on non-zero exit.
2. **Read-only source tree**: build adapters write all generated code, object files, caches, and packaged outputs under `buildRoot` and `artifactOut`, preserving a clean git working tree inside `sourceRoot`.
3. **Version gating before compilation**: if `requires_update_version` specifies a console update (for example, `v1.9.0`, `v4.0.1`, or `v13.0.5`) and `dumpInput` is absent or mismatches the expected version, the adapter exits cleanly with a structured skip status rather than failing mid-build.
4. **Least privilege and offline determinism**: `BuildUser` runs without administrator elevation and rejects unverified remote binary downloads during compilation.

## 6. Deepening Opportunities

Applying the dependency classification from codebase design (in-process, local-substitutable, remote-but-owned, true external), four concrete deepening opportunities exist as the monorepo matures:

1. **Unified `BuildUser` dispatcher module (local-substitutable + process adapter)**: today `build_entrypoint` is a human- and agent-readable reference string. Adding a single `tools/build-port.mjs` module that reads `tools/port-index.json` and dispatches to the five `build_system` adapters would concentrate build invocation, log capture, and version-gate checks in one deep module. Tests can inject a dry-run command-runner adapter to verify command generation for all 26 ports in milliseconds.
2. **Sibling-family patch locality (in-process)**: several vendored ports share common upstream lineages (`super3d` / `superwonders` / `superstars-recomp`, `b2recomp` / `moon-river` / `witch-time`, `totk-pc-recomp` / `totk-pc-recomp-online`, `hkmp` / `ssmp`). Recording a `lineage_family` field in `port-index.json` would let security audits and build fixes propagate across sibling ports with high locality instead of manual cross-checking.
3. **Rectification provenance index (in-process)**: once all security rectification passes finish under `docs/rectification/`, extending `validatePortIndex` to cross-check each initially failing port in `docs/UPSTREAM.json` against its post-rectification verification record will prevent unverified regressions from silently passing CI.
4. **Pre-push privacy and hygiene hook (local-substitutable)**: wiring `node tools/validate-port-index.mjs` into a local pre-commit or CI check guarantees that no nested `.git`, ROM artifact, or private host leak can ever cross the public-vs-private seam.
