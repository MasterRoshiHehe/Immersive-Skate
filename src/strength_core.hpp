// Pushing over rough, loose or sandy ground trains a little strength, the pure part (tests/cardio_test.cpp).
//
// How the game keeps strength (its own script, read 2026-12-26): a gym workout that is done adds 1 to the record's workouts
// and then she cannot train for 16 game hours; the workout that makes three raises the level. Without training one workout is
// lost every two or three game days. Points inside a workout are summed anew from the game's own list, so a part of a workout
// cannot be stored there: the parts are kept here, and only a whole workout goes into the record.
#pragma once
#include "ground_core.hpp"

#include <algorithm>
#include <cmath>

namespace strength {

struct Rules {
    float pushes = 3000;    // on cobbles, for as much as one gym workout
    float day_most = .1f;   // of a gym workout, in one in-game day
    int max_workouts = 3, top_level = 3;  // the record's own: from level 4 on only the gym counts
};
// How much harder than cobbles.
inline constexpr float kHard[ground::kKinds] = {0, 1, 1.5f, 0, 2};
inline constexpr float kMoving = .3f;  // m/s: against a wall a push does nothing (deep sand holds her at .8)

struct Progress {
    float part = 0;   // of the next workout, 0..1
    float today = 0;  // of a workout, on `day`
    int day = -1;     // in-game day of the month
};

// One push. False = it did not count.
inline bool push(Progress& p, const Rules& r, ground::Kind kind, float speed, int day) {
    const float hard = kHard[static_cast<int>(kind)];
    if (!(hard > 0) || day < 0 || !(r.pushes > 0) || !std::isfinite(speed) || speed < kMoving) return false;
    if (day != p.day) p.day = day, p.today = 0;
    const float by = std::min({hard / r.pushes, r.day_most - p.today, 1 - p.part});
    if (!(by > 0)) return false;
    p.part += by, p.today += by;
    if (p.part > .9999f) p.part = 1;
    return true;
}
inline bool due(const Progress& p, const Rules& r, int level, int workouts) {
    return p.part >= 1 && level >= 0 && level < r.top_level && workouts >= 0 && workouts < r.max_workouts;
}
inline void stored(Progress& p) { p.part = 0; }

}  // namespace strength
