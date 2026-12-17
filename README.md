# Hardened PC Ports and Co-op Monorepo

Consolidated, bisected, security-audited, and rectified upstream source repositories for native PC static recompilations, co-op mods, and emulation optimizers.

## Directory Layout

- `tier1-ready/`: Ready Tier-1 static recompilation ports and co-op runtime (`super3d`, `3dnew-world`, `superwonders`, `superstars-recomp`, `b2recomp`, `moon-river`, `botw-native`, `project-dodo`, `totk-pc-recomp`, `totk-pc-recomp-online`, `modrelay`).
- `tier1-update-gated/`: Tier-1 static recompilations requiring specific Switch update dumps (`savage-wind-recomp`, `weeping-of-the-empire`, `age-of-calamity-recomp`, `mk8-online`, `racing-8-dx-recomp`, `opensmash-ultimate`, `pokel-arecomp`, `udpre`, `witch-time`, `bayo3-recomp`).
- `tier2-coop/`: Native PC co-op mods and classic port (`hkmp`, `ssmp`, `jonahbox`, `mgs-reintegral`).
- `tools/`: Optimization utilities (`nx-optimizer`).
- `docs/`: Provenance manifest (`docs/UPSTREAM.json`), rejected repositories (`docs/REJECTED-REPOS.md`), immutable `SecurityGate` audit bundles (`docs/audits/`), security rectification log, and architecture guide.

## Legal and Privacy Notice

This repository contains zero game ROMs, zero console updates, zero encryption keys (`prod.keys`), zero copyrighted Nintendo assets, zero personal credentials, and zero private host/network configurations. Each subdirectory preserves its upstream open-source `LICENSE`.
