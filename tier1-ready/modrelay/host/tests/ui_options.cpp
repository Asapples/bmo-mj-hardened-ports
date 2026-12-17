// The SDK's profile reader (ui/document.hpp) against nlohmann::json, and the options view
// (ui/options.hpp) against a style that records what it is asked to draw.
#include <modrelay/ui/options.hpp>
#include "json.hpp"
#include <imgui.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { \
    std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

using Json = nlohmann::json;
namespace ui = modrelay::ui;

struct Parsed {
    std::vector<ui::Node> nodes;
    std::vector<char> strings;
    ui::Document document;
    bool ok;
    explicit Parsed(const std::string& text, size_t capacity = 0) {
        if (!capacity) capacity = text.size() + 1;
        nodes.resize(capacity);
        strings.resize(text.size() + capacity);
        ok = document.parse(text.data(), text.size(), nodes.data(), uint16_t(capacity), strings.data(), strings.size());
    }
};

// ---- The reader against nlohmann on random documents ----------------------------------------
std::mt19937 rng(1234);
std::string random_string() {
    static const char* pieces[] = {"a", "Z", "é", "Ω", "😀", " ", "\"", "\\", "/", "\n", "\t", "\x01", "×", "«»"};
    std::string s;
    for (int n = rng() % 6; n--;) s += pieces[rng() % std::size(pieces)];
    return s;
}
Json random_value(int depth) {
    switch (rng() % (depth < 4 ? 8 : 5)) {
    case 0: return nullptr;
    case 1: return rng() % 2 == 0;
    case 2: return int64_t(rng() % 2000000) - 1000000;
    case 3: return double(int64_t(rng() % 200000) - 100000) / double(1 + rng() % 1000);
    case 4: return random_string();
    case 5: case 6: {
        Json object = Json::object();
        for (int n = rng() % 5; n--;) object[random_string()] = random_value(depth + 1);
        return object;
    }
    default: {
        Json array = Json::array();
        for (int n = rng() % 5; n--;) array.push_back(random_value(depth + 1));
        return array;
    }
    }
}
bool same(const Json& expected, ui::Ref ref) {
    switch (expected.type()) {
    case Json::value_t::null: return ref.type() == ui::Type::Null;
    case Json::value_t::boolean: return ref.is_bool() && ref.boolean(!expected.get<bool>()) == expected.get<bool>();
    case Json::value_t::number_integer: case Json::value_t::number_unsigned:
        return ref.is_integer() && ref.integer(0) == expected.get<int32_t>() && ref.number(0) == expected.get<double>();
    case Json::value_t::number_float:
        return ref.is_number() && ref.number(0) == expected.get<double>() &&
               ref.integer(0) == expected.get<int32_t>();
    case Json::value_t::string: return ref.is_string() && expected.get<std::string>() == ref.string(nullptr);
    case Json::value_t::array: {
        if (!ref.is_array() || ref.size() != expected.size()) return false;
        auto item = ref.begin();
        for (const auto& value : expected) {
            if (!same(value, *item)) return false;
            ++item;
        }
        return true;
    }
    case Json::value_t::object: {
        if (!ref.is_object() || ref.size() != expected.size()) return false;
        for (const auto& [key, value] : expected.items())
            if (!same(value, ref[key.c_str()])) return false;
        return true;
    }
    default: return false;
    }
}

