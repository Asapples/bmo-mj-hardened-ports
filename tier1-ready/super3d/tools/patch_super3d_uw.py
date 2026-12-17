#!/usr/bin/env python3
"""Patch Super Mario 3D World + Bowser's Fury (v1.0.0 / v1.2.2) recompiled main sources for dynamic 21:9 / 32:9 ultrawide.

Uses runtime nx::uw_aspect_scale() / nx::uw_aspect_bits() so 16:9, 21:9, and 32:9 all work
from the F1 menu / pc-settings.ini without rebuilding.
"""
import glob
import os
import sys

DECL = "namespace nx { float uw_aspect_scale(); uint32_t uw_aspect_bits(); }\n"

# Each entry is (label, [(old, new), ...]) where variants cover v1.0.0 and v1.2.2.
PATCHES = [
    (
        "aspect constant (0x8b6c1c / 0x8bd10c)",
        [
            (
                '    c.x[30] = NXB + 0x8b6c1cull; main_00765BC0(c); // bl #0x765bc0\n'
                '    c.x[8] = uint32_t(0x8e39ull); // mov w8, #0x8e39\n'
                '    c.x[8] = uint32_t((uint32_t(c.x[8]) & 0xffffull) | 0x3fe30000ull); // movk w8, #0x3fe3, lsl #16',
                '    c.x[30] = NXB + 0x8b6c1cull; main_00765BC0(c); // bl #0x765bc0\n'
                '    c.x[8] = nx::uw_aspect_bits(); // sm3dw uw patch (0x8b6c1c)',
            ),
            (
                '    c.x[30] = NXB + 0x8bd10cull; main_0076BA10(c); // bl #0x76ba10\n'
                '    c.x[8] = uint32_t(0x8e39ull); // mov w8, #0x8e39\n'
                '    c.x[8] = uint32_t((uint32_t(c.x[8]) & 0xffffull) | 0x3fe30000ull); // movk w8, #0x3fe3, lsl #16',
                '    c.x[30] = NXB + 0x8bd10cull; main_0076BA10(c); // bl #0x76ba10\n'
                '    c.x[8] = nx::uw_aspect_bits(); // sm3dw uw patch (0x8bd10c)',
            ),
        ],
    ),
    (
        "viewport aspect (0x8fade0 / 0x901650)",
        [
            (
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // fdiv s0, s0, s1\n'
                '    { uint64_t a = c.x[0] + 0x124ull; nx::st<uint32_t>(a, c.v[0].u32[0]); } // str s0, [x0, #0x124]\n'
                '    if (c.x[2] == 0) goto L_8FAE00; // cbz x2, #0x8fae00\n'
                '    { uint64_t a = c.x[2] + 0x10ull; auto v0 = nx::ld<uint32_t>(a + 0); auto v1 = nx::ld<uint32_t>(a + 4); { nx::V128 t_ = nx::vzero(); t_.u32[0] = v0; c.v[0] = t_; } { nx::V128 t_ = nx::vzero(); t_.u32[0] = v1; c.v[1] = t_; } } // ldp s0, s1, [x2, #0x10]\n'
                '    { uint64_t a = c.x[2] + 0x8ull; auto v0 = nx::ld<uint32_t>(a + 0); auto v1 = nx::ld<uint32_t>(a + 4); { nx::V128 t_ = nx::vzero(); t_.u32[0] = v0; c.v[2] = t_; } { nx::V128 t_ = nx::vzero(); t_.u32[0] = v1; c.v[3] = t_; } } // ldp s2, s3, [x2, #8]\n'
                '    { float r_ = float((c.v[1].f32[0]) - (c.v[3].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[1] = t_; } // fsub s1, s1, s3\n'
                '    { float r_ = float((c.v[0].f32[0]) - (c.v[2].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // fsub s0, s0, s2\n'
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // fdiv s0, s0, s1',
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])) * nx::uw_aspect_scale(); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // sm3dw uw patch (0x8fade0)\n'
                '    { uint64_t a = c.x[0] + 0x124ull; nx::st<uint32_t>(a, c.v[0].u32[0]); } // str s0, [x0, #0x124]\n'
                '    if (c.x[2] == 0) goto L_8FAE00; // cbz x2, #0x8fae00\n'
                '    { uint64_t a = c.x[2] + 0x10ull; auto v0 = nx::ld<uint32_t>(a + 0); auto v1 = nx::ld<uint32_t>(a + 4); { nx::V128 t_ = nx::vzero(); t_.u32[0] = v0; c.v[0] = t_; } { nx::V128 t_ = nx::vzero(); t_.u32[0] = v1; c.v[1] = t_; } } // ldp s0, s1, [x2, #0x10]\n'
                '    { uint64_t a = c.x[2] + 0x8ull; auto v0 = nx::ld<uint32_t>(a + 0); auto v1 = nx::ld<uint32_t>(a + 4); { nx::V128 t_ = nx::vzero(); t_.u32[0] = v0; c.v[2] = t_; } { nx::V128 t_ = nx::vzero(); t_.u32[0] = v1; c.v[3] = t_; } } // ldp s2, s3, [x2, #8]\n'
                '    { float r_ = float((c.v[1].f32[0]) - (c.v[3].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[1] = t_; } // fsub s1, s1, s3\n'
                '    { float r_ = float((c.v[0].f32[0]) - (c.v[2].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // fsub s0, s0, s2\n'
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])) * nx::uw_aspect_scale(); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // sm3dw uw patch (0x8fade0b)',
            ),
            (
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // fdiv s0, s0, s1\n'
                '    { uint64_t a = c.x[0] + 0x124ull; nx::st<uint32_t>(a, c.v[0].u32[0]); } // str s0, [x0, #0x124]\n'
                '    if (c.x[2] == 0) goto L_901670; // cbz x2, #0x901670\n'
                '    { uint64_t a = c.x[2] + 0x10ull; auto v0 = nx::ld<uint32_t>(a + 0); auto v1 = nx::ld<uint32_t>(a + 4); { nx::V128 t_ = nx::vzero(); t_.u32[0] = v0; c.v[0] = t_; } { nx::V128 t_ = nx::vzero(); t_.u32[0] = v1; c.v[1] = t_; } } // ldp s0, s1, [x2, #0x10]\n'
                '    { uint64_t a = c.x[2] + 0x8ull; auto v0 = nx::ld<uint32_t>(a + 0); auto v1 = nx::ld<uint32_t>(a + 4); { nx::V128 t_ = nx::vzero(); t_.u32[0] = v0; c.v[2] = t_; } { nx::V128 t_ = nx::vzero(); t_.u32[0] = v1; c.v[3] = t_; } } // ldp s2, s3, [x2, #8]\n'
                '    { float r_ = float((c.v[1].f32[0]) - (c.v[3].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[1] = t_; } // fsub s1, s1, s3\n'
                '    { float r_ = float((c.v[0].f32[0]) - (c.v[2].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // fsub s0, s0, s2\n'
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // fdiv s0, s0, s1',
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])) * nx::uw_aspect_scale(); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // sm3dw uw patch (0x901650)\n'
                '    { uint64_t a = c.x[0] + 0x124ull; nx::st<uint32_t>(a, c.v[0].u32[0]); } // str s0, [x0, #0x124]\n'
                '    if (c.x[2] == 0) goto L_901670; // cbz x2, #0x901670\n'
                '    { uint64_t a = c.x[2] + 0x10ull; auto v0 = nx::ld<uint32_t>(a + 0); auto v1 = nx::ld<uint32_t>(a + 4); { nx::V128 t_ = nx::vzero(); t_.u32[0] = v0; c.v[0] = t_; } { nx::V128 t_ = nx::vzero(); t_.u32[0] = v1; c.v[1] = t_; } } // ldp s0, s1, [x2, #0x10]\n'
                '    { uint64_t a = c.x[2] + 0x8ull; auto v0 = nx::ld<uint32_t>(a + 0); auto v1 = nx::ld<uint32_t>(a + 4); { nx::V128 t_ = nx::vzero(); t_.u32[0] = v0; c.v[2] = t_; } { nx::V128 t_ = nx::vzero(); t_.u32[0] = v1; c.v[3] = t_; } } // ldp s2, s3, [x2, #8]\n'
                '    { float r_ = float((c.v[1].f32[0]) - (c.v[3].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[1] = t_; } // fsub s1, s1, s3\n'
                '    { float r_ = float((c.v[0].f32[0]) - (c.v[2].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // fsub s0, s0, s2\n'
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])) * nx::uw_aspect_scale(); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[0] = t_; } // sm3dw uw patch (0x901650b)',
            ),
        ],
    ),
    (
        "camera aspect (0x91cfc8 / 0x9237d8)",
        [
            (
                '    c.x[9] = uint64_t(0x8e39ull); // mov x9, #0x8e39\n'
                '    c.x[9] = uint64_t((c.x[9] & 0xffffffff0000ffffull) | 0x3fe30000ull); // movk x9, #0x3fe3, lsl #16\n'
                '    c.x[9] = uint64_t((c.x[9] & 0xffffffffffffull) | 0x41f0000000000000ull); // movk x9, #0x41f0, lsl #48',
                '    c.x[9] = uint64_t(nx::uw_aspect_bits()) | 0x41f0000000000000ull; // sm3dw uw patch (0x91cfc8)',
            ),
        ],
    ),
    (
        "projection aspect (0x9692d0 / 0x9701c0)",
        [
            (
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[3] = t_; } // fdiv s3, s0, s1\n'
                '    c.x[8] = uint64_t(NXB + 0xd9f000ull); // adrp x8, #0xd9f000\n'
                '    { uint64_t a = c.x[8] + 0x1e0ull; { nx::V128 t_ = nx::vzero(); t_.u32[0] = nx::ld<uint32_t>(a); c.v[2] = t_; } } // ldr s2, [x8, #0x1e0]',
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])) * nx::uw_aspect_scale(); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[3] = t_; } // sm3dw uw patch (0x9692d0)\n'
                '    c.x[8] = uint64_t(NXB + 0xd9f000ull); // adrp x8, #0xd9f000\n'
                '    { uint64_t a = c.x[8] + 0x1e0ull; { nx::V128 t_ = nx::vzero(); t_.u32[0] = nx::ld<uint32_t>(a); c.v[2] = t_; } } // ldr s2, [x8, #0x1e0]',
            ),
            (
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[3] = t_; } // fdiv s3, s0, s1\n'
                '    c.x[8] = uint64_t(NXB + 0xda6000ull); // adrp x8, #0xda6000\n'
                '    { uint64_t a = c.x[8] + 0xb40ull; { nx::V128 t_ = nx::vzero(); t_.u32[0] = nx::ld<uint32_t>(a); c.v[2] = t_; } } // ldr s2, [x8, #0xb40]',
                '    { float r_ = float((c.v[0].f32[0]) / (c.v[1].f32[0])) * nx::uw_aspect_scale(); nx::V128 t_ = nx::vzero(); t_.f32[0] = r_; c.v[3] = t_; } // sm3dw uw patch (0x9701c0)\n'
                '    c.x[8] = uint64_t(NXB + 0xda6000ull); // adrp x8, #0xda6000\n'
                '    { uint64_t a = c.x[8] + 0xb40ull; { nx::V128 t_ = nx::vzero(); t_.u32[0] = nx::ld<uint32_t>(a); c.v[2] = t_; } } // ldr s2, [x8, #0xb40]',
            ),
        ],
    ),
]


def main():
    gen_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join("private", "sm3dw", "gen", "main")
    files = sorted(glob.glob(os.path.join(glob.escape(gen_dir), "code_*.cpp")))
    for label, variants in PATCHES:
        already = False
        matches = []
        for path in files:
            with open(path, "r", encoding="utf-8", newline="") as f:
                raw = f.read()
            text = raw.replace("\r\n", "\n")
            for old, new in variants:
                if new in text:
                    already = True
                    break
                c = text.count(old)
                if c:
                    matches.append((path, raw, text, old, new, c))
            if already:
                break
        if already:
            print(f"already patched: {label}")
            continue
        total = sum(m[5] for m in matches)
        if total != 1:
            raise RuntimeError(f"{label}: expected 1 match across {len(files)} files, found {total}")
        path, raw, text, old, new, _ = matches[0]
        if DECL not in text:
            text = text.replace('#include "funcs.h"\n', '#include "funcs.h"\n' + DECL, 1)
        text = text.replace(old, new, 1)
        if "\r\n" in raw:
            text = text.replace("\n", "\r\n")
        with open(path, "w", encoding="utf-8", newline="") as f:
            f.write(text)
        print(f"patched: {os.path.basename(path)} ({label})")


if __name__ == "__main__":
    main()
