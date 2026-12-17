#include "service.h"
#include <modrelay/native.h>
#include <modrelay/text.h>
#include <3ds/applets/swkbd.h>
#include <3ds/ipc.h>
#include <3ds/result.h>
#include <3ds/services/apt.h>
#include <3ds/services/gspgpu.h>
#include <3ds/svc.h>

enum { NativeError = -1, PageSize = 0x1000 };
#define SessionLimit ((Result)0xd0401834)
_Static_assert(sizeof(SwkbdState) == 0x400, "Unexpected keyboard applet ABI");
_Static_assert(sizeof(aptCaptureBufInfo) == 0x20, "Unexpected capture info ABI");

static u64 deadline_after(unsigned seconds) {
    return svcGetSystemTick() + (u64)seconds * 268123480u;
}

Result mr_3ds_call_service(Handle service) {
    Result rc = svcSendSyncRequest(service);
    return R_FAILED(rc) ? rc : (Result)getThreadCommandBuffer()[1];
}

Result mr_3ds_get_service(Handle srv, Handle *service, const char *name) {
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(5, 4, 0);
    cmd[1] = cmd[2] = 0;
    char *packed = (char *)&cmd[1];
    unsigned size = 0;
    while (size < 8 && name[size]) {
        packed[size] = name[size];
        ++size;
    }
    cmd[3] = size;
    cmd[4] = 1;
    Result rc = mr_3ds_call_service(srv);
    if (R_SUCCEEDED(rc)) *service = cmd[3];
    return rc;
}


Result mr_3ds_open_srv(Handle *srv) {
    Result rc = svcConnectToPort(srv, "srv:");
    if (R_FAILED(rc)) return rc;
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(1, 0, 2);
    cmd[1] = IPC_Desc_CurProcessId();
    cmd[2] = 0;
    rc = mr_3ds_call_service(*srv);
    if (R_FAILED(rc)) svcCloseHandle(*srv);
    return rc;
}

/* NS releases the single APT:U session slot only once it has handled the
 * previous close, so a request issued right after one can find the port full. */
static Result open_apt(Handle srv, Handle *apt) {
    const u64 deadline = deadline_after(1);
    Result rc;
    while ((rc = mr_3ds_get_service(srv, apt, "APT:U")) == SessionLimit && svcGetSystemTick() < deadline)
        svcSleepThread(1000000);
    return rc;
}

static void asciiToUtf16(u16 *out, const char *in) {
    while (*in) *out++ = (u8)*in++;
    *out = 0;
}

/* APT service ports have a single session on hardware. Keep the mutex
 * across open/request/close only, so the applet can use APT between calls. */
static Result call_apt(Handle srv, Handle lock) {
    Result rc = svcWaitSynchronization(lock, 3000000000LL);
    if (rc != 0) return R_FAILED(rc) ? rc : NativeError;

    u32 *cmd = getThreadCommandBuffer();
    const unsigned words = 1 + (cmd[0] & 0x3f) + ((cmd[0] >> 6) & 0x3f);
    u32 request[9];
    if (words > sizeof(request) / sizeof(request[0])) {
        svcReleaseMutex(lock);
        return NativeError;
    }
    for (unsigned i = 0; i < words; ++i) request[i] = cmd[i];

    Handle apt = 0;
    rc = open_apt(srv, &apt);
    if (R_SUCCEEDED(rc)) {
        for (unsigned i = 0; i < words; ++i) cmd[i] = request[i];
        rc = mr_3ds_call_service(apt);
        svcCloseHandle(apt);
    }
    svcReleaseMutex(lock);
    return rc;
}

static Result appletCommand(Handle srv, Handle lock, unsigned command, unsigned applet) {
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(command, 1, 0);
    cmd[1] = applet;
    return call_apt(srv, lock);
}

// Only consume messages sent by swkbd. APT can also hold system notifications.
static Result cancel_parameter(Handle srv, Handle lock, unsigned sender) {
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(0xf, 4, 0);
    cmd[1] = 1;
    cmd[2] = sender;
    cmd[3] = 1;
    cmd[4] = APPID_APPLICATION;
    Result rc = call_apt(srv, lock);
    return R_SUCCEEDED(rc) && !cmd[2] ? NativeError : rc;
}

