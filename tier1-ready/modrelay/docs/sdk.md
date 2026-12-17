# ModRelay SDK

This page is for mod authors. It describes what a game mod links from
`include/` and `src/`, and what each platform backend adds.

## Memory buses and configuration

A mod exposes three kinds of shared memory to the Hub:

- **Message buses** (`memory_bus.h`): a lane per data stream. Mailbox 0 is
  written by the game, mailboxes 1 to 3 by the Hub, one per remote player.
  Each mailbox is a sequence-locked latest-value slot: odd while being written,
  even when complete. The payload format belongs to the mod.
- **The JSON profile** (`profile.h`, `tools/embed_profile.py`), embedded in the
  module and read-only for the Hub. It declares tabs, sections, sub-tabs,
  lists, switches, choices, sliders and diagnostics, with English and French
  labels.
- **The configuration bus** (`config.h`): the mod publishes each setting's
  applied value; the Hub writes requests into a separate, write-only command
  area. The game validates each request and publishes the value it applied.

Shared keys of the Hub–mod contract live in `config.h`: `MR_SESSION_KEY`,
`MR_NICKNAME_KEY`, `MR_GAME_COMPATIBLE_KEY`, `MR_POSE_VALID_KEY`.
`tools/contract_keys.py` reads them for scripts.

## Native network transport

The memory buses are always active. The native TCP transport (`transport.h`)
joins the same server and rooms as the Hub and carries the same lanes, message
kinds and payloads, so a mod works the same through the Hub or on its own.

1. Initialise the message buses, then an `mr_transport` session with the
   platform driver. Give it two separate buffers of at least
   `MR_RELAY_HEADER_SIZE + capacity` bytes, where `capacity` covers the
   largest lane.
2. Bind every lane with `mr_transport_bind` or `mr_transport_bind_lanes`. Each
   lane needs a local, 4-byte aligned area of `MR_BUS_BYTES(lane capacity)`.
   In C, use `mr_transport_send` and `mr_transport_receive`: they work in both
   modes (memory and network).
3. Ask for the server address with `mr_open_connection_keyboard` from the
   thread the backend expects.
4. On the thread that owns the session, call `mr_transport_connect` with the
   address and a room number, then `mr_transport_poll` regularly. The mode
   becomes `MR_TRANSPORT_NETWORK` once the server answers. An error, or
   `mr_transport_set_mode(session, MR_TRANSPORT_MEMORY)`, returns to the
   memory buses. `session.self` and `session.peers` tell who is present.
5. The owner thread may differ from the game thread; the game thread then only
   sends, receives and reads `mode`, `self` and `peers`.

Each poll sends everything queued in one write and reads what is available in
one read. Snapshots travel packed when that is smaller (`MR_RELAY_PACKED` in
`relay_protocol.h`). A platform driver can set `send_interval_ms` to space out
the updates of a lane.

## The Connect button: `link.h`

`mr_link` implements a Connect/Disconnect button on top of the transport:
keyboard request, connection, disconnection, priority to a Hub session,
resending the last pose while the game is suspended (HOME menu) and a clean
shutdown.

- The game calls `mr_link_toggle` from its button, `mr_link_frame` every
  frame, and `mr_link_keyboard` when `mr_link_keyboard_due` says so, wrapped in
  its own graphics calls if the applet needs them.
- A press while connected disconnects. Otherwise it drops any attempt still
  under way and asks for an address right away.
- The thread that owns the transport calls `mr_link_poll`.
- **3DS:** `mr_3ds_link_start` creates that thread (`backends/3ds/link_thread.c`)
  and `mr_3ds_link_close` closes the session before the process ends.
- **Switch:** `mr_switch_link_update`, called every frame from the game thread,
  runs the keyboard, starts the network thread on its first call and returns
  an error code to display (0 otherwise). A session that reached the server
  and then ended reports no error.

## Text keyboard: `mr_text_prompt`

`mr_switch_text_keyboard` and `mr_3ds_text_keyboard` open the system keyboard
for one line of UTF-8 text (`MR_TEXT_PROMPT_MAX` characters at most), from the
game thread. The mod gives a title, an initial text and optionally an `accept`
function: a refused text reopens the keyboard with `retry_title`. The server
address keyboard is one such prompt. `text.h` converts between UTF-8 and
UTF-16.

## The Hub's pages: `ui/document.hpp` and `ui/options.hpp`

