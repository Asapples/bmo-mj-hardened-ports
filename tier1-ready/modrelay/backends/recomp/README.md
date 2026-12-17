# Recompilation backend

This folder is the **toolkit** ModRelay provides to recompilation projects (PC
ports of a Switch or 3DS game). The split is fixed:

- **the mod** provides a patch, knowing nothing of the recompilation project;
- **the SDK** provides this toolkit, knowing nothing of the game or the recompiler;
- **each recompilation** plugs the toolkit in, knowing nothing of the mod.

The recompiler applies the patch to the player's original files, then
recompiles the result: the mod is compiled with the game. No game code is
distributed, only the patch.

The folder can be copied as is into a recompilation project. It depends only on
Python 3.10+; `lz4` is needed to read the game's compressed NSOs, and
`unicorn` for the `verify` command.

## Contents of a patch

Each mod built for a recompilation has a `Recomp/` folder in its output folder (`dist/` by default, or the one given to `make.ps1 -Dist`):

| Platform | Folder | Contents |
| --- | --- | --- |
| Switch | `dist/Recomp/<mod>/` | `exefs/subsdk9` (the mod's module) and `modrelay-patch.json` |
| 3DS | `dist/Recomp/<title>/` | `code.ips`, `exheader.bin` (the same as for the emulator) and `modrelay-patch.json` |

On 3DS, the IPS and the ExHeader already are a static patch: the description
simply comes with them. On Switch, the emulator mod installs its hooks while the
game runs (exlaunch). That is not possible in a recompiled game, so the
`recomp` backend describes them in `modrelay-patch.json` and the toolkit writes
them into `main` before recompilation.

## Usage (recompiler)

```sh
python modrelay-recomp.py apply --patch <patch folder> --game <original exefs> \
    --out <patched exefs> --integration integration.json [--header modrelay_recomp.h] \
    --base main=0x7000000000 --base subsdk0=0x7004800000 --base subsdk9=0x7005000000 --base sdk=0x7005400000
python modrelay-recomp.py verify --patch <folder> --game <original exefs> [--base ...]
python modrelay-recomp.py inspect --patch <folder>
```

`--layout file.json` replaces the `--base` options with an object `{"main": "0x...", ...}`.
On 3DS, `--game` is the folder of `code.bin` and the bases are not needed.
The same work can be called from Python: `modrelay_recomp.apply(patch, game, out, bases)`.

### What the recompiler must provide (Switch)

1. **Module addresses.** Pass the base of each module of the exefs, at least
   `main` and `subsdk9`. The patch changes neither the size of `main` nor that
   of `subsdk9`: the layout is computed before applying it.
2. **Apply before recompiling.** Use the exefs from `--out` instead of the
   original. `main` keeps its Build ID; only the words of the hooks change.
   `subsdk9` is an added module, to be handled like the others.
3. **Entry points.** `integration.json` lists, per module, the addresses the
   translator cannot find on its own: returns into `main` after a hook, the
   mod's functions, game functions called through a pointer. The module's
   `.eh_frame_hdr` only lists the functions that have an unwind table: these
   entry points complete it.
4. **Loading and the constructor.** Load `subsdk9` like the other modules (BSS
   zeroed, dynamic relocations applied). Then call each `init` address once,
   after the game's modules are initialised and before the game starts, as rtld
   calls `DT_INIT`. The mod then reads its module table and starts.
5. **System calls.** `svcs` lists the SVCs the mod's code may call (usually
   only `0x27` OutputDebugString). The recompiler must handle them. The mod
   does not use `svcQueryMemory`: the toolkit writes its module table. It reads
   the clock from `CNTPCT_EL0`, like the game's SDK.
6. **SDK functions.** The mod calls the `nn::*` functions that `main` imports
   through what `main` was linked to (its GOT): a recompiler that replaces an
   SDK function at link time serves the mod as it serves the game. The others
   come from the `sdk` module.
7. **Network.** The module has no native network transport: it exchanges its
   data through its memory buses, which the Hub finds in the game's process.
   The recompiler loads `RemoteHub.dll` (on Linux `RemoteHub.so`), the Hub
   without a window driven from the game's own menu, or else `Hub.dll`, and
   calls `OpenHubWindow`; otherwise the player runs the Launcher on the game.

