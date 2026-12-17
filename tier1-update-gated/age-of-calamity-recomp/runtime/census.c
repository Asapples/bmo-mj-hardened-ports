// The anonymous player count (F1 > Advanced > Share info, ACR_SHARE_INFO, off by default; default endpoint cleared in
// hardened builds). When built with a non-empty CENSUS_HOST and enabled by the player, a thread at the lowest
// priority sends one line to server/census a minute after start and then every 5 minutes:
//   <a number drawn at each start> <windows|linux|steamdeck> <version> <average fps> <output WxH> <render scale %>
// The server adds the country Cloudflare gives it and keeps no address. Nothing else is sent: no name, no account,
// no file, no hardware id. The thread sleeps between hellos and the game never waits for it; a failed hello is dropped.
// WinHTTP (Windows) and libcurl (Linux, the Steam Deck) are loaded at run time, so a machine without them only loses
// the count. Off in test runs (ACR_HIDDEN_WINDOW, ACR_INPUT_SCRIPT): they are not players.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "gfx.h"
#include "host.h"
#include "platform/platform.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#else
#include <dlfcn.h>
#endif

#ifndef CENSUS_HOST
#define CENSUS_HOST ""
#endif
#define CENSUS_PATH "/v1/hello"
#define FIRST_MS (60u * 1000u)
#define EVERY_MS (5u * 60u * 1000u)

#ifdef _WIN32
typedef HINTERNET(WINAPI *OpenFn)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
typedef HINTERNET(WINAPI *ConnectFn)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
typedef HINTERNET(WINAPI *RequestFn)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR *, DWORD);
typedef BOOL(WINAPI *SendFn)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
typedef BOOL(WINAPI *ReceiveFn)(HINTERNET, LPVOID);
typedef BOOL(WINAPI *TimeoutsFn)(HINTERNET, int, int, int, int);
typedef BOOL(WINAPI *CloseFn)(HINTERNET);

