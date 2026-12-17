#pragma once
// Dear ImGui over the game's frames. Opt-in: the mod's config.mk sets
// MODRELAY_IMGUI := 1, which compiles ImGui and the platform's renderer
// (Switch: NVN, drawn into the presented window texture).
//
// Each presented frame runs the draw callbacks between ImGui::NewFrame and
// ImGui::Render, on the game's render thread. ImGui starts with the first
// frame that has a callback; nothing is allocated before.
//
// Memory, in this order of preference:
//   - an allocator from the mod (set_allocator);
//   - a zone from the mod (set_zone), which the SDK divides itself;
//   - the module's own heap, MODRELAY_IMGUI_HEAP bytes (config.mk, default
//     2 MiB; a mod that gives its memory sets it to 0).
// The memory is asked for when ImGui starts, so a zone may come from a game
// heap that only exists once the game runs. Without memory ImGui stays off.
//
// Input: touch always reaches ImGui. The pad drives ImGui only while ImGui
// holds it, and the game then sees no button and centred sticks. Pressing the
// toggle buttons together (default: both stick clicks) hands the pad from the
// game to ImGui and back; the game never sees that chord.
#include <imgui.h>
#include <stddef.h>
#include <stdint.h>

namespace modrelay::imgui {

using DrawCallback = void (*)();
// alignment: a power of two, up to the platform's page size.
using AllocateFunction = void* (*)(size_t size, size_t alignment);
using FreeFunction = void (*)(void* pointer);
// Gives the zone's start and size; false when there is none yet (asked again
// on the next frame).
using ZoneFunction = bool (*)(void** base, size_t* size);

// Pad buttons, the same on every platform (3DS: Start and Select for Plus and Minus).
enum Button : uint32_t {
    ButtonA = 1u << 0,
    ButtonB = 1u << 1,
    ButtonX = 1u << 2,
    ButtonY = 1u << 3,
    ButtonL = 1u << 4,
    ButtonR = 1u << 5,
    ButtonZL = 1u << 6,
    ButtonZR = 1u << 7,
    ButtonPlus = 1u << 8,
    ButtonMinus = 1u << 9,
    ButtonUp = 1u << 10,
    ButtonDown = 1u << 11,
    ButtonLeft = 1u << 12,
    ButtonRight = 1u << 13,
    ButtonStickL = 1u << 14,
    ButtonStickR = 1u << 15,
};

// Hooks the platform's graphics and input entry points. Call from the mod's
// entry (Switch: modrelay_main, before the game creates its NVN device).
// Recompiled games have no NVN to hook: it does nothing there.
void install();
void set_allocator(AllocateFunction allocate, FreeFunction free);
void set_zone(ZoneFunction zone);
// Up to eight callbacks, run in the order they were added.
bool add_draw(DrawCallback callback);
// True once a frame was drawn.
bool ready();

void set_toggle_buttons(uint32_t buttons);
void set_pad_captured(bool captured);
bool pad_captured();
// Pointer blocking (default on): a touch or click that starts on an ImGui
// window stays ImGui's until it is released, and the platform hides it from
// the game. Off, the game sees every touch as well.
void set_pointer_blocking(bool blocking);
// For the platform's hooks on the game's pointer reads, on the render thread:
// whether the game must not see this pointer state (pixels of ImGui's screen).
bool pointer_blocked(bool down, float x, float y);
// Size of the interface, relative to the platform's own (default 1). The
// platform's follows the screen: on Switch 1.5 times ImGui's default sizes at
// 720p, on 3DS ImGui's default sizes.
void set_scale(float scale);

// A window that shows what the SDK's ImGui offers (widgets, input, memory,
// frame times), to check a port: add_draw(show_test_window).
void show_test_window();

}