Every Hub draws the options a mod describes in the `tabs` of its `mod.json`
the same way. The Hub DLL reads that profile from the game's memory; a Hub
drawn in the game will read it in place through the SDK.

- `ui::Document` parses the profile once, into nodes and string memory the
  caller gives (no allocation), and `ui::Ref` reads it. A missing or mistyped
  value gives the fallback the reader names, as the profile format expects.
- `ui::OptionsView` walks a list of controls (switch, slider, select, input,
  button, readout, checklist, section, separator, nested tabs). It applies their
  `visibleIf` and `enabledIf` rules, defaults, slider steps and checklist
  searches.
- A `ui::Backend` gives and changes the values. The Hub DLL goes through the
  configuration bus.
- A `ui::Style` draws everything, layout included: the frame around the pages
  (`frame`, with the navigation and the header), then each control. The Hub DLL's
  look is `HubStyle` (`host/ui/hub_style.cpp`). A game gives its Hub its own
  style.

`host/tests/ui_options.cpp` checks the reader against nlohmann::json and the
view against a style that records its calls.

## The game's Hub, chat and name: `ui/game_hub.hpp`, `chat.h`, `nickname.h`

`ui::game_hub` is the Hub drawn in the game. It shows the same pages as the Hub
DLL, with the game's style, plus a Connexion page (address, room, name) and a
Tchat page. Its changes go through `mr_option_set`; the mod takes them with
`mr_option_take` where it takes the Hub DLL's requests. A mod written in C
starts it with `mr_game_hub_start` (`ui/game_hub.h`), giving its C++ style as
a pointer.

A game's style only draws: `ui/game_style.hpp` gives what every style does
the same way. Left and right of the D-pad change the chosen control's value
(`pad_direction`, `toggle`, `slider`, `select`; the sticks never do: the left
one scrolls and turns the pages, the right one is the mouse in a recompiled
game), nested pages keep their
chosen page (`Pages`), and the Hub's own words follow its language
(`value_text`, `on_text`, `page_about`, `game_hub::tr`).

The chat is one block in the game's memory, `mr_chat`, filled by whoever
carries the session, so consoles and PCs talk to each other the same way:

- **The native transport**, bound with `mr_transport_bind_chat`, sends what the
  game queued and adds the lines it sends and receives. On the wire a line is a
  `MR_RELAY_CHAT_KIND` frame of UTF-8 text, as the Hub DLL sends it, and names
  come from `MR_RELAY_PROFILE_KIND` frames.
- **The Hub DLL**, during its session, finds the block (the mod defines
  `MR_CHAT_KEY` in its bus, so the Hub waits for it), sends what the game queued
  as its own messages and adds every line of its chat to the game's.

`mr_chat_init` defines `MR_CHAT_KEY`, so it runs before `mr_config_seal`. The
transport part is built with `MODRELAY_CHAT` (Switch builds with the system
services, recompiled ones included, and the 3DS mods).

The player's name is `MR_CUSTOM_NICKNAME_KEY` (`mr_profile_define_custom`),
empty for the console account's. On Switch, `mr_switch_publish_nickname` takes
a new choice and publishes the name in use in `MR_SYSTEM_NICKNAME_KEY`, which
the transport announces and the Hub DLL reads. Both are saved like the other
settings.

The message and the name are typed on the system keyboard: the game's Hub asks
for it, and `game_hub::update()` runs it on the game thread.

## Save data: `storage.h` and `settings.h`

`mr_storage_driver` reads and replaces a small file at the root of the game's
save data, then commits it. Consoles, emulators and recompilations run the
same code, so the file lands next to the game's saves on every platform.

- **Switch:** `mr_switch_storage_driver("save")` uses `nn::fs` on the save
  data the game mounted under that name. Reads report
  `MR_STORAGE_UNAVAILABLE` until it is mounted. `nn::fs` failures return to
  the mod instead of aborting the game. Check the mount name in the game's
  code: some games use another one (`nand`, for example).
- **3DS:** `mr_3ds_storage_driver()` goes through `fs:USER` and the title's
  save archive (`backends/3ds/storage.c`). Some games format that archive with
  no room for an extra file; the write then fails and creates nothing.