// Only consume messages sent by swkbd. APT can also hold system notifications.
static Result waitParameter(Handle srv, Handle lock, unsigned applet, APT_Command signal,
                            void *buffer, unsigned capacity, unsigned expected_size,
                            unsigned seconds, Handle *received) {
    u32 *cmd = getThreadCommandBuffer();
    u32 *statics = getThreadStaticBuffers();
    const u32 saved[] = {statics[0], statics[1]};
    const u64 end = deadline_after(seconds);
    Result result = NativeError;
    while (svcGetSystemTick() < end) {
        statics[0] = IPC_Desc_StaticBuffer(capacity, 0);
        statics[1] = (u32)buffer;
        cmd[0] = IPC_MakeHeader(0xe, 2, 0);
        cmd[1] = APPID_APPLICATION;
        cmd[2] = capacity;
        Result rc = call_apt(srv, lock);
        if (R_SUCCEEDED(rc)) {
            const unsigned sender = cmd[2];
            const unsigned signal_received = cmd[3];
            const unsigned size_received = cmd[4];
            const Handle handle = cmd[6];
            if ((sender == applet || sender == APPID_NONE) && signal_received == (u32)signal) {
                // Glance already provides the capture handle and the keyboard
                // result payload. Acknowledge without transferring a second handle.
                result = cancel_parameter(srv, lock, sender);
                if (R_SUCCEEDED(result) && size_received != expected_size) result = NativeError;
                if (received && R_SUCCEEDED(result)) *received = handle;
                else if (handle) svcCloseHandle(handle);
                break;
            }
            if (handle) svcCloseHandle(handle);
        }
        svcSleepThread(10000000);
    }
    statics[0] = saved[0];
    statics[1] = saved[1];
    return result;
}

static Result serviceCommand(Handle service, unsigned command) {
    getThreadCommandBuffer()[0] = IPC_MakeHeader(command, 0, 0);
    return mr_3ds_call_service(service);
}

static unsigned capture_pixel_bytes(unsigned format) {
    if (format == GSP_RGBA8_OES) return 4;
    if (format == GSP_BGR8_OES) return 3;
    return 2;
}

static bool readable_frame(const u32 *framebuffer, unsigned pitch, unsigned rows) {
    const u32 address = (u32)framebuffer;
    if (!address || pitch > PageSize) return false;
    MemInfo info;
    PageInfo page;
    return R_SUCCEEDED(svcQueryMemory(&info, &page, address)) &&
           (info.perm & MEMPERM_READ) && info.base_addr <= address &&
           address - info.base_addr <= info.size &&
           pitch * rows <= info.size - (address - info.base_addr);
}

static bool capture_layout(Handle gpu, aptCaptureBufInfo *layout, GSPGPU_CaptureInfo *screens) {
    if (!gpu || R_FAILED(serviceCommand(gpu, 0x18))) return false;
    u32 response[8];
    for (unsigned i = 0; i < 8; ++i) response[i] = getThreadCommandBuffer()[2+i];
    for (unsigned i = 0; i < 2; ++i) {
        GSPGPU_CaptureInfoEntry *screen = &screens->screencapture[i];
        screen->framebuf0_vaddr = (u32 *)response[4*i];
        screen->framebuf1_vaddr = (u32 *)response[4*i+1];
        screen->format = response[4*i+2];
        screen->framebuf_widthbytesize = response[4*i+3];
        if (!screen->framebuf0_vaddr || (screen->format & 7) > GSP_RGBA4_OES ||
            screen->framebuf_widthbytesize < 240 * capture_pixel_bytes(screen->format & 7))
            return false;
    }
    layout->is3D = (screens->screencapture[0].format & 0x20) != 0 &&
                   screens->screencapture[0].framebuf1_vaddr != NULL;
    layout->top.format = screens->screencapture[0].format & 7;
    layout->bottom.format = screens->screencapture[1].format & 7;
    const unsigned top_bytes = capture_pixel_bytes(layout->top.format);
    const unsigned bottom_bytes = capture_pixel_bytes(layout->bottom.format);
    layout->bottom.leftOffset = layout->bottom.rightOffset = 0;
    layout->top.leftOffset = bottom_bytes * 0x14000;
    layout->top.rightOffset = layout->top.leftOffset + (layout->is3D ? top_bytes * 0x19000 : 0);
    layout->size = layout->top.rightOffset + top_bytes * 0x20000;
    return true;
}

static void capture_screen(u8 *dst, const u32 *framebuffer, unsigned pitch, unsigned rows, unsigned bpp) {
    const u8 *src = (const u8 *)framebuffer;
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < 240; ++x) {
            unsigned tile = (y / 8) * 32 + x / 8;
            unsigned mx = x & 7, my = y & 7;
            unsigned pixel = (mx & 1) | ((my & 1) << 1) | ((mx & 2) << 1) |
                             ((my & 2) << 2) | ((mx & 4) << 2) | ((my & 4) << 3);
            for (unsigned i = 0; i < bpp; ++i)
                dst[(tile * 64 + pixel) * bpp + i] = src[y * pitch + x * bpp + i];
        }
    }
}

