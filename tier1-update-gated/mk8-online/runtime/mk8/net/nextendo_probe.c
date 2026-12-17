#include <stdio.h>
#include <SDL3/SDL.h>
#include "mbedtls/platform_util.h"
#include "net/nextendo.h"
#include "net/netcfg.h"
#include "net/token.h"
#include "net/mk8_social.h"
#include <stdlib.h>
#include <string.h>

extern void game_net_config_set(const char *, const char *);
extern bool mk8_nextendo_enabled(void);
extern void mk8_nextendo_launcher_snapshot(void);
extern void mk8_nextendo_use_account_only(void);

static bool open_login(bool open_browser) {
    char url[1024];
    if (!nextendo_begin_sign_in(NULL, url, sizeof url)) {
        NxStatus status; nextendo_status(&status);
        fprintf(stderr, "Nextendo: %s\n", status.message);
        return false;
    }
    puts(url); fflush(stdout); // PKCE challenge only, never the verifier or callback code.
    if (open_browser && !strncmp(url, "https://", 8))
        SDL_OpenURL(url);  // (portable: Windows and Linux)
    return true;
}

// Before game initialization. The launcher owns the private refresh-token slot.
int mk8_nextendo_launcher_probe(bool login) {
    if (!mk8_nextendo_enabled()) return 1;
#ifdef __linux__
    const char *forget=getenv("MK8_NEXTENDO_FORGET_SAVED");
    if (!login && forget && !strcmp(forget,"1")) {
        extern bool mk8_nextendo_forget_saved(void);
        return mk8_nextendo_forget_saved() ? 0 : 1;
    }
#endif
    mk8_nextendo_use_account_only();
    bool signed_in = nextendo_signed_in();
    if (login && !signed_in) {
        if (!open_login(!getenv("RECOMP_NEXTENDO_API"))) return 1;
        for (int i = 0; i < 3100; ++i) {
            NxStatus status;
            nextendo_status(&status);
            if (status.state == NX_SIGNED_IN) break;
            if (status.state == NX_ERROR || status.state == NX_SIGNED_OUT) return 1;
            SDL_Delay(100);
        }
        if (!nextendo_signed_in()) return 1;
    }
    mk8_nextendo_launcher_snapshot();
    return 0;
}

// CLI probe runs before data-path/game initialization and never reads game files.
int mk8_nextendo_probe(bool keep_session) {
    bool reuse = keep_session && mk8_nextendo_enabled() && nextendo_signed_in();
    if (!reuse && !open_login(keep_session)) return 1;
    for (int i = 0; i < 3100; ++i) {
        NxStatus status; nextendo_status(&status);
        if (status.state == NX_SIGNED_IN) {
            // 15 s covered the sign-in refresh and the game token together; on a slow connection the refresh took all
            // of it and the token was never asked for (#125). (A second attempt would spend another refresh token.)
            bool ok = nextendo_prepare_game_login(45000);
            if (!ok && reuse && !nextendo_signed_in()) {
                // The server rejected the saved grant. Start PKCE once in this launch.
                reuse = false;
                if (!open_login(keep_session)) return 1;
                continue;
            }
            puts(ok ? "OAuth and NEX token validated; gameplay not verified." : "OAuth accepted; NEX token unavailable.");
            if (ok) {
                mk8_nextendo_load_country();
                game_net_config_set("backend", "nextendo");
                net_config_reload();
                char jwt[4096];
                ok = net_backend() == NET_BACKEND_NEXTENDO && net_id_token(jwt, sizeof jwt) > 0;
                mbedtls_platform_zeroize(jwt, sizeof jwt);
                puts(ok ? "BAAS adapter generated a token; server acceptance not verified." : "BAAS adapter unavailable or online access refused.");
            }
            if (ok && getenv("MK8_NEXTENDO_SOCIAL_TEST")) {
                Mk8Social *social=calloc(1,sizeof *social);
                if (!social) return 2;
                // Exercise the guest's cold read before the overlay has been opened.
                bool native_ok=mk8_read_native_friends(social);
                int same_game=0, with_values=0;
                for (int f=0;native_ok && f<social->count;++f) {
                    same_game+=social->friends[f].same_game;
                    with_values+=social->friends[f].app_values[0]!=0;
                }
                printf("Native friends: ok=%d count=%d same_game=%d with_values=%d\n",
                       native_ok,social->count,same_game,with_values);
                mk8_social_refresh();
                for (int j=0;j<250;++j) {
                    mk8_social_snapshot(social);
                    if (!social->busy) break;
                    SDL_Delay(100);
                }
                printf("Social: friends=%d count=%d lobby=%d in_lobby=%d players=%d/%d\n",
                    social->friends_ok,social->count,social->lobby_ok,social->in_lobby,social->players,social->capacity);
                int ids=0;
                for (int r=0;r<social->lobby_count;++r) if (social->lobbies[r].id[0]) ++ids;
                printf("Listings: valid=%d rooms=%d players=%d ids=%d\n",social->listings_ok,social->lobby_count,social->online_players,ids);
                ok=!social->busy && social->friends_ok && social->lobby_ok && social->listings_ok;
                nextendo_sign_out();
                mk8_social_snapshot(social);
                if (social->friends_ok || social->count || social->lobby_ok || mk8_read_native_friends(social)) ok=false;
                free(social);
            }
            if (!keep_session) nextendo_sign_out();
            return ok ? 0 : 2;
        }
        if (status.state == NX_ERROR) {
            fprintf(stderr, "Nextendo: %s\n", status.message);
            nextendo_sign_out();
            return 1;
        }
        SDL_Delay(100);
    }
    nextendo_sign_out();
    return 3;
}
