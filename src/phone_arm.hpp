// Her phone on the board: Skate's body, and only the arm with the phone from Leonida. Leonida's own animation says where the hand is
// from her head and how it is turned; her Skate shoulder reaches for that place. Pure maths, no game access
// (tests/phone_arm_test.cpp). All of it in her own space: +x right, +y ahead, +z up.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstring>

#include "start_blend.hpp"

namespace phone_arm {

using blend::Xf;
inline constexpr float kDeg = 3.14159265f / 180;
inline constexpr float kFront = .10f, kKeep = .05f;  // m the hand is in front of her chest: when the turn is chosen, and to keep it
inline constexpr float kMaxTurn = 110 * kDeg, kTurnRate = 240 * kDeg;
inline constexpr float kRaised = .5f;                // m from her head: further off the arm hangs
inline constexpr float kReach = .985f;               // of the arm's length: an arm that is all straight snaps

inline float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline void sub(const float* a, const float* b, float* o) {
    for (int k = 0; k < 3; ++k) o[k] = a[k] - b[k];
}
inline float length(const float* a) { return std::sqrt(dot(a, a)); }
inline void about_z(float a, float* q) { q[0] = q[1] = 0, q[2] = std::sin(a / 2), q[3] = std::cos(a / 2); }
// The shortest turn that takes a's direction to b's.
inline void between(const float* a, const float* b, float* q) {
    const float n = length(a) * length(b);
    q[0] = q[1] = q[2] = 0, q[3] = 1;
    if (!(n > 1e-8f)) return;
    const float c = dot(a, b) / n;
    if (c < -.9999f) {  // about any axis across it
        float x[3] = {-a[1], a[0], 0};
        if (length(x) < 1e-4f) x[0] = 1;
        const float l = length(x);
        for (int k = 0; k < 3; ++k) q[k] = x[k] / l;
        q[3] = 0;
        return;
    }
    q[0] = (a[1] * b[2] - a[2] * b[1]) / n, q[1] = (a[2] * b[0] - a[0] * b[2]) / n, q[2] = (a[0] * b[1] - a[1] * b[0]) / n, q[3] = 1 + c;
    const float l = std::sqrt(dot(q, q) + q[3] * q[3]);
    for (int k = 0; k < 4; ++k) q[k] /= l;
}

struct Game {  // Leonida's own pose
    Xf head, upper, fore, hand;
};
struct Body {  // Skate's
    float head[3] = {}, shoulder[3] = {}, chest[2] = {0, 1};  // chest: where it faces, flat, length 1
};

// Her stance is sideways. When the hand would end up behind her chest, all of it (hand, phone, camera) goes round her head
// towards her chest, as little as it takes.
inline float front(const Game& g, const Body& b, float turn) {
    float d[3], q[4], r[3];
    sub(g.hand.t, g.head.t, d);
    about_z(turn, q), blend::rotate(q, d, r);
    return (b.head[0] + r[0] - b.shoulder[0]) * b.chest[0] + (b.head[1] + r[1] - b.shoulder[1]) * b.chest[1];
}
inline float turn_for(const Game& g, const Body& b) {
    float best = 0, most = front(g, b, 0);
    if (most >= kFront) return 0;
    for (float a = 5 * kDeg; a <= kMaxTurn; a += 5 * kDeg)
        for (const float t : {a, -a}) {
            const float f = front(g, b, t);
            if (f >= kFront) return t;
            if (f > most) most = f, best = t;
        }
    return best;
}
struct Turn {
    float at = 0, want = 0;
    float tick(const Game& g, const Body& b, float dt) {
        float d[3];
        sub(g.hand.t, g.head.t, d);
        if (length(d) < kRaised && front(g, b, want) < kKeep) want = turn_for(g, b);
        at += std::clamp(want - at, -kTurnRate * dt, kTurnRate * dt);
        return at;
    }
};

struct Arm {
    float upper[4], fore[4], hand[4], elbow[3], wrist[3];
    bool full = false;  // the hand is where it should be, not just as near as the arm reaches
};
inline bool solve(const Game& g, const Body& b, float turn, Arm& o) {
    float z[4], d[3], u[3], f[3], to[3];
    about_z(turn, z);
    sub(g.hand.t, g.head.t, d), blend::rotate(z, d, d);
    sub(g.fore.t, g.upper.t, u), blend::rotate(z, u, u);
    sub(g.hand.t, g.fore.t, f), blend::rotate(z, f, f);
    const float l1 = length(u), l2 = length(f);
    if (!(l1 > .05f && l2 > .05f && l1 < 1 && l2 < 1)) return false;
    for (int k = 0; k < 3; ++k) to[k] = b.head[k] + d[k] - b.shoulder[k];
    const float far_ = length(to), n = std::clamp(far_, std::fabs(l1 - l2) + .03f, (l1 + l2) * kReach);
    if (!(far_ > .02f)) return false;
    o.full = std::fabs(n - far_) < .003f;
    for (float& v : to) v /= far_;
    // the elbow stays on the side Leonida has it, a little lower
    float p[3] = {u[0], u[1], u[2] - .05f};
    const float along = dot(p, to);
    for (int k = 0; k < 3; ++k) p[k] -= to[k] * along;
    float pl = length(p);
    if (pl < .02f) p[0] = -to[0] * -to[2], p[1] = -to[1] * -to[2], p[2] = -(1 - to[2] * to[2]), pl = length(p);
    if (pl < 1e-4f) return false;
    const float x = (l1 * l1 - l2 * l2 + n * n) / (2 * n), y = std::sqrt(std::max(0.0f, l1 * l1 - x * x));
    float nu[3], nf[3], q[4], t[4];
    for (int k = 0; k < 3; ++k) nu[k] = to[k] * x + p[k] / pl * y, nf[k] = to[k] * n - nu[k];
    for (int k = 0; k < 3; ++k) o.elbow[k] = b.shoulder[k] + nu[k], o.wrist[k] = b.shoulder[k] + to[k] * n;
    between(u, nu, q), blend::mul(z, g.upper.q, t), blend::mul(q, t, o.upper);
    between(f, nf, q), blend::mul(z, g.fore.q, t), blend::mul(q, t, o.fore);
    blend::mul(z, g.hand.q, o.hand);
    return std::isfinite(o.elbow[0] + o.elbow[1] + o.elbow[2] + o.upper[3] + o.fore[3] + o.hand[3]);
}

}  // namespace phone_arm