static void copy_capture(Handle block, const aptCaptureBufInfo *layout, const GSPGPU_CaptureInfo *screens) {
    const u32 end = 0x14000000;
    for (u32 address = 0x10000000; address < end;) {
        MemInfo info;
        PageInfo page;
        if (R_FAILED(svcQueryMemory(&info, &page, address)) || !info.size ||
            info.base_addr > UINT32_MAX - info.size) return;
        u32 next = info.base_addr + info.size;
        if (next <= address) return;
        if (info.state == MEMSTATE_FREE && layout->size <= end - address &&
            layout->size <= next - address &&
            R_SUCCEEDED(svcMapMemoryBlock(block, address, MEMPERM_READWRITE, MEMPERM_READWRITE))) {
            u8 *mapped = (u8 *)address;
            const GSPGPU_CaptureInfoEntry *top = &screens->screencapture[0];
            const GSPGPU_CaptureInfoEntry *bottom = &screens->screencapture[1];
            if (readable_frame(bottom->framebuf0_vaddr, bottom->framebuf_widthbytesize, 320))
                capture_screen(mapped + layout->bottom.leftOffset, bottom->framebuf0_vaddr,
                               bottom->framebuf_widthbytesize, 320, capture_pixel_bytes(layout->bottom.format));
            if (readable_frame(top->framebuf0_vaddr, top->framebuf_widthbytesize, 400))
                capture_screen(mapped + layout->top.leftOffset, top->framebuf0_vaddr,
                               top->framebuf_widthbytesize, 400, capture_pixel_bytes(layout->top.format));
            if (layout->is3D && readable_frame(top->framebuf1_vaddr, top->framebuf_widthbytesize, 400))
                capture_screen(mapped + layout->top.rightOffset, top->framebuf1_vaddr,
                               top->framebuf_widthbytesize, 400, capture_pixel_bytes(layout->top.format));
            svcUnmapMemoryBlock(block, address);
            return;
        }
        address = next;
    }
}

static Result restore_gpu(Handle gpu) {
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(0x16, 1, 2);
    cmd[1] = 0;
    cmd[2] = IPC_Desc_SharedHandles(1);
    cmd[3] = CUR_PROCESS_HANDLE;
    Result rc = mr_3ds_call_service(gpu);
    return R_FAILED(rc) ? rc : serviceCommand(gpu, 0x1a);
}

static void unlock_applet_transition(Handle srv, Handle lock) {
    u8 input[4] = {0x10, 0, 0, 0}, output = 0;
    u32 *statics = getThreadStaticBuffers();
    const u32 saved[] = {statics[0], statics[1]};
    statics[0] = IPC_Desc_StaticBuffer(sizeof(output), 0);
    statics[1] = (u32)&output;
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(0x4b, 3, 2);
    cmd[1] = 7;
    cmd[2] = sizeof(input);
    cmd[3] = sizeof(output);
    cmd[4] = IPC_Desc_StaticBuffer(sizeof(input), 1);
    cmd[5] = (u32)input;
    call_apt(srv, lock);
    statics[0] = saved[0];
    statics[1] = saved[1];
}

