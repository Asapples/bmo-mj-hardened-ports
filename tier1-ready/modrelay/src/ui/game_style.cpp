#include <modrelay/ui/game_style.hpp>
#include <modrelay/ui/game_hub.hpp>
#include <imgui_internal.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace modrelay::ui::game_style {
namespace {

// The item takes the key, so that it changes the value rather than the choice.
bool held(ImGuiID id, ImGuiKey key) {
    ImGui::SetKeyOwner(key, id);
    return ImGui::IsKeyPressed(key, ImGuiInputFlags_Repeat, id);
}

}

int pad_direction() {
    if (!ImGui::IsItemFocused()) return 0;
    const ImGuiID id = ImGui::GetItemID();
    // Both sides take their keys every frame, whichever is pressed. The D-pad
    // only: the left stick turns the pages, and changes no value.
    const bool left = held(id, ImGuiKey_GamepadDpadLeft);
    const bool right = held(id, ImGuiKey_GamepadDpadRight);
    return right ? 1 : left ? -1 : 0;
}

bool pad_pressed(ImGuiKey key) {
    if (!ImGui::IsItemFocused()) return false;
    const ImGuiID id = ImGui::GetItemID();
    ImGui::SetKeyOwner(key, id);
    return ImGui::IsKeyPressed(key, 0, id);
}

bool toggle(bool pressed, bool* value, bool on_left) {
    const bool before = *value;
    if (pressed) *value = !*value;
    // Left and right pick the side drawn there, as in the games' options.
    const int direction = pad_direction();
    if (direction) *value = (direction < 0) == on_left;
    return *value != before;
}

SliderResult slider(const Slider& s, mr_config_value* value, int direction, float touched) {
    if (s.type == MR_CONFIG_FLOAT) {
        const float step = s.step > 0 ? s.step : (s.max - s.min) / 20.f;
        float next = value->number;
        if (direction) {
            next += float(direction) * step;
        } else if (touched >= 0.f) {
            next = s.min + touched * (s.max - s.min);
            if (step > 0) next = s.min + roundf((next - s.min) / step) * step;
        }
        next = next < s.min ? s.min : next > s.max ? s.max : next;
        if (next == value->number) return direction ? SliderResult::Changed : SliderResult::None;
        value->number = next;
        return SliderResult::Changed;
    }
    if (s.type == MR_CONFIG_INT) {
        int32_t next = value->integer;
        if (direction) next += direction;
        else if (touched >= 0.f) next = s.imin + int32_t(roundf(touched * float(s.imax - s.imin)));
        next = next < s.imin ? s.imin : next > s.imax ? s.imax : next;
        if (next == value->integer) return direction ? SliderResult::Changed : SliderResult::None;
        value->integer = next;
        return SliderResult::Changed;
    }
    return SliderResult::None;
}

SliderValue slider_value(const Slider& s, const mr_config_value& value) {
    SliderValue shown{};
    if (s.type == MR_CONFIG_FLOAT) {
        shown.fill = s.max > s.min ? (value.number - s.min) / (s.max - s.min) : 0;
        shown.low = value.number <= s.min;
        shown.high = value.number >= s.max;
        // A scale ("×" in its format) keeps its sign.
        snprintf(shown.text, sizeof shown.text, strstr(s.format, "×") ? "%.2f ×" : "%.2f", double(value.number));
    } else if (s.type == MR_CONFIG_INT) {
        shown.fill = s.imax > s.imin ? float(value.integer - s.imin) / float(s.imax - s.imin) : 0;
        shown.low = value.integer <= s.imin;
        shown.high = value.integer >= s.imax;
        snprintf(shown.text, sizeof shown.text, "%d", int(value.integer));
    }
    shown.fill = shown.fill < 0 ? 0 : shown.fill > 1 ? 1 : shown.fill;
    return shown;
}

bool select(bool pressed, const SelectOption* options, unsigned count, int32_t* value, unsigned* at) {
    unsigned index = 0;
    for (unsigned i = 0; i < count; ++i)
        if (options[i].value == *value) index = i;
    int direction = pressed ? 1 : 0;
    if (const int pad = pad_direction()) direction = pad;
    bool changed = false;
    if (direction && count) {
        index = (index + count + unsigned(direction)) % count;
        *value = options[index].value;
        changed = true;
    }
    *at = index;
    return changed;
}

void value_text(mr_config_type type, const mr_config_value& value, char* text, size_t size) {
    switch (type) {
    case MR_CONFIG_STRING: snprintf(text, size, "%.*s", int(sizeof value.text), value.text); break;
    case MR_CONFIG_BOOL: snprintf(text, size, "%s", value.boolean ? game_hub::tr("Yes", "Oui") : game_hub::tr("No", "Non")); break;
    case MR_CONFIG_FLOAT: snprintf(text, size, "%.2f", double(value.number)); break;
    default: snprintf(text, size, "%d", int(value.integer)); break;
    }
}

const char* on_text() { return game_hub::tr("On", "Activé"); }
const char* off_text() { return game_hub::tr("Off", "Désactivé"); }

const char* page_about(const Page& page) {
    if (page.tab) return game_hub::tr("Settings apply at once, for this game.",
                                      "Les réglages s'appliquent tout de suite, pour cette partie.");
    if (!strcmp(page.id, "chat"))
        return game_hub::tr("Messages from the players in the room, on consoles as on PCs.",
                            "Les messages des joueurs du salon, sur console comme sur PC.");
    return nullptr;
}

void Pages::begin(ImGuiID pages_id, int turn) {
    id = pages_id;
    index = 0;
    ImGuiStorage* storage = ImGui::GetStateStorage();
    count = storage->GetInt(id + 1, 0);
    selected = storage->GetInt(id, 0) + turn;
    if (selected >= count) selected = count - 1;
    if (selected < 0) selected = 0;
}

bool Pages::next(bool touched) {
    if (touched) selected = index;
    return index++ == selected;
}

void Pages::end() {
    if (selected >= index) selected = index - 1;
    if (selected < 0) selected = 0;
    ImGuiStorage* storage = ImGui::GetStateStorage();
    storage->SetInt(id, selected);
    storage->SetInt(id + 1, index);
}

}
