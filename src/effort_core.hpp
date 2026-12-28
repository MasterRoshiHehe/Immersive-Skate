// What skating costs her: Leonida's own stamina goes down a little with every push, much more when the push button is
// hammered, and pushes come slower once she is nearly out of it. The same effort makes her sweat. The pure part, tested
// in tests/effort_test.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace effort {

constexpr float kFloor = 0.10f;   // of her full stamina: skating never takes her below this, so she can still run
constexpr float kTired = 0.25f;   // below this pushes come slower
constexpr float kEasy = 0.007f, kHard = 0.024f;  // share of the full stamina per push, calm and hammered

struct Out {
    float cost = 0;       // share of the full stamina to take now
    bool block = false;   // keep the push button from Skate this tick
    bool pushed = false;  // a push began
};

struct Pusher {
    static constexpr float kLeak = 0.55f, kCalm = 2.2f, kFull = 5.5f;  // one push every 2 s never leaves "calm"
    static constexpr float kHeldS = 0.9f, kMinGapS = 0.18f, kSlowestS = 1.7f;
    float heat = 0, since = 9, breath = 0;
    bool was = false, letting = false;

    float haste() const { return std::clamp((heat - kCalm) / (kFull - kCalm), 0.0f, 1.0f); }

    // `have` = her stamina now, 0..1; `can` = on the board with the wheels down
    Out tick(bool button, bool can, float have, float dt) {
        Out o;
        dt = std::clamp(dt, 0.0f, 0.25f);
        heat = std::max(0.0f, heat - kLeak * dt);
        since += dt;
        if (!button || !can) {
            was = button, letting = false;
            return o;
        }
        const float weak = std::clamp((kTired - have) / (kTired - kFloor), 0.0f, 1.0f);
        const float gap = std::max(was ? kHeldS : kMinGapS, weak * kSlowestS);
        if ((!was || !letting || since >= kHeldS) && since >= gap) {
            o.pushed = true, letting = true, since = 0;
            heat = std::min(kFull, heat + 1.0f);
            o.cost = kEasy + (kHard - kEasy) * haste();
        }
        // out of breath: the button reaches Skate for the push itself, not for the wait after it
        if (weak > 0 && (!letting || since > 0.3f)) o.block = true;
        was = true;
        return o;
    }
};

// How much of `cost` may really be taken: never past the floor.
inline float take(float have, float cost) { return std::clamp(have - kFloor, 0.0f, std::max(cost, 0.0f)); }

// 0..0.85, what the game calls exertion: minutes of steady pushing, or about one of hammering, to get there.
struct Sweat {
    static constexpr float kMost = 0.85f, kCool = 0.004f;
    float level = 0;
    void tick(const Out& o, float haste, bool landed, float dt) {
        if (o.pushed) level += 0.016f + 0.016f * haste;
        if (landed) level += 0.012f;
        level = std::clamp(level - kCool * std::clamp(dt, 0.0f, 0.25f), 0.0f, kMost);
    }
};

}  // namespace effort
