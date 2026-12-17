#include "hub_style.hpp"
#include "ui_theme.hpp"
#include "ui_language.hpp"
#include "json.hpp"
#include <algorithm>
#include <cstring>

namespace modrelay::host {
namespace {
namespace ui = modrelay_ui;
namespace sdk = ::modrelay::ui;
namespace localization = multiplayer::localization;

ui::Icon icon(const char* name) {
    struct Entry { const char* name; ui::Icon icon; };
    static const Entry icons[]{{"portal", ui::Portal}, {"sliders", ui::Sliders}, {"sync", ui::Sync},
        {"clock", ui::Clock}, {"song", ui::Song}, {"chat", ui::Chat}, {"pulse", ui::Pulse}};
    for (const auto& entry : icons)
        if (!std::strcmp(entry.name, name)) return entry.icon;
    return ui::Settings;
}
bool ends_with(const char* text, const char* suffix) {
    const auto n = std::strlen(text), m = std::strlen(suffix);
    return n >= m && !std::strcmp(text + n - m, suffix);
}
}

const char* HubStyle::tr(const char* source) { return localization::tr(source); }

std::string readout_text(mr_config_type type, const mr_config_value& value, bool french) {
    switch (type) {
    case MR_CONFIG_STRING:
        return std::string(value.text, static_cast<size_t>(std::find(std::begin(value.text), std::end(value.text), char(0)) -
                                                           std::begin(value.text)));
    case MR_CONFIG_BOOL: return value.boolean ? (french ? "Oui" : "Yes") : (french ? "Non" : "No");
    case MR_CONFIG_INT: case MR_CONFIG_ENUM: return nlohmann::json(value.integer).dump();
    case MR_CONFIG_FLOAT: return nlohmann::json(value.number).dump();
    default: return nlohmann::json(nullptr).dump();
    }
}

void HubStyle::frame(sdk::Frame& f) {
    const float width = f.width, height = f.height;
    ui::style(scale);
    ImGui::PushFont(ui::body, ui::s(19));
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({width, height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("##Hub", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
    const bool expanded = width > ui::s(1030);
    const float sidebar = ui::s(expanded ? 224.f : 76.f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.065f, .135f, .13f, 1));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::s(14), ui::s(22)});
    ImGui::BeginChild("navigation", {sidebar, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
    auto* draw = ImGui::GetWindowDrawList();
    const auto origin = ImGui::GetWindowPos();
    ui::crest(draw, ui::at(origin, 38, 43), 29, ui::rgba(217, 193, 125));
    if (expanded) {
        ui::text(draw, ui::at(origin, 61, 26), f.brand, 17, ui::rgba(246, 239, 209), true);
        ui::text(draw, ui::at(origin, 62, 54), "O N L I N E", 10, ui::rgba(183, 194, 164));
    }
    ImGui::Dummy({0, ui::s(85)});
    if (expanded) {
        ImGui::TextColored({.58f,.65f,.54f,1}, "%s", tr("NAVIGATION"));
        ImGui::Dummy({0, ui::s(5)});
    }
    for (unsigned i = 0; i < f.count; ++i) {
        const auto& page = f.pages[i];
        const auto pos = ImGui::GetCursorScreenPos();
        const auto w = ImGui::GetContentRegionAvail().x;
        if (ImGui::InvisibleButton(page.id, {w, ui::s(48)}, ImGuiButtonFlags_EnableNav))
            f.active = page.id;
        const bool selected = !std::strcmp(f.active, page.id);
        if (selected || ImGui::IsItemHovered() || ImGui::IsItemFocused())
            draw->AddRectFilled(pos, {pos.x + w, pos.y + ui::s(48)},
                selected ? ui::rgba(42, 82, 65) : ui::rgba(28, 59, 50), ui::s(5));
        if (selected) draw->AddRectFilled(ui::at(pos, 0, 11), ui::at(pos, 3, 34), ui::rgba(217, 193, 125), ui::s(2));
        ui::icon(draw, ui::at(pos, expanded ? 15.f : 12.f, 12), icon(page.icon), ui::rgba(217, 220, 185), 22);
        if (expanded)
            ui::centered_text(draw, ui::at(pos, 48, 0), ui::s(48), page.label, 15, ui::rgba(244, 240, 213));
        else if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", page.label);
        if (page.unread)
            draw->AddCircleFilled({pos.x + w - ui::s(8), pos.y + ui::s(9)}, ui::s(3), ui::rgba(218, 187, 105));
    }
    if (expanded && f.version) {
        const auto footer = std::max(ImGui::GetCursorPosY() + ui::s(30), height - ui::s(117));
        ImGui::SetCursorPosY(footer);
        ui::ornament(draw, {origin.x + sidebar * .5f, origin.y + footer}, 154, ui::rgba(160,164,114,110));
        ImGui::Dummy({0, ui::s(14)});
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.85f, .85f, .68f, 1));
        ImGui::TextWrapped("%s%s", tr("Accès anticipé — Version "), f.version);
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    const sdk::Page* page = f.pages;
    for (unsigned i = 0; i < f.count; ++i)
        if (!std::strcmp(f.pages[i].id, f.active)) { page = &f.pages[i]; break; }
    if (page == f.pages) f.active = page->id;
    ImGui::SetCursorPos({sidebar, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::s(26), ui::s(22)});
    ImGui::BeginChild("workspace", {width - sidebar, height}, ImGuiChildFlags_AlwaysUseWindowPadding,
        ImGuiWindowFlags_NoScrollbar);
    const auto header = ImGui::GetCursorScreenPos();
    const auto usable = ImGui::GetContentRegionAvail().x;
    auto* header_draw = ImGui::GetWindowDrawList();
    ui::text(header_draw, header, f.title, 10.5f, ui::color(ui::gold));
    ui::text(header_draw, ui::at(header, 0, 24), page->label, 32, ui::color(ui::ink), true);
    if (usable > ui::s(610)) {
        if (page->actions && f.actions) {
            ImGui::SetCursorScreenPos({header.x + usable - ui::s(310), header.y + ui::s(14)});
            f.actions(f, *page);
        }
        ImGui::SetCursorScreenPos({header.x + usable - ui::s(150), header.y + ui::s(19)});
        ui::badge(f.online ? tr("PARTIE EN LIGNE") : tr("HORS LIGNE"), f.online);
    }
    ImGui::SetCursorScreenPos(ui::at(header, 0, 81));
    header_draw->AddLine(ui::at(header, 0, 67), {header.x + usable, header.y + ui::s(67)},
        ui::rgba(192,193,165,140), ui::s(1));
    const float minimum = ui::s(page->min_width);
    if (usable < minimum) ImGui::SetNextWindowContentSize({minimum, 0});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, {0, 0, 0, 0});
    ImGui::PushID(page->id);
    ImGui::BeginChild("page", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    f.content(f, *page);
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::PopStyleColor();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopFont();
}

void HubStyle::section(const char* title) { ui::section(title); }
void HubStyle::end_section() { ImGui::Separator(); }
void HubStyle::separator() { ImGui::Separator(); }
bool HubStyle::begin_pages() { return ImGui::BeginTabBar("subtabs"); }
bool HubStyle::page(const char* label) { return ImGui::BeginTabItem(label); }
void HubStyle::end_page() { ImGui::EndTabItem(); }
void HubStyle::end_pages() { ImGui::EndTabBar(); }

bool HubStyle::begin_checklist(const char* title, int desired, char* search, size_t search_size) {
    if (*title) ui::section(title);
    const int columns = std::min(desired, std::max(1, int(ImGui::GetContentRegionAvail().x / ui::s(225))));
    if (search) {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##filter", tr("Search…", "Rechercher…"), search, search_size);
    }
    return ImGui::BeginTable("choices", columns, ImGuiTableFlags_SizingStretchSame);
}
void HubStyle::checklist_item() { ImGui::TableNextColumn(); }
bool HubStyle::check_tile(const char* label, bool* checked) {
    return ui::check_tile(label, checked, ImGui::GetContentRegionAvail().x);
}
void HubStyle::end_checklist_item() { ImGui::Dummy({0, ui::s(4)}); }
void HubStyle::end_checklist() { ImGui::EndTable(); }

bool HubStyle::toggle(const char* title, bool* value) { return ui::toggle(title, value); }

sdk::SliderResult HubStyle::slider(const sdk::Slider& s, mr_config_value* value) {
    ImGui::TextUnformatted(s.title);
    ImGui::SetNextItemWidth(s.reset ? -ui::s(123) : -1);
    bool changed = false;
    if (s.type == MR_CONFIG_FLOAT)
        changed = ImGui::SliderFloat("##value", &value->number, s.min, s.max,
            ends_with(s.format, " ×") ? "%.2f ×" : "%.2f", ImGuiSliderFlags_AlwaysClamp);
    else if (s.type == MR_CONFIG_INT)
        changed = ImGui::SliderInt("##value", &value->integer, s.imin, s.imax, "%d", ImGuiSliderFlags_AlwaysClamp);
    auto result = changed ? sdk::SliderResult::Changed : sdk::SliderResult::None;
    if (s.reset) {
        ImGui::SameLine();
        if (ui::button(tr("Reset", "Réinitialiser"))) result = sdk::SliderResult::Reset;
    }
    return result;
}

bool HubStyle::select(const char* title, const sdk::SelectOption* options, unsigned count, int32_t* value) {
    const char* selected = "";
    for (unsigned i = 0; i < count; ++i)
        if (options[i].value == *value) selected = options[i].label;
    ImGui::TextUnformatted(title);
    ImGui::SetNextItemWidth(-1);
    bool changed = false;
    if (ImGui::BeginCombo("##value", selected)) {
        for (unsigned i = 0; i < count; ++i)
            if (ImGui::Selectable(options[i].label, options[i].value == *value)) {
                *value = options[i].value;
                changed = true;
            }
        ImGui::EndCombo();
    }
    return changed;
}

bool HubStyle::input(const char* title, char* text, size_t size) {
    ImGui::TextUnformatted(title);
    ImGui::SetNextItemWidth(-1);
    return ImGui::InputText("##value", text, size);
}

bool HubStyle::button(const char* title) { return ui::button(title, true); }

void HubStyle::readout(const char* title, mr_config_type type, const mr_config_value& value) {
    ImGui::Text("%s  %s", title, readout_text(type, value, french).c_str());
}

void HubStyle::description(const char* text) {
    if (*text && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", text);
}

}
