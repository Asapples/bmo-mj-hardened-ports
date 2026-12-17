#include "input.hpp"
#include <modrelay/imgui.hpp>
#include <imgui_internal.h>

namespace modrelay::imgui {
namespace {

// Read by the platform's pad filter on the game's threads.
volatile bool g_captured;
volatile uint32_t g_toggle = ButtonStickL | ButtonStickR;
input::Sample g_last;
uint32_t g_previous;
// Buttons hidden from ImGui until each is released: the chord's, from the
// toggle, and L or R pressed with the right stick moved.
uint32_t g_swallowed;
bool g_touching;
bool g_focus;
// Pointer blocking: whether the current press started on a window.
bool g_blocking = true;
bool g_pointerDown;
bool g_pointerOwned;

struct KeyMap {
    uint32_t button;
    ImGuiKey key;
};

// Keys by position: A is the right face button, which activates with
// ConfigNavSwapGamepadButtons.
constexpr KeyMap Keys[] = {
    {ButtonA, ImGuiKey_GamepadFaceRight}, {ButtonB, ImGuiKey_GamepadFaceDown},
    {ButtonX, ImGuiKey_GamepadFaceUp},    {ButtonY, ImGuiKey_GamepadFaceLeft},
    {ButtonL, ImGuiKey_GamepadL1},        {ButtonR, ImGuiKey_GamepadR1},
    {ButtonZL, ImGuiKey_GamepadL2},       {ButtonZR, ImGuiKey_GamepadR2},
    {ButtonPlus, ImGuiKey_GamepadStart},  {ButtonMinus, ImGuiKey_GamepadBack},
    {ButtonUp, ImGuiKey_GamepadDpadUp},   {ButtonDown, ImGuiKey_GamepadDpadDown},
    {ButtonLeft, ImGuiKey_GamepadDpadLeft}, {ButtonRight, ImGuiKey_GamepadDpadRight},
    {ButtonStickL, ImGuiKey_GamepadL3},   {ButtonStickR, ImGuiKey_GamepadR3},
};

constexpr float DeadZone = 0.15f;

void stick(ImGuiIO& io, const float* value, ImGuiKey left, ImGuiKey right, ImGuiKey up, ImGuiKey down) {
    const auto axis = [&](ImGuiKey key, float amount) {
        amount = amount > DeadZone ? (amount - DeadZone) / (1.f - DeadZone) : 0.f;
        io.AddKeyAnalogEvent(key, amount > 0.f, amount);
    };
    axis(left, -value[0]);
    axis(right, value[0]);
    axis(up, value[1]);
    axis(down, -value[1]);
}

}

void set_toggle_buttons(uint32_t buttons) {
    if (buttons) g_toggle = buttons;
}

void set_pad_captured(bool captured) {
    if (captured && !g_captured) g_focus = true;
    g_captured = captured;
}

bool pad_captured() { return g_captured; }

void set_pointer_blocking(bool blocking) { g_blocking = blocking; }

bool pointer_blocked(bool down, float x, float y) {
    if (!down) {
        g_pointerDown = g_pointerOwned = false;
        return false;
    }
    if (!g_blocking || !ImGui::GetCurrentContext()) return false;
    // Decided when the press starts, from the windows of the last frame.
    if (!g_pointerDown) {
        g_pointerOwned = false;
        for (const ImGuiWindow* window : GImGui->Windows)
            if (window->WasActive && !window->Hidden && !(window->Flags & ImGuiWindowFlags_NoMouseInputs) &&
                window->OuterRectClipped.Contains(ImVec2(x, y))) {
                g_pointerOwned = true;
                break;
            }
    }
    g_pointerDown = true;
    return g_pointerOwned;
}

namespace input {

uint32_t toggle_buttons() { return g_toggle; }

const Sample& last() { return g_last; }

void feed(const Sample& sample) {
    ImGuiIO& io = ImGui::GetIO();
    g_last = sample;
    const uint32_t toggle = g_toggle;
    const uint32_t pressed = sample.buttons & ~g_previous;
    g_previous = sample.buttons;
    if ((sample.buttons & toggle) == toggle && (pressed & toggle)) {
        set_pad_captured(!g_captured);
        g_swallowed = toggle;
    }
    // The right stick does nothing in ImGui, nor the L or R a game presses with
    // it: a recompiled game's free camera turns with L held as the stick (the
    // mouse) moves. However little it moves.
    if (sample.stickR[0] != 0.f || sample.stickR[1] != 0.f) g_swallowed |= pressed & (ButtonL | ButtonR);
    g_swallowed &= sample.buttons;

    // The toggle chord itself never reaches ImGui, but its buttons alone do
    // (L and R are the chord on the 3DS).
    const bool captured = g_captured;
    const uint32_t buttons = captured ? sample.buttons & ~g_swallowed : 0;
    if (captured) io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    else io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
    for (const KeyMap& map : Keys) io.AddKeyEvent(map.key, (buttons & map.button) != 0);
    const float centre[2] = {0.f, 0.f};
    stick(io, captured ? sample.stickL : centre, ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight,
          ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown);
    stick(io, captured ? sample.stickR : centre, ImGuiKey_GamepadRStickLeft, ImGuiKey_GamepadRStickRight,
          ImGuiKey_GamepadRStickUp, ImGuiKey_GamepadRStickDown);

    if (sample.touching) {
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(sample.touch[0] * io.DisplaySize.x, sample.touch[1] * io.DisplaySize.y);
        if (!g_touching) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    } else if (g_touching) {
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        // A lifted finger hovers nothing: otherwise the item under it stays lit
        // while the pad's choice is elsewhere.
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    g_touching = sample.touching;
}

void after_new_frame() {
    if (!g_focus) return;
    g_focus = false;
    if (!GImGui->NavWindow)
        ImGui::FocusTopMostWindowUnderOne(nullptr, nullptr, nullptr, ImGuiFocusRequestFlags_None);
}

}
}
