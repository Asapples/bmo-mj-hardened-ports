// Discord status (F1 > Advanced > Discord status, ACR_DISCORD, on by default): the player's Discord profile shows the
// game, the time since launch and two buttons (the repository, the Discord server) in the menu language, through the
// local Discord client's IPC pipe (Windows) or socket (Linux, the Steam Deck; the Flatpak and Snap clients' folders
// too). No library: the protocol is a frame header (op, length, little-endian) and a JSON body. A thread at the lowest
// priority sends the activity on connecting, when the menu language changes and every 5 minutes (which also notices a
// client that went away); without a Discord client it tries again every 30 s. Nothing goes to the network from here:
// the local client does that. Off in test runs (ACR_HIDDEN_WINDOW, ACR_INPUT_SCRIPT).
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cfg.h"
#include "host.h"
#include "platform/platform.h"
#include "ui_text.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#define APP_ID "1579113635991789671"
#define REPO "https://github.com/eliasm4r/AgeOfCalamityRecomp"
#define INVITE "https://discord.gg/QynX7J6JFU"
#define LOOK_MS 5000u
#define REFRESH_S 300
#define RETRY_S 30

enum { OP_HANDSHAKE = 0, OP_FRAME = 1, OP_CLOSE = 2 };

#ifdef _WIN32
typedef HANDLE Conn;
#define NO_CONN INVALID_HANDLE_VALUE

static Conn conn_open(void) {
    for (int i = 0; i < 10; i++) {
        char name[64];
        snprintf(name, sizeof name, "\\\\.\\pipe\\discord-ipc-%d", i);
        HANDLE h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) return h;
    }
    return NO_CONN;
}
static int conn_write(Conn c, const void *p, uint32_t n) {
    DWORD w = 0;
    return WriteFile(c, p, n, &w, NULL) && w == n;
}
static int conn_read(Conn c, void *p, uint32_t n) {
    uint8_t *b = p;
    while (n) {
        DWORD r = 0;
        if (!ReadFile(c, b, n, &r, NULL) || !r) return 0;
        b += r, n -= r;
    }
    return 1;
}
static void conn_close(Conn c) { CloseHandle(c); }
static unsigned long self_pid(void) { return GetCurrentProcessId(); }
#else
typedef int Conn;
#define NO_CONN (-1)

static Conn conn_open(void) {
    const char *roots[] = {getenv("XDG_RUNTIME_DIR"), getenv("TMPDIR"), getenv("TMP"), getenv("TEMP"), "/tmp"};
    const char *subs[] = {"", "app/com.discordapp.Discord/", "snap.discord/", ".flatpak/dev.vencord.Vesktop/xdg-run/"};
    for (size_t r = 0; r < sizeof roots / sizeof *roots; r++) {
        if (!roots[r]) continue;
        for (size_t s = 0; s < sizeof subs / sizeof *subs; s++)
            for (int i = 0; i < 10; i++) {
                struct sockaddr_un a = {0};
                a.sun_family = AF_UNIX;
                snprintf(a.sun_path, sizeof a.sun_path, "%s/%sdiscord-ipc-%d", roots[r], subs[s], i);
                int fd = socket(AF_UNIX, SOCK_STREAM, 0);
                if (fd < 0) return NO_CONN;
                if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) return fd;
                close(fd);
            }
    }
    return NO_CONN;
}
static int conn_write(Conn c, const void *p, uint32_t n) {
    const uint8_t *b = p;
    while (n) {
        ssize_t w = send(c, b, n, MSG_NOSIGNAL);
        if (w <= 0) return 0;
        b += w, n -= (uint32_t)w;
    }
    return 1;
}
static int conn_read(Conn c, void *p, uint32_t n) {
    uint8_t *b = p;
    while (n) {
        ssize_t r = recv(c, b, n, 0);
        if (r <= 0) return 0;
        b += r, n -= (uint32_t)r;
    }
    return 1;
}
static void conn_close(Conn c) { close(c); }
static unsigned long self_pid(void) { return (unsigned long)getpid(); }
#endif

static int send_frame(Conn c, uint32_t op, const char *json) {
    uint32_t n = (uint32_t)strlen(json);
    uint8_t head[8];
    for (int i = 0; i < 4; i++) head[i] = (uint8_t)(op >> 8 * i), head[4 + i] = (uint8_t)(n >> 8 * i);
    return conn_write(c, head, 8) && conn_write(c, json, n);
}

