# Licences

Licence texts of the third-party components shipped with ModRelay and the
mods. Each output (the Hub Release, a mod's dist) holds a `licenses/` folder
with only the files that concern it.

| File | Component | Shipped in |
| --- | --- | --- |
| `Cinzel-OFL-1.1.txt` | Cinzel font | Hub, Loopback |
| `Manrope-OFL-1.1.txt` | Manrope font | Hub, Loopback; nickname atlas of 3DS mods |
| `DearImGui-MIT.txt` | Dear ImGui | Hub, Loopback; Switch mods built with `MODRELAY_IMGUI`; 3DS mods |
| `utf8proc.md` | utf8proc | Hub, Loopback |
| `nlohmann-json-MIT.txt` | JSON for Modern C++ | Hub |
| `Steamworks.txt` | `steam_api64.dll`, `libsteam_api.so` (Valve) | Windows and Linux Releases |
| `libctru-zlib.txt` | libctru | 3DS mods |
| `exlaunch-GPL-2.0.txt` | exlaunch (`backends/switch`) | Switch mods |
| `Atmosphere-NOTICE.txt` | Atmosphère (files of `backends/switch/source` marked "Atmosphère-NX", GPL-2.0) | Switch mods |
| `libnx-ISC.txt` | libnx (`backends/switch/source/lib/nx`, and the library linked with the native network transport) | Switch mods |
| `And64InlineHook-MIT.txt` | And64InlineHook (`backends/switch/source/lib/hook/nx64/hook_impl.cpp`) | Switch mods |
| `rtld-ISC.txt` | rtld (`backends/switch/source/rtld`) | Switch mods |
| `nvn-headers-MIT.txt` | NVN declarations (`third_party/nvn/nvn.h`) | Switch mods built with `MODRELAY_IMGUI` |

`tools/licenses.py` copies a selection of these files into an output.
