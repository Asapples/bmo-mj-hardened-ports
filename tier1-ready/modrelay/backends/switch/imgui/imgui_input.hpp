#pragma once
#include <imgui/input.hpp>

namespace modrelay::imgui::nx {

// Wraps the system's pad functions; call before the game reads its pads.
void install_input();
// This frame's pad and touch, on the render thread.
input::Sample read_input();

}