// ---- The options view against a recording style ----------------------------------------------
struct Recorder final : ui::Style {
    std::vector<std::string> calls;
    std::map<std::string, bool> press;   // controls to change this frame, by title
    ui::SliderResult slider_result = ui::SliderResult::None;
    float slider_value = 0;
    int32_t select_value = 0;
    std::string search;
    void frame(ui::Frame&) override {}
    void section(const char* title) override { calls.push_back(std::string("section ") + title); }
    void end_section() override { calls.push_back("end_section"); }
    void separator() override { calls.push_back("separator"); }
    bool begin_pages() override { calls.push_back("pages"); return true; }
    bool page(const char* label) override { calls.push_back(std::string("page ") + label); return std::strstr(label, "###p1"); }
    void end_page() override { calls.push_back("end_page"); }
    void end_pages() override { calls.push_back("end_pages"); }
    bool begin_checklist(const char* title, int columns, char* search_text, size_t size) override {
        calls.push_back(std::string("checklist ") + title + " " + std::to_string(columns) + (search_text ? " search" : ""));
        if (search_text) std::snprintf(search_text, size, "%s", search.c_str());
        return true;
    }
    void checklist_item() override {}
    bool check_tile(const char* label, bool* checked) override {
        calls.push_back(std::string("tile ") + label + (*checked ? " on" : " off"));
        if (!press.count(label)) return false;
        *checked = !*checked;
        return true;
    }
    void end_checklist_item() override {}
    void end_checklist() override { calls.push_back("end_checklist"); }
    bool toggle(const char* title, bool* value) override {
        calls.push_back(std::string("toggle ") + title + (*value ? " on" : " off") + (ImGui::GetStyle().Alpha < 1 ? " disabled" : ""));
        if (!press.count(title)) return false;
        *value = !*value;
        return true;
    }
    ui::SliderResult slider(const ui::Slider& s, mr_config_value* value) override {
        char text[160];
        std::snprintf(text, sizeof text, "slider %s %g..%g %d..%d '%s'%s", s.title, s.min, s.max, s.imin, s.imax, s.format,
                      s.reset ? " reset" : "");
        calls.push_back(text);
        if (slider_result == ui::SliderResult::Changed) value->number = slider_value;
        return press.count(s.title) ? slider_result : ui::SliderResult::None;
    }
    bool select(const char* title, const ui::SelectOption* options, unsigned count, int32_t* value) override {
        std::string line = std::string("select ") + title + " " + std::to_string(*value) + ":";
        for (unsigned i = 0; i < count; ++i) line += " " + std::to_string(options[i].value) + "=" + options[i].label;
        calls.push_back(line);
        if (!press.count(title)) return false;
        *value = select_value;
        return true;
    }
    bool input(const char* title, char* text, size_t) override {
        calls.push_back(std::string("input ") + title + " '" + text + "'");
        return false;
    }
    bool button(const char* title) override { calls.push_back(std::string("button ") + title); return press.count(title) != 0; }
    void readout(const char* title, mr_config_type type, const mr_config_value& value) override {
        calls.push_back(std::string("readout ") + title + " " + std::to_string(type) + " " +
                        (type == MR_CONFIG_FLOAT ? std::to_string(value.number) : std::to_string(value.integer)));
    }
    void description(const char* text) override { if (*text) calls.push_back(std::string("description ") + text); }
};
struct Values final : ui::Backend {
    std::map<std::string, mr_config_value> applied;
    std::vector<std::string> changes;
    mr_config_value value(ui::Ref control, mr_config_type type) override {
        const auto found = applied.find(ui::text(control, "key", ""));
        return found != applied.end() ? found->second : ui::decode(type, control["default"]);
    }
    void change(ui::Ref control, mr_config_type type, const mr_config_value& value) override {
        char text[96];
        if (type == MR_CONFIG_FLOAT) std::snprintf(text, sizeof text, "%s %d %g", ui::text(control, "key", ""), int(type), value.number);
        else std::snprintf(text, sizeof text, "%s %d %d", ui::text(control, "key", ""), int(type), value.integer);
        changes.push_back(text);
        applied[ui::text(control, "key", "")] = value;
    }
};

