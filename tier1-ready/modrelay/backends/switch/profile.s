.section .modrelay.profile,"a",%progbits
.balign 4
/* The game's own Hub reads it there (src/ui/game_hub.cpp). */
.global modrelay_profile
modrelay_profile:
.incbin "modrelay_profile.bin"
