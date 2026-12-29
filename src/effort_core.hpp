// What skating costs her: Leonida's own stamina goes down a little with every push, much more when the push button is
// hammered, a little with a trick, and pushes come slower once she is nearly out of it. On the board it comes back only
// while she rolls without pushing. The same effort makes her sweat. The pure part, tested
// in tests/effort_test.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace effort {

constexpr float kFloor = 0.10f;   // of her full stamina: skating never takes her below this, so she can still run
constexpr float kTired = 0.25f;   // below this pushes come slower
constexpr float kWhole = 0.3f;    // s the button stays down for Skate once a push began: let go sooner, she breaks the push off (measured in its engine: .2 s is nearly enough, .3 s is)
constexpr float kEasy = 0.012f, kHard = 0.024f;  // share of the full stamina per push, calm and hammered

struct Out {
    float cost = 0;       // share of the full stamina to take now
    bool block = false;   // keep the push button from Skate this tick
    bool pushed = false;  // a push began
    bool keep = false;    // Skate is to see the button down still, so that the push is a whole one
};

struct Pusher {
    static constexpr float kLeak = 0.55f, kCalm = 2.2f, kFull = 5.5f;  // one push every 2 s never leaves "calm"
    static constexpr float kHeldS = 0.9f, kMinGapS = 0.18f, kSlowestS = 1.7f;
    float heat = 0, since = 9, whole = 9;
    bool was = false, letting = false;

    float haste() const { return std::clamp((heat - kCalm) / (kFull - kCalm), 0.0f, 1.0f); }

    // `have` = her stamina now, 0..1; `can` = on the board with the wheels down; `calm` = she pushes in rhythm, which costs what calm
    // pushes do however fast it gets
    Out tick(bool button, bool can, float have, float dt, bool calm = false) {
        Out o;
        dt = std::clamp(dt, 0.0f, 0.25f);
        heat = std::max(0.0f, heat - kLeak * dt);
        since += dt;
        if (!can) whole = 9;
        whole += dt;
        if (!button || !can) {
            was = button, letting = false;
            o.keep = whole < kWhole;
            return o;
        }
        const float weak = std::clamp((kTired - have) / (kTired - kFloor), 0.0f, 1.0f);
        const float gap = std::max(was ? kHeldS : kMinGapS, weak * kSlowestS);
        if ((!was || !letting || since >= kHeldS) && since >= gap) {
            o.pushed = true, letting = true, since = whole = 0;
            if (!calm) heat = std::min(kFull, heat + 1.0f);
            o.cost = calm ? kEasy : kEasy + (kHard - kEasy) * haste();
        }
        // out of breath: the button reaches Skate for the push itself, not for the wait after it
        o.keep = whole < kWhole;
        if (weak > 0 && !o.keep) o.block = true;
        was = true;
        return o;
    }
};

// What a trick costs, by Skate's own name for it. Manuals, powerslides and reverts are free.
inline float trick(std::string_view id) {
    if (id.starts_with("GRIND_")) return 0.006f;
    if (id.starts_with("ID_TRICK_GROUND")) return 0;
    if (id == "ID_TRICK_FLIP_OLLIE" || id == "ID_TRICK_FLIP_NOLLIE") return 0.008f;
    return id.starts_with("ID_TRICK_") ? 0.012f : 0;
}

// The game fills her stamina up again within a second or two on the board, so a push was free. Here it comes back only
// when she has rolled for a while without pushing or doing a trick, and not all at once.
struct Refill {
    static constexpr float kAfterPush = 2.0f, kAfterTrick = 1.0f, kPerS = 0.05f, kMeal = 0.25f;
    float had = -1, push = 9, trick = 9, stuck = 0;
    void spent(float share) { had = std::max(0.0f, had - share); }
    // `have` = her stamina now, 0..1. Returns what to add to it (mostly below zero: what the game gave back).
    float tick(float have, bool pushing, bool pushed, bool tricked, bool down, float dt) {
        push = pushing || pushed ? 0 : push + dt;
        trick = tricked ? 0 : trick + dt;
        if (had < 0 || have < had - 0.03f || have > had + kMeal) had = have;  // a start, the game took some, or food and drink
        const bool rest = down && push >= kAfterPush && trick >= kAfterTrick;
        const float to = std::min(1.0f, had + (rest ? kPerS * dt : 0.0f));
        // Resting with a game that gives nothing: it comes from here. Small steps are left to the game.
        had = rest ? to : had;
        const float by = had - have;
        return std::fabs(by) > 0.002f ? by : 0.0f;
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
