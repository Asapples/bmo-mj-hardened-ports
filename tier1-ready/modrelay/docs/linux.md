# ModRelay for Linux

The x86-64 package in `Release/Linux` contains `Launcher`, `Hub.so`, `RemoteHub.so`,
`Loopback`, `Server`, the Steam redistributable `libsteam_api.so`, and licences.
Keep these files together. The build targets Ubuntu 22.04 / glibc 2.35 or
newer. A desktop session with SDL2 and OpenGL 3.0 is required for the windows.

On Debian/Ubuntu, runtime dependencies are:

```sh
sudo apt install libsdl2-2.0-0 libsdl2-image-2.0-0 libopengl0 libgl1
```

## Start a game

Run `./Launcher` to choose a running emulator or enter the path to its native
Linux executable. To pass game arguments exactly, launch from a terminal:

```sh
./Launcher --launch /path/to/citra-qt -- "/path/to/My game.3ds"
./Launcher --launch /path/to/Ryujinx -- "/path/to/My game.nsp"
./Launcher --pid 12345
./Launcher --remote --pid 12345
./Launcher --list
./Server --bind 0.0.0.0 --port 8000
./Loopback
```

The Hub has the same connection, chat, diagnostics and appearance pages as
Windows. Additional pages come from the JSON embedded in the running mod.
The three buses and the TCP/Steam payloads are unchanged. The graphical
Loopback discovers the available players after connecting; it requires no
per-game configuration. `--headless`, `--room`, `--peer` and `--frozen` remain
available for scripted tests.

With `--remote` (or *Remote Hub* ticked in the picker) the Launcher loads
`RemoteHub.so`: the Hub without its window, driven from the game's own
multiplayer menu, until the emulator ends. From the picker, the Launcher's
window stays open and says so; closing it stops the remote Hub.
A recompiled game built with a ModRelay mod loads `RemoteHub.so` by itself
when it lies next to its executable: no Launcher is needed then.

Linux loads `Hub.so` into the Launcher, which opens the Hub window and reads
or writes the selected emulator using `process_vm_readv` / `process_vm_writev`.
No code is injected into the emulator. The Launcher remains the parent of an
emulator it starts, allowing normal Linux Yama memory-access checks to pass
without changing system-wide permissions. Attaching to an independently
started process with `--pid` or the picker depends on that process's ptrace
permissions. If Linux denies access, close the emulator and start it with
`Launcher --launch`. Do not run an emulator or the Hub as root for this.

The process identity is pinned using a pidfd where available, with a start-time
fallback; an exited emulator's PID cannot silently redirect bus writes into
an unrelated process. A game reload in the same emulator triggers discovery
again. Closing the Hub leaves the emulator running.

Flatpak/container sandboxing and wrappers which start the actual emulator in
another process can require selecting that actual process and granting the
appropriate sandbox access. The validated launch path is a native executable.

Settings are stored in `$XDG_CONFIG_HOME/ModRelay/Hub.settings.json`, or
`~/.config/ModRelay/Hub.settings.json` when XDG_CONFIG_HOME is unset.

Steam support is compiled in the supplied build. The Linux Steam client must
be running and signed in. Automated validation covers loading the Steam-linked
Hub; a live Steam lobby between accounts has not been tested in WSL.

## Build

```sh
sudo apt install build-essential cmake pkg-config python3 libsdl2-dev libsdl2-image-dev libgl-dev
# Optional graphical tests, isolated from the user's desktop:
sudo apt install xvfb python3-pil
sh update-release.sh
```

Use the complete Steamworks SDK in `third_party/steamworks`, including
`redistributable_bin/linux64/libsteam_api.so`; Windows-only redistributables
are insufficient. CMake selects `linuxarm64` for an ARM64 source build, which
also needs that matching SDK redistributable. To build without Steam:

```sh
sh update-release.sh -DSTEAMWORKS_SDK=
```

The Linux Steam redistributable used here is the one of Steamworks SDK 1.65.
SHA-256: `eb2dd015b84177cf4f4326fe578aab375fd8931bbbd719c7492420d9777007fe`.
Valve's redistribution terms apply; the SDK itself is not included in this
repository. Obtain the full SDK from Valve for source builds.

Tests cover the three buses in a separate native process, read-only JSON,
configuration commands and acknowledgements, reloads, process exit, TCP
relay between Hub fixtures, mixed-game Loopback discovery and replay, and
SDL/OpenGL rendering/shutdown of Launcher, Hub and Loopback. The UI tests
also check argument forwarding (spaces and literal shell characters) and
failure messages for invalid process IDs and nonexistent executables.
These are native fixtures, not a validation inside a Linux game emulator.