`--header` produces the same information in C (`modrelay_recomp_inits`,
`modrelay_recomp_svcs`).

### On 3DS

`apply` applies the IPS to `code.bin` (growing it over the BSS, like an
emulator) and replaces `exheader.bin`. The recompiler must follow the new
ExHeader (BSS, memory mode, services). `seeds.code` lists the mod's functions
(Thumb functions have bit 0 set).

## `modrelay-patch.json` format (version 1)

Numbers are hexadecimal strings. A reader rejects any other `version`.

| Key | Contents |
| --- | --- |
| `format`, `version` | `"modrelay-patch"`, `1` |
| `platform` | `"switch"` or `"3ds"` |
| `mod` | `name`, `id`, `version` of the mod |
| `game` | `title_id`, `version` (if known) |
| `requires` | expected game files: `main.build_id` (Switch), `code.bin.sha256` (3DS) |
| `seeds` | entry points per module, as offsets (Switch) or addresses (3DS) |

**Switch** adds:

| Key | Contents |
| --- | --- |
| `module` | `name` (`subsdk9`), `file`, `sha256`, `init` (constructor), `layout` (module table), `inline_entry`, `inline_float_entry` |
| `hooks[]` | `site` (offset in `main`), `kind` (`function`, `inline`, `inline-float`), `slot`, `callback`, `flag` (offsets in the module), `original` (1 to 3 words expected at `site`) |
| `svcs` | SVC numbers of the module |

**3DS** adds `files[]`: `file`, `format` (`ips` or `replace`), `target`, `sha256`.

### Switch hooks

The module reserves a 128-byte slot for each hook (`slot`), filled with `BRK`
until the patch is applied:

| Offset | Contents |
| --- | --- |
| `+0x00` | `function`: if the hook's flag is 0, runs the original, otherwise jumps to the callback (uses `x16`). `inline`: saves LR and calls the entry that saves the registers; callback offset at `+0x10`. |
| `+0x20` | the instructions moved out of `main`, rewritten for their new address, then the return into `main`. `Orig()` of a `function` hook calls this code. |
| `+0x70` | the original instructions (3 words, 0 when unused), then the hook's offset in `main` |

`main` gets a `B` to the slot if the module is within 128 MiB, otherwise
`adrp/add/br x17` over three instructions, like exlaunch. A hook stays inactive
until the mod calls `InstallAtOffset`: the game then runs its own instructions.
The mod reads `main` through `main_matches`, which sees the original
instructions at the hook sites.

## Mod side (Switch)

The mod's sources do not change: `MODRELAY_HOOK_TRAMPOLINE`,
`MODRELAY_HOOK_INLINE` and `InstallAtOffset(offset)` serve both targets.
`make.ps1 -Recomp -GameMain <main>` (or `backends/switch/recomp.ps1`, which also
checks each hook in Unicorn) builds the module in `build/recomp` and writes
`dist/Recomp`. The mod and game versions come from `mod.json` (`version`,
`gameVersion`).

Constraints of the recompilation target:

- no native transport, even if the mod asks for it
  (`MODRELAY_NATIVE_TRANSPORT := 1`): `MODRELAY_NATIVE_TRANSPORT` is not
  defined, and `src/transport.c`, `src/link.c` and `backends/switch/native` are
  not compiled. The mod keeps its memory buses and the system services
  (`backends/switch/system`: save data, keyboard; `src/settings.c`);
- a hook's offset is a compile-time constant; `InstallAtPtr` and
  `InstallAtFuncPtr` are rejected;
- a game function called through a pointer goes through
  `modrelay::platform::main_function<F>(offset)` or `main_entry(offset)`, which
  declare it as an entry point;
- the moved instructions cannot be a SIMD literal load;
- a long jump uses `x17`, like exlaunch, and assumes nothing jumps into the two
  instructions that follow the hook.

Switch 2 NSOs (non-standard segment compression) are not supported.

## Tests

`python -m unittest discover -s tests` (also run by `ctest`): moved instructions
run in Unicorn, applying to a small synthetic game, rejection of a wrong `main`
or of a modified instruction, 3DS patch. Unicorn is installed in
`ModRelay/build/test-deps`:
`python -m pip install --target build/test-deps unicorn==2.1.4`.
