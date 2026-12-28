// Her phone on the board: does Leonida's camera show it as it does on foot, and if not, where our own goes to show it like that.
// Pure maths, no natives (tests/phone_view_test.cpp). Leonida shows the phone on its model in her hand, through a long lens from
// over her shoulder: a hand a few cm from its place is out of the picture.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace phone_view {

inline constexpr float kPi = 3.14159265f, kDeg = kPi / 180;
inline constexpr uint64_t kRaiseMs = 900;    // from the phone coming out: this long to lift it and for Leonida's camera to get there
inline constexpr uint64_t kRaiseKnownMs = 450;  // the next times, once Leonida's camera missed it
inline constexpr uint64_t kMissMs = 300;     // out of the picture this long, one glance is not enough
inline constexpr uint64_t kSurviveMs = 1500; // the phone went away this soon after our camera came: that was the camera
inline constexpr float kReach = .5f;         // m from her head: a hand further off just hangs
inline constexpr float kFar = 1.3f;          // m from the camera
inline constexpr float kLong = 40;           // deg: Leonida's phone camera has a smaller field of view than this
inline constexpr float kOff = 38 * kDeg, kOffLong = 2.5f * kDeg, kOffShare = .13f;  // from where the hand belongs; by the field of view
// Where Leonida has the hand from its phone camera (chain34's log, on the board, camera one frame behind her taken out).
inline constexpr float kAhead = .52f, kRight = .03f, kPitch = -16 * kDeg, kYawOff = .03f, kFov = 22;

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
    float fov = 0;             // deg
    float heading = 0, turn = 0;  // of her; how far the arm is turned about her head
    Hand hand[2];
    uint64_t now = 0;
};
struct Seen {
    int hand = -1;  // the one that holds it: the raised one
    float reach = 0, dist = 0, off = 0;
    bool fine = false;
};
struct View {
    float at[3] = {}, yaw = 0, pitch = 0, fov = kFov;
};

inline void axes(float yaw, float pitch, float f[3], float r[3], float u[3]) {
    const float c = std::cos(pitch), s = std::sin(pitch), x = -std::sin(yaw), y = std::cos(yaw);
    f[0] = x * c, f[1] = y * c, f[2] = s;
    r[0] = y, r[1] = -x, r[2] = 0;
    u[0] = -x * s, u[1] = -y * s, u[2] = c;
}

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
    const float d[3] = {p[0] - in.cam[0], p[1] - in.cam[1], p[2] - in.cam[2]};
    float f[3], r[3], u[3], c = 0;
    axes(in.yaw, in.pitch, f, r, u);
    s.dist = std::hypot(d[0], d[1], d[2]);
    for (int k = 0; k < 3; ++k) c += d[k] * (f[k] * kAhead + r[k] * kRight);
    c /= std::hypot(kAhead, kRight);
    s.off = s.dist > 1e-3f ? std::acos(std::clamp(c / s.dist, -1.0f, 1.0f)) : kPi;
    const bool lens = in.fov > 1 && in.fov < kLong;
    s.fine = s.dist < kFar && s.off < (lens ? std::max(kOffLong, kOffShare * in.fov * kDeg) : kOff);
    return s;
}

// The hand where Leonida has it in the picture; round her head as far as the arm is.
inline View aim(const In& in, int hand, float fov) {
    View v;
    v.yaw = in.heading + in.turn + kYawOff, v.pitch = kPitch;
    if (fov > 5 && fov < kLong) v.fov = fov;
    float f[3], r[3], u[3];
    axes(v.yaw, v.pitch, f, r, u);
    for (int k = 0; k < 3; ++k) v.at[k] = in.hand[hand].at[k] - f[k] * kAhead - r[k] * kRight;
    return v;
}

class Watch {
public:
    bool ours = false;  // our camera shows the phone, until it is away
    int lost = 0;       // times the phone went away right after ours came: twice and it stays Leonida's
    // true once, when ours takes over
    bool tick(const In& in, const Seen& s) {
        if (ours && took_ && !in.task) {
            if (in.now - took_ < kSurviveMs) ++lost;
            else lost = 0;
            took_ = 0;
        }
        if (!in.out) {
            since_ = miss_ = 0, ours = false;
            return false;
        }
        if (!since_) since_ = in.now;
        if (ours) return false;
        const bool miss = lost < 2 && in.task && s.hand >= 0 && s.reach < kReach && !s.fine && in.now - since_ >= (known_ ? kRaiseKnownMs : kRaiseMs);
        if (!miss) miss_ = 0;
        else if (!miss_) miss_ = in.now;
        else if (in.now - miss_ >= kMissMs) return took_ = in.now, known_ = ours = true;
        return false;
    }

private:
    uint64_t since_ = 0, miss_ = 0, took_ = 0;
    bool known_ = false;
};

}  // namespace phone_view