static Result showKeyboard(mr_3ds_native *native, Handle srv, Handle lock, Handle shared, SwkbdState *config, u8 *parameter) {
    const unsigned applet = APPID_SOFTWARE_KEYBOARD;
    native->keyboard_stage = 7;
    Result rc = appletCommand(srv, lock, 0x18, applet);
    if (R_FAILED(rc)) return rc;

    const Handle gpu = native->gsp_handle ? *(const volatile Handle *)native->gsp_handle : 0;
    aptCaptureBufInfo capture = { .size = 0x80000, .top = {0, 0, 1},
                                 .bottom = {0x48000, 0x48000, 1} };
    GSPGPU_CaptureInfo screens = {0};
    const bool has_framebuffer = capture_layout(gpu, &capture, &screens);

    native->keyboard_stage = 8;
    u32 *cmd = getThreadCommandBuffer();
    const u64 ready = deadline_after(5);
    do {
        rc = appletCommand(srv, lock, 9, applet);
        if (R_SUCCEEDED(rc) && (cmd[2] & 0xff)) break;
        if (svcGetSystemTick() >= ready) return R_FAILED(rc) ? rc : NativeError;
        svcSleepThread(10000000);
    } while (true);

    native->keyboard_stage = 9;
    const u64 send_deadline = deadline_after(3);
    do {
        cmd[0] = IPC_MakeHeader(0xc, 4, 4);
        cmd[1] = APPID_APPLICATION;
        cmd[2] = applet;
        cmd[3] = APTCMD_REQUEST;
        cmd[4] = sizeof(capture);
        cmd[5] = IPC_Desc_SharedHandles(1);
        cmd[6] = 0;
        cmd[7] = IPC_Desc_StaticBuffer(sizeof(capture), 0);
        cmd[8] = (u32)&capture;
        rc = call_apt(srv, lock);
        if (R_SUCCEEDED(rc)) break;
        svcSleepThread(10000000);
    } while (svcGetSystemTick() < send_deadline);
    if (R_FAILED(rc)) return rc;

    native->keyboard_stage = 10;
    Handle capture_block = 0;
    rc = waitParameter(srv, lock, applet, APTCMD_RESPONSE, parameter, PageSize, 0, 3, &capture_block);
    if (R_FAILED(rc)) return rc;
    if (capture_block) {
        if (has_framebuffer) copy_capture(capture_block, &capture, &screens);
        svcCloseHandle(capture_block);
    }

    cmd[0] = IPC_MakeHeader(0x40, 1, 2);
    cmd[1] = sizeof(capture);
    cmd[2] = IPC_Desc_StaticBuffer(sizeof(capture), 0);
    cmd[3] = (u32)&capture;
    call_apt(srv, lock);

    native->keyboard_stage = 11;
    bool released_gpu = false;
    if (gpu && has_framebuffer) {
        serviceCommand(gpu, 0x19);
        rc = serviceCommand(gpu, 0x17);
        if (R_FAILED(rc)) return rc;
        released_gpu = true;
    }

    cmd[0] = IPC_MakeHeader(0x1e, 2, 4);
    cmd[1] = applet;
    cmd[2] = sizeof(*config);
    cmd[3] = IPC_Desc_SharedHandles(1);
    cmd[4] = shared;
    cmd[5] = IPC_Desc_StaticBuffer(sizeof(*config), 0);
    cmd[6] = (u32)config;
    rc = call_apt(srv, lock);
    if (R_SUCCEEDED(rc)) {
        native->keyboard_stage = 12;
        appletCommand(srv, lock, 0x43, APPID_APPLICATION);
        rc = waitParameter(srv, lock, applet, APTCMD_WAKEUP_EXIT, parameter, PageSize,
                           sizeof(*config), 300, NULL);
        if (R_SUCCEEDED(rc)) {
            const SwkbdState *reply = (const SwkbdState *)parameter;
            config->result = reply->result;
            config->text_offset = reply->text_offset;
            config->text_length = reply->text_length;
        }
    }
    if (released_gpu) {
        Result restored = restore_gpu(gpu);
        unlock_applet_transition(srv, lock);
        if (R_SUCCEEDED(rc) && R_FAILED(restored)) rc = restored;
    }
    return rc;
}

