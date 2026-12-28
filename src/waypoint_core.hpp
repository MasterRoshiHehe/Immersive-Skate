// Waypoint guide, the pure part: which way the arrow points, and the distance text. Tested in tests/waypoint_test.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace waypoint {

inline float wrap(float a) { return std::remainder(a, 6.28318531f); }

// Radians the arrow turns to the left from straight up; 0 = the waypoint is straight ahead of the camera.
// Headings as the game's: 0 faces +y, positive turns left, so forward is (-sin, cos).
inline float turn_left(float dx, float dy, float camera_yaw) { return wrap(std::atan2(-dx, dy) - camera_yaw); }

inline void distance_text(float metres, bool imperial, char* out, std::size_t n) {
    const float m = std::max(0.0f, metres);
    if (imperial) {
        const float ft = m * 3.28084f;
        if (ft < 1000.0f) std::snprintf(out, n, "%.0f ft", std::round(ft / 10.0f) * 10.0f);
        else std::snprintf(out, n, "%.1f mi", m / 1609.344f);
    } else if (m < 995.0f) {
        std::snprintf(out, n, "%.0f m", m < 100.0f ? std::round(m) : std::round(m / 10.0f) * 10.0f);
    } else {
        std::snprintf(out, n, "%.1f km", m / 1000.0f);
    }
}

}  // namespace waypoint
