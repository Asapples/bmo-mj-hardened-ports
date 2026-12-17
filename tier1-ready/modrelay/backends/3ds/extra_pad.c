#include <modrelay/extra_pad.h>
#include <3ds/ipc.h>
#include <3ds/result.h>
#include <3ds/svc.h>
#include "service.h"

static const volatile uint32_t *g_pad;
static int g_opened;
static uint32_t g_held, g_pressed;

static const volatile uint32_t *open_pad(void) {
    Handle srv = 0, irrst = 0;
    if (R_FAILED(mr_3ds_open_srv(&srv))) return 0;
    const Result rc = mr_3ds_get_service(srv, &irrst, "ir:rst");
    svcCloseHandle(srv);
    if (R_FAILED(rc)) return 0;
    u32 *cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(1, 0, 0);  // GetHandles
    if (R_FAILED(mr_3ds_call_service(irrst))) return 0;
    const Handle memory = cmd[3];
    cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(2, 2, 0);  // Initialize: update period (ms), raw C-stick
    cmd[1] = 10;
    cmd[2] = 0;
    if (R_FAILED(mr_3ds_call_service(irrst))) return 0;
    for (u32 address = 0x10000000; address < 0x14000000;) {
        MemInfo info;
        PageInfo page;
        if (R_FAILED(svcQueryMemory(&info, &page, address)) || !info.size) return 0;
        if (info.state == MEMSTATE_FREE &&
            R_SUCCEEDED(svcMapMemoryBlock(memory, address, MEMPERM_READ, (MemPerm)0x10000000)))
            return (const volatile uint32_t *)address;
        address = info.base_addr + info.size;
    }
    return 0;
}

const volatile uint32_t *mr_3ds_extra_pad(void) {
    if (!g_opened) {
        g_opened = 1;
        g_pad = open_pad();
    }
    return g_pad;
}

void mr_3ds_extra_pad_update(void) {
    const volatile uint32_t *pad = mr_3ds_extra_pad();
    const uint32_t index = pad ? pad[4] : 8;
    const uint32_t held = index < 8 ? pad[6 + index * 4] : 0;
    g_pressed = held & ~g_held;
    g_held = held;
}

uint32_t mr_3ds_extra_pad_held(void) { return g_held; }

uint32_t mr_3ds_extra_pad_pressed(void) { return g_pressed; }