mr_transfer_status mr_3ds_text_keyboard(mr_3ds_native *native, const mr_text_prompt *prompt,
                                        char *out, unsigned capacity) {
    if (!prompt || !out || !capacity || !prompt->max_length || prompt->max_length > MR_TEXT_PROMPT_MAX)
        return MR_TRANSFER_INVALID_ARGUMENT;
    out[0] = 0;
    if (!native || !native->keyboard_active || !native->apt_parameter_event || !native->keyboard_address)
        return MR_TRANSFER_UNAVAILABLE;
    const volatile Handle *game_parameter_event = (const volatile Handle*)native->apt_parameter_event;
    Handle srv = 0;
    native->keyboard_stage = 1;
    Result rc = mr_3ds_open_srv(&srv);
    native->keyboard_result = (uint32_t)rc;
    if (R_FAILED(rc)) return MR_TRANSFER_UNAVAILABLE;
    mr_transfer_status status = MR_TRANSFER_UNAVAILABLE;
    Handle apt = 0, lock = 0, shared = 0;
    u32 page = 0, ignored;
    bool allocated = false;
    native->keyboard_stage = 2;
    rc = open_apt(srv, &apt);
    u32 *cmd = getThreadCommandBuffer();
    if (R_SUCCEEDED(rc)) {
        native->keyboard_stage = 3;
        cmd[0] = IPC_MakeHeader(1, 1, 0);
        cmd[1] = 0;
        rc = mr_3ds_call_service(apt);
        if (R_SUCCEEDED(rc)) lock = cmd[5];
        svcCloseHandle(apt);
        apt = 0;
    }
    if (R_SUCCEEDED(rc)) {
        native->keyboard_stage = 4;
        if (native->use_reserved_memory) {
            page = native->keyboard_address;
        } else {
            rc = svcControlMemory(&page, native->keyboard_address, 0, PageSize, MEMOP_ALLOC,
                                  MEMPERM_READ | MEMPERM_WRITE);
            allocated = R_SUCCEEDED(rc);
            if (!allocated) page = 0;
        }
    }
    if (R_SUCCEEDED(rc)) {
        native->keyboard_stage = 5;
        rc = svcCreateMemoryBlock(&shared, page, PageSize, MEMPERM_READ | MEMPERM_WRITE,
                                  MEMPERM_READ | MEMPERM_WRITE);
        if (R_FAILED(rc)) shared = 0;
    }
    if (R_SUCCEEDED(rc)) {
        native->keyboard_stage = 6;
        const u64 ready = deadline_after(10);
        do {
            rc = appletCommand(srv, lock, 9, APPID_APPLICATION);
            if (R_SUCCEEDED(rc) && cmd[2]) break;
            rc = NativeError;
            svcSleepThread(100000000);
        } while (svcGetSystemTick() < ready);
    }
    if (R_SUCCEEDED(rc)) {
        if (!*game_parameter_event) { rc = NativeError; goto cleanup; }
        *native->keyboard_active = 1;
        __sync_synchronize();

        // NS can return a full-size static descriptor even for the empty
        // capture acknowledgement. Use the same capacity as libctru.
        u32 parameter[PageSize / sizeof(u32)];
        // The text the keyboard opens with: the initial one, then a refused one.
        u16 input[MR_TEXT_PROMPT_MAX + 1];
        mr_utf8_to_utf16(prompt->initial, input, prompt->max_length + 1);
        bool invalid = false;
        for (;;) {
            SwkbdState config = {
                .type = SWKBD_TYPE_NORMAL, .num_buttons_m1 = 1,
                .valid_input = SWKBD_NOTEMPTY, .max_text_len = (u16)prompt->max_length,
                .default_qwerty = true, .button_submits_text = {[SWKBD_BUTTON_RIGHT] = true},
                .initial_text_offset = 0, .dict_offset = -1, .initial_status_offset = -1,
                .initial_learning_offset = -1, .shared_memory_size = PageSize, .version = 5,
                .result = SWKBD_NONE, .status_offset = -1, .learning_offset = -1, .text_offset = -1
            };
            mr_utf8_to_utf16(invalid && prompt->retry_title ? prompt->retry_title : prompt->title,
                             config.hint_text, SWKBD_MAX_HINT_TEXT_LEN + 1);
            asciiToUtf16(config.button_text[SWKBD_BUTTON_LEFT], "Annuler");
            asciiToUtf16(config.button_text[SWKBD_BUTTON_RIGHT], "Valider");
            for (unsigned i = 0; i <= prompt->max_length; ++i) ((u16 *)page)[i] = input[i];
            rc = showKeyboard(native, srv, lock, shared, &config, (u8 *)parameter);
            if (R_FAILED(rc)) break;
            if (config.result != SWKBD_D1_CLICK1) {
                if (config.result == SWKBD_D1_CLICK0) status = MR_TRANSFER_CANCELLED;
                break;
            }
            if (config.text_offset < 0 || (config.text_offset & 1) ||
                config.text_length > prompt->max_length ||
                (u32)config.text_offset > PageSize - 2u * config.text_length) {
                break;
            }
            const u16 *text = (const u16 *)(page + config.text_offset);
            for (unsigned i = 0; i < config.text_length; ++i) input[i] = text[i];
            input[config.text_length] = 0;
            if (mr_utf16_to_utf8(input, config.text_length, out, capacity) &&
                (!prompt->accept || prompt->accept(prompt->context, out))) {
                status = MR_TRANSFER_OK;
                break;
            }
            out[0] = 0;
            invalid = true;
        }
        // APT may still have a pending parameter addressed to the game.
        // Restore the SDK dispatcher and wake it only if such a message remains.
        u32 *statics = getThreadStaticBuffers();
        const u32 saved[] = {statics[0], statics[1]};
        statics[0] = IPC_Desc_StaticBuffer(sizeof(parameter), 0);
        statics[1] = (u32)parameter;
        cmd[0] = IPC_MakeHeader(0xe, 2, 0);
        cmd[1] = APPID_APPLICATION;
        cmd[2] = sizeof(parameter);
        const bool has_pending = R_SUCCEEDED(call_apt(srv, lock));
        statics[0] = saved[0];
        statics[1] = saved[1];
        if (has_pending && cmd[6]) svcCloseHandle(cmd[6]);
        if (*game_parameter_event) svcClearEvent(*game_parameter_event);
        __sync_synchronize();
        *native->keyboard_active = 0;
        if (has_pending && *game_parameter_event) svcSignalEvent(*game_parameter_event);
    }
cleanup:
    native->keyboard_result = (uint32_t)rc;
    if (shared) svcCloseHandle(shared);
    if (allocated) svcControlMemory(&ignored, page, 0, PageSize, MEMOP_FREE, 0);
    if (lock) svcCloseHandle(lock);
    svcCloseHandle(srv);
    return status;
}

