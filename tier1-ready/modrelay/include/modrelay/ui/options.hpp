#pragma once
// The Hub's pages, drawn the same way by every Hub (the DLL and the one in the
// game): the profile describes the options (document.hpp), a Backend reads and
// changes their values, and a Style draws them. A Style decides everything
// that is seen: colours, shapes and layout, down to where the tabs go.
#include <modrelay/config.h>
#include <modrelay/ui/document.hpp>

namespace modrelay::ui {

// The values of the options. The Hub DLL goes through the configuration bus,
// the game's Hub through the SDK.
class Backend {
public:
    virtual ~Backend() = default;
    // The control's value: a change waiting to be applied, else the applied
    // value, else the control's default.
    virtual mr_config_value value(Ref control, mr_config_type type) = 0;
    virtual void change(Ref control, mr_config_type type, const mr_config_value& value) = 0;
};

// "bool", "int", "float", "enum", "string" or "action"; 0 otherwise.
mr_config_type config_type(const char* name);
// The control's valueType, fallback when absent.
mr_config_type value_type(Ref control, const char* fallback);
// A value of the given type from JSON (a control's default); zero when mistyped.
mr_config_value decode(mr_config_type type, Ref value);

struct SelectOption {
    int32_t value;
    const char* label;
};
struct Slider {
    const char* title;
    mr_config_type type;
    float min, max;       // MR_CONFIG_FLOAT
    int32_t imin, imax;   // MR_CONFIG_INT
    float step;           // the profile's step for floats (0: none)
    const char* format;   // the profile's format text ("" when none)
    bool reset;           // offers a reset to the default
    bool gauge = true;    // shows where the value lies between its bounds
};
enum class SliderResult { None, Changed, Reset };

// One page of the Hub, for the navigation.
struct Page {
    const char* id;
    const char* label;
    const char* icon;   // the profile's icon names, and the Hub's own pages'
    bool unread;        // something new waits there (a chat message)
    Ref tab;            // the profile's tab, for the profile's pages
    bool actions;       // the Hub has controls for the page's header (Frame::actions)
    float min_width;    // narrowest width the content is laid out for (0: any)
};
struct Frame;
using DrawPage = void (*)(const Frame& frame, const Page& page);
// The whole Hub: its pages, the one shown, and who draws a page's content.
struct Frame {
    float width, height;
    const char* title;     // the mod's title
    const char* brand;
    const char* version;   // null when unknown
    bool online;
    const Page* pages;
    unsigned count;
    const char* active;    // id of the page shown; the style changes it on a choice
    DrawPage content;      // a page's content
    DrawPage actions;      // the Hub's own controls in the header of a page that has some
    void* user;
    bool close;            // set by the style when the player asks to leave (a Hub in the game)
};

class Style {
public:
    virtual ~Style() = default;
    // The Hub around the pages: navigation, header, then frame.content. L and
    // R turn the Hub's pages after it, unless it locks them for this frame
    // (ImGui::SetKeyOwner with ImGuiInputFlags_LockThisFrame).
    virtual void frame(Frame& frame) = 0;

    virtual void section(const char* title) = 0;
    virtual void end_section() = 0;   // after the controls a section holds
    virtual void separator() = 0;
    // Nested pages ("tabs" controls): page() for each, end_page() after an open one.
    virtual bool begin_pages() = 0;
    virtual bool page(const char* label) = 0;   // "label###id"
    virtual void end_page() = 0;
    virtual void end_pages() = 0;
    // A checklist; search is null unless the list is searchable. Returns false
    // when nothing is to be drawn (no end_checklist then).
    virtual bool begin_checklist(const char* title, int columns, char* search, size_t search_size) = 0;
    virtual void checklist_item() = 0;   // before each tile shown
    virtual bool check_tile(const char* label, bool* checked) = 0;
    virtual void end_checklist_item() = 0;
    virtual void end_checklist() = 0;

    virtual bool toggle(const char* title, bool* value) = 0;
    virtual SliderResult slider(const Slider& slider, mr_config_value* value) = 0;
    virtual bool select(const char* title, const SelectOption* options, unsigned count, int32_t* value) = 0;
    virtual bool input(const char* title, char* text, size_t size) = 0;
    virtual bool button(const char* title) = 0;
    virtual void readout(const char* title, mr_config_type type, const mr_config_value& value) = 0;
    // A readout the player can choose (A or a touch) to change its value:
    // true when chosen. Default: a button "title : value".
    virtual bool readout_button(const char* title, mr_config_type type, const mr_config_value& value);
    // A chat line (the game's Hub). own: this player's; a null name is a
    // note of the Hub's own. The rows can be reached with the pad, to read
    // back. Default: plain text.
    virtual void chat_line(const char* name, const char* text, bool own);
    // The description of the item just drawn (empty when it has none).
    virtual void description(const char* text) = 0;
};

// Draws the profile's controls with a style; owns the checklists' searches.
class OptionsView {
public:
    OptionsView(Style& style, Backend& backend) : style_(style), backend_(backend) {}
    void set_language(const char* language) { language_ = language; }
    const char* language() const { return language_; }
    // A list of controls (a tab's or a page's "controls").
    void controls(Ref list);
    void control(Ref control);
    // A "visibleIf" or "enabledIf" rule of the control holds (true when absent).
    bool condition(Ref control, const char* property);

private:
    void checklist(Ref control, const char* title);
    void field(Ref control, const char* kind, const char* title);
    char* search(const char* id);

    Style& style_;
    Backend& backend_;
    const char* language_ = "en";
    enum { Searches = 16, SearchSize = 96 };
    struct Search { uint32_t id; char text[SearchSize]; };
    Search searches_[Searches] = {};
    unsigned search_count_ = 0;
};

}
