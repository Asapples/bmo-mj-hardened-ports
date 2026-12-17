"""Makes the Hub's text face for consoles short on memory (3DS): Manrope
(host/assets/Manrope.ttf) cut down to the characters of French and English
text, without hinting, which ImGui's rasteriser does not read. Its strokes are
made thicker: at the small screen's sizes the face is too thin to read.

    python tools/subset_hub_font.py

Writes backends/3ds/imgui/Manrope-subset.ttf, which the 3DS ImGui build holds
(backends/3ds/imgui/fonts.S). Needs fontTools and freetype-py.
"""
import ctypes
import io
from pathlib import Path

import freetype
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables import ttProgram
from fontTools.ttLib.tables._g_l_y_f import Glyph, GlyphCoordinates

SDK = Path(__file__).resolve().parents[1]
SOURCE = SDK / 'host/assets/Manrope.ttf'
OUTPUT = SDK / 'backends/3ds/imgui/Manrope-subset.ttf'
# Printable ASCII and Latin-1, then the typography the Hub's texts use.
CHARACTERS = [*range(0x20, 0x7f), *range(0xa0, 0x100), 0x152, 0x153, 0x178, 0x2013, 0x2014, 0x2018, 0x2019,
              0x201c, 0x201d, 0x2022, 0x2026, 0x20ac]
# Added to each stroke's width, in font units (2000 to the em), and half as
# much to its height.
EMBOLDEN = 70


def embolden(font, path):
    """Thickens every glyph as FreeType's synthetic bold does, its advance
    widened by as much (spaces keep theirs). Accents built from other glyphs
    become plain outlines."""
    face = freetype.Face(str(path))
    glyf, hmtx = font['glyf'], font['hmtx']
    for index, name in enumerate(font.getGlyphOrder()):
        face.load_glyph(index, freetype.FT_LOAD_NO_SCALE | freetype.FT_LOAD_NO_HINTING)
        outline = face.glyph.outline
        advance, _ = hmtx[name]
        if outline.n_points:
            freetype.raw.FT_Outline_EmboldenXY(ctypes.byref(outline._FT_Outline), EMBOLDEN, EMBOLDEN // 2)
            glyph = Glyph()
            glyph.numberOfContours = len(outline.contours)
            glyph.endPtsOfContours = list(outline.contours)
            glyph.coordinates = GlyphCoordinates([(x + EMBOLDEN // 2, y) for x, y in outline.points])
            glyph.flags = bytearray(tag & 1 for tag in outline.tags)
            glyph.program = ttProgram.Program()
            glyph.program.fromBytecode(b'')
            glyph.recalcBounds(glyf)
            glyf[name] = glyph
            hmtx[name] = (advance + EMBOLDEN, glyph.xMin)


def main():
    options = subset.Options()
    options.hinting = False
    options.layout_features = []
    options.name_IDs = ['*']
    options.notdef_outline = True
    options.glyph_names = False
    font = subset.load_font(str(SOURCE), options)
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=CHARACTERS)
    subsetter.subset(font)
    subset.save_font(font, str(OUTPUT), options)
    font = TTFont(OUTPUT)
    embolden(font, OUTPUT)
    data = io.BytesIO()
    font.save(data)
    OUTPUT.write_bytes(data.getvalue())
    print(f'{OUTPUT.name}: {OUTPUT.stat().st_size} bytes')


if __name__ == '__main__':
    main()
