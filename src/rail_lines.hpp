#pragma once
// Grind lines of a template (<key>.rails): one line of text per grind line, "x y z x y z ..." in model space, two
// points (a straight lip) or more (a line that follows the body). '#' starts a remark. No game code: tests/rail_lines_test.
#include <array>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace rail_lines {

using Line = std::vector<std::array<float, 3>>;
constexpr size_t kMaxPoints = 64;

// Empty when the text is no line: a remark, less than two whole points, a number that is not one, too many points.
inline Line parse(const char* s) {
    Line out;
    if (!s || *s == '#') return out;
    float v[3];
    int n = 0;
    for (;;) {
        char* end = nullptr;
        const float f = std::strtof(s, &end);
        if (end == s) break;
        if (!std::isfinite(f) || std::fabs(f) > 1000.0f) return {};
        s = end;
        v[n++] = f;
        if (n == 3) {
            if (out.size() == kMaxPoints) return {};
            out.push_back({v[0], v[1], v[2]});
            n = 0;
        }
    }
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
    if (*s || n || out.size() < 2) return {};
    return out;
}

}  // namespace rail_lines
