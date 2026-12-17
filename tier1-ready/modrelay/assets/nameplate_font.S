/* The baked Manrope atlas used by modrelay/nameplate.h. Assemble with the
 * assets directory on the include path (-Wa,-I<ModRelay>/assets). */
.section .rodata.nameplate,"a",%progbits
.balign 4
.global mr_nameplate_atlas
.type mr_nameplate_atlas,%object
mr_nameplate_atlas:
    .incbin "nameplate_glyphs.bin"
.size mr_nameplate_atlas,.-mr_nameplate_atlas
