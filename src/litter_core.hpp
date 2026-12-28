// Small litter under the board: cups, cans, wrappers, chips bags, and the piles of them the game puts in alleys (one
// model whose pieces hang on their own bones). It does not stop the board: a piece in the board's way is knocked away
// by Leonida's physics. Now and then (litter_stop_chance) one catches the wheels after all.
// Pure: no VISE, no game (tests/litter_test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace litter {

struct Piece {
    uint8_t bone;
    int16_t lo[3], hi[3];  // model space, mm
    float mid(int k) const { return static_cast<float>(lo[k] + hi[k]) * 0.0005f; }
    float half(int k) const { return static_cast<float>(hi[k] - lo[k]) * 0.0005f; }
    float reach() const { return std::max(half(0), half(1)); }
};

struct Model {
    uint64_t key;    // name64
    uint16_t first;  // kPieces
    uint8_t n;
    bool pile;       // the pieces break off one by one
    const char* name;
};

#include "litter_table.inl"

inline const Model* find(uint64_t key) {
    const Model* e = std::end(kModels);
    const Model* m = std::lower_bound(std::begin(kModels), e, key, [](const Model& a, uint64_t k) { return a.key < k; });
    return m != e && m->key == key ? m : nullptr;
}

struct V3 {
    float x = 0, y = 0, z = 0;
};

inline constexpr float kMinSpeed = 0.8f;   // m/s: below this the board only stands among the litter
inline constexpr float kHalfWidth = 0.14f;  // half the board's width, with its wheels
inline constexpr float kHalfLength = 0.42f;
inline constexpr float kBigPiece = 0.40f;  // half length: a sheet this big stays where it lies

// Where a piece is, seen from the board: metres ahead and to the left.
struct Seen {
    float ahead = 0, left = 0, up = 0;
};
inline Seen seen(const V3& board, const V3& vel, const V3& piece) {
    const float hv = std::max(std::hypot(vel.x, vel.y), 1e-3f), fx = vel.x / hv, fy = vel.y / hv;
    const float dx = piece.x - board.x, dy = piece.y - board.y;
    return {dx * fx + dy * fy, dy * fx - dx * fy, piece.z - board.z};
}

// Will the board meet it within `lead_s`? The board has to be on the ground beside it, not above it in the air.
inline bool meets(const Seen& s, float speed, float reach, float lead_s) {
    const float r = std::min(reach, 0.25f);
    return std::fabs(s.left) <= kHalfWidth + r && s.ahead >= -kHalfLength && s.ahead <= kHalfLength + r + speed * lead_s &&
           s.up > -0.30f && s.up < 0.35f;
}

// xorshift32, 0..1
inline float roll(uint32_t& seed) {
    if (!seed) seed = 0x9E3779B9u;
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return static_cast<float>(seed >> 8) / 16777216.0f;
}

struct Kick {
    V3 v, spin;  // m/s, rad/s
};
// Knocked along with the board, out to the side it lies on, and a little up.
inline Kick kick(const V3& vel, const Seen& s, uint32_t& seed) {
    const float hv = std::max(std::hypot(vel.x, vel.y), 1e-3f), fx = vel.x / hv, fy = vel.y / hv;
    const float along = std::min(hv, 8.0f) * (0.45f + 0.45f * roll(seed));
    const float side = (s.left >= 0 ? 1.0f : -1.0f) * (0.3f + std::min(hv, 8.0f) * (0.08f + 0.17f * roll(seed)));
    const float up = 0.4f + std::min(hv, 8.0f) * (0.05f + 0.15f * roll(seed));
    Kick k;
    k.v = {fx * along - fy * side, fy * along + fx * side, up};
    const float w = 2.0f + hv;
    k.spin = {(roll(seed) - 0.5f) * 2 * w, (roll(seed) - 0.5f) * 2 * w, (roll(seed) - 0.5f) * 2 * w};
    return k;
}

}  // namespace litter