static bool accept_endpoint(void *endpoint, const char *text) {
    return mr_parse_endpoint(text, endpoint);
}

static mr_transfer_status keyboard(void *context, const char *initial, mr_endpoint *endpoint) {
    char text[MR_ENDPOINT_TEXT_SIZE];
    const mr_text_prompt prompt = {"ModRelay - IPv4:port", NULL, "IPv4 ou port invalide", initial,
                                   MR_ENDPOINT_TEXT_SIZE - 1, accept_endpoint, endpoint};
    return mr_3ds_text_keyboard(context, &prompt, text, sizeof(text));
}

enum { SocketContextSize = 0x100000, SocketWouldBlock = -6,
       SocketInProgress = -26, SocketNotConnected = -56 };


static Result openSocketService(Handle srv, Handle *soc, Handle *memory, u32 *context, u32 address, bool reserved) {
    Result rc = mr_3ds_get_service(srv, soc, "soc:U");
    if (R_SUCCEEDED(rc)) {
        if (reserved) {
            *context = address;
        } else {
            rc = svcControlMemory(context, address, 0, SocketContextSize, MEMOP_ALLOC,
                                  MEMPERM_READ | MEMPERM_WRITE);
            if (R_FAILED(rc)) *context = 0;
        }
    }
    if (R_SUCCEEDED(rc)) {
        rc = svcCreateMemoryBlock(memory, *context, SocketContextSize, 0,
                                  MEMPERM_READ | MEMPERM_WRITE);
        if (R_FAILED(rc)) *memory = 0;
    }
    if (R_FAILED(rc)) return rc;
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(1, 1, 4);
    cmd[1] = SocketContextSize;
    cmd[2] = IPC_Desc_CurProcessId();
    cmd[3] = 0;
    cmd[4] = IPC_Desc_SharedHandles(1);
    cmd[5] = *memory;
    return mr_3ds_call_service(*soc);
}

enum { AcConfigSize = 0x200, NdmInfrastructure = 1 };

static Result ac_config_command(Handle ac, u8 *config, unsigned command, unsigned value) {
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(command, 1, 2);
    cmd[1] = value;
    cmd[2] = IPC_Desc_StaticBuffer(AcConfigSize, 0);
    cmd[3] = (u32)config;
    return mr_3ds_call_service(ac);
}

/* A title that has not asked for the network gets no access point: the system
 * drops the link when it starts. Claim infrastructure mode from NDM, as
 * Rosalina's socket layer does, then have AC connect if the link is down.
 * Both sessions stay open with the socket; closing them releases the link. */
static void hold_network(mr_3ds_native *native, Handle srv) {
    u32 *cmd = getThreadCommandBuffer();
    if (!native->ndm && R_SUCCEEDED(mr_3ds_get_service(srv, &native->ndm, "ndm:u"))) {
        cmd[0] = IPC_MakeHeader(9, 0, 0);  // Undo a title's SuspendScheduler.
        mr_3ds_call_service(native->ndm);
        cmd[0] = IPC_MakeHeader(1, 1, 2);
        cmd[1] = NdmInfrastructure;
        cmd[2] = IPC_Desc_CurProcessId();
        if (R_SUCCEEDED(mr_3ds_call_service(native->ndm))) {
            cmd[0] = IPC_MakeHeader(4, 0, 2);  // Keep NDM from switching modes.
            cmd[1] = IPC_Desc_CurProcessId();
            mr_3ds_call_service(native->ndm);
        }
    }
    if (native->ac || R_FAILED(mr_3ds_get_service(srv, &native->ac, "ac:u"))) return;
    const Handle ac = native->ac;
    cmd[0] = IPC_MakeHeader(0xd, 0, 0);
    if (R_FAILED(mr_3ds_call_service(ac)) || cmd[2]) return;  // Already connected.

    u8 config[AcConfigSize];
    u32 *statics = getThreadStaticBuffers();
    const u32 saved[] = {statics[0], statics[1]};
    statics[0] = IPC_Desc_StaticBuffer(AcConfigSize, 0);
    statics[1] = (u32)config;
    Handle connected = 0;
    cmd[0] = IPC_MakeHeader(1, 0, 0);
    Result rc = mr_3ds_call_service(ac);
    if (R_SUCCEEDED(rc)) rc = ac_config_command(ac, config, 0x25, 2);  // Network area.
    if (R_SUCCEEDED(rc)) rc = ac_config_command(ac, config, 0x22, 7);  // All three slots.
    if (R_SUCCEEDED(rc)) {
        cmd[0] = IPC_MakeHeader(0x2d, 2, 2);
        cmd[1] = cmd[2] = 0;
        cmd[3] = IPC_Desc_StaticBuffer(AcConfigSize, 0);
        cmd[4] = (u32)config;
        rc = mr_3ds_call_service(ac);
    }
    if (R_SUCCEEDED(rc)) rc = svcCreateEvent(&connected, RESET_ONESHOT);
    if (R_SUCCEEDED(rc)) {
        cmd[0] = IPC_MakeHeader(4, 0, 6);
        cmd[1] = IPC_Desc_CurProcessId();
        cmd[3] = IPC_Desc_SharedHandles(1);
        cmd[4] = connected;
        cmd[5] = IPC_Desc_StaticBuffer(AcConfigSize, 1);
        cmd[6] = (u32)config;
        if (R_SUCCEEDED(mr_3ds_call_service(ac))) svcWaitSynchronization(connected, 8000000000LL);
    }
    if (connected) svcCloseHandle(connected);
    statics[0] = saved[0];
    statics[1] = saved[1];
}

