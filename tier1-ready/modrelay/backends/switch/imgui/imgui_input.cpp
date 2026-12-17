// Pad and touch for ImGui on Switch, through the system's hid functions.
//
// The game reads its pads with nn::hid::GetNpadStates or GetNpadState, one per
// controller style. Wrapping the system's own functions lets ImGui see every
// pad the game reads, whatever the game, and hide the pad from the game while
// ImGui holds it. Touch is read directly: few games read it themselves; a
// recompiled game, whose module cannot look symbols up, has no touch.
#include "imgui_input.hpp"
#include "symbols.hpp"
#include <modrelay/imgui.hpp>
#include <cstdio>
#include <cstring>

namespace modrelay::imgui::nx {
namespace {

// nn::hid's NpadFullKeyState, NpadHandheldState, NpadJoyDualState,
// NpadJoyLeftState and NpadJoyRightState share this layout.
struct NpadState {
    int64_t samplingNumber;
    uint64_t buttons;
    int32_t stickL[2];
    int32_t stickR[2];
    uint32_t attributes;
    uint32_t reserved;
};
static_assert(sizeof(NpadState) == 0x28);

struct TouchState {
    uint64_t deltaTime;
    uint32_t attributes;
    uint32_t fingerId;
    uint32_t x, y;
    uint32_t diameterX, diameterY;
    uint32_t rotationAngle;
    uint32_t reserved;
};
struct TouchScreenState {
    int64_t samplingNumber;
    int32_t count;
    int32_t reserved;
    TouchState touches[16];
};
static_assert(sizeof(TouchState) == 0x28 && sizeof(TouchScreenState) == 0x290);

// nn::hid::NpadButton bits, in the order of the SDK's Button bits.
constexpr uint64_t NativeButtons[] = {
    1u << 0,  1u << 1,  1u << 2,  1u << 3,   // A B X Y
    1u << 6,  1u << 7,  1u << 8,  1u << 9,   // L R ZL ZR
    1u << 10, 1u << 11,                      // Plus Minus
    1u << 13, 1u << 15, 1u << 12, 1u << 14,  // Up Down Left Right
    1u << 4,  1u << 5,                       // StickL StickR
};

constexpr uint32_t to_buttons(uint64_t native) {
    uint32_t buttons = 0;
    for (unsigned i = 0; i < sizeof(NativeButtons) / sizeof(*NativeButtons); ++i)
        if (native & NativeButtons[i]) buttons |= 1u << i;
    return buttons;
}

constexpr uint64_t to_native(uint32_t buttons) {
    uint64_t native = 0;
    for (unsigned i = 0; i < sizeof(NativeButtons) / sizeof(*NativeButtons); ++i)
        if (buttons & (1u << i)) native |= NativeButtons[i];
    return native;
}

constexpr int Styles = 5;
// Npad ids 0 to 7, then Handheld (0x20) and Other (0x10).
constexpr int Ids = 10;
// Ticks (19.2 MHz) a pad's last reading counts for: a quarter of a second.
constexpr uint64_t Fresh = 19'200'000 / 4;

struct Reading {
    uint64_t tick;
    uint64_t buttons;
    int32_t stickL[2];
    int32_t stickR[2];
};
// Written on the game's threads, read on the render thread: a torn reading
// only costs one frame of input.
Reading g_readings[Styles][Ids];

int id_index(uint32_t id) {
    if (id < 8) return int(id);
    if (id == 0x20) return 8;
    if (id == 0x10) return 9;
    return -1;
}

void filter(int style, NpadState* states, int count, const uint32_t* id) {
    if (!states || count <= 0) return;
    if (const int index = id ? id_index(*id) : -1; index >= 0) {
        Reading& reading = g_readings[style][index];
        reading.buttons = states[0].buttons;
        std::memcpy(reading.stickL, states[0].stickL, sizeof(reading.stickL));
        std::memcpy(reading.stickR, states[0].stickR, sizeof(reading.stickR));
        reading.tick = modrelay::platform::ticks();
    }
    const bool captured = pad_captured();
    const uint64_t toggle = to_native(input::toggle_buttons());
    for (int i = 0; i < count; ++i) {
        NpadState& state = states[i];
        if (captured) {
            state.buttons = 0;
            std::memset(state.stickL, 0, sizeof(state.stickL));
            std::memset(state.stickR, 0, sizeof(state.stickR));
        } else if ((state.buttons & toggle) == toggle) {
            state.buttons &= ~toggle;
        }
    }
}

template<int Style>
struct GetNpadStates : modrelay::platform::ImportHook<GetNpadStates<Style>> {
    static int Callback(NpadState* states, int count, const uint32_t* id) {
        const int result = GetNpadStates::Orig(states, count, id);
        filter(Style, states, count, id);
        return result;
    }
};

template<int Style>
struct GetNpadState : modrelay::platform::ImportHook<GetNpadState<Style>> {
    static void Callback(NpadState* state, const uint32_t* id) {
        GetNpadState::Orig(state, id);
        filter(Style, state, 1, id);
    }
};

// Mangled names of the style's state type, as in GetNpadStates(Npad...State*, int, unsigned const&).
constexpr const char* StyleNames[Styles] = {
    "16NpadFullKeyState", "17NpadHandheldState", "16NpadJoyDualState", "16NpadJoyLeftState", "17NpadJoyRightState",
};

#ifdef MODRELAY_RECOMP
// A recompiled game: the hooks are on main's imports, named at compile time.
template<int Style>
void install_style() {
#define MODRELAY_INSTALL_STYLE(index, state)                                                       \
    if constexpr (Style == index) {                                                                \
        MODRELAY_RECOMP_INSTALL_IMPORT(GetNpadStates<Style>, "_ZN2nn3hid13GetNpadStatesEPNS0_" state "EiRKj"); \
        MODRELAY_RECOMP_INSTALL_IMPORT(GetNpadState<Style>, "_ZN2nn3hid12GetNpadStateEPNS0_" state "ERKj");    \
    }
    MODRELAY_INSTALL_STYLE(0, "16NpadFullKeyState")
    MODRELAY_INSTALL_STYLE(1, "17NpadHandheldState")
    MODRELAY_INSTALL_STYLE(2, "16NpadJoyDualState")
    MODRELAY_INSTALL_STYLE(3, "16NpadJoyLeftState")
    MODRELAY_INSTALL_STYLE(4, "17NpadJoyRightState")
#undef MODRELAY_INSTALL_STYLE
}
#else
template<int Style>
void install_style() {
    char name[96];
    std::snprintf(name, sizeof(name), "_ZN2nn3hid13GetNpadStatesEPNS0_%sEiRKj", StyleNames[Style]);
    if (const uintptr_t address = find_symbol(name)) GetNpadStates<Style>::InstallAtPtr(address);
    std::snprintf(name, sizeof(name), "_ZN2nn3hid12GetNpadStateEPNS0_%sERKj", StyleNames[Style]);
    if (const uintptr_t address = find_symbol(name)) GetNpadState<Style>::InstallAtPtr(address);
}
#endif

using InitializeTouchScreen = void (*)();
using GetTouchScreenState = void (*)(TouchScreenState* state);
GetTouchScreenState g_getTouch;
bool g_touchReady;

float stick_value(int32_t value) {
    const float scaled = float(value) / 32767.f;
    return scaled < -1.f ? -1.f : scaled > 1.f ? 1.f : scaled;
}

}

void install_input() {
    install_style<0>();
    install_style<1>();
    install_style<2>();
    install_style<3>();
    install_style<4>();
#ifndef MODRELAY_RECOMP
    g_getTouch = reinterpret_cast<GetTouchScreenState>(
        find_symbol("_ZN2nn3hid19GetTouchScreenStateILm16EEEvPNS0_16TouchScreenStateIXT_EEE"));
#endif
}

input::Sample read_input() {
    input::Sample sample{};
    const uint64_t now = modrelay::platform::ticks();
    uint64_t buttons = 0;
    float strongestL = 0.f, strongestR = 0.f;
    for (const auto& style : g_readings)
        for (const Reading& reading : style) {
            if (!reading.tick || now - reading.tick > Fresh) continue;
            buttons |= reading.buttons;
            const float l[2] = {stick_value(reading.stickL[0]), stick_value(reading.stickL[1])};
            const float r[2] = {stick_value(reading.stickR[0]), stick_value(reading.stickR[1])};
            if (l[0] * l[0] + l[1] * l[1] > strongestL) {
                strongestL = l[0] * l[0] + l[1] * l[1];
                std::memcpy(sample.stickL, l, sizeof(l));
            }
            if (r[0] * r[0] + r[1] * r[1] > strongestR) {
                strongestR = r[0] * r[0] + r[1] * r[1];
                std::memcpy(sample.stickR, r, sizeof(r));
            }
        }
    sample.buttons = to_buttons(buttons);

    if (g_getTouch && !g_touchReady) {
        // Touch is read from the render thread, once ImGui runs.
        if (const auto initialize = reinterpret_cast<InitializeTouchScreen>(
                find_symbol("_ZN2nn3hid21InitializeTouchScreenEv")))
            initialize();
        g_touchReady = true;
    }
    if (g_getTouch) {
        TouchScreenState touch{};
        g_getTouch(&touch);
        if (touch.count > 0) {
            // The touch screen's coordinates are on a 1280x720 grid.
            sample.touching = true;
            sample.touch[0] = float(touch.touches[0].x) / 1280.f;
            sample.touch[1] = float(touch.touches[0].y) / 720.f;
        }
    }
    return sample;
}

}
