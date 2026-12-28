// Leonida-style falls cost a little health. The pure part, tested in tests/skating_fits_test.cpp.
// Small on purpose, with a floor: health may not come back by itself (the "I'm Bleeding" script), and a bad session on
// the board must not send her to the hospital.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fall {

struct Cost {
    float low = 0.02f, high = 0.08f;        // part of full health at slow_mps / fast_mps
    float slow_mps = 4.0f, fast_mps = 20.0f;
    float floor = 0.5f;                     // never takes her below this part
};

inline int loss(const Cost& c, int full, float speed) {
    const float t = std::clamp((speed - c.slow_mps) / (c.fast_mps - c.slow_mps), 0.0f, 1.0f);
    return static_cast<int>(std::lround(static_cast<float>(full) * (c.low + (c.high - c.low) * t)));
}
inline int least(const Cost& c, int full) { return static_cast<int>(std::ceil(static_cast<float>(full) * c.floor)); }

// The health to set after a fall at `speed`, or -1 to leave it alone. `before` = at the start of the fall, `now` = after
// it: what the game took by itself counts.
inline int health_after(const Cost& c, int before, int now, int full, float speed) {
    if (before <= 0 || now <= 0 || full <= 0 || !std::isfinite(speed)) return -1;
    const int want = std::max(before - loss(c, full, speed), least(c, full));
    return want < now ? want : -1;
}

// Leonida's own damage from hitting the ground in an ordinary fall, held to the same cost (a crash at full speed keeps Leonida's
// damage: the caller passes it as `other`). Fed the health every tick of the fall, it gives back
// what the ground took beyond that, at once, so several knocks can not add up. Anything else that took health (`other`:
// a person, a car, a bullet, fire, or not known) is left as it is, and so is a loss of 1: that is how the "I'm
// Bleeding" script bleeds her.
struct Cap {
    int base = 0;  // the health she would have without the ground's damage; 0 = off
    int seen = 0, full = 0;
    int low = 0;  // what she had before the last give-back
    uint64_t raised = 0;
    int ground = 0, others = 0, given = 0;  // for the log

    void start(int hp, int max) {
        *this = {};
        if (hp > 0 && max > 0) base = seen = hp, full = max;
    }
    // The health to set, or -1. `speed` = the fastest of this fall so far.
    int step(const Cost& c, int now, int max, float speed, bool other, uint64_t t) {
        if (base <= 0) return -1;
        if (now <= 0 || max <= 0 || !std::isfinite(speed)) return base = 0, -1;
        if (max != full || now >= seen) {  // the bar itself changed (food, adrenaline), or she healed
            base = std::min(base + now - seen, max);
            seen = now, full = max;
            return -1;
        }
        const int drop = seen - now;
        // Just after a give-back: it may show up a moment later, or "I'm Bleeding" holds healing at 65 %. Never fight it.
        const bool back = raised && (now == low || now == static_cast<int>(static_cast<float>(full) * 0.65f));
        if (!other && back && t - raised < 300) return -1;
        if (other || drop == 1 || (back && t - raised < 600)) {
            base -= drop, others += drop, seen = now;
            return -1;
        }
        ground += drop;
        const int keep = base - std::min(loss(c, full, speed), std::max(0, base - least(c, full)));
        seen = now;
        if (now >= keep) return -1;
        low = now, raised = t, given += keep - now, seen = keep;
        return keep;
    }
};

// The fastest she went in the last 700 ms before a fall: a car she rides into has already stopped her when it begins.
struct Recent {
    static constexpr int kN = 64;
    float v[kN] = {};
    uint64_t t[kN] = {};
    int at = 0;
    void add(float speed, uint64_t now) {
        if (!std::isfinite(speed)) return;
        v[at] = speed, t[at] = now, at = (at + 1) % kN;
    }
    float top(uint64_t now) const {
        float m = 0;
        for (int i = 0; i < kN; ++i)
            if (t[i] && now - t[i] <= 700) m = std::max(m, v[i]);
        return m;
    }
};

}  // namespace fall
