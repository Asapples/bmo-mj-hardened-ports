#pragma once
#include <modrelay/config.h>

#if !defined(_WIN32)
#define MR_HUB_API __attribute__((visibility("default")))
#elif defined(MODRELAY_BUILD_HUB)
#define MR_HUB_API __declspec(dllexport)
#else
#define MR_HUB_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum mr_hub_status {
    MR_HUB_STOPPED, MR_HUB_DISCOVERING, MR_HUB_CONNECTING, MR_HUB_CONNECTED, MR_HUB_FAILED
} mr_hub_status;

/* Called from the host process after the library has loaded. mod_id is the
 * FNV identifier from the profile, or zero for discovery. */
MR_HUB_API bool mr_hub_start_tcp(const char* ipv4, uint16_t port, uint32_t room, uint32_t mod_id);
/* lobby=0 creates a room. Read the assigned Steam ID with mr_hub_steam_lobby. */
MR_HUB_API bool mr_hub_start_steam(uint32_t app, uint64_t lobby, bool private_room, uint32_t mod_id);
MR_HUB_API uint64_t mr_hub_steam_lobby(void);
MR_HUB_API void mr_hub_stop(void);
MR_HUB_API mr_hub_status mr_hub_state(void);
/* Probe is synchronous and should run off the UI thread. */
MR_HUB_API uint32_t mr_hub_probe(uint32_t mod_id);
MR_HUB_API uint32_t mr_hub_game(void);
#if defined(__linux__)
/* Linux Launcher hosts the UI and attaches to the selected emulator's buses.
 * Call while stopped. Zero selects this process (embedded hosts and tests). */
MR_HUB_API bool mr_hub_attach_process(uint32_t pid);
MR_HUB_API int OpenHubWindow(void*);
#endif
/* Returns required bytes including the NUL, zero when no profile is available. */
MR_HUB_API size_t mr_hub_profile(char* buffer, size_t capacity);
typedef struct mr_hub_diagnostics {
    uint32_t protocol, sequence;
    uint64_t sent, received;
} mr_hub_diagnostics;
MR_HUB_API bool mr_hub_get_diagnostics(mr_hub_diagnostics* value);
MR_HUB_API bool mr_hub_request(uint32_t key, mr_config_type type, const mr_config_value* value);
MR_HUB_API bool mr_hub_applied(uint32_t key, mr_config_type type, mr_config_value* value);

#ifdef __cplusplus
}
#endif
