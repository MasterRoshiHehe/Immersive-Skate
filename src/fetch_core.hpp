// A board that lies somewhere, and how it gets back to her: Skate 3's force pull, the kick-up, and her jump onto it. The pure
// part (no game access), tested in tests/fetch_test.cpp.
//
// Force pull: BoardPossession "retrieve" (TU3 75BB8..) and its own tuning (physics_skatecontroller: RetrievalTimeVsDist,
// RetrievalSpeedCurve, DistanceForBoardReturn). Measured with Skate's runtime: the board leaves the ground 14 ticks after the
// press, and her hand waits for it high in front of her. Jump: LandingOnDeckManager::Assist (82D78D30) with the limit of
// BipedAir's first tick.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fetch {

struct Vec {
    float x = 0, y = 0, z = 0;
};

inline float curve(const float (&x)[8], const float (&y)[8], float v) {
    if (!(v > x[0])) return y[0];
    for (int i = 1; i < 8; ++i)
        if (v < x[i]) return y[i - 1] + (y[i] - y[i - 1]) * (v - x[i - 1]) / (x[i] - x[i - 1]);
    return y[7];
}

constexpr float kReturnM = 30.0f;        // from further away it starts there
constexpr uint64_t kRaiseMs = 233;       // the arm goes up first
constexpr uint64_t kSettleMs = 270;      // the hand stays up that long once the board is in it
inline float pull_seconds(float dist) {
    constexpr float x[8] = {0.0f, 3.013f, 8.9577f, 18.1596f, 26.6287f, 34.5277f, 41.2052f, 50.0f};
    constexpr float y[8] = {0.1286f, 0.3571f, 0.6036f, 0.7429f, 0.8179f, 0.8679f, 0.925f, 1.0f};
    return curve(x, y, std::min(dist, kReturnM));
}
inline float pull_way(float t) {  // slow off the ground, then it snaps to her
    constexpr float x[8] = {0.0f, 0.202f, 0.3355f, 0.5472f, 0.7459f, 0.8388f, 0.9674f, 1.0f};
    constexpr float y[8] = {0.0f, 0.0393f, 0.0786f, 0.1929f, 0.4179f, 0.5821f, 0.975f, 1.0f};
    return curve(x, y, t);
}

enum class Way { none, glide, pull, kick };  // glide: over a moment, as she moves; pull, kick: from where it lies
constexpr float kKickS = 0.36f, kKickUp = 0.30f;
inline float share(Way w, float t) { return w == Way::pull ? pull_way(t) : t * t * (3.0f - 2.0f * t); }
inline float lift(Way w, float t) { return w == Way::kick ? kKickUp * 4.0f * t * (1.0f - t) : 0.0f; }  // m above the straight line

// ---- her jump, when it can end on the deck ----
constexpr float kG = 9.8f, kDeckZ = 0.10f, kMaxChange = 3.5f, kUpright = 0.71f, kMinS = 0.4f;
struct Lock {
    bool ok = false;
    Vec v{};      // her take-off instead of `v`
    float s = 0;  // until her feet are on the deck
    float off = 0;  // how much of her take-off changes, m/s
};
// feet: hers at the take-off; v: her take-off; board, board_v: where the board is and rolls; up_z: how upright it is.
inline Lock lock(const Vec& feet, const Vec& v, const Vec& board, const Vec& board_v, float up_z) {
    Lock l;
    const Vec to{board.x - feet.x, board.y - feet.y, board.z + kDeckZ - feet.z};
    const float d = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z), disc = v.z * v.z - 2.0f * kG * to.z;
    if (!std::isfinite(d + disc + v.x + v.y + board_v.x + board_v.y) || !(up_z > kUpright) || disc < 0.0f) return l;
    const float t = (v.z + std::sqrt(disc)) / kG;  // down at the deck's height
    if (!(t > kMinS)) return l;
    l.s = std::min(t * 1.3f, std::max(t * 0.75f, std::sqrt(2.0f * d / kG)));
    l.v = {to.x / l.s + board_v.x, to.y / l.s + board_v.y, to.z / l.s + 0.5f * kG * l.s};
    const float x = l.v.x - v.x, y = l.v.y - v.y, z = l.v.z - v.z;
    l.off = std::sqrt(x * x + y * y + z * z);
    // she has to be on her way there: a jump on the spot beside it stays a jump
    l.ok = l.off < kMaxChange && v.x * to.x + v.y * to.y > 0.5f * std::hypot(v.x, v.y) * std::hypot(to.x, to.y) && std::hypot(v.x, v.y) > 1.0f;
    return l;
}

// A board that rolls on after a fall, until it lies still.
struct Rest {
    static constexpr float kStill = 0.15f, kJump = 3.0f;  // m/s; m in one tick = Skate put it somewhere else
    static constexpr uint64_t kStillMs = 350;
    enum class Is { rolling, still, gone };
    Vec at{};
    uint64_t t = 0, since = 0;
    void reset() { *this = {}; }
    Is tick(const Vec& p, uint64_t now) {
        if (!std::isfinite(p.x + p.y + p.z)) return Is::gone;
        if (t) {
            if (now <= t) return Is::rolling;
            const float d = std::sqrt((p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y) + (p.z - at.z) * (p.z - at.z));
            if (d > kJump) return Is::gone;
            if (d * 1000.0f / static_cast<float>(now - t) > kStill) since = 0;
            else if (!since) since = now;
        }
        at = p, t = now;
        return since && now - since >= kStillMs ? Is::still : Is::rolling;
    }
};
}  // namespace fetch
