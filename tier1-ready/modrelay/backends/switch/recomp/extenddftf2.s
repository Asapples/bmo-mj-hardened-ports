// __extenddftf2 (double to long double) for recompiled games (MODRELAY_RECOMP),
// in place of libgcc's: libgcc writes the high half of the result with
// FMOV Vd.D[1], Xn, which a recompiler's lifter may not know; this one writes
// it with INS (MOV Vd.D[1], Xn). The conversion is exact: no rounding, and a
// signalling NaN comes back quiet without raising Invalid.
// Newlib's scanf (ImGui's sscanf) calls it.

    .section .text.__extenddftf2, "ax", %progbits
    .global __extenddftf2
    .type __extenddftf2, %function
    .p2align 2
__extenddftf2:
    fmov x0, d0
    lsr x1, x0, #63                 // sign
    ubfx x2, x0, #52, #11           // exponent
    ubfx x3, x0, #0, #52            // fraction
    cmp x2, #0x7ff
    b.eq 3f
    cbz x2, 4f
    mov x5, #0x3c00                 // a normal number: 16383 - 1023 more
    add x2, x2, x5
1:  lsl x4, x3, #60                 // the fraction's low 4 bits, at the top of the low word
    lsr x3, x3, #4                  // its 48 high bits
2:  orr x3, x3, x2, lsl #48
    orr x3, x3, x1, lsl #63
    fmov d0, x4
    mov v0.d[1], x3
    ret
3:  mov x2, #0x7fff                 // infinity, or a NaN made quiet
    cbz x3, 1b
    orr x3, x3, #0x8000000000000
    b 1b
4:  mov x4, #0                      // zero
    cbz x3, 2b
    clz x5, x3                      // a subnormal: normalised, the leading one dropped
    lsl x3, x3, x5
    mov x2, #15372
    sub x2, x2, x5
    lsl x3, x3, #1
    lsl x4, x3, #48
    lsr x3, x3, #16
    b 2b
    .size __extenddftf2, . - __extenddftf2