static void release_network(mr_3ds_native *native) {
    u32 *cmd = getThreadCommandBuffer();
    if (native->ac) svcCloseHandle(native->ac);
    if (native->ndm) {
        cmd[0] = IPC_MakeHeader(5, 0, 2);
        cmd[1] = IPC_Desc_CurProcessId();
        mr_3ds_call_service(native->ndm);
        cmd[0] = IPC_MakeHeader(2, 0, 2);
        cmd[1] = IPC_Desc_CurProcessId();
        mr_3ds_call_service(native->ndm);
        svcCloseHandle(native->ndm);
    }
    native->ac = native->ndm = 0;
}

static int socketReply(Handle soc) {
    Result rc = mr_3ds_call_service(soc);
    if (R_FAILED(rc)) {

        return -1;
    }
    return (int)getThreadCommandBuffer()[2];
}

static int newSocket(Handle soc) {
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(2, 3, 2);
    cmd[1] = 2;  // AF_INET
    cmd[2] = 1;  // SOCK_STREAM
    cmd[3] = 0;  // protocol selected by the service
    cmd[4] = IPC_Desc_CurProcessId();
    cmd[5] = 0;
    return socketReply(soc);
}

static bool connectPeer(Handle soc, int fd, const mr_endpoint *endpoint) {
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(0x13, 3, 2);
    cmd[1] = fd;
    cmd[2] = 4;  // F_SETFL
    cmd[3] = 4;  // O_NONBLOCK in the SOC ABI
    cmd[4] = IPC_Desc_CurProcessId();
    cmd[5] = 0;
    if (socketReply(soc) < 0) return false;

    u8 address[8] = {8, 2, endpoint->port >> 8, endpoint->port & 255};
    for (unsigned i = 0; i < 4; ++i) address[4 + i] = endpoint->address[i];
    cmd[0] = IPC_MakeHeader(6, 2, 4);
    cmd[1] = fd;
    cmd[2] = sizeof(address);
    cmd[3] = IPC_Desc_CurProcessId();
    cmd[4] = 0;
    cmd[5] = IPC_Desc_StaticBuffer(sizeof(address), 0);
    cmd[6] = (u32)address;
    int result = socketReply(soc);
    if (result == 0 || result == SocketWouldBlock || result == SocketInProgress) return true;

    return false;
}

enum { SocketChunk = 0x1fff };

/* Uses the static-buffer commands only. soc:U needs its mapped-buffer
 * commands from 0x2000 bytes, so callers stay within SocketChunk. */
static int sendOrReceive(Handle soc, int fd, u8 *data, unsigned size, bool send) {
    u32 *cmd = getThreadCommandBuffer();
    u32 *statics = getThreadStaticBuffers();
    const u32 saved[] = {statics[0], statics[1], statics[2], statics[3]};
    u8 emptyAddress[8] = {0};
    cmd[1] = fd;
    cmd[2] = size;
    cmd[3] = 0;
    cmd[4] = 0;
    cmd[5] = IPC_Desc_CurProcessId();
    cmd[6] = 0;
    if (send) {
        cmd[0] = IPC_MakeHeader(0xa, 4, 6);
        cmd[7] = IPC_Desc_StaticBuffer(size, 2);
        cmd[8] = (u32)data;
        cmd[9] = IPC_Desc_StaticBuffer(0, 1);
        cmd[10] = (u32)emptyAddress;
    } else {
        cmd[0] = IPC_MakeHeader(8, 4, 2);
        statics[0] = IPC_Desc_StaticBuffer(size, 0);
        statics[1] = (u32)data;
        statics[2] = IPC_Desc_StaticBuffer(0, 1);
        statics[3] = (u32)emptyAddress;
    }
    const int result = socketReply(soc);
    for (unsigned i = 0; i < 4; ++i) statics[i] = saved[i];
    return result;
}

