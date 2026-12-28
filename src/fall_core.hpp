// Leonida-style falls cost a little health. The pure part, tested in tests/skating_fits_test.cpp.
// Small on purpose, with a floor: health may not come back by itself (the "I'm Bleeding" script), and a bad session on
// the board must not send her to the hospital.
#pragma once
#include <algorithm>
#include <cmath>

namespace fall {

struct Cost {
    float low = 0.02f, high = 0.08f;        // part of full health at slow_mps / fast_mps
    float slow_mps = 4.0f, fast_mps = 20.0f;
    float floor = 0.5f;                     // never takes her below this part
};

// The health to set after a fall at `speed`, or -1 to leave it alone. `before` = at the start of the fall, `now` = after
// it: what the game took by itself counts.
inline int health_after(const Cost& c, int before, int now, int full, float speed) {
    if (before <= 0 || now <= 0 || full <= 0 || !std::isfinite(speed)) return -1;
    const float t = std::clamp((speed - c.slow_mps) / (c.fast_mps - c.slow_mps), 0.0f, 1.0f);
    const int loss = static_cast<int>(std::lround(static_cast<float>(full) * (c.low + (c.high - c.low) * t)));
    const int least = static_cast<int>(std::ceil(static_cast<float>(full) * c.floor));
    const int want = std::max(before - loss, least);
    return want < now ? want : -1;
}

}  // namespace fall