const char* profile = R"({"tabs":[{"id":"t","controls":[
 {"kind":"section","id":"s","label":{"en":"Sec","fr":"Séc"},"controls":[
   {"kind":"switch","key":"a","valueType":"bool","default":true,"label":"A","description":{"fr":"Desc A"}},
   {"kind":"switch","key":"b","valueType":"bool","label":"B","enabledIf":{"key":"a","equals":true}},
   {"kind":"switch","key":"c","valueType":"bool","label":"C","visibleIf":{"key":"a","equals":false}}]},
 {"kind":"separator"},
 {"kind":"slider","key":"f","valueType":"float","min":0.5,"max":2,"step":0.25,"default":1,"format":"%.2f x","reset":true,"label":"F"},
 {"kind":"slider","key":"i","valueType":"int","min":5,"max":1,"label":"I"},
 {"kind":"select","key":"e","valueType":"enum","default":2,"label":"E","options":[{"value":1,"label":"One"},{"value":2,"label":{"en":"Two","fr":"Deux"}}]},
 {"kind":"input","key":"s","valueType":"string","default":"x\u00e9","label":"S"},
 {"kind":"button","key":"go","valueType":"action","label":"Go","enabledIf":{"key":"e","valueType":"enum","equals":2}},
 {"kind":"readout","key":"i","valueType":"int","label":"R"},
 {"kind":"readout","key":"i","label":"No type"},
 {"kind":"tabs","pages":[{"id":"p1","label":"P1","controls":[
   {"kind":"checklist","id":"l","label":"L","columns":7,"searchable":true,"options":[
     {"key":"x","label":"Xylo","default":true},{"key":"y","label":"Yak"},{"key":"z","label":"Zebra","visibleIf":{"key":"x","equals":false}}]}]},
  {"id":"p2","label":{"en":"P2"},"controls":[{"kind":"switch","key":"p2","valueType":"bool","label":"In P2"}]}]}
]}]})";

std::vector<std::string> draw(ui::OptionsView& view, Recorder& style, ui::Ref controls) {
    style.calls.clear();
    ImGui::NewFrame();
    ImGui::Begin("test");
    view.controls(controls);
    ImGui::End();
    ImGui::Render();
    return style.calls;
}

