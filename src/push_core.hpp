// Cardio gives a slightly higher top speed: Skate's own pushing stops at about 8.55 m/s, and small nudges while she
// pushes carry her a little past it. The pure part, tested in tests/skating_fits_test.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace push {

// fitness 0..1 from the game's cardio record: levels 0..3, with the finished workouts as steps in between.
inline float fitness(int level, int workouts) {
    return std::clamp((static_cast<float>(level) + static_cast<float>(std::clamp(workouts, 0, 3)) / 3.0f) / 3.0f, 0.0f, 1.0f);
}

struct Nudger {
    // 8.55: speeds while riding pile up at 8.3 - 8.8 m/s in the run logs of 2026-12-24
    static constexpr float kPushTop = 8.55f, kFrom = 7.6f, kStep = 0.15f;
    static constexpr uint64_t kEveryMs = 250, kPushMs = 1200;
    uint64_t pushed = 0, last = 0;

    // m/s to add along the travel this tick (0 = nothing). `gain` = the extra part of the top speed, e.g. 0.05.
    float tick(bool push_button, bool wheels_down, float vx, float vy, float vz, float gain, uint64_t now) {
        if (push_button) pushed = now;
        const float v = std::hypot(vx, vy);
        const float top = kPushTop * (1.0f + gain);
        if (!pushed || now - pushed > kPushMs || !wheels_down || !(gain > 0.0f)) return 0.0f;
        if (!std::isfinite(v + vz) || v < kFrom || v >= top || std::fabs(vz) > 0.08f * v) return 0.0f;  // flat ground only
        if (last && now - last < kEveryMs) return 0.0f;
        last = now;
        return std::min(kStep, top - v);
    }
};

}  // namespace push
