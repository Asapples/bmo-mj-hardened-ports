#pragma once
// The Hub DLL's look: a navigation column on the left and the page on the
// right, in the theme of ui_theme.hpp. It stays the same whatever the game.
#include <modrelay/ui/options.hpp>
#include <string>

namespace modrelay::host {

// A value as the Hub shows it: text, Yes/No, or the number as JSON writes it.
std::string readout_text(mr_config_type type, const mr_config_value& value, bool french);

class HubStyle final : public ui::Style {
public:
    float scale = 1.35f;
    bool french = false;

    void frame(ui::Frame& frame) override;
    void section(const char* title) override;
    void end_section() override;
    void separator() override;
    bool begin_pages() override;
    bool page(const char* label) override;
    void end_page() override;
    void end_pages() override;
    bool begin_checklist(const char* title, int columns, char* search, size_t search_size) override;
    void checklist_item() override;
    bool check_tile(const char* label, bool* checked) override;
    void end_checklist_item() override;
    void end_checklist() override;
    bool toggle(const char* title, bool* value) override;
    ui::SliderResult slider(const ui::Slider& slider, mr_config_value* value) override;
    bool select(const char* title, const ui::SelectOption* options, unsigned count, int32_t* value) override;
    bool input(const char* title, char* text, size_t size) override;
    bool button(const char* title) override;
    void readout(const char* title, mr_config_type type, const mr_config_value& value) override;
    void description(const char* text) override;

private:
    const char* tr(const char* en, const char* fr) const { return french ? fr : en; }
    // The Hub's French texts, in its language (ui_language.hpp).
    static const char* tr(const char* source);
};

}
