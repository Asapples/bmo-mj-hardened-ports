#pragma once

// Readouts every mod publishes for the Hub's Diagnostic tab: whether the game
// version is supported, whether the local pose is published, and the status
// of each remote player. A mod adds its own readouts next to these.
#include "matrix_blend.h"
#include "players.h"
#include "readout.hpp"
#include <cstdio>

namespace modrelay {
class CommonDiagnostics {
public:
    void define(ConfigBus& config, bool compatible) {
        Readout compatibility;
        compatibility.define(config, MR_GAME_COMPATIBLE_KEY, MR_CONFIG_BOOL);
        compatibility.flag(compatible);
        detected.define(config, MR_POSE_VALID_KEY, MR_CONFIG_BOOL);
        constexpr const char* peerKeys[] = {"diagnostic.remote.1", "diagnostic.remote.2", "diagnostic.remote.3"};
        static_assert(MR_BUS_PEERS == sizeof(peerKeys) / sizeof(peerKeys[0]));
        for (unsigned i = 0; i < MR_BUS_PEERS; ++i) remote[i].define(config, peerKeys[i], MR_CONFIG_INT);
    }
    // True at most every `interval` ticks: readouts change on the Hub's
    // timescale, not every frame.
    bool due(uint64_t tick, uint64_t interval) {
        if (tick - last_ < interval) return false;
        last_ = tick;
        return true;
    }
    // A position as "x / y / z" with one decimal, or empty without a pose.
    static void position(Readout& readout, bool valid, const uint32_t (&bits)[3]) {
        char coordinates[MR_CONFIG_TEXT_SIZE]{};
        if (valid)
            std::snprintf(coordinates, sizeof(coordinates), "%.1f / %.1f / %.1f",
                          mr_float(bits[0]), mr_float(bits[1]), mr_float(bits[2]));
        readout.text(coordinates, sizeof(coordinates));
    }

    Readout detected, remote[MR_BUS_PEERS];

private:
    uint64_t last_ = 0;
};
}
