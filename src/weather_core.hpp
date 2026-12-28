// Wet ground and wind on the board. Pure: no Windows, no VISE (tests/weather_test.cpp).
// The game's own numbers, read only (Leonida 1.0.2.1; places found in its code): how wet the roads are, which rises in rain and dries
// slowly, and the wind as a vector. Dynamic Weather & Seasons works on the same numbers. Dry and calm is exactly grip 1, pull 0.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace weather {

constexpr uintptr_t kRoadWet = 0xAB46228;                                         // f32 0..1
constexpr uintptr_t kWindFixed = 0x9FEFFB4, kWindSet = 0x9FEFFC0, kWindSetBy = 0x9FEFFCC;  // u32 bit 7, f32[4], f32
constexpr uintptr_t kWindObject = 0x9E44F08, kWindMain = 0x170, kWindGust = 0x180;         // pointer; f32[4] each in it

struct Air { float x = 0, y = 0, z = 0; };  // m/s, the way it blows, Leonida's world

template <class Read>  // bool(uintptr_t at, void* to, size_t bytes)
bool read_wet(Read&& read, uintptr_t image, float& wet) {
    float w = 0;
    if (!image || !read(image + kRoadWet, &w, sizeof w) || !(w >= -0.01f && w <= 1.01f)) return false;
    return wet = std::clamp(w, 0.0f, 1.0f), true;
}
template <class Read>
bool read_wind(Read&& read, uintptr_t image, Air& air) {
    uint32_t bits = 0;
    float a[4]{}, b[4]{}, by = 1;
    if (!image || !read(image + kWindFixed, &bits, sizeof bits)) return false;
    if (bits & 0x80u) {
        if (!read(image + kWindSet, a, sizeof a) || !read(image + kWindSetBy, &by, sizeof by)) return false;
    } else {
        uint64_t object = 0;
        if (!read(image + kWindObject, &object, sizeof object) || object < 0x10000u || !read(static_cast<uintptr_t>(object) + kWindMain, a, sizeof a) ||
            !read(static_cast<uintptr_t>(object) + kWindGust, b, sizeof b))
            return false;
    }
    air = {a[0] * by + b[0], a[1] * by + b[1], a[2] * by + b[2]};
    return std::isfinite(air.x + air.y + air.z);
}
inline float length(const Air& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
// The vector is believed only while it is as long as the game's own GET_WIND_SPEED says.
inline bool agrees(const Air& a, float speed) { return std::isfinite(speed) && std::fabs(length(a) - speed) <= 0.5f + 0.1f * speed; }

constexpr float kCalm = 5;          // m/s of wind that is not felt: the game's fair weather has 2 to 4
constexpr float kSoakedGrip = .45f; // taken off the wheels' hold on soaked ground
constexpr float kSoakedDrag = .25f; // m/s2

// m/s2 along the way she rolls (vx, vy).
inline float push(const Air& air, float vx, float vy) {
    const float v = std::hypot(vx, vy), w = std::hypot(air.x, air.y);
    if (!(w > kCalm) || !(v > .5f)) return 0;
    const float u = (air.x * vx + air.y * vy) / v * (w - kCalm) / w;  // what of it blows her way
    const float a = u < 0 ? std::max(-1.5f, -.003f * u * (u - 2 * v))
                          : (v < u ? std::min(.4f, .006f * (u - v) * (u - v)) * std::clamp((12 - v) / 3, 0.0f, 1.0f) : 0.0f);
    return a * std::clamp((v - .5f) / 1.5f, 0.0f, 1.0f);  // a board that stands is not blown away
}

struct In {
    bool roof = false;
    float wet = 0;
    Air air{};
    float vx = 0, vy = 0;
};
struct Ride {
    float wet_by = 1, wind_by = 1;  // ini wet_ground, wind: 1 = as built, 0 = off
    float wet = 0, open = 1;        // what she feels of both now, eased over a second
    float grip = 1, pull = 0;

    void tick(const In& in, float dt) {
        const float want = in.roof ? 0 : std::clamp((in.wet - .05f) / .95f, 0.0f, 1.0f), step = std::clamp(dt, 0.0f, .1f);
        wet += std::clamp(want - wet, -step, step);
        open += std::clamp((in.roof ? 0.0f : 1.0f) - open, -step, step);
        grip = std::clamp(1 - kSoakedGrip * wet * wet_by, .3f, 1.0f);
        pull = std::clamp(push(in.air, in.vx, in.vy) * open * wind_by - kSoakedDrag * wet * wet_by, -3.0f, .8f);
    }
};
}  // namespace weather
