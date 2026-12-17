#include <modrelay/nickname.h>

/* The freestanding payload uses the game's thread and owns only these handles.
 * A system call returns with r1-r3 and r12 overwritten on the console. */
static int send_command(uint32_t handle) {
    register uint32_t argument asm("r0") = handle;
    asm volatile("svc 0x32" : "+r"(argument) : : "r1", "r2", "r3", "r12", "memory", "cc");
    return (int)argument;
}

static void close_handle(uint32_t handle) {
    register uint32_t argument asm("r0") = handle;
    asm volatile("svc 0x23" : "+r"(argument) : : "r1", "r2", "r3", "r12", "memory", "cc");
}

mr_config_value mr_3ds_system_nickname(void) {
    uint32_t tls;
    asm volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tls));
    volatile uint32_t* cmd = (volatile uint32_t*)(tls + 0x80);
    uint32_t saved[5];
    for (unsigned i = 0; i < 5; ++i) saved[i] = cmd[i];
    uint16_t name[14] = {0};
    register uint32_t result asm("r0");
    register uintptr_t port asm("r1") = (uintptr_t)"srv:";
    asm volatile("svc 0x2d" : "=r"(result), "+r"(port) : : "r2", "r3", "r12", "memory", "cc");
    // Register variables hold their value only at the asm statement itself.
    const int32_t connected = (int32_t)result;
    const uint32_t srv = (uint32_t)port;
    if (!connected) {
        cmd[0] = 0x10002;
        cmd[1] = 0x20;
        cmd[2] = 0;
        if (!send_command(srv) && !cmd[1]) {
            cmd[0] = 0x50100;
            cmd[1] = 0x3a676663; // cfg:
            cmd[2] = 'u';
            cmd[3] = 5;
            cmd[4] = 1;
            if (!send_command(srv) && !cmd[1] && cmd[3]) {
                const uint32_t cfg = cmd[3];
                cmd[0] = 0x10082;
                cmd[1] = sizeof(name);
                cmd[2] = 0xa0000;
                cmd[3] = (sizeof(name) << 4) | 0xc;
                cmd[4] = (uintptr_t)name;
                if (send_command(cfg) || cmd[1]) name[0] = 0;
                close_handle(cfg);
            }
        }
        close_handle(srv);
    }
    for (unsigned i = 0; i < 5; ++i) cmd[i] = saved[i];
    char utf8[40];
    size_t bytes = 0;
    // The first 10 UTF-16 units are the username; the block also stores metadata.
    for (unsigned i = 0; i < 10 && name[i]; ++i) {
        uint32_t code = name[i];
        if (code >= 0xd800 && code <= 0xdbff && i + 1 < 10 &&
            name[i + 1] >= 0xdc00 && name[i + 1] <= 0xdfff)
            code = 0x10000 + ((code - 0xd800) << 10) + (name[++i] - 0xdc00);
        if (code >= 0xd800 && code <= 0xdfff) continue;
        if (code < 0x80) utf8[bytes++] = (char)code;
        else {
            unsigned more = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
            utf8[bytes++] = (char)((0xffu << (7 - more)) | (code >> (6 * more)));
            while (more) utf8[bytes++] = (char)(0x80 | ((code >> (6 * --more)) & 0x3f));
        }
    }
    return mr_profile_utf8(utf8, bytes);
}
