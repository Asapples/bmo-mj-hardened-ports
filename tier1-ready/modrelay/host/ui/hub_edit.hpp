#pragma once
// An option the Hub changed. The game takes a moment to apply a request and
// publish the new value: until then the Hub shows its change, not the old
// value. Once the game publishes it, or when it never does (refused, game
// closed), the game's value shows again.
#include <modrelay/config.h>
#include <chrono>
#include <cstring>

namespace modrelay::host {

struct HubEdit {
    using Clock = std::chrono::steady_clock;
    static constexpr auto Wait = std::chrono::seconds(2);

    mr_config_type type{};
    mr_config_value value{};
    // Not yet requested from the game.
    bool pending{};
    // Requested, not yet applied by the game.
    bool waiting{};
    Clock::time_point requested{};

    void sent(Clock::time_point now) {
        pending = false;
        waiting = true;
        requested = now;
    }
    // The value to show, or nullptr for the game's (applied, nullptr when unknown).
    const mr_config_value* shown(const mr_config_value* applied, Clock::time_point now) {
        if (pending) return &value;
        if (!waiting) return nullptr;
        if ((applied && same(*applied)) || now - requested > Wait) {
            waiting = false;
            return nullptr;
        }
        return &value;
    }
    bool same(const mr_config_value& other) const {
        switch (type) {
        case MR_CONFIG_BOOL: return (value.boolean != 0) == (other.boolean != 0);
        case MR_CONFIG_INT: case MR_CONFIG_ENUM: return value.integer == other.integer;
        case MR_CONFIG_FLOAT: return value.number == other.number;
        case MR_CONFIG_STRING: return strncmp(value.text, other.text, sizeof value.text) == 0;
        default: return true;
        }
    }
};

}
