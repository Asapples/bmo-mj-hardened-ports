"""Bake the Manrope outlines into the guest renderer's compact triangle atlas.

The committed atlas is used by regular builds. Regeneration requires fonttools,
the same Manrope TTF as the Hub and a host libtess2 shared library.
"""

import argparse
import ctypes as c
import math
import struct
from pathlib import Path

from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont


def midpoint(a, b):
    return ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)


def distance(point, start, end):
    dx, dy = end[0] - start[0], end[1] - start[1]
    x, y = point[0] - start[0], point[1] - start[1]
    length = dx * dx + dy * dy
    t = min(1, max(0, (x * dx + y * dy) / length)) if length else 0
    return math.hypot(x - t * dx, y - t * dy)


class Outline(BasePen):
    def __init__(self, glyph_set, tolerance):
        super().__init__(glyph_set)
        self.tolerance = tolerance
        self.contours = []

    def _moveTo(self, point):
        self.contours.append([point])

    def _lineTo(self, point):
        self.contours[-1].append(point)

    def _qCurveToOne(self, control, end):
        self.quadratic(self._getCurrentPoint(), control, end)

    def quadratic(self, start, control, end, depth=0):
        if depth == 12 or distance(control, start, end) <= self.tolerance:
            self._lineTo(end)
            return
        ac, cb = midpoint(start, control), midpoint(control, end)
        mid = midpoint(ac, cb)
        self.quadratic(start, ac, mid, depth + 1)
        self.quadratic(mid, cb, end, depth + 1)

    def _curveToOne(self, a, b, end):
        self.cubic(self._getCurrentPoint(), a, b, end)

    def cubic(self, start, a, b, end, depth=0):
        if depth == 12 or max(distance(a, start, end), distance(b, start, end)) <= self.tolerance:
            self._lineTo(end)
            return
        sa, ab, be = midpoint(start, a), midpoint(a, b), midpoint(b, end)
        p, q = midpoint(sa, ab), midpoint(ab, be)
        mid = midpoint(p, q)
        self.cubic(start, sa, p, mid, depth + 1)
        self.cubic(mid, q, be, end, depth + 1)


def load_tess(path):
    api = c.CDLL(str(path.resolve()))
    api.tessNewTess.argtypes = [c.c_void_p]
    api.tessNewTess.restype = c.c_void_p
    api.tessDeleteTess.argtypes = [c.c_void_p]
    api.tessAddContour.argtypes = [c.c_void_p, c.c_int, c.c_void_p, c.c_int, c.c_int]
    api.tessTesselate.argtypes = [c.c_void_p, c.c_int, c.c_int, c.c_int, c.c_int, c.POINTER(c.c_float)]
    api.tessTesselate.restype = c.c_int
    api.tessGetVertexCount.argtypes = api.tessGetElementCount.argtypes = [c.c_void_p]
    api.tessGetVertices.argtypes = api.tessGetElements.argtypes = [c.c_void_p]
    api.tessGetVertices.restype = c.POINTER(c.c_float)
    api.tessGetElements.restype = c.POINTER(c.c_int)
    return api


def triangulate(api, contours, scale):
    tess = api.tessNewTess(None)
    if not tess:
        raise MemoryError("libtess2 initialization failed")
    try:
        for contour in contours:
            if len(contour) < 3:
                continue
            coords = (c.c_float * (len(contour) * 2))(*(v for p in contour for v in p))
            api.tessAddContour(tess, 2, coords, 8, len(contour))
        if not api.tessTesselate(tess, 1, 0, 3, 2, (c.c_float * 3)(0, 0, 1)):
            return None
        count = api.tessGetVertexCount(tess)
        if count > 255:
            return None
        source = api.tessGetVertices(tess)
        points = [(round(source[2*i] * scale), round(source[2*i+1] * scale)) for i in range(count)]
        elements = api.tessGetElements(tess)
        indices = bytearray()
        for i in range(api.tessGetElementCount(tess)):
            a, b, d = elements[3*i:3*i+3]
            if min(a, b, d) < 0 or max(a, b, d) >= count:
                raise ValueError("libtess2 returned an invalid index")
            p, q, r = points[a], points[b], points[d]
            cross = (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0])
            if cross:
                indices.extend((a, b, d) if cross > 0 else (a, d, b))
        return points, indices
    finally:
        api.tessDeleteTess(tess)


def bake(font, api):
    glyphs = font.getGlyphSet()
    cmap = font.getBestCmap()
    scale = 16 * 64 / (font["hhea"].ascent - font["hhea"].descent)
    records = []
    geometry = bytearray()
    # Record offsets are absolute from the start of the atlas.
    codepoints = sorted(code for code in cmap if code <= 0xFFFF)
    header_size = 4 + 16 * len(codepoints)
    for code in codepoints:
        glyph = glyphs[cmap[code]]
        for tolerance in (0.015, 0.03, 0.06, 0.12, 0.24):
            outline = Outline(glyphs, tolerance * 64 / scale)
            glyph.draw(outline)
            mesh = triangulate(api, outline.contours, scale) if outline.contours else ([], [])
            if mesh is not None:
                break
        else:
            raise ValueError(f"Could not triangulate U+{code:04X}")
        points, indices = mesh
        if len(geometry) & 1:
            geometry.append(0)
        vertex_offset = header_size + len(geometry)
        for x, y in points:
            geometry.extend(struct.pack("<hh", x, y))
        index_offset = header_size + len(geometry)
        geometry.extend(indices)
        records.append(struct.pack("<4H2I", code, round(glyph.width * scale),
                                   len(points), len(indices), vertex_offset, index_offset))
    return struct.pack("<I", len(records)) + b"".join(records) + geometry


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("font", type=Path)
    parser.add_argument("libtess", type=Path)
    parser.add_argument("--output", type=Path,
                        default=Path(__file__).resolve().parents[1] / "assets/nameplate_glyphs.bin")
    args = parser.parse_args()
    data = bake(TTFont(args.font), load_tess(args.libtess))
    args.output.write_bytes(data)
    print(f"{struct.unpack_from('<I', data)[0]} glyphs, {len(data)} bytes")


if __name__ == "__main__":
    main()
