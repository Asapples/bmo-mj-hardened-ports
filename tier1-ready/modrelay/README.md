# ModRelay

**Online multiplayer for game mods on Nintendo 3DS and Nintendo Switch** — on
real consoles, in emulators and in PC recompilations.

ModRelay is the shared foundation of a family of multiplayer mods: a small C
SDK that a game mod links in, a Windows/Linux **Hub** that connects to the mod
running in an emulator, a cross-platform relay **Server**, and the build
tooling for each target. The SDK knows nothing about any particular game: each
mod decides what it sends (player poses, names, game state…) and how it shows
the other players.

## Features

- **One protocol everywhere.** Each mod exchanges snapshots on up to 16 lanes
  (poses, names, timers…), with one slot per remote player (up to 4 players
  per room). Snapshots are packed on the wire when that saves bytes.
- **Emulators through the Hub.** The Hub finds the mod's shared memory buses
  in the emulator process and relays them through the TCP server or through
  Steam lobbies (public or private).
- **Consoles without a PC.** On Switch and 3DS the mod connects to the server
  by itself: the system keyboard asks for the server address, and a network
  thread keeps the game thread free.
- **Mod settings in the Hub.** A mod embeds a JSON profile describing its
  tabs, switches, sliders, lists and diagnostics (English and French labels);
  the Hub draws them and sends validated commands back.
- **The Hub inside the game.** With ImGui (Switch, 3DS, recompilations), the
  mod draws the same pages in the game, with its own look, plus the
  connection and the chat; a recompiled game or the remote Hub carries its
  session.
- **Persistent settings.** The last server address and the settings a player
  changed are kept in a small key/value file in the game's own save data,
  readable by every version of the mod.
- **PC recompilations.** A toolkit turns a Switch or 3DS mod into a static
  patch that a recompilation project applies before recompiling the game.

## Components

| Component | What it is |
| --- | --- |
| `include/`, `src/` | The SDK: memory buses, configuration, transport, link (Connect button logic), settings, shared helpers |
| `backends/3ds/` | 3DS native backend (keyboard applet, sockets, save data, IPS and ExHeader tools) |
| `backends/switch/` | Switch native backend and module build system, based on exlaunch |
| `backends/recomp/` | Toolkit for recompilation projects (Python) |
| `host/` | Windows/Linux Hub, Launcher, Loopback and relay Server |
| `tools/` | Profile embedding, nameplate font baking, licence copying |
| `licenses/` | Third-party licence texts shipped with the builds |

```
 game + mod ──memory bus── Hub (Windows/Linux) ──┐
 (emulator)                                ├── Server (TCP) or Steam ── other players
 game + mod ──native TCP (console)─────────┘
```

## Getting started (players)

1. Install the mod for your game and platform (each mod provides its own
   package: emulator mod folder, Luma3DS, Atmosphère or recompilation patch).
2. **On an emulator:** keep `Hub.dll`, `RemoteHub.dll`, `Launcher.exe` and
   `steam_api64.dll` together (on Linux `Hub.so`, `RemoteHub.so`, `Launcher`
   and `libsteam_api.so`), start the game, then run `Launcher.exe` and pick the emulator
   process. The Hub detects the mod; its *Diagnostics* tab shows what it
   receives. With **Remote Hub** ticked (`--remote`), the Launcher loads
   `RemoteHub.dll` instead: the Hub without its window, driven from the game's
   own multiplayer menu (server, Steam rooms, invitations). A recompiled game
   starts `RemoteHub.dll` (else `Hub.dll`; on Linux `RemoteHub.so`) itself
   when it lies next to its executable; both export the same entry, so either
   one works under either name.
3. **On a console:** use the mod's *Connect* button in the game menus and type
   the server address (`IPv4:port`).
4. Everyone uses the same server address and room number. The default port
   is **8000/TCP**.