static int post(const char *body) {
    static const char host[] = CENSUS_HOST;
    if (!host[0]) return 0;
    static HMODULE dll;
    static OpenFn open_;
    static ConnectFn connect_;
    static RequestFn request_;
    static SendFn send_;
    static ReceiveFn receive_;
    static TimeoutsFn timeouts_;
    static CloseFn close_;
    if (!dll) {
        dll = LoadLibraryW(L"winhttp.dll");
        if (!dll) return 0;
        open_ = (OpenFn)(void *)GetProcAddress(dll, "WinHttpOpen");
        connect_ = (ConnectFn)(void *)GetProcAddress(dll, "WinHttpConnect");
        request_ = (RequestFn)(void *)GetProcAddress(dll, "WinHttpOpenRequest");
        send_ = (SendFn)(void *)GetProcAddress(dll, "WinHttpSendRequest");
        receive_ = (ReceiveFn)(void *)GetProcAddress(dll, "WinHttpReceiveResponse");
        timeouts_ = (TimeoutsFn)(void *)GetProcAddress(dll, "WinHttpSetTimeouts");
        close_ = (CloseFn)(void *)GetProcAddress(dll, "WinHttpCloseHandle");
    }
    if (!open_ || !connect_ || !request_ || !send_ || !receive_ || !timeouts_ || !close_) return 0;
    int ok = 0;
    HINTERNET session = open_(L"AgeOfCalamityRecomp", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return 0;
    timeouts_(session, 5000, 5000, 8000, 8000);
    HINTERNET connection = connect_(session, L"" CENSUS_HOST, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connection ? request_(connection, L"POST", L"" CENSUS_PATH, NULL, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                   : NULL;
    if (request) {
        DWORD n = (DWORD)strlen(body);
        ok = send_(request, L"Content-Type: text/plain\r\n", (DWORD)-1, (LPVOID)body, n, n, 0) &&
             receive_(request, NULL);
        close_(request);
    }
    if (connection) close_(connection);
    close_(session);
    return ok;
}
#else
typedef void *(*InitFn)(void);
typedef int (*SetoptFn)(void *, int, ...);
typedef int (*PerformFn)(void *);
typedef void (*CleanupFn)(void *);
enum { OPT_TIMEOUT = 13, OPT_NOSIGNAL = 99, OPT_URL = 10002, OPT_POSTFIELDS = 10015, OPT_USERAGENT = 10018 };

static int post(const char *body) {
    static const char host[] = CENSUS_HOST;
    if (!host[0]) return 0;
    static void *lib;
    static InitFn init_;
    static SetoptFn setopt_;
    static PerformFn perform_;
    static CleanupFn cleanup_;
    if (!lib) {
        lib = dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);
        if (!lib) lib = dlopen("libcurl-gnutls.so.4", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return 0;
        init_ = (InitFn)dlsym(lib, "curl_easy_init");
        setopt_ = (SetoptFn)dlsym(lib, "curl_easy_setopt");
        perform_ = (PerformFn)dlsym(lib, "curl_easy_perform");
        cleanup_ = (CleanupFn)dlsym(lib, "curl_easy_cleanup");
    }
    if (!init_ || !setopt_ || !perform_ || !cleanup_) return 0;
    void *curl = init_();
    if (!curl) return 0;
    setopt_(curl, OPT_URL, "https://" CENSUS_HOST CENSUS_PATH);
    setopt_(curl, OPT_POSTFIELDS, body);
    setopt_(curl, OPT_USERAGENT, "AgeOfCalamityRecomp");
    setopt_(curl, OPT_TIMEOUT, 10L);
    setopt_(curl, OPT_NOSIGNAL, 1L);
    int ok = perform_(curl) == 0;
    cleanup_(curl);
    return ok;
}
#endif

static const char *system_name(void) {
#ifdef _WIN32
    return "windows";
#else
    return strcmp(cfg_device_profile(), "deck") ? "linux" : "steamdeck";
#endif
}

static void census_thread(void *arg) {
    (void)arg;
    plat_thread_priority(PLAT_PRIO_LOWEST);
    uint8_t raw[16];
    if (!plat_random(raw, sizeof raw)) return;
    char id[33];
    for (int i = 0; i < 16; i++) snprintf(id + 2 * i, 3, "%02x", raw[i]);
    char version[25];
    snprintf(version, sizeof version, "%s", rt_port_version);
    version[strcspn(version, "+ ")] = 0;   // 0.4.0+973c626: the release
    int sent = 0, failed = 0;
    uint64_t frames = gfx_stats().frames, at = plat_now_ns();
    for (uint32_t wait = FIRST_MS;; wait = EVERY_MS) {
        plat_sleep_ms(wait);
        uint64_t f = gfx_stats().frames, t = plat_now_ns();
        double secs = (double)(t - at) / 1e9;
        unsigned fps = secs > 0 ? (unsigned)(((double)(f - frames)) / secs + 0.5) : 0;
        frames = f, at = t;
        if (!cfg_bool("ACR_SHARE_INFO")) continue;   // switched off in F1: nothing leaves
        unsigned out[2], scene[2];
        res_sizes(out, scene);
        unsigned scale = out[0] ? (scene[0] * 100 + out[0] / 2) / out[0] : 100;
        char body[160];
        snprintf(body, sizeof body, "%s %s %s %u %ux%u %u", id, system_name(), version, fps > 999 ? 999 : fps,
                 out[0], out[1], scale < 10 ? 10 : scale > 999 ? 999 : scale);
        if (post(body)) sent++;
        else failed++;
        if (sent + failed == 1) rt_log("census: first hello %s", sent ? "sent" : "not sent (no connection)");
    }
}

void census_start(void) {
    static const char host[] = CENSUS_HOST;
    if (!host[0]) {
        rt_log("census: disabled (no endpoint configured)");
        return;
    }
    if (getenv("ACR_HIDDEN_WINDOW") || getenv("ACR_INPUT_SCRIPT")) return;
    rt_log("census: %s (F1 > Advanced > Share info)", cfg_bool("ACR_SHARE_INFO") ? "on" : "off");
    plat_thread_spawn(census_thread, NULL, "census", 256u << 10);
}
