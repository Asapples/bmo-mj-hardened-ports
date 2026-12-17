#include <modrelay/nickname.h>
#include <modrelay/options.h>
#include "../../system/sdk_symbol.hpp"

namespace {
// The console account's name, once the account service answers: true when known.
bool account_nickname(mr_config_value* out) {
    using modrelay::switch_native::sdk_symbol;
    struct Uid { uint64_t value[2]; };
    using Initialized = bool (*)();
    using OpenUsers = uint32_t (*)(int*, Uid*, int);
    using LastUser = uint32_t (*)(Uid*);
    using Nickname = uint32_t (*)(char*, const Uid&);
    static bool resolved = false, complete = false, known = false;
    static mr_config_value name{};
    static uint64_t nextAttempt = 0;
    static Initialized initialized = nullptr;
    static OpenUsers openUsers = nullptr;
    static LastUser lastUser = nullptr;
    static Nickname nickname = nullptr;
    *out = name;
    if (complete) return known;
    const auto now = modrelay::platform::ticks();
    if (now < nextAttempt) return false;
    nextAttempt = now + 19200000;
    if (!resolved) {
        initialized = sdk_symbol<Initialized>("_ZN2nn7account6detail13IsInitializedEv");
        openUsers = sdk_symbol<OpenUsers>("_ZN2nn7account13ListOpenUsersEPiPNS0_3UidEi");
        lastUser = sdk_symbol<LastUser>("_ZN2nn7account17GetLastOpenedUserEPNS0_3UidE");
        nickname = sdk_symbol<Nickname>("_ZN2nn7account11GetNicknameEPNS0_8NicknameERKNS0_3UidE");
        resolved = true;
        if (!initialized || !lastUser || !nickname) { complete = true; return false; }
    }
    if (!initialized()) return false;
    Uid uid{};
    Uid users[8]{};
    int count = 0;
    if (openUsers && !openUsers(&count, users, 8) && count == 1)
        uid = users[0];
    else if (lastUser(&uid))
        return false;
    if (!(uid.value[0] || uid.value[1])) return false;
    alignas(8) char text[0x40]{};
    if (nickname(text, uid)) return false;
    *out = name = mr_profile_utf8(text, 0x20);
    return complete = known = true;
}
}

extern "C" void mr_switch_publish_system_nickname(mr_config_slot* slot) {
    static bool published = false;
    mr_config_value name;
    if (!slot || published || !account_nickname(&name)) return;
    mr_config_publish(slot, name);
    published = true;
}

extern "C" void mr_switch_publish_nickname(mr_config_slot* name, mr_config_slot* custom) {
    if (!name) return;
    mr_config_value value;
    // Blank brings the account's name back.
    if (custom && mr_option_take(custom, &value)) mr_config_publish(custom, mr_profile_choice(value));
    mr_config_value shown;
    if (custom && custom->applied.text[0]) shown = custom->applied;
    else if (!account_nickname(&shown)) return;
    for (unsigned i = 0; i < sizeof(shown.text); ++i)
        if (shown.text[i] != name->applied.text[i]) {
            mr_config_publish(name, shown);
            return;
        }
}
