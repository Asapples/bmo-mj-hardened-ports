#include <modrelay/ui/options.hpp>

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <stdio.h>
#include <string.h>

namespace modrelay::ui {

void Style::chat_line(const char* name, const char* text, bool own) {
    (void)own;
    if (name) ImGui::TextWrapped("%s : %s", name, text);
    else ImGui::TextWrapped("%s", text);
}
bool Style::readout_button(const char* title, mr_config_type type, const mr_config_value& value) {
    // The id stays the title's: the focus stays on the button when the value changes.
    char label[sizeof value.text + 160];
    switch (type) {
    case MR_CONFIG_STRING:
        snprintf(label, sizeof label, "%s : %.*s###%s", title, int(sizeof value.text), value.text, title);
        break;
    case MR_CONFIG_FLOAT: snprintf(label, sizeof label, "%s : %.2f###%s", title, double(value.number), title); break;
    default: snprintf(label, sizeof label, "%s : %d###%s", title, int(value.integer), title); break;
    }
    return button(label);
}
namespace {

bool is(const char* a, const char* b) { return strcmp(a, b) == 0; }

// The value as the profile would write it equals the rule's "equals" (true when absent).
bool equals(mr_config_type type, const mr_config_value& value, Ref expected) {
    if (!expected) return type == MR_CONFIG_BOOL && value.boolean != 0;
    switch (type) {
    case MR_CONFIG_BOOL: return expected.is_bool() && expected.boolean(false) == (value.boolean != 0);
    case MR_CONFIG_INT: case MR_CONFIG_ENUM:
        if (!expected.is_number()) return false;
        return expected.is_integer() ? expected.integer(0) == value.integer : double(value.integer) == expected.number(0);
    case MR_CONFIG_FLOAT: return expected.is_number() && double(value.number) == expected.number(0);
    case MR_CONFIG_STRING: {
        if (!expected.is_string()) return false;
        char text[MR_CONFIG_TEXT_SIZE + 1] = {};
        memcpy(text, value.text, MR_CONFIG_TEXT_SIZE);
        return is(text, expected.string(""));
    }
    default: return expected.type() == Type::Null;
    }
}

}

mr_config_type config_type(const char* name) {
    if (is(name, "bool")) return MR_CONFIG_BOOL;
    if (is(name, "int")) return MR_CONFIG_INT;
    if (is(name, "float")) return MR_CONFIG_FLOAT;
    if (is(name, "enum")) return MR_CONFIG_ENUM;
    if (is(name, "string")) return MR_CONFIG_STRING;
    if (is(name, "action")) return MR_CONFIG_ACTION;
    return mr_config_type{};
}

mr_config_type value_type(Ref control, const char* fallback) {
    return config_type(text(control, "valueType", fallback));
}

mr_config_value decode(mr_config_type type, Ref data) {
    switch (type) {
    case MR_CONFIG_BOOL: return mr_config_bool(data.boolean(false));
    case MR_CONFIG_ENUM: case MR_CONFIG_INT: return mr_config_int(data.is_integer() ? data.integer(0) : 0);
    case MR_CONFIG_FLOAT: return mr_config_float(float(data.number(0)));
    case MR_CONFIG_STRING: {
        mr_config_value result{};
        const char* text = data.string("");
        const size_t n = strlen(text);
        memcpy(result.text, text, n < sizeof(result.text) - 1 ? n : sizeof(result.text) - 1);
        return result;
    }
    default: return {};
    }
}

bool OptionsView::condition(Ref control, const char* property) {
    const Ref rule = control[property];
    if (!rule) return true;
    if (!rule.is_object()) return false;
    const mr_config_type type = value_type(rule, "bool");
    return equals(type, backend_.value(rule, type), rule["equals"]);
}

char* OptionsView::search(const char* id) {
    const uint32_t key = mr_config_hash(id);
    for (unsigned i = 0; i < search_count_; ++i)
        if (searches_[i].id == key) return searches_[i].text;
    if (search_count_ == Searches) return nullptr;
    searches_[search_count_].id = key;
    return searches_[search_count_++].text;
}

void OptionsView::controls(Ref list) {
    if (!list.is_array()) return;
    for (Ref c : list) control(c);
}

void OptionsView::control(Ref c) {
    if (!c.is_object() || !condition(c, "visibleIf")) return;
    const char* kind = text(c, "kind", "");
    const char* title = label(c, "label", language_);
    ImGui::PushID(text(c, "id", text(c, "key", title)));
    ImGui::BeginDisabled(!condition(c, "enabledIf"));
    if (is(kind, "section")) {
        style_.section(title);
        controls(c["controls"]);
        style_.end_section();
    } else if (is(kind, "separator")) {
        style_.separator();
    } else if (is(kind, "tabs")) {
        if (style_.begin_pages()) {
            for (Ref page : c["pages"]) {
                char name[512];
                const char* page_label = label(page, "label", language_);
                snprintf(name, sizeof name, "%s###%s", page_label, text(page, "id", page_label));
                if (style_.page(name)) {
                    controls(page["controls"]);
                    style_.end_page();
                }
            }
            style_.end_pages();
        }
    } else if (is(kind, "checklist")) {
        checklist(c, title);
    } else {
        field(c, kind, title);
    }
    ImGui::EndDisabled();
    style_.description(label(c, "description", language_));
    ImGui::PopID();
}

void OptionsView::checklist(Ref c, const char* title) {
    const int columns = int(std::clamp(integer(c, "columns", 2), int32_t(1), int32_t(4)));
    char* searched = flag(c, "searchable", false) ? search(text(c, "id", title)) : nullptr;
    if (!style_.begin_checklist(title, columns, searched, SearchSize)) return;
    ImGuiTextFilter filter;
    if (searched) {
        memcpy(filter.InputBuf, searched, SearchSize);
        filter.Build();
    }
    for (Ref option : c["options"]) {
        const char* option_label = label(option, "label", language_);
        if (!filter.PassFilter(option_label) || !condition(option, "visibleIf")) continue;
        style_.checklist_item();
        ImGui::PushID(text(option, "key", option_label));
        bool checked = backend_.value(option, MR_CONFIG_BOOL).boolean != 0;
        ImGui::BeginDisabled(!condition(option, "enabledIf"));
        if (style_.check_tile(option_label, &checked)) backend_.change(option, MR_CONFIG_BOOL, mr_config_bool(checked));
        ImGui::EndDisabled();
        style_.description(label(option, "description", language_));
        style_.end_checklist_item();
        ImGui::PopID();
    }
    style_.end_checklist();
}

void OptionsView::field(Ref c, const char* kind, const char* title) {
    const mr_config_type type = value_type(c, "");
    mr_config_value value = backend_.value(c, type);
    bool changed = false;
    if (is(kind, "switch") && type == MR_CONFIG_BOOL) {
        bool checked = value.boolean != 0;
        changed = style_.toggle(title, &checked);
        value = mr_config_bool(checked);
    } else if (is(kind, "slider")) {
        Slider slider{title, type, 0, 0, 0, 0, float(number(c, "step", 0)), text(c, "format", ""), flag(c, "reset", false)};
        slider.min = float(number(c, "min", 0));
        slider.max = std::max(slider.min, float(number(c, "max", 1)));
        slider.imin = integer(c, "min", 0);
        slider.imax = std::max(slider.imin, integer(c, "max", 100));
        const SliderResult result = style_.slider(slider, &value);
        if (result == SliderResult::Changed && type == MR_CONFIG_FLOAT && slider.step > 0)
            value.number = std::clamp(slider.min + std::round((value.number - slider.min) / slider.step) * slider.step,
                                      slider.min, slider.max);
        if (result == SliderResult::Reset) value = decode(type, c["default"]);
        changed = result != SliderResult::None;
    } else if (is(kind, "select") && (type == MR_CONFIG_ENUM || type == MR_CONFIG_INT)) {
        SelectOption options[64];
        unsigned count = 0;
        for (Ref option : c["options"])
            if (count < 64) options[count++] = {integer(option, "value", 0), label(option, "label", language_)};
        int32_t selected = value.integer;
        if ((changed = style_.select(title, options, count, &selected))) value = mr_config_int(selected);
    } else if (is(kind, "input") && type == MR_CONFIG_STRING) {
        changed = style_.input(title, value.text, sizeof(value.text));
    } else if (is(kind, "button") && type == MR_CONFIG_ACTION) {
        changed = style_.button(title);
        value.action = 1;
    } else if (is(kind, "readout") && type) {
        style_.readout(title, type, value);
    }
    if (changed) backend_.change(c, type, value);
}

}
