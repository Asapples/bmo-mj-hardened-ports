# Changelog

## 0.5.18

### Added
- **Older CPUs** (Intel Sandy Bridge / Ivy Bridge, AMD FX, CPUs without AVX2): the build now checks the CPU of the PC
  it runs on and makes an x86-64-v2 build when it lacks AVX2, instead of a game that refuses to start. It runs slower
  than the AVX2 build. `tools/build.py --cpu v2|v3` forces one.

## 0.5.17

### Changed
- **Cheats apart from mods**: your own cheat files now go in a `cheats` folder next to the game, any name and as many
  as you like; they show in F1 > Cheats only, no longer in the Mods tab. **F1 > Cheats > Add a cheat file** asks a
  name, makes the file and opens the folder. The Cheats tab tells the game's built-in cheats from the ones you added.
  On update, a mod that held only a cheat file moves there by itself (`cheats/<mod name>.txt`), its cheats' switches
  kept. Mods with cheats among other files work as before.

### Fixed
- **Typing in the F1 menu**: text boxes (the new cheat file's name, the amiibo folder) did not take typed letters.

## 0.5.16

### Added
- **Button layout** (#52): F1 > Controls > Button layout picks which button confirms. Xbox and PlayStation put A on
  the bottom button (A / cross confirms, B / circle goes back); Nintendo keeps it on the right, as on the Switch
  (the default); Automatic picks from the controller. `pad_layout` in settings.ini is no longer reset to Nintendo.
- **32:10 screens** (#7): 3840x1200 and 5120x1600 in F1 > Display > Game resolution.

### Fixed
- **Ultrawide subtitles** (#7): in cutscenes the subtitles' dark shadow stretched into two bands on either side of the
  text on a screen wider than 16:9. It now has the same size as at 16:9.
- **Ultrawide menus** (#7): the camp's Battles and Installations tabs and the character select showed a second copy
  of their list at the far left; the Installations map showed its own edge at the far left and battle icons in the
  black side areas, and the character select's stats boxes ran past the blue background. They now stop at the 16:9
  area's edge, as the screen's edge cuts them at 16:9.
- **Cloud saves between PCs** (#51): each install named its save folder after its own random ID (account.uid), so a
  save copied from another install (RecompLauncher's cloud saves, or by hand) stayed in a folder this install never
  opened. Every install now uses the same folder name: a copied save loads as it is. The first start renames the
  install's save folder once. RecompLauncher also backs up the Steam Deck / Linux save folder, and no longer
  settings.ini (each PC keeps its own settings).
- **Ultrawide HUD after the Loot tab** (#49): when the pause menu closed after the Loot tab, the leader's portrait
  and the gauge under the hearts showed at the 16:9 area's edge for a moment, then jumped to the screen's edge. They
  now stay at the screen's edge.
- **Setup stuck on "unable to lock database"** (#50, #53): a stuck pacman of another MSYS2 (C:\msys64) kept the
  setup's own MSYS2 locked. Only a pacman of the setup's own MSYS2 counts now, as MSYS2 itself lists it, and the log
  says when the lock has to stay.
- **Crackling sound**: on Windows the sound crackled when the game hitched in busy scenes, and on some Bluetooth
  headphones. The sound now keeps 60 ms queued (was 20 ms). `audio_prefill_ms` in settings.ini still sets it.

## 0.5.15

### Fixed
- **Ultrawide HUD after the Loot tab** (#49): on a screen wider than 16:9, after the pause menu's Loot tab the
  leader's portrait and the gauge under the hearts moved back to the 16:9 area. They now go back to the screen's edge.

## 0.5.14

### Added
- **Keyboard icons**: while you play with the keyboard and mouse, the button icons show the keys (default keys;
  the sticks show the movement keys and the mouse). The gamepad's icons come back as soon as it is used, and stay
  for a button whose shown key you rebound. F1 > Controls > Keyboard icons turns it off.

### Fixed
- **Mouse camera**: a slow mouse did not turn the camera and a fast one jumped to half speed; it now turns smoothly.
- **Ultrawide hearts** (#49): on a screen wider than 16:9 the hearts stayed at the edge of the 16:9 area while the
  rest of the HUD went to the screen's edge. They now sit at the edge, above the special gauge.

## 0.5.13

### Fixed
- **Infinite Rupees crash** (#47): the built-in cheat wrote to a fixed memory address that did not hold the
  rupees, and on some PCs it crashed the game. It now finds the real rupee count and sets it to 9,999,999.

## 0.5.12

### Added
- **Built-in cheats** (#47): F1 > Mods has a "Built-in" group with the game's own cheats: Infinite Rupees,
  Infinite Health, Full Special Gauge and Instant Sheikah Runes. No cheat file needed.

### Fixed
- **F1 menu in Chinese** (#46): the menu now draws with the Chinese font first (no more mixed Japanese glyphs or
  "??"), and lines break properly between Chinese characters.
- **Setup stuck at step 3** on a PC without MSYS2: it waited forever after "MSYS2 is now ready to use".
- **CPUs without AVX2** (Intel before Haswell, AMD FX): the game closed at once with no message. It now says that
  the CPU is not supported.

## 0.5.11

### Fixed
- **RecompLauncher**: since 0.5.9 the launcher could not use this project's file (Play named no program for Linux),
  so Easy Setup was off. Play has a Linux entry again.

## 0.5.10

### Changed
- **RecompLauncher**: the launcher now checks that the folder you pick holds Age of Calamity (by its title ID), so
  the game page shows Verified Copies.

## 0.5.9

### Fixed
- **Updates through RecompLauncher**: after an update, Play still started the old version until the setup was run
  by hand. Play now goes through the setup, which updates the game first when its version changed, then starts it.

## 0.5.8

### Fixed
- **Updrafts above 30 fps**: at 60 the wind did not carry you far enough (Impa fell short), above 60 it lifted you
  forever. The arc from the top of an updraft is now the same at every frame rate.

## 0.5.7

### Fixed
- **Wrong letters on the wheel held with R1, and on the HUD's A and B prompts, with remapped buttons**: they showed the
  default layout while the rest of the game showed your own. They now follow your buttons like every other prompt.

## 0.5.6

### Added
- **Xbox and PlayStation icons in more places**: the rune wheel shown while a button is held, the special attack icon
  at the top left, the tabs, the L/R hints and the + button of the HUD now follow the button prompts setting.

### Changed
- **Settings that apply at once**: the button prompts and soft shadows change in game, without a restart. DLAA and
  contact shadows do too when they were on at start.
- **Setup**: the window fits the screen and scrolls when it is taller (long DLC lists), and the Update page is
  clearer: the PC choice is locked, and a note says what ticking the Steam Deck does.

### Fixed
- **Button prompts changed in a mission kept some old icons** (L1 and R1 menus, settings menu): every button texture
  already shown is now redrawn with the new buttons.

## 0.5.5

### Added
- **Field of view**: F1 > Game > Field of view, from 70 to 150 %. It changes the battle camera only; menus and
  cutscenes keep their own view.
- **Discord status**: while Discord is open, your profile shows that you are playing, for how long, with buttons to
  the project and its Discord server. Switch it off in F1 > Advanced > Discord status.

### Fixed
- **FOV mods made the game crash when entering a stage**: ExeFS patches that put their code in the game's read-only
  data (as the pchtxt FOV mod for 1.3.0 does) now work.
- **The setup held the CPU at 100 %**: the build and the shader preparation now run at a lower priority on three
  quarters of the cores, so the PC stays usable.

## 0.5.4

### Fixed
- **16:10 camp map frame** (#44): the blue glow of the frame's corners stayed at the 16:9 top and bottom edges, away
  from the corners. It now sits behind them, as at 16:9.

## 0.5.3

### Fixed
- **16:10 Loot tab**: the grid of the pause menu's Loot tab sat too low and its last row was cut. It is back in place,
  four full rows.
- **Ultrawide camp map** (#7): the two columns of blue Sheikah text stayed at the 16:9 edges, over the map. They now
  sit at the screen's edges.
- **Ultrawide camp map frame** (#7): the blue glow behind the frame's corners stretched far toward the centre, and the
  vertical blue lines in the side bars were spread twice as wide at 32:9. The glow now sits behind its corners as
  at 16:9, and the lines keep their spacing.

## 0.5.2

Thanks to lustrousdragon for testing every ultrawide build at 32:9 and sending screenshots each time: most of the
ultrawide fixes since 0.3.8 come from those reports (#7).

### Fixed
- **Ultrawide results screen** (#7): at 32:9 a second copy of the EX challenge list showed on the left, and the
  leader's pill stayed far to the left of the rest. The list now shows once, the pill sits under the weapons won, and
  the rupees and Victory stay at the right edge.
- **Ultrawide menus** (#7): the Options menu's column, the mission preparation's Buy button and the results screen's
  lists no longer go to the side or off screen. Only the battle HUD moves to the screen's edges.
- **16:10 special attacks**: the dark bands of a special attack now reach the top and bottom of the screen instead of
  stopping at the 16:9 edges.
- **A mod switched off in F1 > Mods kept its code cheats on**: they now go off with the mod.

### Known issues
- **16:10 Loot tab**: in the pause menu's Loot tab the grid sits too low and its last row is cut.

## 0.5.1

### Added
- **The F1 menu in 15 languages**: English, French, German, Spanish, Italian, Dutch, Polish, Brazilian Portuguese,
  Turkish, Indonesian, Vietnamese, Russian, Japanese, Korean, and Simplified (#32) and Traditional Chinese. F1 >
  Language > Menu language, or Automatic to follow the system. Japanese, Korean and Chinese use the system's font
  (Yu Gothic, Malgun Gothic, Microsoft YaHei / JhengHei on Windows, Noto CJK on Linux); without one the menu stays in
  English. The software keyboard (naming the horse) also has Polish, Turkish, Indonesian, Vietnamese and Brazilian
  Portuguese texts.
- **Brazilian Portuguese game text through the Triforce Heroes fan translation**: put their mod (Emulador version)
  in `mods/` and choose F1 > Language > Game language > Português (Brasil) · mod: the mod is switched on, and a new
  save starts in English, the language the translation replaces (with a save, set the game's own Text language to
  English). Choosing another language switches the mod off. The port does not ship the translation; the README links
  to it.
- **F1 > Language > Game language says what it does**: it is the language a new save starts with. The game keeps the
  text and voice language in the save, so with a save it is changed in the game's own Settings.

### Fixed
- **The cursor of the Royal Ancient Lab's research tree ran too fast above 30 fps** (Facilities): it moved once per
  frame, 4 times as fast at 120 fps. It now keeps the game's speed at every frame rate, like the world map's cursor.

## 0.5.0

### Added
- **Anonymous player count** (F1 > Advanced > Share info, on by default): every 5 minutes the game sends a
  number drawn at each start, its system, version, average fps, resolution and render scale; the server adds the
  country and keeps no address. It shows me how the game runs on players' PCs. No name, no account, no file.
- **Frame generation** (F1 > Display > Frame generation, off by default): AMD FSR 3 makes a picture between each two
  frames while the game runs at 60, for PCs that cannot go much above 60. A native high frame rate stays smoother
  and more responsive where the PC can run it. Off with DLAA, HDR or a frame limit of 60 or less.
- **A shortcut to the game at the top of the install folder**, next to the Start Menu one: the game itself is in
  `dist\AgeOfCalamityRecomp`.

### Fixed
- **Update from 0.3.x stopped at "could not rename the game folder"** (#39): when another program holds a file in
  `dist/windows` (an Explorer window, an antivirus), the setup now tries again for a few seconds, then copies the saves,
  settings and mods into `dist/AgeOfCalamityRecomp` and goes on. The old folder is deleted by itself once the game
  has run from the new one.
- **Cheats that write a fixed address did nothing** (#15): the game was given 96 MiB more memory than on the Switch,
  so all its data sat 96 MiB further and those cheats wrote to an unused place. It now gets the Switch's amount:
  rupees, power, materials, Korok seeds and the rest work again, at every resolution.
- **The setup remembers where the game is installed** (#38): it opens on the folder of the last build instead of the
  default one in AppData.
- **Stutters in big battles**: a frame of 40-70 ms came every few seconds when many enemies were on screen. A write
  to graphics memory the game had not touched for a while waited for a Windows memory query that other threads kept
  busy; that query is skipped now. The replayed big battle went from 2-6 such frames to none.

## 0.4.0

### Added
- **Code cheats** (#34): Atmosphere cheats that change the game's code are built into the game by the setup and switch
  on and off in F1 > Cheats like the others. Adding or changing a cheat file makes the game rebuild itself once at its
  next start (the setup opens, builds, and starts the game again). The cheat VM also runs the C0-C3 opcodes.
- **ExeFS patch mods**: `.ips` (IPS, IPS32) and `.pchtxt` patches for the game's main work, code patches and writes into
  the game's data alike. Where two mods patch the same code, the one higher in F1 > Mods runs. A write into the
  game's constants is refused only where the lifted code took them in (jump tables); the Mods tab says so.

### Changed
- **The game folders carry the game's name**: `dist/AgeOfCalamityRecomp` (was `dist/windows`) and
  `dist/AgeOfCalamityRecomp-SteamDeck` (was `dist/steamdeck`). An Update renames the old folder, saves and settings
  included; shortcuts made by the setup point to the new one after an Update from the setup window.

### Fixed
- **Mods in the Atmosphere layout** (`atmosphere/contents/01002B00111A2000/...`) were not found.
- **Cheats with nested conditions** ran the code of a failed outer condition.
- **Missions that stalled above 60 fps** (#35): the mission scripts' timers could stop counting for good above 60 fps,
  so enemies (the Fire Wizzrobe, the moblins) and tutorials of the first mission never came. They count again.
- **16:10 camp map and HUD** (#31): the camp map's frame and the HUD's top and bottom rows reach the screen's edges.
- **Big battles above 60 fps**: the game no longer makes more updates than it shows pictures in heavy frames, which
  could lock big battles at 30 fps for seconds at 144.

## 0.3.12

### Added
- **16:10 screens** (#31): 1920x1200 and 2560x1600 in the game resolution list. The 3D view keeps the 16:9 width and
  shows more above and below, the UI stays 1920x1080 in the middle; movies and facility pictures keep 16:9 with
  blurred bands above and below.

### Fixed
- **Endless loads and missions that never started or ended above 60 fps**: the camera timelines (Link's paraglider
  take-off at a mission's start, among others) could miss their keys when several ran at once, and the game waited
  forever. The take-off plays again.
- **Ultrawide cutscene subtitles** (#7): the subtitles and the speaker's name are no longer stretched across the
  screen.
- **Battle map cursor speed** (#26): the cursor of the map opened in a battle moved twice as fast at 60 fps (and more
  above); it now moves at the same speed at every frame rate.

### Known issues
- **Elemental rods**: the target circle moves faster above 30 fps.
- **Link's blue warp-out**: in cutscenes where a character vanishes in blue, Link lacks the rising threads the others
  have.
- **Ultrawide camp map**: the area names near the sides of the screen stop at the 16:9 edges.

## 0.3.11

### Changed
- **Ultrawide facility pictures and movies** (#7): the facilities' background pictures (training ground, blacksmith,
  laboratory...) keep their 16:9 shape instead of being stretched, and they and the movies get a blurred, darker copy
  of themselves on the sides instead of black bars.
- **No logo jingle at launch**: the screen stays black for a moment and the title screen comes.

### Fixed
- **Ultrawide names and gauges over units** (#7): at 21:9 and 32:9 a unit's name and gauges moved by half the screen
  to one side once it had been far from the centre, and the target dot of a far enemy kept to the 16:9 width; they now
  stay over their unit.
- **Ultrawide item pick-up notifications** (#7) sit in their corner of the screen.
- **F9 made Link fidget and the game run at 30 fps** (a debug key left in): removed, F9 is free for screen recording.

### Known issues
- **Ultrawide camp map**: the area names near the sides of the screen stop at the 16:9 edges.

## 0.3.10

### Changed
- **No logo pictures at launch**: the publisher and studio logos (not made for wide screens) are no longer shown; the
  screen stays black while the second one's jingle plays, then the title screen comes.
- **Ultrawide HUD at the screen edges** (#7): at 21:9 and 32:9 the battle HUD sits against the sides of the screen as
  on a 16:9 one (hearts in the top left corner, ally portraits and dialogue box on the left, minimap in the bottom
  right), the title screen's menu and logo on the right edge, and the camp map's frame around the whole screen. Menus
  stay centred.

### Fixed
- **DLAA / DLSS stutters in battle**: each step of the game's dynamic resolution made DLSS build itself again (about
  60 ms each, a stutter every time). With NVIDIA DLSS on, the game's dynamic resolution is now off (the scene keeps its
  full size).
- **Controller not answering** when it shows up twice (a virtual copy from Steam Input or a remapping tool): player 1
  read the copy that never moves. Until player 1's controller is used, the first one that is becomes player 1's.
- **Ultrawide markers over units** (#7): an enemy's name, health bar and weak point gauge, and an ally's name, sat at
  half their distance from the centre of the screen at 21:9 and 32:9; they are now over the unit.
- **Setup: "nca out of bounds"** (#28) when the game folder also holds other games: a package the keys cannot read is
  now skipped instead of stopping the check.
- **Setup: "unable to lock database"** (#29) on every try after a build tools install was closed while downloading:
  the setup now stops the leftover package manager of its own MSYS2 copy.

## 0.3.9

### Added
- **Game's own dead zone** (Controls tab of the F1 menu): the original game ignores a stick tilted less than about half
  way, whatever the dead zone set in the menu, so walking slowly or steering finely was impossible. Turn it off to have
  the slightest tilt past your own dead zone move Link and the camera. On by default, as in the original game.
- **Controller disconnected**: when the gamepad of player 1 is lost, the game pauses with a notice and resumes once a
  gamepad is back (or a key is pressed), as on the Switch.
- 5120x1440 in the resolution list.

### Fixed
- **Flurry Rush pausing at 60 fps** (#20): after two or three blows, Link hung in slow motion for almost two seconds
  before the rest of the rush. A hit's short stop now lasts as long as at 30 fps, at every frame rate.
- **Ultrawide** (#7, #22): videos keep their 16:9 picture with bars at the sides instead of being stretched; the unit
  markers line up with the units; the haze of the title screen reaches the edges.
- **FXAA** now works at every output size and render scale (it only worked at 1080p with the scale at 100 %). It is
  greyed out in the menu while DLSS or FSR 3.1 is on, which already smooth the edges.
- **Sound crackling on loud moments** (#13): the mix, folded from 5.1 to stereo, could clip at full volume. A limiter
  now keeps it just under full scale.

## 0.3.8

### Added
- **Ultrawide screens** (#7): at 21:9 (2560x1080, 3440x1440, 3840x1600) and 32:9 (3840x1080) the 3D view widens to
  the whole screen instead of being stretched, and the HUD and menus keep their shape, centred as on a 16:9 screen.
  The new sizes are in the resolution list. Screens narrower than 16:9 (16:10, such as 1920x1200) show the game at
  16:9 with bars above and below instead of cutting its sides. This is new: reports from players with such a screen
  are welcome.

### Fixed
- A rare crash while loading, in the update of a unit's marker.

## 0.3.7

### Fixed
- **Sound turning metallic after a while** (#18, #13; Linux and Steam Deck, after 5 to 25 minutes): once the sound card
  had run a little ahead of the PC, the audio was mixed in bursts, and the game's own sound effects, which it works
  out between two mixes, could not keep up. Mixes now stay evenly spaced, as TotK Recomp does, and Linux keeps a little
  more audio queued (60 ms).
- **Crash at the end of the first mission** on a new save (#16).
- **Button prompts after a remap** (#17): when A, B, X or Y is remapped, the prompts show the button that now does the
  action (from the next start).
- **Steam Deck plugged into a TV or a monitor**: the game now runs in docked mode there, with its sharper picture.
- **Linux update**: an update unpacked over an older folder now always rebuilds the game (it could keep the old one).

### Changed
- The game's log notes once a minute any audio problem it saw (skipped audio, starved sounds, late mixes).

## 0.3.6

### Fixed
- **Sound turning choppy and robotic after a few minutes** (#13, seen on Steam Deck and Linux): when the sound card
  plays slightly faster than the PC's clock, the queued audio slowly ran out and, after 4 to 5 minutes, every bit of
  sound came with a gap. The audio now follows the sound card's pace when it falls behind. The log also notes, once a
  minute, any audio that went missing.

## 0.3.5

### Fixed
- **Endless loading screen**: starting a mission could, rarely and at random, stay on the black loading screen
  forever (fine after a restart). The game's job system could leave a loading job queued with all its workers asleep;
  a worker that sleeps for a quarter of a second is now woken to check for one.

## 0.3.4

### Fixed
- **Magnesis** (#8): a caught object now stays in front of Link at every frame rate. At 60 fps it flew off and
  disappeared, above 60 fps it shook in every direction and could freeze the game.
- **Stasis above 60 fps**: casting it could freeze the game.

### Added
- **5.1 surround sound** (experimental): a new setting in the Sound tab sends the game's six audio channels to a 5.1
  system. It is off by default and applies after a restart.

### Changed
- **Settings menu**: every setting has a shorter, clearer description, in English and French.
- **RecompLauncher settings**: the same descriptions as the menu, and the 5.1 setting.

## 0.3.3

### Fixed
- **Build stopping at "Unpack the game data" with a cartridge dump** (#12): a base game in XCI format passed the check,
  then was refused. XCI now works at every step, and choosing a `.7z`, `.zip` or `.rar` says to unpack it first.

- **Title screen above 60 fps** (#10): Continue played the camera zoom twice and never reached the world map. It now
  plays once, without a jump, and goes to the map at every frame rate. The title screen itself runs at 60 fps.
- **Cutscene cameras above 60 fps**: a camera timeline could step past the moment that starts its next part. The
  take-off at the start of a mission now ends, and Link no longer shakes during it.

### Added
- **Compressed dumps**: NSZ and XCZ files are accepted. The setup unpacks them and checks every file against its hash.

### Known issues
- **Magnesis** (#8) only works correctly at 30 fps. At 60 fps a caught object flies off and disappears, and above 60 fps
  the rune can freeze the game. Switch to 30 fps with L3 + R3 before using it.

## 0.3.2

### Fixed
- **Build stopping at "Install the build tools" with "could not lock database"**: an MSYS2 install that was interrupted
  left a lock file behind, and every later build stopped on it. The setup now removes that lock when no `pacman` is
  running, on Windows and in the private WSL distro.
- **An interrupted or outdated MSYS2**: a first install that was cut off now resumes, and an MSYS2 that cannot get the
  packages is left alone while the build uses its own copy.
- **Busy download servers**: downloads and packages are tried again after a pause instead of stopping the build.
- **A `PYTHONHOME`, `PYTHONPATH` or inherited `PATH`** on the PC no longer breaks MSYS2's Python.
- **Update with the game open** now says to close it, instead of failing with a file error.
- **Drives**: FAT32 is refused at the start with a clear message, exFAT counts the extra 11 GB it needs, a network path
  is refused, and MSYS2's drive is checked for free space.
- **A shader preparation failure** (a graphics driver crash) no longer fails the build: the game works and prepares
  them while it plays.
- **`prod.keys.txt`** (saved by Notepad with the extension hidden) is accepted.

## 0.3.1

### Fixed
- **Build stopping on a PC that already has MSYS2** (`DLL load failed while importing binascii`): the build tools step
  now checks that MSYS2's Python can load what the build needs. When it cannot, that MSYS2 is left untouched and the
  build installs its own copy in `C:/AgeOfCalamityRecomp-tools/msys64` (about 1.5 GB).
- **The game window comes to the front** when it opens, instead of staying behind the other windows. If Windows
  refuses (you moved to another program during the start), its taskbar button flashes.
- **Aiming**: the left stick no longer moves the aim of the bow and the other aimed actions, only the right stick does.
  **Aim with the left stick** (Controls tab, and in RecompLauncher; off by default) brings the game's original aiming
  back, at once.
- **A `profile` folder that is a junction or symbolic link** (saves kept on another disk) no longer stops the game at
  start with "cannot create directory".

## 0.3.0

### Added
- **Dynamic resolution setting** (Screen tab, and in RecompLauncher): in battles the game draws the 3D scene smaller
  for a moment when frames run late; in a charge across Hyrule Field at 60 fps it went down to 70 % of its height for
  a few seconds, a softer picture. **Off (full size)** keeps the scene at its full size every frame (patch set
  `dynres`); **Game** (default) leaves it to the game. Applies at once. Clearing the game's enable bytes instead, as
  the community "Locked" cheats do, held a battle's loading screen forever.
- **Each file of the dump can be chosen on its own**: the setup asks for one folder with everything, or, with "I
  choose each file on its own", for the base game, the update, `prod.keys` and the DLCs one by one, wherever they
  are (another disk, separate folders). The choices are kept for the next build. The build tools take the same
  files with `--nsp <file>` (repeatable) and `--keys`, with or without `--game-dir`.
- **The setup shows the time left** ("about 12 min left") next to the step, once the build has measured the PC for a
  minute: each step's expected time, scaled by how fast this PC went on the steps done so far (steps with nothing to
  do are left out). RecompLauncher's prepare step gets it in its progress text too. The bar no longer stands still
  for minutes: the RomFS merge reports the bytes hactool has written, and the steps that print no progress move with
  their expected time (up to 90 % of the step).
- **AMD FSR 3.1**: the DLSS / DLAA setting now also works on AMD and Intel graphics cards, on NVIDIA cards without
  DLSS, and on Linux and the Steam Deck (built there, not yet tried on a Linux device; DLSS stays Windows only). A new **Upscaler** row (Screen tab, and in RecompLauncher) picks it: **Automatic** (default)
  takes NVIDIA DLSS where the card and `nvngx_dlss.dll` have it, else FSR 3.1; **NVIDIA DLSS** or **AMD FSR 3.1**
  force one. **FSR 3.1 sharpness** (0-100 %, default 80, applies at once) sets its own sharpening.
  FSR 3.1 takes the same picture, depth, motion vectors and jitter as DLSS, in every mode: Native (DLAA)
  anti-aliases the scene at full size, Quality, Balanced and Performance draw it smaller and scale it up. In a
  Hyrule Field battle at 1080p and 60 fps it costs the same as DLSS. The AMD FidelityFX SDK's upscaler (MIT) is built
  into the game, as in TotK Recomp.
- **Gyro calibration** (Controls tab, **Calibrate gyro**): put the controller down, press, and leave it still for two
  seconds. The gyroscope's resting drift is measured and taken off every reading, so the aim no longer creeps to the
  side; the result is kept in `settings.ini` for that controller and loaded again when it connects. A controller that
  moved during the measure is refused. **Gyro calibration** turns the correction off without losing it.
- **Language tab and a French menu**: the settings menu (F1) gets a Language tab with **Menu language** (Automatic,
  English, Français; applies at once) and **Game language**, moved there from the Game tab. Automatic shows the menu in
  the system's language when it is translated, else in English. The whole menu and the performance overlay are in
  French; a text not translated yet shows in English.
- **`ACR_CRUMB_DRAWS=1` works with the recorder thread on** (it needed `ACR_VK_RECORDER=0` before): after a lost GPU
  device the log names the shaders of the draw the GPU was in. A diagnostic only: it slows the GPU a lot.

### Fixed
- **Crash when a mission starts** (issue #5, "vk: upload submit failed (-4)", seen on the Daruk mission): one kind
  of indirect draw skipped the thread that records the GPU commands in order, so it ran before its render pass and
  bindings and the GPU wrote to an invalid address. It now goes through the recorder like every other draw.
- **Linux: "the build stopped at Install the build tools" on Bazzite** (and other Fedora Atomic systems: Silverblue,
  Kinoite, Bluefin), whose `dnf` refuses to install anything. There, and on SteamOS (which the setup refused until now),
  the build tools now go into a distrobox container, `acr-build` (Arch Linux), which shares your home folder; the
  compile and the other steps that need the tools run inside it. Without distrobox the setup says so.
- **Windows build stopped after the game code with "DLL load failed while importing _rust"** (issue #6): the RomFS
  index and the shader preparation read the already decrypted game data, but imported the decryption library
  (`cryptography`) anyway, and an MSYS2 whose `cryptography` cannot load its DLL (an MSYS2 updated only in part)
  stopped there. They no longer need it.
- **No "Report a problem..." button when the build failed** (issue #6): the setup had it only once the game was
  installed. It now appears next to "Check files" as soon as a build stops, and the error box points to it.
- Gyro aiming: held still, the controller's "down" is put right within a second (it took about two), so an aim up or
  down no longer turns the camera to the side as well after a quick move; and the motion starts from the controller's
  first real reading instead of from a sensor that has not reported yet. Both from TotK Recomp.

## 0.2.1

### Fixed
- **"hactool could not open base.nsp" while the files check said all was good**: at each start hactool also reads
  the key files in the player's own `.switch` folder (`%USERPROFILE%\.switch`, `~/.switch`), left there by other
  Switch tools, and stops on a line it rejects (Lockpick's `master_kek_source` with an extra `00`, a key of another
  length, a rights ID twice in `title.keys`) before opening anything. The check reads the `prod.keys` of the game
  folder, so it saw nothing wrong. Every hactool run of the setup now uses the keys of the game folder only. Each NSP
  is checked against its file table once extracted (hactool ends with code 0 when a file could not be written, e.g.
  a full disk), a run cut short extracts again, and hactool's output goes to `build/v130/extract-base.log` (key
  values hidden), in the diagnostic report too, with its last line in the error.

## 0.2.0

### Fixed
- **World map cursor twice as fast at 60 fps** (issues #1 to #3): the cursor moved by a fixed step per game update,
  so at 60 fps it crossed the map in 2 seconds instead of 5. Its step now follows the frame rate (patch set `cursor`,
  `ACR_PATCH_CURSOR=0` turns it off). The same holds for the other menus that move a pointer with the stick.
- **In-engine cutscenes twice as fast at 60 fps** (issues #1 and #2): a cutscene's clock counted one 30 fps frame
  per game update, so at 60 fps the actors, the camera and the subtitles ran twice as fast. The clock now steps
  30 frames per second at any frame rate (patch set `event`, `ACR_PATCH_EVENT=0` turns it off); checked on the
  opening cutscene of the second story battle, shot for shot against 30 fps. Cutscenes still animate at 30 frames a
  second, as on the Switch.
- **The whole game too fast at 120, 144 and 240 fps** when the frame rate stays under the limit (issue #1): the game
  updates at the pace of the limit on its own thread, so it made more updates than frames shown (240 set, 120 shown:
  about 230 updates a second), and each update stepped a whole frame's time: the game ran up to twice as fast. Each
  update now steps the time shown divided by the updates made in it; measured speed 1.00 at 120, 144 and 240 (it was
  1.91 at 240), and the cutscene above keeps the 30 fps timing at 240.
- **Render scale 125 % and 140 % are back** (supersampling, issue of 0.1.0): the game keeps its GPU textures in a pool
  of 1510 MiB, cut from a GPU heap of fixed size, and the larger scene filled it, so a story cutscene of the first
  battle loaded forever. Both now grow with the scene (patch set `texpool`, `ACR_PATCH_TEXPOOL=0` turns it off): 1786
  MiB at 140 %.
- **Presentation on graphics cards without Mailbox** (AMD on Windows, issue #4): the game fell back to plain VSync,
  which holds a late frame for a whole refresh, so a GPU-bound 50 fps judders between 60 and 30. It now takes
  Adaptive VSync (FIFO relaxed) where the driver has it: frames on time wait for the refresh as before, a late one is
  shown at once. The menu shows "in use: Adaptive VSync", and the log lists the present modes the card offers.
- **GPU busy in the performance overlay** now counts the copies made to the graphics card before each part of a frame
  (VRAM mirror). They were counted as idle time, so on an RX 6800 running at 99 % the overlay showed 3 to 5 ms of GPU
  work a frame (issue #4). At 1080p on an RTX 4070 the same scene reads 8.1 ms instead of 3.3 ms.
- **Less GPU time a frame**: the game flushes about a dozen small ranges of its GPU buffer pool each frame (about
  9 MiB at 1080p), and the runtime copied the whole span between the first and the last of them to the graphics card
  every frame: about 115 MiB at 1080p, 3 ms of an RTX 4070 (11 ms with a 3840x2160 scene). Only the flushed ranges
  are copied now, 20 MiB a frame at 1080p. This weighs most where copies to the card are slow, such as the AMD cards
  of issue #4 (GPU at 99 % for little power).
- **Unlit picture with a black rectangle after "New game" at render scales above 100 %**: while a new game loads, the
  game copies the last picture into a texture of the scene's size, with a rectangle of the output's size. A larger
  scene got the picture in its top left corner only, and the rest still held the colours of the last scene, shown
  unlit at 150 % and 200 %. The copy now covers the whole texture (patch set `hold`, `ACR_PATCH_HOLD=0` turns it off);
  checked at 125, 150 and 200 % on the same recorded inputs: the screen stays black while loading, as at 100 %.
- **Long freeze when the first mission starts, on a first launch**: the setup translates each of the game's shaders
  once, answering its questions about what it reads with defaults: a 2D texture at each slot, float vertex inputs.
  Play binds something else to some of them: buffers where a shader fetches the light and decal lists, integer bone
  and instance indices, 3D or cube textures, images. These variants were translated while the frame waited: on an
  RTX 4070 the first frame of the tutorial battle took 2.6 s (2 s of it translation), and two more 0.8 and 0.9 s.
  The setup now reads how each translated shader uses its textures and vertex inputs, and translates the variants
  play asks for as well, and leaves out the default variant of a fragment shader that reads such a buffer (play never
  used one). On the same recorded inputs from a new game, that first frame takes 0.5 to 0.6 s (the graphics driver
  building the scene's pipelines, once) and nothing is translated during the 5 minutes (100 shaders before). The setup's
  shader step takes about 3 minutes more (8.4 instead of 5.3 on that PC) and the shader cache 1.1 GB more (7.6 GB).
  An install prepared by an earlier version prepares again at its next update, translating only the new variants.

### Added
- **Render scale 150 %, 175 % and 200 %** (up to 3840x2160 for a 1920x1080 picture): the larger scenes that stopped
  the game as the second intro movie started were the same full texture pool, and from 175 % on the game's pool of
  GPU buffers (215 MiB, cut from the same heap) ran out when a save was loaded. It now grows with the scene too, by
  116 MiB at 200 %.
- **Game resolution 2560x1440 and 3840x2160** (Screen tab): the game draws its picture and its HUD at that size, so
  text, icons and the minimap stay sharp on a 1440p or 4K screen. The game made its window's images a fixed 1920x1080,
  so a larger picture showed only its top left corner; they now take the game resolution. The 3D scene keeps at most
  3840x2160 pixels: at 3840x2160, 100 % draws it at full size, and Game (75 %) with DLSS or the game's FSR brings a
  2880x1620 scene up to 4K for less GPU work. DLSS also runs at these sizes (the game's scaling draw there is in its
  1920x1080 layout units). At these resolutions 100 % draws the scene 2 pixels smaller on each side (2558x1438 at
  2560x1440): a scene of exactly the output's size had the passes of in-engine cutscenes drawn in its top left corner,
  and a cutscene showed only the top left 56 % of its picture, enlarged.
- **Two-player co-op with a second controller** (issue #1): the game saw a single controller, so "Two players" on the
  map found no one to join. A second connected controller is now player 2 (the game's controller 2, a full
  controller): the map's two-player prompt accepts it, the battle splits the screen and each controller drives and
  rumbles for its own player. If player 1's controller is unplugged, player 2's takes its place. `ACR_PLAYER2=0`
  keeps the second controller out of the game.
- **Update without the NSPs**: when the install folder already holds the game, the setup empties and greys out the
  NSP folder and only offers **Update**, which builds from the game data the first build extracted
  (`make_build.py --update`). The DLC unpacked then are kept; to add one, build from the NSP folder.

## 0.1.1

### Fixed
- **Endless loading at the first cutscene** with the 3D render scale at 125 % or 140 %: the game's GPU texture pool
  has a fixed size and the larger scene filled it. Render scale now goes up to 100 %; a `settings.ini` with 125 or
  140 is read as 100. Supersampling comes back once that pool can be grown.

## 0.1.0 (beta)

First beta of AgeOfCalamityRecomp: Hyrule Warriors: Age of Calamity (update 1.3.0) built for Windows and the Steam
Deck from your own copy of the game.

### Setup
- The Windows download is an installer: the zip holds only the setup, which asks where to put the game
  (`%LOCALAPPDATA%\AgeOfCalamityRecomp` by default) and builds it there. The extracted zip can be deleted afterwards;
  a newer zip installs over the same folder.
- A plain setup window, started by `AgeOfCalamityRecomp Setup.exe` on Windows and `setup.sh` on Linux: the folder with
  your NSPs and `prod.keys` with a check mark for each file found, the platforms, a progress bar in percent and the
  log behind **Show details**. Where Smart App Control refuses the setup exe, `python/Setup (if blocked).exe` opens the
  same window.
- It is an installer only: the game's settings are in the game (F1, or Minus + Plus on a controller). Run it again on
  a folder that already holds the game and **Update** installs the new version over it, redoing only what changed and
  keeping your saves and settings.
- The Windows build uses the whole PC: a first install takes about 20 minutes on an 8-core PC with an NVIDIA card,
  the shader preparation included, and the progress bar follows it to the end. A dump on another disk is read in
  place instead of being copied first.
- **Shaders prepared before play**: every one of the game's 40,727 shaders is translated by the setup (and, on AMD,
  built into the graphics driver's cache), so a fight does not stop to translate them. Without it, the first seconds
  of each fight skipped about 170 draws (objects missing, effects blinking) and stalled for up to 700 ms.
- With an NVIDIA RTX graphics card the setup downloads NVIDIA's DLSS library (`nvngx_dlss.dll` 310.9.1, from NVIDIA's
  DLSS SDK repository, checked against its pinned hash).
- The game goes in the Start Menu, and on the desktop unless the box is unticked, with its own icon.
- The Steam Deck part says how the folder reaches the Deck (copied by hand or sent over SSH) and when the 10.9 GB of
  game data are needed.
- A `recomplauncher.json` for RecompLauncher: the build, the game, its saves, logs and main settings.

### Graphics
- **60 fps**: Frame rate 60 in the quick menu or the full menu. The game runs at the right speed (the same distance
  run and the same dialogue timing as at 30), and a 1080p battle holds 59-60 fps on a Ryzen 7 5800X with an RTX 4070.
  Big fights hold it too: the frames are now prepared for the GPU on a thread of their own (Advanced tab, GPU frame
  prep on its own thread, on by default), where the game thread alone fell to about 45 fps.
- **NVIDIA DLAA** (DLSS at full resolution) works in Age of Calamity: it finds the game's own scene depth and camera,
  gets the camera's motion with a reprojection worked out in double precision, uses NVIDIA's transformer model
  (preset K), the real time between frames and a jitter sequence as long as NVIDIA asks for. Edges are smooth and
  details stay steady when the camera moves.
- **DLSS Quality, Balanced and Performance** now really run DLSS: the scene is drawn at a lower resolution and
  DLSS brings it up to the output, in place of the game's own scaling. The HUD stays at full resolution and is
  never passed through DLSS.
- **DLSS model** setting (Screen tab): Automatic (NVIDIA's advice per mode, K for DLAA), K, or J, which leaves a
  little less ghosting behind moving characters for a little more flicker. It applies at once.
- **Steadier 60 fps**: the shader cache is saved in calm moments (5 s without a new shader, at most every 2 minutes,
  and at exit) instead of every 20 s, which dropped 60 fps to 54 for a second every 24 s in long battles.
- **120, 144 and 240 fps (experimental, still in development)** in the Frame rate setting (full menu and quick menu), applied at once in the middle of a
  game: as in the TotK recomp, above 60 the game steps by the real time of each frame, so it runs at the right speed
  at any rate, cutscenes included. Smoother battles too: about half the time of turning the game's graphics commands
  into Vulkan went to a check made on every draw, and the game's main thread no longer waits as often for its
  processor core.
- **FXAA** for every graphics card: the picture goes through an FXAA pass just before the game draws the HUD, so the
  edges of the 3D scene are smoothed while the HUD stays sharp. It is on by default and
  turns itself off while DLAA or DLSS runs.
- **Shadow resolution** works in Age of Calamity: the sun's 1024x2048 shadow map is drawn up to 4 times larger on
  each side, so shadow edges on stairs and walls no longer show steps that crawl when the camera moves.
- **Render scale** up to 140 %: 100 % draws the 3D scene at full 1920x1080, and 125 % and 140 % draw it larger and
  scale it down (supersampling, 2688x1512 at 140 %). 150 % and more crash the game: one of its own fixed memory heaps
  runs out when a cutscene starts.
- With fullscreen on, the game opens fullscreen straight away, behind your other windows while it loads, instead of
  showing its picture in the top left corner and then growing to the whole screen.
- The options menu (F1) has its own Sheikah-blue look and shows only the settings that do something in this game.
- **Frame queue** (Game tab, off by default): the game starts its next frame while the previous one waits for its
  turn on screen, so a slow frame is less likely to be dropped, for up to one frame more input delay.

### Sound
- **Output device** (Sound tab): the system default, or a device chosen by name. The sound moves to it at once; if it
  is unplugged the system default plays until it is back.

### Controls
- **Xbox button prompts** (Controls tab, Button prompts: Xbox; applies at once, no restart): the game's prompts and menus show A, B,
  X and Y in the Xbox colours, LB, RB, LT, RT, Menu and View. With the Nintendo layout (A on the right button) the
  prompt for A shows B, as that button is labelled B on an Xbox pad. The setup draws them over the game's own button
  textures from your copy of the game.
- **PlayStation button prompts** (Button prompts: PlayStation): cross, circle, square and triangle in their colours,
  L1, R1, L2, R2, Options and Create.
- **One button layout**: every controller plays by position as on the Switch (A on the right button: circle on a
  PlayStation pad, B on an Xbox pad). The Button layout option is gone (an older settings.ini reads as Nintendo); the
  remapping rows of the Controls tab change any button instead.
- Keyboard and mouse with every key rebindable; Xbox, PlayStation and Switch controllers with rumble and motion.

### Cleanup
- Settings left over from the recompilations this port started from, which never did anything in Age of Calamity,
  are gone: shadow map size, shadow cascade range, field of view, stick camera speed, game speed and cloth on the
  clock, and high frame rate fixes. Lines left for them in `settings.ini` do nothing (the log names them unknown).
- Code made for those games' files and versions is gone too (their resource size table for mods, their zstd
  decoder, a wait made for one Astral Chain version's uniform buffers): Age of Calamity has none of them.
- Earlier logs are kept as `logs/game.1.log` to `game.4.log`. On Linux the window belongs to
  `AgeOfCalamityRecomp.desktop`, so the taskbar shows the game's icon.

### Known limits
- Above 60 fps a busy battle stays around 85-110 fps on a Ryzen 7 5800X: the game's main thread is the limit.
- With Xbox or PlayStation prompts, the L and R tabs at the top of the menus and the stick and d-pad icons keep the Switch's look.
- In DLSS Quality, Balanced and Performance, each step of the game's own dynamic resolution (it lowers the 3D
  resolution down to 70 % in big fights, then raises it again a step at a time) starts DLSS over, which costs
  15 to 35 ms (sometimes a dropped frame) and a frame of softer edges.
- The first seconds after a fight starts are a little soft: the game loads its sharp textures progressively, as on
  the Switch.
