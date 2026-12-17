// MK8 amiibo (nfp:user): virtual NFC reader for user-supplied NTAG215 .bin dumps.
// Protocol and struct layouts follow Horizon OS nn::nfp::detail::IUser (libnx / Switchbrew).
#include "hle.h"
#include "ipc.h"
#include "kernel.h"
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NFP_DEVICE_NOT_FOUND   MAKE_RESULT(115, 64)
#define NFP_WRONG_STATE        MAKE_RESULT(115, 73)
#define NFP_TAG_NOT_FOUND      MAKE_RESULT(115, 97)
#define NFP_APP_AREA_NOT_FOUND MAKE_RESULT(115, 128)
#define NFP_INVALID_ARG        MAKE_RESULT(115, 131)

#define NFP_DEVICE_ID 1u

enum { NFP_NON_INITIALIZED = 0, NFP_INITIALIZED = 1 };

enum {
    NFP_DEV_INITIALIZED = 0,
    NFP_DEV_SEARCHING   = 1,
    NFP_DEV_TAG_FOUND   = 2,
    NFP_DEV_TAG_REMOVED = 3,
    NFP_DEV_TAG_MOUNTED = 4,
    NFP_DEV_UNAVAILABLE = 5,
};

typedef struct {
    bool present;
    uint8_t uid[7];
    uint8_t head[4];  // NTAG215 0x54..0x57
    uint8_t tail[4];  // NTAG215 0x58..0x5B
    char name[64];
} NfpVirtualTag;

typedef struct {
    int state;
    int device_state;
    KEvent *activate_ev;
    KEvent *deactivate_ev;
    KEvent *avail_ev;
} NfpUserState;

static pthread_mutex_t g_nfp_lock = PTHREAD_MUTEX_INITIALIZER;
static NfpUserState *g_nfp_active_user;
static NfpVirtualTag g_nfp_tag;
static NfpVirtualTag g_nfp_pending_tag;
static bool g_nfp_prompt_pending;

static void nfp_signal_event(KEvent *ev) {
    if (!ev) return;
    pthread_mutex_lock(&g_klock);
    kernel_signal(ev);
    pthread_mutex_unlock(&g_klock);
}

static uint32_t nfp_new_event(KEvent **out_ev) {
    uint32_t writable = 0, readable = 0;
    KEvent *ev = kernel_create_event_pair(&writable, &readable);
    if (out_ev) *out_ev = ev;
    return readable;
}

static bool nfp_valid_handle(const IpcReq *req) {
    if (!req->data || req->data_size < 8) return false;
    return IN(uint32_t, 0) == NFP_DEVICE_ID;
}

static bool nfp_write_buf(IpcReq *req, const void *src, size_t size) {
    IpcBuf *buf = out_buf(req, 0);
    if (!buf || !buf->addr || buf->size < size) return false;
    memcpy((void *)(uintptr_t)buf->addr, src, size);
    return true;
}

static void nfp_fill_tag_info(uint8_t out[0x58], const NfpVirtualTag *tag) {
    memset(out, 0, 0x58);
    memcpy(out, tag->uid, 7);
    out[0x0A] = 7;  // uuid_length
    uint32_t protocol = 1u;  // NfcProtocol_TypeA
    uint32_t tag_type = 2u;  // NfcTagType_Type2 (NTAG215)
    memcpy(out + 0x20, &protocol, 4);
    memcpy(out + 0x24, &tag_type, 4);
}

static void nfp_fill_model_info(uint8_t out[0x40], const NfpVirtualTag *tag) {
    memset(out, 0, 0x40);
    out[0x00] = tag->head[0];  // character_id[0] (game_character_id hi)
    out[0x01] = tag->head[1];  // character_id[1] (game_character_id lo)
    out[0x02] = tag->head[2];  // character_id[2] (character_variant)
    out[0x03] = tag->tail[2];  // series_id
    out[0x04] = tag->tail[1];  // numbering_id lo (byte-swapped from NTAG215 BE)
    out[0x05] = tag->tail[0];  // numbering_id hi
    out[0x06] = tag->head[3];  // nfp_type (figure_type)
}

static void nfp_fill_common_info(uint8_t out[0x40]) {
    memset(out, 0, 0x40);
    uint16_t year = 2024;
    uint16_t write_counter = 1;
    uint32_t app_area_size = 0xD8;
    memcpy(out + 0x00, &year, 2);
    out[0x02] = 1;
    out[0x03] = 1;
    memcpy(out + 0x04, &write_counter, 2);
    memcpy(out + 0x08, &app_area_size, 4);
}

static void nfp_fill_register_info(uint8_t out[0x100], const NfpVirtualTag *tag) {
    memset(out, 0, 0x100);
    uint16_t year = 2024;
    memcpy(out + 0x58, &year, 2);
    out[0x5A] = 1;
    out[0x5B] = 1;
    const char *label = tag->name[0] ? tag->name : "amiibo";
    snprintf((char *)(out + 0x5C), 41, "%s", label);
}

