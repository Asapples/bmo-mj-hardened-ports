#pragma once
// What the styles of the game's Hub (game_hub.hpp) share: how their controls
// answer the pad and a touch, the state of nested pages, and the Hub's own
// words in its language. A style then only draws. The functions that read the
// pad work on the item just drawn (the control's row).
#include <modrelay/ui/options.hpp>
#include <imgui.h>

namespace modrelay::ui::game_style {

// Left (-1) or right (+1) of the D-pad while the item is chosen: they change
// its value instead of moving the choice, and repeat while held. 0 otherwise.
// (The left stick turns the Hub's pages and scrolls them: game_hub.hpp.)
int pad_direction();
// The key pressed this frame while the item is chosen, which then owns it
// (a slider's reset).
bool pad_pressed(ImGuiKey key);

// A switch: pressed (A or a touch) flips it; left and right pick the side
// drawn there: on_left, the "on" side is on the left (two cases), else on the
// right (a slider whose knob goes right when on). True when it changed.
bool toggle(bool pressed, bool* value, bool on_left = true);

// A slider moved by direction steps (-1 or +1), or to the place touched along
// its case (0 to 1; negative: no touch). Changed when the value moved.
SliderResult slider(const Slider& slider, mr_config_value* value, int direction, float touched = -1.f);
// Where a slider's value stands: from 0 to 1 between its bounds, whether it
// is at either bound, and as shown.
struct SliderValue {
    float fill;
    bool low, high;
    char text[48];
};
SliderValue slider_value(const Slider& slider, const mr_config_value& value);

// A choice among options: pressed or right takes the next one, left the one
// before, round the list. at: the option shown. True when it changed.
bool select(bool pressed, const SelectOption* options, unsigned count, int32_t* value, unsigned* at);

// A readout's value as text; a bool as yes or no.
void value_text(mr_config_type type, const mr_config_value& value, char* text, size_t size);
// A switch's two sides.
const char* on_text();
const char* off_text();
// What a page is about, when its chosen item has no description: the
// profile's pages and the chat have a text; null for the others.
const char* page_about(const Page& page);

// Nested pages, between begin_pages() and end_pages(): the chosen one, kept
// by ImGui from frame to frame under id (and id + 1), and their count on the
// last frame.
struct Pages {
    ImGuiID id = 0;
    int index = 0, selected = 0, count = 0;
    // turn: -1 or +1 when the style's keys turn the pages, else 0.
    void begin(ImGuiID pages_id, int turn);
    // The next page, true when it is the chosen one; touched: chosen now.
    bool next(bool touched);
    void end();
};

}
