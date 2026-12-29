// What skating trains besides cardio: tiny shares of a gym set, per muscle, handed to the gym training script (event
// "training.small"). That script holds the limit of the day shared with other activities, and the ceiling. The pure
// part, tested in tests/gains_test.cpp. The amounts are the skate plan's ("What skating trains", approved 12-29).
#pragma once
#include "ground_core.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace gains {

enum Muscle { thighs, butt, calves, shoulders, triceps, forearms, abs, obliques, kMuscles };
inline constexpr const char* kNames[kMuscles] = {"thighs", "butt", "calves", "shoulders", "triceps", "forearms", "abs", "obliques"};
enum Kind { push, landing, ride, invert, kKinds };
inline constexpr float kDay[kKinds] = {300, 40, 600, 10};  // pushes, landings, seconds, inverts: a full day's worth
inline constexpr float kShare[kKinds][kMuscles] = {        // of one gym set, for that
    {.06f, .05f, .05f}, {.04f, .03f, .04f}, {0, 0, .01f, 0, 0, 0, .02f, .03f}, {0, 0, 0, .1f, .08f, .05f, .03f, .02f}};
inline constexpr float kPush[ground::kKinds] = {1, 1.5f, 1.75f, 1, 2};  // smooth, rough, loose, grass, sand

inline constexpr float kAirS = .3f;       // shorter is a kerb or a bump
inline constexpr float kBigDrop = 2.5f;   // m, from the highest point
inline constexpr float kBigCounts = 3;
inline constexpr float kMoving = 1.0f;    // m/s, for the ride
inline constexpr float kCardioS = 600;    // of riding, once a day

struct Day {
    int day = -1, cardio_day = -1;
    float done[kKinds]{};
    float ridden = 0;                       // towards the cardio ride, over midnight too
    std::array<float, kMuscles> owed{};     // not sent yet
    bool cardio = false, any = false;

    void add(Kind k, float n, int today) {
        if (today < 0 || !(n > 0)) return;
        if (today != day) day = today, std::fill(std::begin(done), std::end(done), 0.0f);
        n = std::min(n, kDay[k] - done[k]);
        if (!(n > 0)) return;
        done[k] += n, any = true;
        for (int m = 0; m < kMuscles; ++m) owed[m] += kShare[k][m] * n / kDay[k];
    }
    void rode(float s, int today) {
        add(ride, s, today);
        if (today < 0 || today == cardio_day) return;
        if ((ridden += s) >= kCardioS) ridden = 0, cardio_day = today, cardio = true;
    }
};

// Skate's own states tell a landing and an invert: 100-103 wheels on the ground, 200-202 in the air, 600 a hand plant.
struct Moves {
    float air = 0, top = 0;
    bool plant = false;
    struct Out { float landings = 0, inverts = 0; };
    // `on`: she is on the board and has not fallen.
    Out tick(bool on, uint32_t state, float z, float dt) {
        Out o;
        if (!on || !std::isfinite(z) || (state >= 300 && state < 400) || (state >= 500 && state < 600)) return *this = {}, o;
        if (state == 600) plant = true;
        if (state >= 200 && state <= 202) {
            top = air > 0 ? std::max(top, z) : z;
            air += std::clamp(dt, 0.0f, .1f);
        } else if (state >= 100 && state <= 103) {
            if (plant) o.inverts = 1;
            else if (air >= kAirS) o.landings = top - z >= kBigDrop ? kBigCounts : 1;
            air = 0, plant = false;
        } else {
            air = 0;  // a grind, a plant: what comes after it counts by itself
        }
        return o;
    }
};

inline std::string event(const char* who, Day& d) {
    std::string s = "{\"source\":\"skate\",\"who\":\"" + std::string(who) + "\",\"muscles\":{";
    bool first = true;
    for (int m = 0; m < kMuscles; ++m) {
        if (!(d.owed[m] > 0)) continue;
        char b[48];
        std::snprintf(b, sizeof b, "%s\"%s\":%.7f", first ? "" : ",", kNames[m], d.owed[m]);
        s += b, first = false;
    }
    s += d.cardio ? "},\"cardio\":true}" : "},\"cardio\":false}";
    d.owed = {}, d.cardio = d.any = false;
    return s;
}

}  // namespace gains