`mr_settings` (`src/settings.c`) keeps the last server address, the room, and
every setting the mod accepted from a command or from the game's Hub, except
`MR_SESSION_KEY` and actions.
At start-up the values come back as commands, which the mod validates like the
Hub's. The file is a list of key/value entries read the same way by every
version of a mod: a key the mod defines with the same type is applied, any
other entry is skipped, and a setting without an entry keeps its default. A
damaged file leaves every default. The file is written once values have been
stable for a second (`MR_SETTINGS_QUIET_FRAMES`), never before it was read.

Fill `storage`, `name` and `config`, call `mr_settings_bind_link` after
`mr_link_init`, then `mr_settings_update` every frame from the game thread.

## Shared helpers

- `players.h`: number of remote players (`MR_BUS_PEERS`).
- `transport.h`: `mr_transport_bind_lanes` binds every lane from one reserve.
- `draw_distance.h`: draw-distance setting, from the configuration bus to the
  render hooks.
- `matrix_blend.h`: 3×4 matrix interpolation (rotation, scale, translation)
  with two fallbacks for matrices that do not decompose.
- `playout.h` and `pose_playout.hpp`: playout queue and delay for received
  poses; the game stores and blends its own samples.
- `pose_codec.hpp` (Switch): wire format of a pose; the game describes its
  models (`Codec::model`) and their validation (`Codec::valid`).
- `nameplate.h` and `assets/nameplate_font.S`: player-name meshes built from a
  baked Manrope atlas (`tools/bake_nameplate_font.py`).
- `connection_labels.h`, `pica_texture.h`: Connect/Disconnect labels as 4-bit
  masks, and 3DS texture helpers to paint them into menu textures.
- `words.h`, `scene.h`, `diagnostics.hpp`: word copies, resource-name and scene
  identifiers, common Hub diagnostics.
- `resend.h`: a large, rarely changing part of a snapshot sent only after it
  changes and once in a while (`mr_resend_due`), recognised by its hash
  (`mr_hash_words`).

## Platform notes

### Switch

- Add `MODRELAY_NATIVE_TRANSPORT := 1` to the module configuration to link the
  native backend and libnx, and get the driver with
  `mr_switch_transport_driver()`. It also brings the system services
  (`backends/switch/system`: save data, keyboard; `src/settings.c`).
- The recompilation variant (`make.ps1 -Recomp`) never has the native
  transport: `MODRELAY_NATIVE_TRANSPORT` is not defined there and the mod
  talks to the Hub through its memory buses only. It keeps the system
  services; guard the transport, the link and the Connect button with
  `#ifdef MODRELAY_NATIVE_TRANSPORT`.
- The backend calls the SDK the game already loaded (sockets, keyboard,
  `nn::fs`), from a game thread the SDK initialised. The keyboard applet needs
  a title in the foreground; the title needs access to `appletOE` and `bsd:u`.
- `make.ps1` builds a module with devkitPro from PowerShell (`-Dist`,
  `-BuildDir` and `-Defines` let a mod build several variants side by side),
  `check-main.ps1` checks the game's Build ID, `verify.ps1` checks the module
  and writes `build-manifest.json`, and `recomp.ps1` builds the recompilation
  patch and checks every hook in Unicorn.

### 3DS

- Compile `src/transport.c` and `backends/3ds/native.c` with
  `MODRELAY_FREESTANDING_C`, and link libctru and libgcc.
- Keep `mr_3ds_native` zero-initialised in the mod's working memory and get the
  driver with `mr_3ds_transport_driver(&native)`. Provide an aligned, reserved
  address for the keyboard page (4 KiB) and one for the SOC context (1 MiB),
  the address of the game's APT event handle and a pointer to the
  `keyboard_active` flag. The game's own APT dispatcher hook must leave the
  keyboard parameters to ModRelay while that flag is set. These addresses
  depend on the game and its version.
- The ExHeader must allow `APT:U`, `soc:U` and the memory-management SVCs the
  backend uses. Every `soc:U` call blocks its thread for a few milliseconds on
  hardware: run the session on its own thread.
- `backends/3ds/patch.py` (IPS), `exheader.py` (ExHeader and Luma3DS package),
  `luma.S` (code made executable at start-up under Luma3DS), `startup.c`
  (game-version check before the game starts) and `mr_3ds_flush_data_cache`
  (painted textures visible to the GPU).

### Recompilation

`backends/recomp` turns a built mod into a patch applied to the player's game
files before recompilation. Its README describes the patch format and what a
recompilation project must provide.