static void nfp_stage_tag(const NfpVirtualTag *tag) {
    KEvent *to_deactivate = NULL;
    KEvent *to_activate = NULL;
    pthread_mutex_lock(&g_nfp_lock);
    g_nfp_prompt_pending = false;
    if (g_nfp_active_user &&
        (g_nfp_active_user->device_state == NFP_DEV_TAG_FOUND ||
         g_nfp_active_user->device_state == NFP_DEV_TAG_MOUNTED)) {
        // Previous tag is still mounted: lift it first so MK8D runs StopDetection -> StartDetection,
        // and StartDetection will immediately present g_nfp_pending_tag.
        g_nfp_pending_tag = *tag;
        g_nfp_pending_tag.present = true;
        g_nfp_tag.present = false;
        g_nfp_tag.name[0] = '\0';
        g_nfp_active_user->device_state = NFP_DEV_TAG_REMOVED;
        to_deactivate = g_nfp_active_user->deactivate_ev;
    } else {
        g_nfp_tag = *tag;
        g_nfp_tag.present = true;
        g_nfp_pending_tag.present = false;
        if (g_nfp_active_user &&
            (g_nfp_active_user->device_state == NFP_DEV_SEARCHING ||
             g_nfp_active_user->device_state == NFP_DEV_TAG_REMOVED)) {
            g_nfp_active_user->device_state = NFP_DEV_TAG_FOUND;
            to_activate = g_nfp_active_user->activate_ev;
        }
    }
    pthread_mutex_unlock(&g_nfp_lock);
    if (to_deactivate) nfp_signal_event(to_deactivate);
    if (to_activate) nfp_signal_event(to_activate);
    LOG("[nfp] virtual amiibo tapped: %s (%02x%02x%02x%02x %02x%02x%02x%02x)\n",
        tag->name, tag->head[0], tag->head[1], tag->head[2], tag->head[3],
        tag->tail[0], tag->tail[1], tag->tail[2], tag->tail[3]);
}

bool mk8_nfp_validate_bin_file(const char *path) {
    if (!path || !*path) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t raw[1025];
    size_t n = fread(raw, 1, sizeof raw, f);
    fclose(f);
    return n >= 532 && n <= 1024 && raw[0x5B] == 0x02;
}

bool mk8_nfp_tap_bin_file(const char *path, char *err, size_t err_size) {
    if (err && err_size) err[0] = '\0';
    if (!path || !*path) {
        if (err && err_size) snprintf(err, err_size, "Empty file path");
        return false;
    }
    FILE *f = fopen(path, "rb");
    if (!f) {
        if (err && err_size) snprintf(err, err_size, "Could not open file (%s)", strerror(errno));
        return false;
    }
    uint8_t raw[1025];
    size_t n = fread(raw, 1, sizeof raw, f);
    fclose(f);
    if (n < 532 || n > 1024) {
        if (err && err_size) snprintf(err, err_size, "Invalid amiibo .bin size (%zu bytes)", n);
        return false;
    }
    if (raw[0x5B] != 0x02) {
        if (err && err_size) snprintf(err, err_size, "File is not a valid amiibo dump");
        return false;
    }
    NfpVirtualTag tag;
    memset(&tag, 0, sizeof tag);
    // NTAG215 UID: bytes 0..2 and 4..7 (byte 3 is BCC0)
    tag.uid[0] = raw[0x00];
    tag.uid[1] = raw[0x01];
    tag.uid[2] = raw[0x02];
    tag.uid[3] = raw[0x04];
    tag.uid[4] = raw[0x05];
    tag.uid[5] = raw[0x06];
    tag.uid[6] = raw[0x07];
    memcpy(tag.head, raw + 0x54, 4);
    memcpy(tag.tail, raw + 0x58, 4);
    const char *base = strrchr(path, '/');
    const char *bslash = strrchr(path, '\\');
    if (bslash && (!base || bslash > base)) base = bslash;
    snprintf(tag.name, sizeof tag.name, "%s", base ? base + 1 : path);
    nfp_stage_tag(&tag);
    return true;
}

void mk8_nfp_remove_tag(void) {
    KEvent *to_deactivate = NULL;
    pthread_mutex_lock(&g_nfp_lock);
    g_nfp_tag.present = false;
    g_nfp_tag.name[0] = '\0';
    if (g_nfp_active_user && (g_nfp_active_user->device_state == NFP_DEV_TAG_FOUND ||
                              g_nfp_active_user->device_state == NFP_DEV_TAG_MOUNTED)) {
        g_nfp_active_user->device_state = NFP_DEV_TAG_REMOVED;
        to_deactivate = g_nfp_active_user->deactivate_ev;
    }
    pthread_mutex_unlock(&g_nfp_lock);
    if (to_deactivate) nfp_signal_event(to_deactivate);
}

