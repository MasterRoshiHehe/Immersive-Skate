// The board under her arm while Leonida walks her: hanging arm, fingers around the board's lower long edge, board level along
// her side. The pure part (no game access), tested in tests/hold_test.cpp. Quaternions are xyzw.
//
// Hand bone of both hands [static, skeleton.json]: x = wrist -> fingers, y = thumb side, z = her right when the arm hangs
// with the thumb forward. So the palm looks along -z (right hand) or +z (left hand), and fingers close about -z.
// Board ("ref") axes: x = across, y = deck up (grip side), z = nose.
#pragma once
#include "start_blend.hpp"

namespace hold {
enum Side : int { none = -1, left = 0, right = 1 };

constexpr float kRad = 3.14159265358979f / 180.0f;
constexpr float kOutDeg = 14.0f, kBackDeg = -6.0f, kElbowDeg = 14.0f;  // clear of the hip; the board's nose a little up
// knuckle, middle, tip of finger 1..4: each goes round the edge about 9.5 mm from the deck (half a finger's thickness)
constexpr float kCurlDeg[4][3] = {{-76, -86, -34}, {-80, -90, -28}, {-56, -94, -34}, {-60, -74, -40}};
constexpr float kEdgeInHand = 0.066f, kPalmSkin = 0.022f, kDeckThick = 0.012f;              // where the edge lies, before the ped's scale / m

inline void cross(const float* a, const float* b, float* o) {
    const float r[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    std::memcpy(o, r, sizeof(r));
}
inline float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline bool unit(float* v) {
    const float n = std::sqrt(dot(v, v));
    if (!(n > 1e-6f)) return false;
    for (int k = 0; k < 3; ++k) v[k] /= n;
    return true;
}
// m[row][column], columns = the axes
inline void quat_of(const float m[3][3], float* q) {
    const float tr = m[0][0] + m[1][1] + m[2][2];
    if (tr > 0.0f) {
        const float s = std::sqrt(tr + 1.0f) * 2.0f;
        q[3] = 0.25f * s, q[0] = (m[2][1] - m[1][2]) / s, q[1] = (m[0][2] - m[2][0]) / s, q[2] = (m[1][0] - m[0][1]) / s;
        return;
    }
    const int i = m[0][0] > m[1][1] ? (m[0][0] > m[2][2] ? 0 : 2) : (m[1][1] > m[2][2] ? 1 : 2), j = (i + 1) % 3, k = (i + 2) % 3;
    const float s = std::sqrt(std::max(1e-9f, 1.0f + m[i][i] - m[j][j] - m[k][k])) * 2.0f;
    q[i] = 0.25f * s, q[3] = (m[k][j] - m[j][k]) / s, q[j] = (m[j][i] + m[i][j]) / s, q[k] = (m[k][i] + m[i][k]) / s;
}
inline void matrix_of(const float* q, float m[3][3]) {
    for (int c = 0; c < 3; ++c) {
        const float e[3] = {c == 0 ? 1.0f : 0.0f, c == 1 ? 1.0f : 0.0f, c == 2 ? 1.0f : 0.0f};
        float r[3];
        blend::rotate(q, e, r);
        for (int k = 0; k < 3; ++k) m[k][c] = r[k];
    }
}
inline void about_z(float deg, float* q) { q[0] = q[1] = 0, q[2] = std::sin(deg * kRad * 0.5f), q[3] = std::cos(deg * kRad * 0.5f); }

struct Arm {
    float upper[4], fore[4], hand[4];  // each relative to its parent bone
};
// clav: the collar bone in the skeleton's bind pose; to_right: from the left shoulder to the right one; up = +z.
// swing: the whole arm turned forward / m.
inline bool arm(int side, const float* clav, const float* to_right, float out_deg, float swing_deg, Arm& a) {
    float r[3] = {to_right[0], to_right[1], 0.0f};
    if (side < 0 || !unit(r)) return false;
    const float up[3] = {0, 0, 1};
    float f[3];
    cross(up, r, f);
    const float s = (kBackDeg + swing_deg) * kRad, o = out_deg * kRad, sg = side == right ? 1.0f : -1.0f;
    float x[3], y[3], z[3];
    for (int k = 0; k < 3; ++k) x[k] = (f[k] * std::sin(s) - up[k] * std::cos(s)) * std::cos(o) + r[k] * sg * std::sin(o);
    for (int k = 0; k < 3; ++k) z[k] = r[k] - x[k] * dot(r, x);
    if (!unit(x) || !unit(z)) return false;
    cross(z, x, y);
    const float m[3][3] = {{x[0], y[0], z[0]}, {x[1], y[1], z[1]}, {x[2], y[2], z[2]}};
    float q[4], c[4];
    quat_of(m, q), blend::conj(clav, c), blend::mul(c, q, a.upper);
    about_z(kElbowDeg, a.fore);
    a.hand[0] = a.hand[1] = a.hand[2] = 0, a.hand[3] = 1;
    return true;
}
// A finger bone's local with the joint (0..2) of finger 0..3 closed to the grip.
inline void finger(int which, int joint, const float* bind, float* q) {
    const float now_ = 2.0f * std::atan2(bind[2], bind[3]) / kRad;
    float d[4];
    about_z(kCurlDeg[which][joint] - now_, d);
    blend::mul(bind, d, q);
}

// A bone's local seen in a mirror: Skate's left arm for her right one and the other way round. bp, bc = parent and bone in
// the bind pose (skeleton space, x across), the _to ones those of the other side's bones.
inline void mirrored(const float* l, const float* bp, const float* bc, const float* bp_to, const float* bc_to, float* o) {
    float c[4], t[4];
    blend::mul(bp, l, t), blend::conj(bc, c), blend::mul(t, c, t);
    t[1] = -t[1], t[2] = -t[2];
    blend::conj(bp_to, c), blend::mul(c, t, t), blend::mul(t, bc_to, o);
}
// Skate's share k over the holding arm's share a over Leonida's own: one rotation and its share.
inline float layered(const float* hold_q, float a, const float* skate_q, float k, float* q) {
    const float w = 1.0f - (1.0f - a) * (1.0f - k);
    if (w > 0.0f) blend::nlerp(hold_q, skate_q, k / w, q);
    return w;
}

// The board's axes in the hand (columns), and the hand's point the lower edge's underside lies on.
inline void grip(int side, float rel[3][3], float at[3], float scale) {
    const float s = side == right ? 1.0f : -1.0f;
    const float m[3][3] = {{s, 0, 0}, {0, 0, 1}, {0, -s, 0}};
    std::memcpy(rel, m, sizeof(m));
    at[0] = kEdgeInHand * scale, at[1] = 0.0f, at[2] = -s * kPalmSkin;
}
// Which long edge is the lower one: +1 = the board's +x.
inline float lower_edge(int side) { return side == right ? 1.0f : -1.0f; }

// An underarm throw: back, forward, home.
constexpr uint64_t kThrowMs = 700, kThrowLetGo = 290;
inline float throw_swing(uint64_t ms) {
    constexpr float t[4] = {0, 160, 330, 700}, v[4] = {0, -35, 55, 0};
    for (int i = 0; i < 3; ++i)
        if (static_cast<float>(ms) < t[i + 1]) {
            const float w = (static_cast<float>(ms) - t[i]) / (t[i + 1] - t[i]);
            return v[i] + (v[i + 1] - v[i]) * w * w * (3.0f - 2.0f * w);
        }
    return 0.0f;
}
inline float toward(float at, float want, float step) { return at < want ? std::min(want, at + step) : std::max(want, at - step); }
}  // namespace hold
