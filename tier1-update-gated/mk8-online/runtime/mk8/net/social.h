#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Text of the in-game panels in the launcher language (MK8_UI_LANGUAGE: "pt-BR" or "es"; anything else is English).
static inline const char *mk8_ui_text(const char *pt, const char *en, const char *es) {
    const char *language = getenv("MK8_UI_LANGUAGE");
    if (language && !strcmp(language, "pt-BR")) return pt;
    if (language && !strcmp(language, "es")) return es;
    return en;
}

typedef struct {
    uint64_t pid;
    char name[128], code[32];
    int presence; // -1 unknown, 0 offline, 1 online, 2 playing
    bool same_game, favorite;
    uint8_t app_values[0xc0];
} Mk8Friend;
typedef struct {
    char id[64], mode[96], kind[48], state[48];
    int count, capacity;
} Mk8Lobby;
typedef struct {
    bool busy, friends_ok, lobby_ok, in_lobby, listings_ok;
    int count, requests, sent, players, capacity;
    int lobby_count, online_players;
    Mk8Lobby lobbies[128];
    Mk8Friend friends[300];
    char listings_error[160];
    char friends_error[160], lobby_error[160], lobby_id[64], lobby_mode[64];
} Mk8Social;

// Nonblocking UI API. Refresh is throttled; account data never leaves memory.
void mk8_social_snapshot(Mk8Social *out);
void mk8_social_refresh(void);
// Guest service call. May block on a cold cache. Never returns another account's list.
bool mk8_read_native_friends(Mk8Social *out);

// Only an unambiguous service ID can identify a room across refreshes.
static inline int mk8_lobby_index(const Mk8Social *state,const char *id) {
    if (!state->listings_ok || !id || !*id || state->lobby_count<0 ||
        (size_t)state->lobby_count>sizeof state->lobbies/sizeof *state->lobbies) return -1;
    int found=-1;
    for (int i=0;i<state->lobby_count;i++) {
        if (strcmp(state->lobbies[i].id,id)) continue;
        if (found>=0) return -1;
        found=i;
    }
    return found;
}

void mk8_menu_nextendo_snapshot(Mk8Social *out,bool *connected,bool *account_available);
