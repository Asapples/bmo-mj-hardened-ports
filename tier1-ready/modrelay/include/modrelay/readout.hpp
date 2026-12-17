#pragma once

#include "config.hpp"
#include <cstring>

namespace modrelay {
// A guest-owned value exposed through the configuration bus. Ignore any
// setting requests targeting the key and always publish the actual value.
class Readout {
public:
    void define(ConfigBus& bus, const char* key, ConfigType type) {
        slot_ = mr_config_define(&bus, key, type, {});
    }
    void publish(ConfigValue value) {
        ConfigValue ignored{};
        if (!mr_config_take(slot_, &ignored) &&
            !std::memcmp(&value, &previous_, sizeof(value))) return;
        mr_config_publish(slot_, value);
        previous_ = value;
    }
    void text(const char* value, size_t capacity) {
        ConfigValue output{};
        size_t length = 0;
        while (length < capacity && length + 1 < sizeof(output.text) && value[length]) ++length;
        std::memcpy(output.text, value, length);
        publish(output);
    }
    void integer(int32_t value) { publish(mr_config_int(value)); }
    void flag(bool value) { publish(mr_config_bool(value)); }

private:
    ConfigSlot* slot_ = nullptr;
    ConfigValue previous_{};
};
}