int main() {
    // Random documents, as nlohmann writes them (escaped or raw UTF-8).
    for (int i = 0; i < 2000; ++i) {
        const Json value = random_value(0);
        const std::string text = value.dump(rng() % 2 ? -1 : 2, ' ', rng() % 2);
        Parsed parsed(text);
        CHECK(parsed.ok);
        CHECK(same(value, parsed.document.root()));
    }
    // Numbers as the profiles write them, read as JSON's strtod reads them.
    for (const char* number : {"0.1", "1e3", "-2.5E-3", "123456789012345", "0.30000000000000004", "1.7976931348623157e308"}) {
        Parsed parsed(number);
        CHECK(parsed.ok && parsed.document.root().number(0) == Json::parse(number).get<double>());
    }
    // Rejected: malformed text, and documents larger than the nodes given.
    for (const char* bad : {"", "{", "[1,]", "{\"a\":1,}", "{\"a\" 1}", "\"\\x\"", "\"\x01\"", "tru", "01", "1.", "-",
                            "\"\\ud800\"", "\"\\udc00\"", "[1] 2", "{\"a\":}", "nul"})
        CHECK(!Parsed(bad).ok);
    CHECK(!Parsed("[1,2,3]", 3).ok && Parsed("[1,2,3]", 4).ok);
    CHECK(Parsed("\xef\xbb\xbf{}").ok);
    // Readers fall back on absent and mistyped values.
    {
        Parsed parsed(R"({"s":"x","n":2.9,"i":-3,"b":true,"l":{"fr":"Bonjour","en":"Hello"},"e":{"en":"Only"},"o":{"fr":3}})");
        const auto root = parsed.document.root();
        CHECK(!std::strcmp(ui::text(root, "s", "-"), "x") && !std::strcmp(ui::text(root, "n", "-"), "-"));
        CHECK(ui::integer(root, "n", 0) == 2 && ui::integer(root, "i", 0) == -3 && ui::integer(root, "b", 7) == 7);
        CHECK(ui::number(root, "i", 0) == -3 && ui::number(root, "missing", 1.5) == 1.5);
        CHECK(ui::flag(root, "b", false) && ui::flag(root, "n", true));
        CHECK(!std::strcmp(ui::label(root, "l", "fr"), "Bonjour") && !std::strcmp(ui::label(root, "l", "en"), "Hello"));
        CHECK(!std::strcmp(ui::label(root, "e", "fr"), "Only") && !std::strcmp(ui::label(root, "s", "fr"), "x"));
        CHECK(!std::strcmp(ui::label(root, "o", "fr"), "") && !std::strcmp(ui::label(root, "missing", "fr"), ""));
        CHECK(!root["s"]["x"] && !ui::Ref()["x"] && ui::Ref().size() == 0);
    }

    // The options view.
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {800, 600};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    Parsed parsed(profile);
    CHECK(parsed.ok);
    const auto controls = parsed.document.root()["tabs"].first()["controls"];
    Recorder style;
    Values values;
    // Rules read the values the game publishes for their keys.
    values.applied["a"] = mr_config_bool(true);
    values.applied["x"] = mr_config_bool(true);
    ui::OptionsView view(style, values);
    view.set_language("fr");
    const std::vector<std::string> expected{
        "section Séc", "toggle A on", "description Desc A", "toggle B off", "end_section", "separator",
        "slider F 0.5..2 0..2 '%.2f x' reset", "slider I 5..5 5..5 ''", "select E 2: 1=One 2=Deux", "input S 'xé'",
        "button Go", "readout R 2 0", "pages", "page P1###p1", "checklist L 4 search", "tile Xylo on", "tile Yak off",
        "end_checklist", "end_page", "page P2###p2", "end_pages"};
    const auto first = draw(view, style, controls);
    if (first != expected)
        for (const auto& call : first) std::printf("  %s\n", call.c_str());
    CHECK(first == expected);
    // A switch turned off hides and disables what depends on it; the change goes to the backend.
    style.press = {{"A", true}};
    draw(view, style, controls);
    CHECK(values.changes == std::vector<std::string>{"a 1 0"});
    style.press.clear();
    auto calls = draw(view, style, controls);
    CHECK(calls[1] == "toggle A off" && calls[3] == "toggle B off disabled" && calls[4] == "toggle C off");
    // Sliders: a change snaps to the step within the bounds; a reset gives the default.
    values.changes.clear();
    style.press = {{"F", true}};
    style.slider_result = ui::SliderResult::Changed;
    style.slider_value = 1.6f;
    draw(view, style, controls);
    style.slider_value = 9.f;
    draw(view, style, controls);
    style.slider_result = ui::SliderResult::Reset;
    draw(view, style, controls);
    CHECK(values.changes == (std::vector<std::string>{"f 3 1.5", "f 3 2", "f 3 1"}));
    // A choice, an action, and an action disabled by its rule.
    values.changes.clear();
    style.slider_result = ui::SliderResult::None;
    style.press = {{"E", true}, {"Go", true}};
    style.select_value = 1;
    draw(view, style, controls);
    CHECK(values.changes == (std::vector<std::string>{"e 5 1", "go 6 1"}));
    // A search keeps the tiles whose label matches; a tile change.
    values.changes.clear();
    style.press = {{"Yak", true}};
    style.search = "ya";
    calls = draw(view, style, controls);
    CHECK(std::count(calls.begin(), calls.end(), "tile Xylo on") == 0 && values.changes == std::vector<std::string>{"y 1 1"});
    // English labels.
    view.set_language("en");
    style.press.clear();
    style.search.clear();
    calls = draw(view, style, controls);
    CHECK(calls[0] == "section Sec" && std::count(calls.begin(), calls.end(), "select E 1: 1=One 2=Two") == 1);
    // A readout to choose: by default a button with its value, whose id stays the title's.
    style.calls.clear();
    style.press.clear();
    mr_config_value address{};
    std::strcpy(address.text, "10.0.0.2:9000");
    CHECK(!style.readout_button("Server", MR_CONFIG_STRING, address));
    style.press["Server : 10.0.0.2:9000###Server"] = true;
    CHECK(style.readout_button("Server", MR_CONFIG_STRING, address));
    CHECK(style.calls == (std::vector<std::string>{"button Server : 10.0.0.2:9000###Server",
                                                   "button Server : 10.0.0.2:9000###Server"}));
    ImGui::DestroyContext();
    std::puts("UI_OPTIONS_OK");
    return 0;
}
