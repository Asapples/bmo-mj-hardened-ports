# Interface resources

Both fonts and their licences are embedded in the RCDATA resources of
`Hub.dll` and `Loopback.exe` by `ui.rc`; on Linux,
`tools/embed_host_assets.py` compiles the fonts and `Steam.png` into the
programs, and SDL_image decodes the PNG. No download or font file is needed at
start-up. The ornaments, emblems, landscapes and most icons are drawn in
`ui/ui_theme.hpp` with ImDrawList; no game image is loaded.
The Steam logo comes from Steam's official SVG, kept in `Steam.svg`.
It is converted to `Steam.png` (256 × 256, CairoSVG) and embedded under ID
105. The PNG is decoded in memory through WIC, then loaded into a Direct3D
texture; no file is extracted at start-up.

- [Cinzel, Google Fonts](https://github.com/google/fonts/tree/main/ofl/cinzel):
  Cinzel Project Authors, SIL Open Font License 1.1, full licence kept in
  `LICENSE-Cinzel.txt` and embedded under ID 103.
- [Manrope, Google Fonts](https://github.com/google/fonts/tree/main/ofl/manrope):
  Manrope Project Authors, SIL Open Font License 1.1, full licence kept in
  `LICENSE-Manrope.txt` and embedded under ID 104.

The TTF files come from the variable fonts `Cinzel[wght].ttf` and
`Manrope[wght].ttf` of the Google Fonts repository. They were instantiated at
`wght=600` for Cinzel and `wght=650` for Manrope with
`fontTools.varLib.instancer.instantiateVariableFont`, for strokes that read
well with ImGui's rasteriser. The resulting static files are versioned: the
build depends neither on Python/fontTools nor on the network.

The window icon `Icon.ico` is embedded under ID 106 (ICON), with sizes from 16
to 256 pixels. Windows loads it from the DLL for the title bar and Alt-Tab; no
external file is needed.
