/* Startup helpers for a module that Luma3DS loads with its game patching.
 * Luma maps the patched module as data: nothing in it is executable until
 * the module asks for it. These run from the title's own code cave, so link
 * them into the bootstrap section. */
.syntax unified
.arch armv6k
.arm
.section .text.bootstrap.modrelay_luma,"ax",%progbits

/* uint32_t mr_luma_enable_code(const uint32_t ranges[][2], unsigned count)
 * Sets RX on each page-aligned {address, size} range through a real handle
 * to the current process; an empty range is skipped. Returns 0, or the first
 * failing result. */
.global mr_luma_enable_code
.type mr_luma_enable_code,%function
mr_luma_enable_code:
    push {r4-r8,lr}
    mov r7,r0
    mov r8,r1
    ldr r1,=0xffff8001
    svc 0x27              @ DuplicateHandle
    cmp r0,#0
    bne 3f
    mov r6,r1
1:
    cmp r8,#0
    beq 2f
    ldr r1,[r7],#4
    ldr r3,[r7],#4
    sub r8,r8,#1
    cmp r3,#0
    beq 1b
    mov r0,r6
    mov r2,#0
    mov r4,#6             @ MEMOP_PROT
    mov r5,#5             @ read + execute
    svc 0x70              @ ControlProcessMemory
    cmp r0,#0
    bne 2f
    b 1b
2:
    mov r4,r0
    mov r0,r6
    svc 0x23              @ CloseHandle
    mov r0,r4
3:
    pop {r4-r8,pc}
.size mr_luma_enable_code,.-mr_luma_enable_code

/* void mr_luma_abort(const char *text, unsigned size)
 * Reports why the module cannot start, then ends the title. */
.global mr_luma_abort
.type mr_luma_abort,%function
mr_luma_abort:
    svc 0x3d              @ OutputDebugString
    svc 0x03              @ ExitProcess
    b .
.size mr_luma_abort,.-mr_luma_abort
.ltorg