bool mk8_nfp_is_searching(void) {
    pthread_mutex_lock(&g_nfp_lock);
    bool searching = g_nfp_active_user && g_nfp_active_user->state == NFP_INITIALIZED &&
                     g_nfp_active_user->device_state >= NFP_DEV_SEARCHING &&
                     g_nfp_active_user->device_state <= NFP_DEV_TAG_MOUNTED;
    pthread_mutex_unlock(&g_nfp_lock);
    return searching;
}

bool mk8_nfp_consume_prompt(void) {
    pthread_mutex_lock(&g_nfp_lock);
    bool pending = g_nfp_prompt_pending;
    g_nfp_prompt_pending = false;
    pthread_mutex_unlock(&g_nfp_lock);
    return pending;
}

int mk8_nfp_ui_status(char *active_name, size_t name_size) {
    int status = 0;
    pthread_mutex_lock(&g_nfp_lock);
    if (active_name && name_size) {
        const char *name = g_nfp_pending_tag.present ? g_nfp_pending_tag.name
                         : g_nfp_tag.present ? g_nfp_tag.name : "";
        snprintf(active_name, name_size, "%s", name);
    }
    if (g_nfp_active_user) {
        if (g_nfp_active_user->device_state == NFP_DEV_SEARCHING) status = 1;
        else if (g_nfp_active_user->device_state == NFP_DEV_TAG_FOUND ||
                 g_nfp_active_user->device_state == NFP_DEV_TAG_MOUNTED) status = 2;
    }
    pthread_mutex_unlock(&g_nfp_lock);
    return status;
}

static void nfp_user_close(Service *s) {
    pthread_mutex_lock(&g_nfp_lock);
    if (g_nfp_active_user == s->state) g_nfp_active_user = NULL;
    g_nfp_prompt_pending = false;
    g_nfp_tag.present = false;
    g_nfp_tag.name[0] = '\0';
    pthread_mutex_unlock(&g_nfp_lock);
    free(s->state);
    s->state = NULL;
}