static void close_socket(void *context) {
    mr_3ds_native *native = context;
    if (native->socket >= 0 && native->soc) {
        u32 *cmd = getThreadCommandBuffer();
        cmd[0] = IPC_MakeHeader(0xb, 1, 2);
        cmd[1] = native->socket;
        cmd[2] = IPC_Desc_CurProcessId();
        cmd[3] = 0;
        mr_3ds_call_service(native->soc);
    }
    // The service keeps the buffer until it is shut down, and a process whose
    // memory it still holds cannot end. Same order as libctru's socExit.
    if (native->soc_memory) svcCloseHandle(native->soc_memory);
    if (native->soc && native->soc_memory) {
        getThreadCommandBuffer()[0] = IPC_MakeHeader(0x19, 0, 0);  // Shutdown
        mr_3ds_call_service(native->soc);
    }
    if (native->soc) svcCloseHandle(native->soc);
    if (native->soc_context && !native->use_reserved_memory) {
        u32 ignored;
        svcControlMemory(&ignored, native->soc_context, 0, SocketContextSize, MEMOP_FREE, 0);
    }
    native->socket = -1;
    native->soc = native->soc_memory = native->soc_context = 0;
    release_network(native);
}

static bool open_socket(void *context, const mr_endpoint *endpoint) {
    mr_3ds_native *native = context;
    if (!native || !native->socket_address || native->soc) return false;
    Handle srv = 0;
    if (R_FAILED(mr_3ds_open_srv(&srv))) return false;
    native->socket = -1;
    hold_network(native, srv);
    const Result rc = openSocketService(srv, &native->soc, &native->soc_memory,
                                        &native->soc_context, native->socket_address,
                                        native->use_reserved_memory);
    svcCloseHandle(srv);
    if (R_SUCCEEDED(rc)) native->socket = newSocket(native->soc);
    if (native->socket >= 0 && connectPeer(native->soc, native->socket, endpoint)) {
        native->connecting = true;
        return true;
    }
    close_socket(context);
    return false;
}

/* Moves chunk after chunk until the socket takes or holds no more. A single
 * chunk per poll is less than one pose: snapshots from several players then
 * pile up in the socket and arrive later and later. An error after some
 * bytes waits for the next call. */
static int transfer(void *context, void *data, unsigned size, bool sending) {
    mr_3ds_native *native = context;
    unsigned done = 0;
    int result = 0;
    while (done < size) {
        const unsigned part = size - done < SocketChunk ? size - done : SocketChunk;
        result = sendOrReceive(native->soc, native->socket, (u8 *)data + done, part, sending);
        if (result <= 0 || (unsigned)result > part) break;
        native->connecting = false;
        done += (unsigned)result;
        if ((unsigned)result < part) break;
    }
    if (done) return (int)done;
    if (result > 0) return MR_IO_FAILED;
    if (result == SocketWouldBlock ||
        (native->connecting && (result == SocketNotConnected || result == SocketInProgress)))
        return MR_IO_AGAIN;
    return MR_IO_FAILED;
}

static int read_socket(void *context, void *data, unsigned size) {
    return transfer(context, data, size, false);
}

static int write_socket(void *context, const void *data, unsigned size) {
    return transfer(context, (void*)data, size, true);
}

static uint32_t clock_ms(void *context) {
    (void)context;
    return (uint32_t)(svcGetSystemTick() / 268123u);
}

mr_transport_driver mr_3ds_transport_driver(mr_3ds_native *native) {
    return (mr_transport_driver){native, keyboard, open_socket, close_socket, read_socket,
                                 write_socket, clock_ms, false, 0};
}

void mr_3ds_flush_data_cache(uintptr_t gsp_handle, uint32_t address, uint32_t size) {
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(8, 2, 2);  // FlushDataCache
    cmd[1] = address;
    cmd[2] = size;
    cmd[3] = IPC_Desc_SharedHandles(1);
    cmd[4] = CUR_PROCESS_HANDLE;
    svcSendSyncRequest(*(const volatile Handle *)gsp_handle);
}