```powershell
.\Launcher.exe --pid 12345
.\Launcher.exe --launch "D:\Emulators\Emulator.exe" -- "D:\Games\Game.rom"
.\Launcher.exe --remote --pid 12345
.\Server.exe --bind 0.0.0.0 --port 8000
```

The Hub keeps its settings in `%LOCALAPPDATA%\ModRelay\Hub.settings.json`
(on Linux `~/.config/ModRelay/Hub.settings.json`). A game's options, and the
player's name when the mod keeps one, stay the game's: the mod saves them with
its saves (`modrelay/settings.h`), and the Hub shows and changes those.
`Loopback.exe` mirrors another player's poses back into the room, which is
handy to test a mod alone (`--headless`, `--room`, `--peer`).

## Building

**Windows tools** (Visual Studio 2022, CMake):

```powershell
cmake -S . -B build/host -G "Visual Studio 17 2022" -A x64
cmake --build build/host --config Release
ctest --test-dir build/host -C Release --output-on-failure
cmake --install build/host --config Release --prefix Release/Win
```

Steam support needs the Steamworks SDK, which is not redistributable:

1. Sign in at https://partner.steamgames.com/downloads with a Steam account
   and accept the Steamworks SDK Access Agreement.
2. Download the Steamworks SDK (ModRelay is built with 1.65).
3. Extract the archive's `sdk` folder to `third_party/steamworks/`, so that
   `third_party/steamworks/public/steam/steam_api.h` and
   `third_party/steamworks/redistributable_bin/win64/steam_api64.dll` exist.
   Or pass `-DSTEAMWORKS_SDK=path` to the first `cmake` command.

CMake finds it there by itself. Without it, the Hub builds without Steam.

**Linux tools** (Launcher, Hub, Loopback and Server; see [Linux instructions](docs/linux.md)):

```sh
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux
ctest --test-dir build/linux --output-on-failure
cmake --install build/linux --prefix Release/Linux
```

**Mods** are built by their own projects with devkitPro: devkitA64 and libnx
for Switch (`backends/switch/make.ps1`), devkitARM and libctru for 3DS.

## Writing a mod

[`docs/sdk.md`](docs/sdk.md) describes the SDK: buses and configuration, the
native transport and the Connect button cycle (`link.h`), the text keyboard,
save-data storage and settings, and the platform notes for Switch and 3DS.
[`backends/recomp/README.md`](backends/recomp/README.md) describes the
recompilation patch format (in French).

The Hub, the Server, Loopback and the mods must be built from the same version
of ModRelay: the wire format is not versioned across releases.

## Security

- The server has **no authentication and no encryption**. Anyone who knows its
  address and a room number can join that room. Run it on a network you trust,
  or share its address only with your players.
- Everything received from the network is treated as untrusted: the transport
  bounds every frame and every packed payload before use, and the SDK helpers
  validate sizes, counts and names. Mods are expected to validate their own
  payloads the same way.
- Steam support uses AppID 480 (Valve's *Spacewar* test application) unless a
  mod's profile declares its own.

## Status

ModRelay is developed alongside its mods and is still evolving: protocols and
APIs can change between versions. Visual validation is done in emulators and
on hardware; the server, buses, relay, link and settings have automated tests.

## License

ModRelay is released under the **MIT License** ([`LICENSE`](LICENSE)), except
`backends/switch`, which contains code from exlaunch and
Atmosphère and is distributed under the **GNU GPL v2**
([`backends/switch/LICENSE`](backends/switch/LICENSE)); Switch modules built
with it are covered by the GPL v2 as well. Third-party components and their
licences are listed in [`licenses/README.md`](licenses/README.md); each build
output receives the licences that apply to it.

## Disclaimer

ModRelay is an independent project. It is not affiliated with, endorsed by or
sponsored by Nintendo or Valve. Nintendo 3DS, Nintendo Switch and Steam are
trademarks of their respective owners. This repository contains no game code
or game assets: mods are applied to games that players own, and their builds
check that the game version matches.
