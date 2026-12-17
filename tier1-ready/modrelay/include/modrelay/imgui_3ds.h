#ifndef MODRELAY_IMGUI_3DS_H
#define MODRELAY_IMGUI_3DS_H

/* ImGui on 3DS, for mods written in C: the same SDK as modrelay/imgui.hpp,
 * drawn by the GPU on the bottom screen.
 *
 * The game builds its GPU work with nn::gx (nngx) command lists. Once the
 * game has built a frame, and before it runs that frame's list, the mod calls
 * mr_imgui_3ds_present: ImGui's drawing goes at the end of the list, into the
 * bottom screen's colour buffer, followed by a second copy of that buffer to
 * the bottom screen (the same transfer the game made, which the list holds).
 * The game itself then sends everything to the GPU.
 *
 * What the mod gives, from the game's own copy of nngx: its state (whose
 * current command list the SDK reads), nngxAdd3DCommand, the function that
 * closes the commands written so far into a request (nngxSplitDrawCmdlist),
 * and a function that makes the game send its whole GPU state again before
 * its next drawing. Touch always reaches ImGui; L + R + Select hands the pad
 * to ImGui and back (mr_imgui_3ds_pad_captured tells the mod when to hide the
 * pad from the game). A touch that starts on an ImGui window is hidden from
 * the game until released, when the mod hooks the game's touch read and asks
 * mr_imgui_3ds_block_touch (pointer blocking, which can be turned off). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uintptr_t hid_memory;          /* the game's mapping of HID shared memory */
    uintptr_t gsp_handle;          /* where the game keeps its gsp::Gpu session handle */
    void *zone;                    /* ImGui's memory: context, fonts, command buffer */
    size_t zone_size;
    size_t gpu_memory;             /* linear memory the SDK maps for the GPU: vertices, font */
    uintptr_t gx_state;            /* nngx's state: the command list being built at +0x9c */
    uintptr_t add_command;         /* nngxAdd3DCommand(buffer, size, copy) */
    uintptr_t split_command_list;  /* nngxSplitDrawCmdlist() */
    void (*invalidate_state)(void);
    /* Optional fallback when the process has no room for extra linear pages.
     * Returns a page-aligned, exclusively owned CPU-heap reserve of at least
     * size bytes, or NULL. The SDK may free these pages to fund its linear
     * allocation. They must never belong to a game allocator or other feature.
     * Queried at first rendering, after the game has mapped its heap. */
    void *(*gpu_reservation)(size_t size);
} mr_imgui_3ds_setup;

void mr_imgui_3ds_install(const mr_imgui_3ds_setup *setup);
bool mr_imgui_3ds_add_draw(void (*callback)(void));
/* The SDK's test window, as a draw callback. */
void mr_imgui_3ds_test_window(void);
/* Once the game has built a frame, before it runs that frame's list. */
void mr_imgui_3ds_present(void);
/* For games reusing the same render target for both screens: call directly
 * after the native bottom-display transfer is queued, before building the
 * next rendering pass. Inserts ImGui BEFORE that transfer and invalidates
 * native state while the game can still regenerate its next pass. Do not
 * also call present at frame end. */
void mr_imgui_3ds_present_before_transfer(void);
bool mr_imgui_3ds_pad_captured(void);
void mr_imgui_3ds_set_touch_blocking(bool blocking);
/* From the mod's hook on the game's touch read, with what it read: true when
 * the game must not see this touch. */
bool mr_imgui_3ds_block_touch(bool touching, uint16_t x, uint16_t y);

#ifdef __cplusplus
}
#endif

#endif
