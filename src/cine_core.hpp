// Cinematic camera on the board: shots with changing angles that follow her, cut one after the other. Pure maths, no natives
// (tests/cine_test.cpp). Ours only when Leonida's own cinematic camera does not take her while she rides (camera.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>

namespace cine {

inline constexpr float kPi = 3.14159265f, kDeg = kPi / 180;
inline constexpr float kChest = .9f;        // m over the board: what every shot looks at
inline constexpr float kClear = .3f;        // m over the ground, at least
inline constexpr float kStands = 1.2f, kRolls = 2.5f;  // m/s: slower she stands, faster she rolls again
inline constexpr float kHidden = .35f;      // s behind something: the next shot
inline constexpr float kShortest = 1.2f;    // s: no shot is cut sooner for being hidden

enum Shot : int { kRoadside, kLow, kBeside, kLead, kHigh, kOrbit, kShots };
inline const char* name(int s) {
    static const char* const n[] = {"roadside", "low behind", "beside", "ahead", "high", "around her"};
    return s >= 0 && s < kShots ? n[s] : "none";
}

struct World {
    std::function<bool(const float from[3], const float to[3])> clear;  // nothing solid between them
    std::function<bool(float x, float y, float z, float& ground)> ground;
};
struct In {
    float at[3] = {}, vel[3] = {};
    float facing = 0;  // radians, Leonida's sense
    float dt = 0;
};
struct View {
    float at[3] = {};
    float yaw = 0, pitch = 0, fov = 50;
};

inline float wrap(float a) { return std::remainder(a, 2 * kPi); }

// Is she in a picture Leonida took?
struct P3 {
    float x, y, z;
};
struct Look {
    float dist = 0, off = 0;
    bool sees = false;
};
inline Look look(const P3& cam, float yaw, float pitch, const P3& her) {
    const float d[3] = {her.x - cam.x, her.y - cam.y, her.z - cam.z}, c = std::cos(pitch);
    Look l;
    l.dist = std::hypot(d[0], d[1], d[2]);
    const float in = d[0] * -std::sin(yaw) * c + d[1] * std::cos(yaw) * c + d[2] * std::sin(pitch);
    l.off = l.dist > .05f ? std::acos(std::clamp(in / l.dist, -1.0f, 1.0f)) : 0;
    l.sees = !std::isfinite(l.dist + l.off) || (l.dist < 90 && l.off < 50 * kDeg);
    return l;
}

class Camera {
public:
    int shot = -1;
    uint32_t cuts = 0;

    void reset() { *this = Camera{}; }
    View tick(const In& in, const World& w) {
        const float flat = std::hypot(in.vel[0], in.vel[1]);
        const float want = flat > kStands ? std::atan2(-in.vel[0], in.vel[1]) : in.facing;
        if (shot < 0) way_ = want, z_ = in.at[2];
        way_ = wrap(way_ + wrap(want - way_) * (1 - std::exp(-in.dt / .45f)));
        z_ += (in.at[2] - z_) * (1 - std::exp(-in.dt / .12f));
        t_ += in.dt;
        const float eye[3] = {in.at[0], in.at[1], z_ + kChest};
        rolls_ = rolls_ ? flat > kStands : flat > kRolls;
        bool next = shot < 0 || t_ > length(shot) || (shot == kOrbit) == rolls_;
        View v;
        if (!next) {
            place(in, w, v);
            const float d = std::hypot(v.at[0] - eye[0], v.at[1] - eye[1]);
            if (shot == kRoadside && d > 17 && going_away(in, v)) next = true;
            check_ += in.dt;
            if (check_ >= .1f) {
                hidden_ = w.clear && !w.clear(eye, v.at) ? hidden_ + check_ : 0;
                check_ = 0;
            }
            if (hidden_ > kHidden && t_ > kShortest) next = true;
        }
        if (next) {
            cut(in, w, eye);
            place(in, w, v);
        }
        aim(eye, v);
        return v;
    }

private:
    float t_ = 0, way_ = 0, z_ = 0, side_ = 1, hidden_ = 0, check_ = 0, turn_ = 0;
    float stand_[3] = {};
    bool rolls_ = false;
    int turn_no_ = 0;

