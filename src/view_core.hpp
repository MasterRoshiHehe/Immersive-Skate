// First person on the board: where her eyes are and where she looks. Pure maths, no natives (tests/view_test.cpp).
//
// The view looks where the board travels, level with the horizon, so flips and spins do not turn it over; only her head's place
// comes from the body Skate draws. The eyes sit in front of her head in the direction of the view, never inside it.
#pragma once

#include <algorithm>
#include <cmath>

namespace view {

inline constexpr float kPi = 3.14159265f, kDeg = kPi / 180;
inline constexpr float kLag = .18f, kMaxTurn = 270 * kDeg;  // the view follows the way she rides within this, per second
inline constexpr float kMoving = 1.5f;                      // m/s: slower, it looks where she faces
inline constexpr float kDown = -7 * kDeg;                   // a little down, at the ground ahead
inline constexpr float kSlope = .55f, kSlopeMax = 30 * kDeg, kSlopeLag = .28f;
inline constexpr float kUp = .07f, kAhead = .13f;           // head bone -> eyes, m
inline constexpr float kSettle = .25f;                      // s: from the view before the ride into this one
inline constexpr float kBob = .05f;                         // s: smooths her head's movement on her body, not her speed

inline float wrap(float a) { return std::remainder(a, 2 * kPi); }
inline float part(float lag, float dt) { return 1 - std::exp(-dt / lag); }

struct Look {
    bool init = false;
    float yaw = 0, pitch = kDown;

    void start(float from_yaw) { init = true, yaw = from_yaw, pitch = kDown; }
    void tick(float vx, float vy, float vz, float facing, float dt) {
        const float flat = std::hypot(vx, vy);
        const float want = flat > kMoving ? std::atan2(-vx, vy) : facing;
        if (!init) start(std::isfinite(want) ? want : 0);
        if (std::isfinite(want)) {
            const float most = kMaxTurn * dt;
            yaw = wrap(yaw + std::clamp(wrap(want - yaw) * part(kLag, dt), -most, most));
        }
        const float slope = flat > kMoving && std::isfinite(vz) ? std::clamp(std::atan2(vz, flat) * kSlope, -kSlopeMax, kSlopeMax) : 0;
        pitch += (kDown + slope - pitch) * part(kSlopeLag, dt);
    }
};

// Looking around with the right stick while R3 is held. Let go and she looks ahead again. The stick is Skate's until R3 goes
// down with it in the middle (a flick may press it too), and again once it is back there.
struct Glance {
    static constexpr float kSpeed = 220 * kDeg, kSide = 135 * kDeg, kHigh = 50 * kDeg, kLow = -60 * kDeg, kBack = .10f, kDead = .24f;
    bool on = false, takes = false, was = false;
    float yaw = 0, pitch = 0;  // on top of where she looks

    void tick(bool may, bool r3, bool others, float x, float y, float dt) {
        const float push = std::hypot(x, y);
        if (!may || !r3 || others || !std::isfinite(push)) on = false;
        else if (!was && push < kDead) on = true;
        was = r3;
        takes = on || (takes && may && push >= kDead);
        if (!on) {
            const float k = std::exp(-dt / kBack);
            yaw *= k, pitch *= k;
            if (std::fabs(yaw) + std::fabs(pitch) < .002f) yaw = pitch = 0;
            return;
        }
        const float s = push < kDead ? 0 : std::min(1.0f, (push - kDead) / (1 - kDead)) * std::min(1.0f, push) / push;  // finer near the middle
        yaw = std::clamp(yaw - x * s * kSpeed * dt, -kSide, kSide);
        pitch = std::clamp(pitch + y * s * kSpeed * .6f * dt, kLow, kHigh);
    }
};

// How rough ground moves the view: small and quick, never the place, only where it points. `t` in seconds.
inline void rattle(float much, float t, float& yaw, float& pitch) {
    if (!(much > 0)) return;
    pitch += much * .22f * kDeg * (std::sin(t * 71) + .6f * std::sin(t * 113 + 1));
    yaw += much * .12f * kDeg * (std::sin(t * 59 + 2) + .5f * std::sin(t * 97));
}

struct Eyes {
    bool init = false;
    float off[3] = {}, gap[3] = {};  // head seen from her feet; what is left of the view before the ride

    void reset() { init = false, gap[0] = gap[1] = gap[2] = 0; }
    // root: her place this frame; head, up: this frame, world; from: the view before the ride on the first call, or null
    void tick(const float root[3], const float head[3], const float up[3], float yaw, const float* from, float dt, float out[3]) {
        const float a = init ? part(kBob, dt) : 1;
        const float fwd[3] = {-std::sin(yaw), std::cos(yaw), 0};
        for (int k = 0; k < 3; ++k) {
            off[k] += (head[k] + up[k] * kUp - root[k] - off[k]) * a;
            out[k] = root[k] + off[k] + fwd[k] * kAhead;
        }
        if (!init && from) {
            const float d = std::hypot(from[0] - out[0], from[1] - out[1], from[2] - out[2]);
            for (int k = 0; k < 3; ++k) gap[k] = d < 1.5f ? from[k] - out[k] : 0;
        }
        init = true;
        for (int k = 0; k < 3; ++k) out[k] += gap[k], gap[k] *= std::exp(-dt * 3 / kSettle);
    }
};

// Upside down (handplants, body flips): Skate's camera, until she is upright again. A flick through it changes nothing.
struct Over {
    bool on = false;
    float t = 0;
    bool tick(float up_z, float dt) {
        const bool want = on ? up_z < .5f : up_z < .1f;
        t = want != on ? t + dt : 0;
        if (t >= (on ? .15f : .10f)) on = want, t = 0;
        return on;
    }
};

}  // namespace view
