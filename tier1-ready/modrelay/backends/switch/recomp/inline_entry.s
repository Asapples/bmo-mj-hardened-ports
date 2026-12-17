// Inline hook entries for recompiled games (MODRELAY_RECOMP).
// Same register save as exlaunch's exl_inline_hook_impl, but the slot holds the
// callback as an offset from the slot's return address (LR) instead of an
// absolute pointer, so the toolkit needs only module distances.

.set CTX_STACK_BASE_SIZE, 0x100
.set CTX_STACK_FLOAT_SIZE, 0x200

.macro saveRegisters
    sub sp, sp, CTX_STACK_BASE_SIZE
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x19, [sp, #0x90]
    stp x20, x21, [sp, #0xA0]
    stp x22, x23, [sp, #0xB0]
    stp x24, x25, [sp, #0xC0]
    stp x26, x27, [sp, #0xD0]
    stp x28, x29, [sp, #0xE0]
.endm

.macro saveFloatRegisters
    sub sp, sp, CTX_STACK_FLOAT_SIZE
    stp q0, q1, [sp, #0x00]
    stp q2, q3, [sp, #0x20]
    stp q4, q5, [sp, #0x40]
    stp q6, q7, [sp, #0x60]
    stp q8, q9, [sp, #0x80]
    stp q10, q11, [sp, #0xA0]
    stp q12, q13, [sp, #0xC0]
    stp q14, q15, [sp, #0xE0]
    stp q16, q17, [sp, #0x100]
    stp q18, q19, [sp, #0x120]
    stp q20, q21, [sp, #0x140]
    stp q22, q23, [sp, #0x160]
    stp q24, q25, [sp, #0x180]
    stp q26, q27, [sp, #0x1A0]
    stp q28, q29, [sp, #0x1C0]
    stp q30, q31, [sp, #0x1E0]
.endm

.macro restoreRegisters
    ldp x0, x1, [sp, #0x00]
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x8, x9, [sp, #0x40]
    ldp x10, x11, [sp, #0x50]
    ldp x12, x13, [sp, #0x60]
    ldp x14, x15, [sp, #0x70]
    ldp x16, x17, [sp, #0x80]
    ldp x18, x19, [sp, #0x90]
    ldp x20, x21, [sp, #0xA0]
    ldp x22, x23, [sp, #0xB0]
    ldp x24, x25, [sp, #0xC0]
    ldp x26, x27, [sp, #0xD0]
    ldp x28, x29, [sp, #0xE0]
    add sp, sp, CTX_STACK_BASE_SIZE
.endm

.macro restoreFloatRegisters
    ldp q0, q1, [sp, #0x00]
    ldp q2, q3, [sp, #0x20]
    ldp q4, q5, [sp, #0x40]
    ldp q6, q7, [sp, #0x60]
    ldp q8, q9, [sp, #0x80]
    ldp q10, q11, [sp, #0xA0]
    ldp q12, q13, [sp, #0xC0]
    ldp q14, q15, [sp, #0xE0]
    ldp q16, q17, [sp, #0x100]
    ldp q18, q19, [sp, #0x120]
    ldp q20, q21, [sp, #0x140]
    ldp q22, q23, [sp, #0x160]
    ldp q24, q25, [sp, #0x180]
    ldp q26, q27, [sp, #0x1A0]
    ldp q28, q29, [sp, #0x1C0]
    ldp q30, q31, [sp, #0x1E0]
    add sp, sp, CTX_STACK_FLOAT_SIZE
.endm

// Called from a slot with LR = slot + 8; the callback offset is at slot + 0x10.
.macro callCallback
    mov x19, lr
    mov x0, sp
    ldr x20, [x19, #0x8]
    add x20, x20, x19
    blr x20
    mov lr, x19
.endm

.section .text.modrelay_recomp_inline_entry, "ax", %progbits
.global modrelay_recomp_inline_entry
.hidden modrelay_recomp_inline_entry
.type modrelay_recomp_inline_entry, %function
.align 2
modrelay_recomp_inline_entry:
    saveRegisters
    callCallback
    restoreRegisters
    ret
.size modrelay_recomp_inline_entry, . - modrelay_recomp_inline_entry

.section .text.modrelay_recomp_inline_float_entry, "ax", %progbits
.global modrelay_recomp_inline_float_entry
.hidden modrelay_recomp_inline_float_entry
.type modrelay_recomp_inline_float_entry, %function
.align 2
modrelay_recomp_inline_float_entry:
    saveRegisters
    saveFloatRegisters
    callCallback
    restoreFloatRegisters
    restoreRegisters
    ret
.size modrelay_recomp_inline_float_entry, . - modrelay_recomp_inline_float_entry