// One answer from the client, dropped; 0 when the connection is gone. reply gets its start, for the log.
static int read_frame(Conn c, char *reply, size_t cap) {
    uint8_t head[8];
    if (!conn_read(c, head, 8)) return 0;
    uint32_t op = head[0] | head[1] << 8 | head[2] << 16 | (uint32_t)head[3] << 24;
    uint32_t n = head[4] | head[5] << 8 | head[6] << 16 | (uint32_t)head[7] << 24;
    if (n > (1u << 20)) return 0;
    char *b = malloc(n + 1u);
    if (!b) return 0;
    int ok = conn_read(c, b, n);
    b[ok ? n : 0] = 0;
    if (reply) snprintf(reply, cap, "%s", b);
    free(b);
    return ok && op != OP_CLOSE;
}

static int send_activity(Conn c, int64_t since) {
    static unsigned nonce;
    char json[1024];
    snprintf(json, sizeof json,
             "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"acr-%u\",\"args\":{\"pid\":%lu,\"activity\":{"
             "\"type\":0,\"timestamps\":{\"start\":%lld},"
             "\"buttons\":[{\"label\":\"%s\",\"url\":\"" REPO "\"},"
             "{\"label\":\"%s\",\"url\":\"" INVITE "\"}]}}}",
             ++nonce, self_pid(), (long long)since, ui_text(UI_RP_PLAY), ui_text(UI_RP_JOIN));
    if (!send_frame(c, OP_FRAME, json)) return 0;
    char reply[160];
    if (!read_frame(c, reply, sizeof reply)) return 0;
    if (strstr(reply, "\"evt\":\"ERROR\"")) rt_log("discord: the client refused the activity: %s", reply);
    return 1;
}

static void clear_activity(Conn c) {
    char json[160];
    snprintf(json, sizeof json, "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"acr-off\",\"args\":{\"pid\":%lu}}", self_pid());
    if (send_frame(c, OP_FRAME, json)) read_frame(c, NULL, 0);
}

static void discord_thread(void *arg) {
    (void)arg;
    plat_thread_priority(PLAT_PRIO_LOWEST);
    Conn c = NO_CONN;
    int logged = 0;
    int64_t next_try = 0, last_sent = 0;
    const int64_t since = (int64_t)time(NULL);   // the session's start: the timer runs from launch
    const char *shown_lang = NULL;                // a text of the menu language last sent; NULL: nothing sent
    for (;; plat_sleep_ms(LOOK_MS)) {
        int64_t now = (int64_t)time(NULL);
        if (!cfg_bool("ACR_DISCORD")) {
            if (c != NO_CONN) {
                clear_activity(c);
                conn_close(c);
                c = NO_CONN;
                rt_log("discord: status off (F1)");
            }
            continue;
        }
        if (c == NO_CONN) {
            if (now < next_try) continue;
            next_try = now + RETRY_S;
            c = conn_open();
            if (c == NO_CONN) {
                if (!logged++) rt_log("discord: no Discord client running; trying again every %d s", RETRY_S);
                continue;
            }
            char reply[160];
            if (!send_frame(c, OP_HANDSHAKE, "{\"v\":1,\"client_id\":\"" APP_ID "\"}") ||
                !read_frame(c, reply, sizeof reply) || !strstr(reply, "\"cmd\":\"DISPATCH\"")) {   // READY comes as a DISPATCH
                rt_log("discord: the client did not accept the connection: %s", reply);
                conn_close(c);
                c = NO_CONN;
                continue;
            }
            rt_log("discord: connected; the profile shows the game");
            shown_lang = NULL;
        }
        const char *lang_now = ui_text(UI_RP_PLAY);
        if (lang_now == shown_lang && now - last_sent < REFRESH_S) continue;
        if (!send_activity(c, since)) {
            rt_log("discord: the client went away");
            conn_close(c);
            c = NO_CONN;
            continue;
        }
        shown_lang = lang_now;
        last_sent = now;
    }
}

void discord_start(void) {
    if (getenv("ACR_HIDDEN_WINDOW") || getenv("ACR_INPUT_SCRIPT")) return;
    plat_thread_spawn(discord_thread, NULL, "discord", 256u << 10);
}
