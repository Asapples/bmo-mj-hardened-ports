#ifndef MODRELAY_NICKNAME_H
#define MODRELAY_NICKNAME_H

#include "config.h"

/* The name the game announces: the player's own choice, else the system's
 * (the console account's). */
#define MR_SYSTEM_NICKNAME_KEY "profile.system_nickname"
/* The name the player chose in the game's Hub; empty for the system's. */
#define MR_CUSTOM_NICKNAME_KEY "profile.custom_nickname"
#define MR_DEFAULT_NICKNAME "Player"

static inline mr_config_slot* mr_profile_define(mr_config_bus* bus) {
    mr_config_value value = {0};
    const char fallback[] = MR_DEFAULT_NICKNAME;
    for (size_t i = 0; i < sizeof(fallback); ++i) value.text[i] = fallback[i];
    return mr_config_define(bus, MR_SYSTEM_NICKNAME_KEY, MR_CONFIG_STRING, value);
}

/* Both name slots: *custom receives the player's choice. */
static inline mr_config_slot* mr_profile_define_custom(mr_config_bus* bus, mr_config_slot** custom) {
    const mr_config_value empty = {0};
    *custom = mr_config_define(bus, MR_CUSTOM_NICKNAME_KEY, MR_CONFIG_STRING, empty);
    return mr_profile_define(bus);
}

/* Accept complete UTF-8 sequences only and remove control and bidi formatting. */
static inline bool mr_profile_visible(uint32_t code) {
    return code >= 0x20 && !(code >= 0x7f && code <= 0x9f) &&
           code != 0xad && code != 0x61c && code != 0xfeff &&
           !(code >= 0x200b && code <= 0x200f) &&
           !(code >= 0x2028 && code <= 0x202e) &&
           !(code >= 0x2060 && code <= 0x206f);
}

static inline mr_config_value mr_profile_utf8(const char* input, size_t size) {
    mr_config_value value = {0};
    size_t used = 0;
    unsigned count = 0;
    bool nonblank = false;
    for (size_t i = 0; i < size && input[i] && count < 24;) {
        const uint8_t first = (uint8_t)input[i];
        unsigned bytes = first < 0x80 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
        if ((first >= 0x80 && first < 0xc2) || first > 0xf4 || bytes > size - i) break;
        uint32_t code = first & (0xffu >> (bytes == 1 ? 1 : bytes + 1));
        for (unsigned j = 1; j < bytes; ++j) {
            const uint8_t next = (uint8_t)input[i + j];
            if ((next & 0xc0) != 0x80) { code = 0x110000; break; }
            code = (code << 6) | (next & 0x3f);
        }
        if ((bytes == 3 && code < 0x800) || (bytes == 4 && code < 0x10000) ||
            (code >= 0xd800 && code <= 0xdfff) || code > 0x10ffff) break;
        if (mr_profile_visible(code)) {
            if (used + bytes >= sizeof(value.text)) break;
            for (unsigned j = 0; j < bytes; ++j) value.text[used++] = input[i + j];
            nonblank |= code != ' ' && code != 0xa0 && code != 0x3000;
            ++count;
        }
        i += bytes;
    }
    if (!nonblank) {
        const mr_config_value empty = {0};
        value = empty;
        const char fallback[] = MR_DEFAULT_NICKNAME;
        for (size_t i = 0; i < sizeof(fallback); ++i) value.text[i] = fallback[i];
    }
    return value;
}

/* A name the player typed, as the custom slot keeps it: empty when blank (the
 * system's name comes back), else cleaned up as mr_profile_utf8. */
static inline mr_config_value mr_profile_choice(mr_config_value chosen) {
    chosen.text[sizeof(chosen.text) - 1] = 0;
    bool blank = true;
    for (const char* c = chosen.text; *c && blank; ++c) blank = *c == ' ';
    if (blank) {
        const mr_config_value empty = {0};
        return empty;
    }
    return mr_profile_utf8(chosen.text, sizeof(chosen.text));
}

#ifdef __cplusplus
extern "C" {
#endif
void mr_switch_publish_system_nickname(mr_config_slot* slot);
/* Game thread, once per frame: takes a new choice for custom (mr_option_take),
 * then publishes the custom name, or the account's, in name. */
void mr_switch_publish_nickname(mr_config_slot* name, mr_config_slot* custom);
mr_config_value mr_3ds_system_nickname(void);
/* Game thread, once per frame: takes a new choice for custom (mr_option_take),
 * then publishes it in name, or the system's name when it is empty. Until
 * then name keeps what it has (the system's, published at start). */
void mr_3ds_publish_nickname(mr_config_slot* name, mr_config_slot* custom);
#ifdef __cplusplus
}
#endif
#endif
