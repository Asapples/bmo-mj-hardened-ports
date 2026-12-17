# Consolidated Security Rectification Summary

Generated: 2026-12-17

All 26 bisected upstream repositories in this monorepo were audited off-target by Mac Studio `SecurityGate` (hardened Git clone, 40-char SHA pin, Gitleaks, Trivy, YARA-X, Semgrep, CMake/MSBuild RCE hook extractor, and Trojan Source / Unicode Tag prompt-injection scanner). All 19 repositories with initial findings or dependency advisories were rectified in parallel by one dedicated security agent per repository.

## Per-Repository Rectification Reports

| Bisected Path | Upstream Repository | Pinned SHA | Initial Verdict | Rectification Report |
| -- | -- | -- | -- | -- |
| `tier1-ready/super3d` | `vfjoo888/Super3D` | `f4e36cbbcd9f` | FAIL (21 blocking) | [docs/rectification/vfjoo888-super3d.md](./rectification/vfjoo888-super3d.md) |
| `tier1-ready/3dnew-world` | `gminustwo/3dnew-world` | `75ee1e0d9c45` | FAIL (15 blocking) | [docs/rectification/gminustwo-3dnew-world.md](./rectification/gminustwo-3dnew-world.md) |
| `tier1-ready/superwonders` | `vfjoo888/SuperWonders` | `5254c5df69f7` | FAIL (20 blocking) | [docs/rectification/vfjoo888-superwonders.md](./rectification/vfjoo888-superwonders.md) |
| `tier1-ready/superstars-recomp` | `Buguinha0202/SuperstarsRecomp` | `12976d7f580c` | FAIL (29 blocking) | [docs/rectification/buguinha0202-superstarsrecomp.md](./rectification/buguinha0202-superstarsrecomp.md) |
| `tier1-ready/b2recomp` | `K0NL/B2recomp` | `0987da0bc0d6` | PASS (0 blocking) | Clean initial PASS (zero rectification required) |
| `tier1-ready/moon-river` | `Zexyen/Moon-River` | `dd05ee04bf95` | FAIL (53 blocking) | [docs/rectification/zexyen-moon-river.md](./rectification/zexyen-moon-river.md) |
| `tier1-ready/botw-native` | `ryderclanky/BotW-Native` | `c24309b0d904` | PASS (0 blocking) | Clean initial PASS (zero rectification required) |
| `tier1-ready/project-dodo` | `Nycolazs/ProjectDodo` | `5a75cd638e79` | PASS (0 blocking) | Clean initial PASS (zero rectification required) |
| `tier1-ready/totk-pc-recomp` | `valentderah/totk-pc-recomp` | `386de5197938` | PASS (0 blocking) | Clean initial PASS (zero rectification required) |
| `tier1-ready/totk-pc-recomp-online` | `MultiplayerMods/totk-pc-recomp-online` | `0114ba496c0e` | PASS (0 blocking) | Clean initial PASS (zero rectification required) |
| `tier1-ready/modrelay` | `MultiplayerMods/ModRelay` | `edaf2afd00f4` | FAIL (1 blocking) | [docs/rectification/multiplayermods-modrelay.md](./rectification/multiplayermods-modrelay.md) |
| `tier1-update-gated/savage-wind-recomp` | `Revivedx/SavageWindRecomp` | `2e40abc5497f` | FAIL (32 blocking) | [docs/rectification/revivedx-savagewindrecomp.md](./rectification/revivedx-savagewindrecomp.md) |
| `tier1-update-gated/weeping-of-the-empire` | `daniel-madrid-07/weeping-of-the-empire` | `8c61da913b8a` | FAIL (20 blocking) | [docs/rectification/daniel-madrid-07-weeping-of-the-empire.md](./rectification/daniel-madrid-07-weeping-of-the-empire.md) |
| `tier1-update-gated/age-of-calamity-recomp` | `eliasm4r/AgeOfCalamityRecomp` | `dde5b8a34864` | FAIL (2 blocking) | [docs/rectification/eliasm4r-ageofcalamityrecomp.md](./rectification/eliasm4r-ageofcalamityrecomp.md) |
| `tier1-update-gated/mk8-online` | `Vnnc1/MK8-online` | `f172e90574ca` | FAIL (24 blocking) | [docs/rectification/vnnc1-mk8-online.md](./rectification/vnnc1-mk8-online.md) |
| `tier1-update-gated/racing-8-dx-recomp` | `galarianpikachu2021-hue/Racing-8-DX-Recomp` | `2e4d8952fcf8` | FAIL (3 blocking) | [docs/rectification/galarianpikachu2021-hue-racing-8-dx-recomp.md](./rectification/galarianpikachu2021-hue-racing-8-dx-recomp.md) |
| `tier1-update-gated/opensmash-ultimate` | `OpenSmash-Ultimate/OpenSmash-Ultimate` | `c1929eb5e7eb` | FAIL (19 blocking) | [docs/rectification/opensmash-ultimate-opensmash-ultimate.md](./rectification/opensmash-ultimate-opensmash-ultimate.md) |
| `tier1-update-gated/pokel-arecomp` | `fabioschmidt01/PokeL-ARecomp` | `77283ea721d0` | FAIL (89 blocking) | [docs/rectification/fabioschmidt01-pokel-arecomp.md](./rectification/fabioschmidt01-pokel-arecomp.md) |
| `tier1-update-gated/udpre` | `u2-bot/uDPRE` | `debfeb601b07` | FAIL (3 blocking) | [docs/rectification/u2-bot-udpre.md](./rectification/u2-bot-udpre.md) |
| `tier1-update-gated/witch-time` | `Zexyen/Witch-Time` | `61390d29a079` | FAIL (6 blocking) | [docs/rectification/zexyen-witch-time.md](./rectification/zexyen-witch-time.md) |
| `tier1-update-gated/bayo3-recomp` | `aoxzh/bayo3-recomp` | `ae66f1fdb751` | FAIL (9 blocking) | [docs/rectification/aoxzh-bayo3-recomp.md](./rectification/aoxzh-bayo3-recomp.md) |
| `tier2-coop/hkmp` | `Extremelyd1/HKMP` | `b20abb3ee3b1` | PASS (0 blocking) | Clean initial PASS (zero rectification required) |
| `tier2-coop/ssmp` | `Extremelyd1/SSMP` | `85f22476ff4f` | PASS (0 blocking) | Clean initial PASS (zero rectification required) |
| `tier2-coop/jonahbox` | `StratusFearMe21/jonahbox` | `765605084fc3` | PASS (0 blocking) | [docs/rectification/stratusfearme21-jonahbox.md](./rectification/stratusfearme21-jonahbox.md) |
| `tier2-coop/mgs-reintegral` | `Drommedhar/mgs-reintegral` | `ac805023e390` | FAIL (32 blocking) | [docs/rectification/drommedhar-mgs-reintegral.md](./rectification/drommedhar-mgs-reintegral.md) |
| `tools/nx-optimizer` | `MaxLastBreath/nx-optimizer` | `bd98bb3c9ee7` | FAIL (47 blocking) | [docs/rectification/maxlastbreath-nx-optimizer.md](./rectification/maxlastbreath-nx-optimizer.md) |

## Rejected Repository (Excluded from Source Tree)

- `Planethac/BOTW-Multiplayer-Installer` (`5d7c2d433464`): HARD FAIL (10 unverified `WebClient.DownloadFile` calls, arbitrary remote `.exe` execution, Discord CDN zip without Zip-Slip check, non-compiling C# code). See [REJECTED-REPOS.md](./REJECTED-REPOS.md).
