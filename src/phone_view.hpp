// Her phone on the board: is it in Leonida's picture, and if not, where our own camera goes to see it. Pure maths, no natives
// (tests/phone_view_test.cpp). Leonida shows the phone on its model in her hand, so a camera that misses the hand shows nothing.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace phone_view {

inline constexpr float kPi = 3.14159265f, kDeg = kPi / 180;
inline constexpr uint64_t kRaiseMs = 900;    // from the phone coming out: this long to lift it
inline constexpr uint64_t kMissMs = 300;     // out of the picture this long, one glance is not enough
inline constexpr float kReach = .62f;        // m from her head: a hand further off just hangs
inline constexpr float kFar = 1.3f;          // m from the camera
inline constexpr float kOff = 38 * kDeg;     // from the middle of the picture
inline constexpr float kUp = .07f, kAhead = .10f;  // head bone -> eyes

struct Hand {
    bool known = false;
    float at[3] = {};
};
struct In {
    bool out = false;    // the phone is there
    bool task = false;   // ... and not on its way back into her pocket
    bool known = false;  // head, camera
    float head[3] = {}, cam[3] = {};
    float yaw = 0, pitch = 0;  // the camera on the screen, Leonida's sense: forward = (-sin yaw, cos yaw)
    Hand hand[2];
    uint64_t now = 0;
};
struct Seen {
    int hand = -1;  // the one that holds it: the raised one
    float reach = 0, dist = 0, off = 0;
    bool fine = false;
};

inline Seen look(const In& in) {
    Seen s;
    for (int h = 0; h < 2; ++h) {
        if (!in.known || !in.hand[h].known) continue;
        const float* p = in.hand[h].at;
        const float r = std::hypot(p[0] - in.head[0], p[1] - in.head[1], p[2] - in.head[2]);
        if (std::isfinite(r) && (s.hand < 0 || r < s.reach)) s.hand = h, s.reach = r;
    }
    if (s.hand < 0) return s;
    const float* p = in.hand[s.hand].at;
    const float d[3] = {p[0] - in.cam[0], p[1] - in.cam[1], p[2] - in.cam[2]}, c = std::cos(in.pitch);
    const float f[3] = {-std::sin(in.yaw) * c, std::cos(in.yaw) * c, std::sin(in.pitch)};
    s.dist = std::hypot(d[0], d[1], d[2]);
    s.off = s.dist > 1e-3f ? std::acos(std::clamp((d[0] * f[0] + d[1] * f[1] + d[2] * f[2]) / s.dist, -1.0f, 1.0f)) : kPi;
    s.fine = s.dist < kFar && s.off < kOff;
    return s;
}

// From her eyes at the hand.
inline void aim(const In& in, int hand, float at[3], float& yaw, float& pitch) {
    const float* p = in.hand[hand].at;
    float x = p[0] - in.head[0], y = p[1] - in.head[1];
    const float n = std::hypot(x, y);
    if (n > .02f) x /= n, y /= n;
    else x = -std::sin(yaw), y = std::cos(yaw);
    at[0] = in.head[0] + x * std::min(kAhead, n * .4f), at[1] = in.head[1] + y * std::min(kAhead, n * .4f), at[2] = in.head[2] + kUp;
    const float d[3] = {p[0] - at[0], p[1] - at[1], p[2] - at[2]}, flat = std::hypot(d[0], d[1]);
    if (flat > .02f) yaw = std::atan2(-d[0], d[1]);
    pitch = std::clamp(std::atan2(d[2], flat), -80 * kDeg, 60 * kDeg);
}

class Watch {
public:
    bool ours = false;  // our camera shows the phone, until it is away
    // true once, when ours takes over
    bool tick(const In& in, const Seen& s) {
        if (!in.out) {
            since_ = miss_ = 0, ours = false;
            return false;
        }
        if (!since_) since_ = in.now;
        if (ours) return false;
        const bool miss = in.task && s.hand >= 0 && s.reach < kReach && !s.fine && in.now - since_ >= kRaiseMs;
        if (!miss) miss_ = 0;
        else if (!miss_) miss_ = in.now;
        else if (in.now - miss_ >= kMissMs) return ours = true;
        return false;
    }

private:
    uint64_t since_ = 0, miss_ = 0;
};

}  // namespace phone_view
