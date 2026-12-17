/* The Hub's text face (SIL Open Font License) for the Hub drawn in a 3DS game
 * (include/modrelay/ui/fonts.hpp): Manrope cut down to Latin text
 * (tools/subset_hub_font.py). Its own section: a mod that does not draw the
 * Hub leaves it out. */
.section .rodata.modrelay_font_manrope,"a",%progbits
.balign 4
.global modrelay_font_manrope, modrelay_font_manrope_end
modrelay_font_manrope:
.incbin "Manrope-subset.ttf"
modrelay_font_manrope_end:
