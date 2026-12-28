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
// The arm out towards something (right, forward, up as seen from her), the palm to it with the fingers up. The shoulder only
// turns so far: behind her it points to that side.
inline bool aim(int side, const float* clav, const float* to_right, const float dir[3], Arm& a) {
    float r[3] = {to_right[0], to_right[1], 0.0f};
    if (side < 0 || !unit(r)) return false;
    const float up[3] = {0, 0, 1}, sg = side == right ? 1.0f : -1.0f;
    float f[3];
    cross(up, r, f);
    constexpr float kIn = 35.0f, kOut = 110.0f, kLow = -12.0f, kHigh = 45.0f, kBend = 65.0f;
    float yaw = std::atan2(dir[0] * sg, dir[1]) / kRad;  // + = out to that side
    if (yaw < -110.0f) yaw = kOut;
    yaw = std::clamp(yaw, -kIn, kOut);
    const float el = std::clamp(std::atan2(dir[2], std::hypot(dir[0], dir[1])) / kRad, kLow, kHigh) * kRad, w = yaw * kRad;
    float x[3], y[3], z[3];
    for (int k = 0; k < 3; ++k) {
        const float h = f[k] * std::cos(w) + r[k] * sg * std::sin(w);
        x[k] = h * std::cos(el) + up[k] * std::sin(el);
        z[k] = sg * (up[k] * std::cos(el) - h * std::sin(el));  // palm down
    }
    if (!unit(x) || !unit(z)) return false;
    cross(z, x, y);
    const float m[3][3] = {{x[0], y[0], z[0]}, {x[1], y[1], z[1]}, {x[2], y[2], z[2]}};
    float q[4], c[4];
    quat_of(m, q), blend::conj(clav, c), blend::mul(c, q, a.upper);
    about_z(kElbowDeg, a.fore);
    a.hand[0] = a.hand[2] = 0, a.hand[1] = -sg * std::sin(kBend * kRad * 0.5f), a.hand[3] = std::cos(kBend * kRad * 0.5f);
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

// ---- both hands free: the board clamped between her upper arm and her ribs ----
// SKEL_Spine5 [static, skeleton.json]: x = up (10 degrees forward), y = forward, z = her left.
constexpr int kChestBone = 14415;
constexpr float kTuckNoseUp = 28.0f, kTuckNoseOut = 12.0f, kTuckLean = 6.0f;                  // deg; out = clear of her chest
constexpr float kTuckSide = 0.152f, kTuckDown = 0.152f, kTuckAhead = 0.052f;                  // the deck's middle from that bone / m
constexpr float kTuckArmOut = 26.0f, kTuckArmShare = 0.85f;                                   // the arm comes down over the deck
// The board's axes in the chest bone (columns) and where the middle of its grip side lies. The grip side is to her, the
// arm lies across the underside between the trucks. out_m: further off her side.
inline void tuck(int side, float nose_up, float out_m, float scale, float rel[3][3], float at[3]) {
    const float up[3] = {0.985f, -0.174f, 0}, f[3] = {0.174f, 0.985f, 0}, o[3] = {0, 0, side == right ? -1.0f : 1.0f};
    const float a = nose_up * kRad, y = kTuckNoseOut * kRad, l = kTuckLean * kRad;
    float n[3], u[3], x[3];
    for (int k = 0; k < 3; ++k) n[k] = (f[k] * std::cos(y) + o[k] * std::sin(y)) * std::cos(a) + up[k] * std::sin(a);
    for (int k = 0; k < 3; ++k) u[k] = -o[k] * std::cos(l) - up[k] * std::sin(l);
    unit(n);
    const float d = dot(u, n);
    for (int k = 0; k < 3; ++k) u[k] -= n[k] * d;
    unit(u);
    cross(u, n, x);
    for (int k = 0; k < 3; ++k) {
        rel[k][0] = x[k], rel[k][1] = u[k], rel[k][2] = n[k];
        at[k] = (o[k] * kTuckSide - up[k] * kTuckDown + f[k] * kTuckAhead) * scale + o[k] * out_m;
    }
}

// How far Leonida's own pose has a hand hanging below its shoulder, as a share of the arm: 1 = straight down, under 0 = above
// it. u, f: upper arm and forearm under their parents; l1, l2: the forearm's and the hand's place in theirs.
inline float hangs(const float* clav, const float* u, const float* f, const float* l1, const float* l2) {
    float w[4], a[3], b[3];
    blend::mul(clav, u, w), blend::rotate(w, l1, a);
    blend::mul(w, f, w), blend::rotate(w, l2, b);
    return -(a[2] + b[2]) / std::max(1e-3f, std::sqrt(dot(l1, l1)) + std::sqrt(dot(l2, l2)));
}

// The upper arm stays where the board needs it, the hand goes where Leonida has it, as near as the arm reaches: all three
// under their parents. g = Leonida's own, o = the result.
inline bool reach(const Arm& g, const float* upper, const float* l1, const float* l2, Arm& o) {
    float gf[4], gh[4], a[3], b[3], e[3], to[3], from[3], turn[4], nf[4], c[4];
    blend::mul(g.upper, g.fore, gf), blend::mul(gf, g.hand, gh);
    blend::rotate(g.upper, l1, a), blend::rotate(gf, l2, b), blend::rotate(upper, l1, e);
    for (int k = 0; k < 3; ++k) from[k] = b[k], to[k] = a[k] + b[k] - e[k];
    if (!unit(from) || !unit(to)) return false;
    const float d = dot(from, to);
    if (d < -0.98f) return false;
    cross(from, to, turn);
    turn[3] = 1.0f + d;
    const float n = std::sqrt(dot(turn, turn) + turn[3] * turn[3]);
    for (float& v : turn) v /= n;
    blend::mul(turn, gf, nf);
    std::memcpy(o.upper, upper, sizeof(o.upper));
    blend::conj(upper, c), blend::mul(c, nf, o.fore);
    blend::conj(nf, c), blend::mul(c, gh, o.hand);
    return true;
}

// Does she need her hands? `sure`: the game says so (phone, something to eat or drink, a door); `low`: the higher of her two
// hands (hangs()), NaN = not known. In a run her hands are up anyway: what was so before the run stays so.
struct Busy {
    static constexpr uint64_t kSeenMs = 400, kFreeMs = 700;
    static constexpr float kUp = 0.62f, kUpRunning = 0.15f, kDown = 0.70f, kRunMps = 2.4f;
    bool on = false;
    uint64_t up_since = 0, last = 0;
    bool tick(bool sure, float low, float mps, uint64_t now) {
        const float line = mps > kRunMps ? kUpRunning : on ? kDown : kUp;
        const bool up = low < line;  // false for NaN
        if (!up) up_since = 0;
        else if (!up_since) up_since = now;
        if (sure || (up && (on || now - up_since >= kSeenMs))) on = true, last = now;
        else if (on && mps > kRunMps) last = now;  // running arms say nothing: as it was
        else if (on && now - last >= kFreeMs) on = false;
        return on;
    }
    void reset() { *this = {}; }
};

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