    static float length(int s) { return s == kRoadside ? 7.0f : s == kOrbit ? 12.0f : 5.0f; }
    bool going_away(const In& in, const View& v) const {
        return (v.at[0] - in.at[0]) * in.vel[0] + (v.at[1] - in.at[1]) * in.vel[1] < 0;
    }
    // ahead / side / up, seen the way she goes
    void off(const In& in, float ahead, float side, float up, float out[3]) const {
        const float s = std::sin(way_), c = std::cos(way_);
        out[0] = in.at[0] - s * ahead + c * side, out[1] = in.at[1] + c * ahead + s * side, out[2] = z_ + up;
    }
    void place(const In& in, const World& w, View& v) {
        const float k = std::min(1.0f, t_ / length(shot));
        switch (shot) {
            case kRoadside: std::copy(stand_, stand_ + 3, v.at); break;
            case kLow: off(in, -2.4f, .7f * side_, .4f, v.at), v.fov = 58; break;
            case kBeside: off(in, .6f - 1.2f * k, 3.2f * side_, .9f, v.at), v.fov = 48; break;
            case kLead: off(in, 3.4f, 1.1f * side_, .7f, v.at), v.fov = 46; break;
            case kHigh: off(in, -4.5f, 2.0f * side_, 4.2f - .8f * k, v.at), v.fov = 48; break;
            default: {
                const float a = way_ + turn_ + side_ * t_ * 14 * kDeg;
                v.at[0] = in.at[0] - std::sin(a) * 3.2f, v.at[1] = in.at[1] + std::cos(a) * 3.2f, v.at[2] = z_ + 1.1f, v.fov = 46;
            }
        }
        if (shot == kRoadside) return;
        float g = 0;
        if (w.ground && w.ground(v.at[0], v.at[1], v.at[2] + 1.0f, g) && v.at[2] < g + kClear) v.at[2] = g + kClear;
    }
    void aim(const float eye[3], View& v) const {
        const float d[3] = {eye[0] - v.at[0], eye[1] - v.at[1], eye[2] - v.at[2]}, flat = std::hypot(d[0], d[1]);
        v.yaw = std::atan2(-d[0], d[1]);
        v.pitch = std::atan2(d[2], std::max(flat, .01f));
        if (shot == kRoadside) v.fov = std::clamp(2 * std::atan(1.7f / std::max(std::hypot(flat, d[2]), .5f)) / kDeg, 20.0f, 60.0f);
    }
    // The next shot in turn that sees her; a roadside one stands where she will be.
    void cut(const In& in, const World& w, const float eye[3]) {
        static constexpr int order[] = {kRoadside, kLow, kBeside, kRoadside, kLead, kHigh};
        const int was = shot;
        ++cuts, t_ = hidden_ = check_ = 0;
        for (int n = 0; n < 12; ++n) {
            shot = rolls_ ? order[turn_no_++ % 6] : kOrbit;
            side_ = n || cuts > 1 ? -side_ : side_;
            turn_ = (40.0f + 67.0f * ((cuts + n) % 5)) * kDeg;
            if (rolls_ && shot == was) continue;
            if (shot == kRoadside) {
                const float v = std::hypot(in.vel[0], in.vel[1]);
                off(in, std::clamp(v * 1.5f, 5.0f, 14.0f), 3.0f * side_, .7f, stand_);
                float g = 0;
                if (!w.ground || !w.ground(stand_[0], stand_[1], stand_[2] + 1.5f, g) || std::fabs(g - in.at[2]) > 2.5f) continue;
                stand_[2] = g + .6f;
            }
            View v;
            place(in, w, v);
            if (!w.clear || w.clear(eye, v.at)) return;
        }
        shot = rolls_ ? kLow : kOrbit;  // all of them blocked: right behind her
    }
};

}  // namespace cine
