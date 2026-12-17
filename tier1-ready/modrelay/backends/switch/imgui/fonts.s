/* The Hub's typefaces (SIL Open Font License), for the Hub drawn in the game
 * (include/modrelay/ui/fonts.hpp). Each has its own section: a mod that does
 * not use one leaves it out of the module. */
.section .rodata.modrelay_font_cinzel,"a",%progbits
.balign 4
.global modrelay_font_cinzel, modrelay_font_cinzel_end
modrelay_font_cinzel:
.incbin "Cinzel.ttf"
modrelay_font_cinzel_end:

.section .rodata.modrelay_font_manrope,"a",%progbits
.balign 4
.global modrelay_font_manrope, modrelay_font_manrope_end
modrelay_font_manrope:
.incbin "Manrope.ttf"
modrelay_font_manrope_end:
