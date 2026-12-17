### Highlights of Version v0.27.3

**RecompLauncher support**, no more **boxes over the area names and Style titles**, a Linux AMD crash lead, and better recovery when the game code build goes wrong. No game code rebuild.

> [!NOTE]
> **No rebuild needed.** The game code from v0.27.1 / v0.27.2 is kept as it is. The shaders are prepared again once on the first start (the shader translation changed).
>
> 🇧🇷 **Não precisa recompilar.** O código do jogo da v0.27.1 / v0.27.2 continua igual. Os shaders são preparados de novo uma vez na primeira abertura.

#### 🎨 Graphics
- **Area names and Strong / Agile Style text** now reveal with their brush wipe instead of showing as solid grey / white boxes ([#26](https://github.com/fabioschmidt01/PokeL-ARecomp/issues/26), [#54](https://github.com/fabioschmidt01/PokeL-ARecomp/issues/54)). The game draws them with the Switch GPU's *alpha test*, which our Vulkan renderer didn't apply. Fixed by [@witcliff-byte](https://github.com/witcliff-byte) in [#52](https://github.com/fabioschmidt01/PokeL-ARecomp/pull/52) — thank you!
- **Linux with AMD (RADV):** *robust buffer access 2* is now on by default, and it's found under both of its names (`VK_KHR_robustness2` / `VK_EXT_robustness2`): with Mesa 26.3 it never turned on, even when asked ([#37](https://github.com/fabioschmidt01/PokeL-ARecomp/issues/37), [#39](https://github.com/fabioschmidt01/PokeL-ARecomp/issues/39)). The log now says why it's off when it is. It stays off with AMD's own Windows driver, where it caused crashes.
- **Draw distance with mods:** if a mod replaces `field_common_config.bin` with a different layout, the draw distance option no longer writes into it (it could scramble other field settings). The log says when it leaves a mod's file alone.

#### 🚀 RecompLauncher
- PokeL-ARecomp can be installed, set up and started from **[RecompLauncher](https://recomplauncher.com/game/pokel-arecomp)**: it asks for your game, update and keys once, reads and compiles the game for you, and shows the main settings (window, resolution, frame rate, upscaling, anti-aliasing, volume...) on the game's page.
- **Linux folder download:** besides the AppImage, each release now has a `.tar.gz` with the same files unpacked (start `AppRun`), and `recomplauncher.json` is attached on its own too.
- Fixed: with an older `extracted` folder next to the program, the game could load that copy of the game code instead of the right one and close with "built for another version".

#### 🛠️ Game code build (start screen)
- **A damaged game code file** (Windows error 193: a compile cut short, a full disk, an antivirus) is now detected: the game says so and compiles it again on the next start, instead of stopping the same way every time ([#56](https://github.com/fabioschmidt01/PokeL-ARecomp/issues/56)).
- **Generator that stops at once** ([#45](https://github.com/fabioschmidt01/PokeL-ARecomp/issues/45)): it's run again once, alone, before the build gives up, and the log now shows Windows' real exit code and what it means (out of memory, a missing DLL, access violation...) instead of just "255".

#### 🎮 Cheats
- Cheats that change the same game code as the built-in **60 fps** (for example a "60fps" cheat) can't work together with it: they're now turned off, marked **(incompatible)** in the Cheats tab, and pointed to **F1 > Video > Frame rate** instead.

#### 🐞 Logs and bug reports
- **Full logs on Windows:** the session log (`logs/PokeL-ARecomp.log`) had only its first 3 lines, with the rest in `play.log`; it now holds the whole run.
- The bug report form asks for `play.log`, and issues waiting for information are no longer reminded once the reporter has answered.
- Fewer false errors in the log (the Z-A button icon tool is no longer run).

#### 🙏 Thanks
To [@witcliff-byte](https://github.com/witcliff-byte) for the alpha test fix, and to everyone who sent logs, screenshots and test results.

🇧🇷 **Resumo:** suporte ao RecompLauncher; os nomes das áreas e os textos de Estilo aparecem sem as caixas (#26, obrigado @witcliff-byte); no Linux com AMD a *robust buffer access 2* agora liga de verdade (#37); a distância de desenho não mexe mais em arquivos de mods com outro formato; código do jogo danificado é recompilado sozinho (#56); o gerador tenta de novo e o log mostra o erro real (#45); cheats de 60 fps incompatíveis são bloqueados; logs completos no Windows. Não precisa recompilar o jogo.
