#pragma once
// ImGui's input, shared by the platform renderers (see modrelay/imgui.hpp).
#include <stdint.h>

namespace modrelay::imgui::input {

// What the platform read this frame: the pad as the player holds it (also
// while ImGui holds it), and the first touch.
struct Sample {
    uint32_t buttons;  // Button bits
    float stickL[2];   // -1..1, up positive
    float stickR[2];
    bool touching;
    float touch[2];    // 0..1 of the screen, from the top left
};

// Before ImGui::NewFrame, on the render thread.
void feed(const Sample& sample);
// After ImGui::NewFrame: gives the pad a window when ImGui takes it.
void after_new_frame();
// The last sample fed, for the test window.
const Sample& last();
// For the platform's pad filter, which may run on other threads.
uint32_t toggle_buttons();

}
