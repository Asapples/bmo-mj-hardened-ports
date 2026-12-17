// The Hub shows an option it changed until the game applies it, not the old
// value the game still publishes in between.
#include "ui/hub_edit.hpp"
#include <cstdio>
#include <cstdlib>

using modrelay::host::HubEdit;
using namespace std::chrono_literals;

static void check(bool condition, const char* what) {
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    std::exit(1);
}

int main() {
    const auto start = HubEdit::Clock::now();
    const mr_config_value on = mr_config_bool(1), off = mr_config_bool(0);

    // Turned off while the game has it on: off until the game applies it.
    HubEdit edit{MR_CONFIG_BOOL, off, true};
    const mr_config_value* shown = edit.shown(&on, start);
    check(shown && shown->boolean == 0, "off before the request");
    edit.sent(start);
    shown = edit.shown(&on, start + 100ms);
    check(shown && shown->boolean == 0, "off while the game still has it on");
    shown = edit.shown(&on, start + 1900ms);
    check(shown && shown->boolean == 0, "off for up to two seconds");
    check(!edit.shown(&off, start + 2s), "the game's value once applied");
    // Then the game's value, whatever it becomes (the game's own Hub).
    check(!edit.shown(&on, start + 3s), "the game's value afterwards");

    // A request the game never applies: the game's value after two seconds.
    edit = {MR_CONFIG_BOOL, off, true};
    edit.sent(start);
    check(edit.shown(&on, start + 1s) != nullptr, "the change while waiting");
    check(!edit.shown(&on, start + 2001ms), "the game's value once given up");
    check(!edit.shown(&off, start + 2002ms), "given up for good");

    // Unknown to the game yet: the change while waiting.
    edit = {MR_CONFIG_INT, mr_config_int(4), true};
    edit.sent(start);
    check(edit.shown(nullptr, start + 1s) != nullptr, "unpublished: the change");
    check(edit.shown(nullptr, start + 3s) == nullptr, "unpublished: given up");

    // Applied values compare by type.
    edit = {MR_CONFIG_INT, mr_config_int(4), true};
    edit.sent(start);
    check(edit.shown(&on, start) != nullptr, "another integer");
    const mr_config_value four = mr_config_int(4);
    check(!edit.shown(&four, start), "the same integer");
    mr_config_value name{}, other{};
    std::snprintf(name.text, sizeof name.text, "Robin");
    std::snprintf(other.text, sizeof other.text, "Alice");
    edit = {MR_CONFIG_STRING, name, true};
    edit.sent(start);
    check(edit.shown(&other, start) != nullptr, "another text");
    check(!edit.shown(&name, start), "the same text");
    std::puts("hub_edit OK");
}
