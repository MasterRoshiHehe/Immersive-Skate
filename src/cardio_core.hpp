// Skating as cardio, the pure part: riding time -> finished cardio workouts. Tested in tests/cardio_test.cpp.
#pragma once
#include <algorithm>
#include <cmath>

namespace cardio {

struct Rules {
    float need_s = 600.0f;       // moving time for one workout
    float min_speed = 1.5f;      // m/s: standing on the board does not count
    int max_sessions = 3;        // the record's own limit per level
};

struct Progress {
    float ridden_s = 0.0f;
    int done_day = -1;  // in-game day of month of the last workout; at most one a day
};

enum class Due { no, workout, already_today, level_full };

// One tick. `sessions` = finished cardio workouts in the record now.
inline Due step(Progress& p, const Rules& r, bool on_board, float speed, float dt, int day, int sessions) {
    if (on_board && std::isfinite(speed) && speed >= r.min_speed && std::isfinite(dt) && dt > 0.0f)
        p.ridden_s = std::min(r.need_s, p.ridden_s + std::min(dt, 0.1f));
    if (p.ridden_s < r.need_s) return Due::no;
    if (sessions >= r.max_sessions) return Due::level_full;
    if (day == p.done_day) return Due::already_today;
    return Due::workout;
}

inline void finished(Progress& p, int day) {
    p.ridden_s = 0.0f;
    p.done_day = day;
}

}  // namespace cardio
