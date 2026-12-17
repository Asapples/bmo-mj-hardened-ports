#pragma once
#include <charconv>
#include <cstdint>
#include <string_view>

namespace multiplayer::injector {
inline bool parse_pid(std::wstring_view text, uint32_t& pid) {
    uint32_t value = 0;
    if (text.empty()) return false;
    for (wchar_t ch : text) {
        if (ch < L'0' || ch > L'9') return false;
        const auto digit = static_cast<uint32_t>(ch - L'0');
        if (value > (UINT32_MAX - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    if (!value) return false;
    pid = value;
    return true;
}
}

// remote: the remote Hub's box, ticked on opening, then as the player left it.
DWORD pick_process(bool& remote);