void mk8_nfp_user_interface(Service *s, IpcReq *req, IpcResp *resp) {
    NfpUserState *u = s->state;
    KEvent *signal_activate = NULL;
    KEvent *signal_deactivate = NULL;

    pthread_mutex_lock(&g_nfp_lock);
    switch (req->cmd) {
    case 0:  // Initialize
        u->state = NFP_INITIALIZED;
        u->device_state = NFP_DEV_INITIALIZED;
        g_nfp_active_user = u;
        break;
    case 1:  // Finalize
        u->state = NFP_NON_INITIALIZED;
        u->device_state = NFP_DEV_INITIALIZED;
        g_nfp_prompt_pending = false;
        g_nfp_tag.present = false;
        g_nfp_tag.name[0] = '\0';
        if (g_nfp_active_user == u) g_nfp_active_user = NULL;
        break;
    case 2: {  // ListDevices
        uint32_t handle[2] = {NFP_DEVICE_ID, 0};
        if (nfp_write_buf(req, handle, sizeof handle)) {
            OUT(int32_t, 0) = 1;
            resp_size(resp, 4);
        } else {
            OUT(int32_t, 0) = 0;
            resp_size(resp, 4);
            resp->result = NFP_INVALID_ARG;
        }
        break;
    }
    case 3:  // StartDetection
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        u->device_state = NFP_DEV_SEARCHING;
        if (g_nfp_pending_tag.present) {
            g_nfp_tag = g_nfp_pending_tag;
            g_nfp_tag.present = true;
            memset(&g_nfp_pending_tag, 0, sizeof g_nfp_pending_tag);
        }
        if (g_nfp_tag.present) {
            u->device_state = NFP_DEV_TAG_FOUND;
            signal_activate = u->activate_ev;
        } else {
            g_nfp_prompt_pending = true;
        }
        break;
    case 4:  // StopDetection
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        if (u->device_state == NFP_DEV_TAG_FOUND || u->device_state == NFP_DEV_TAG_MOUNTED) {
            g_nfp_tag.present = false;
            g_nfp_tag.name[0] = '\0';
        }
        g_nfp_prompt_pending = false;
        u->device_state = NFP_DEV_INITIALIZED;
        break;
    case 5:  // Mount
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        if (!g_nfp_tag.present || (u->device_state != NFP_DEV_TAG_FOUND && u->device_state != NFP_DEV_TAG_MOUNTED)) {
            resp->result = NFP_TAG_NOT_FOUND;
            break;
        }
        u->device_state = NFP_DEV_TAG_MOUNTED;
        break;
    case 6:  // Unmount
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        g_nfp_tag.present = false;
        g_nfp_tag.name[0] = '\0';
        if (u->device_state == NFP_DEV_TAG_MOUNTED || u->device_state == NFP_DEV_TAG_FOUND) {
            u->device_state = NFP_DEV_TAG_REMOVED;
            signal_deactivate = u->deactivate_ev;
        }
        break;
    case 7:  // OpenApplicationArea
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        resp->result = NFP_APP_AREA_NOT_FOUND;
        break;
    case 10: case 11:  // Flush, Restore
        if (!nfp_valid_handle(req)) resp->result = NFP_DEVICE_NOT_FOUND;
        break;
    case 13: {  // GetTagInfo
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        if (!g_nfp_tag.present) { resp->result = NFP_TAG_NOT_FOUND; break; }
        uint8_t info[0x58];
        nfp_fill_tag_info(info, &g_nfp_tag);
        if (!nfp_write_buf(req, info, sizeof info)) resp->result = NFP_INVALID_ARG;
        break;
    }
    case 14: {  // GetRegisterInfo
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        if (u->device_state != NFP_DEV_TAG_MOUNTED || !g_nfp_tag.present) { resp->result = NFP_WRONG_STATE; break; }
        uint8_t info[0x100];
        nfp_fill_register_info(info, &g_nfp_tag);
        if (!nfp_write_buf(req, info, sizeof info)) resp->result = NFP_INVALID_ARG;
        break;
    }
    case 15: {  // GetCommonInfo
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        if (u->device_state != NFP_DEV_TAG_MOUNTED || !g_nfp_tag.present) { resp->result = NFP_WRONG_STATE; break; }
        uint8_t info[0x40];
        nfp_fill_common_info(info);
        if (!nfp_write_buf(req, info, sizeof info)) resp->result = NFP_INVALID_ARG;
        break;
    }
    case 16: {  // GetModelInfo
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        if (u->device_state != NFP_DEV_TAG_MOUNTED || !g_nfp_tag.present) { resp->result = NFP_WRONG_STATE; break; }
        uint8_t info[0x40];
        nfp_fill_model_info(info, &g_nfp_tag);
        if (!nfp_write_buf(req, info, sizeof info)) resp->result = NFP_INVALID_ARG;
        break;
    }
    case 17:  // AttachActivateEvent
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        resp->copy_handles[resp->ncopy++] = nfp_new_event(&u->activate_ev);
        break;
    case 18:  // AttachDeactivateEvent
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        resp->copy_handles[resp->ncopy++] = nfp_new_event(&u->deactivate_ev);
        break;
    case 19:  // GetState
        OUT(uint32_t, 0) = (uint32_t)u->state;
        resp_size(resp, 4);
        break;
    case 20:  // GetDeviceState
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        OUT(uint32_t, 0) = (uint32_t)u->device_state;
        resp_size(resp, 4);
        break;
    case 21:  // GetNpadId
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        OUT(uint32_t, 0) = 0u;  // NpadIdType_No1 (Player 1)
        resp_size(resp, 4);
        break;
    case 22:  // GetApplicationAreaSize
        if (!nfp_valid_handle(req)) { resp->result = NFP_DEVICE_NOT_FOUND; break; }
        OUT(uint32_t, 0) = 0xD8u;
        resp_size(resp, 4);
        break;
    case 23:  // AttachAvailabilityChangeEvent
        resp->copy_handles[resp->ncopy++] = nfp_new_event(&u->avail_ev);
        break;
    default: {
        static int logged;
        if (logged++ < 20) LOG("[nfp] IUser unhandled cmd %u\n", req->cmd);
        resp->result = NFP_DEVICE_NOT_FOUND;
        break;
    }
    }
    pthread_mutex_unlock(&g_nfp_lock);

    if (signal_activate) nfp_signal_event(signal_activate);
    if (signal_deactivate) nfp_signal_event(signal_deactivate);
}

RT_ON_RESET(mk8_nfp_reset) {
    pthread_mutex_lock(&g_nfp_lock);
    g_nfp_active_user = NULL;
    g_nfp_prompt_pending = false;
    memset(&g_nfp_tag, 0, sizeof g_nfp_tag);
    memset(&g_nfp_pending_tag, 0, sizeof g_nfp_pending_tag);
    pthread_mutex_unlock(&g_nfp_lock);
}

SERVICE("nfp:user", mk8_nfp_user) {
    (void)s;
    if (req->cmd == 0) {  // CreateUserInterface
        NfpUserState *u = calloc(1, sizeof *u);
        if (!u) FATAL("nfp: out of host memory\n");
        Service *user = service_new("IUser", mk8_nfp_user_interface, u);
        user->on_close = nfp_user_close;
        ipc_return_object(resp, user);
        return;
    }
    LOG("[nfp] nfp:user cmd %u (ok)\n", req->cmd);
}
