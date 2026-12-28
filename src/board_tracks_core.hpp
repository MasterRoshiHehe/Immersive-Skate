// Tracks the board leaves where a car's wheels leave some. Pure: no Windows, no VISE (tests/board_tracks_test.cpp).
// On sand, mud and dirt, and for skid marks: the game's own wheel tracks (Leonida 1.0.2.1; places found in its code). Which ground takes
// which track is the game's own table (data/effects/vfxwheelinfo), asked for the tyre its scripts use for trails. In the snow of
// Dynamic Weather & Seasons: that mod draws them, told through a page of memory (its src/snow/board.rs).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace btracks {

constexpr uintptr_t kAdd = 0x10607A0;        // void(point*): the next point of a track
constexpr uintptr_t kLook = 0x105FD30;       // const record*(u32 tyre, u32 state, i32 group), nullptr: this ground takes none
constexpr uintptr_t kMaterials = 0xA9B33C0;  // pointer to the table of the grounds
constexpr uintptr_t kLooks = 0x8758AC8;      // u32 size and, 8 on, pointer: the game's table of what a track looks like
constexpr uintptr_t kWetFrom = 0x9E497E4;    // f32: from this wetness on the ground is wet
constexpr uint32_t kTyre = 0x1DFEF7EF, kDry = 0, kWet = 2;
constexpr uint8_t kAddCode[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x48,
                                0x01, 0x00, 0x00, 0xC5, 0xF8, 0x29, 0xBC, 0x24, 0x30, 0x01, 0x00, 0x00, 0xC5, 0xF8, 0x29, 0xB4};
constexpr uint8_t kLookCode[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0xA6, 0xBA, 0xFF, 0x02, 0x48, 0x85, 0xC0, 0x74, 0x63, 0x8B};

struct Vec { float x = 0, y = 0, z = 0; };
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(Vec a) { return std::sqrt(dot(a, a)); }
inline Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// ---- the game's tables
struct Record {  // as it lies in the game
    uint32_t look = 0;
    float slip_from = 0, slip_full = 0, weight_from = 0, weight_full = 0, width = 0;
    uint32_t other = 0, colour = 0;
    uint8_t thin[2]{}, full[2]{};
    float life = 0, a = 0, b = 0;
};
static_assert(sizeof(Record) == 0x30);
struct Ground { uint32_t row = 0; int32_t group = -1; };  // row in the table; group < 0: wheels leave no track of this kind there

// The ground of this name (joaat, as Leonida answers for a place), looked for once: walks all of them.
template <class Read, class Hash>
bool find_ground(Read&& read, Hash&& joaat, uintptr_t image, uint32_t name, Ground& out) {
    uint64_t table = 0, rows = 0;
    uint32_t n = 0, size = 0;
    if (!image || !read(image + kMaterials, &table, 8) || table < 0x10000u) return false;
    const auto t = static_cast<uintptr_t>(table);
    if (!read(t + 0x18, &n, 4) || !read(t + 0x1C, &size, 4) || !read(t + 0x20, &rows, 8) || !n || n > 0x8000 || size < 0x90 || size > 0x1000 || rows < 0x10000u) return false;
    for (uint32_t i = 0; i < n; ++i) {
        const uintptr_t at = static_cast<uintptr_t>(rows) + uintptr_t{i} * size;
        uint64_t s = 0;
        char text[65]{};
        if (!read(at + 0x18, &s, 8)) return false;
        if (s < 0x10000u || (!read(static_cast<uintptr_t>(s), text, 64) && !read(static_cast<uintptr_t>(s), text, 16)) || joaat(text) != name) continue;
        uint32_t flags = 0;
        out = {i, -1};
        if (!read(at + 0x40, &out.group, 4) || !read(at + 0x88, &flags, 4)) return false;
        if (flags & 8) out.group = -1;  // the wheels pass these over as well
        // Loose sand and mud (DEFORM_*, u8 at +0x8C) a car digs into instead, by its weight. The board does not get at that; there it
        // leaves the flat track of the same ground, which the game's function allows for.
        return true;
    }
    return out = {}, true;
}

// ---- the board: where its wheels are
constexpr float kAxle = .243f, kSide = .095f, kUnder = .0875f;  // from the board's middle to a wheel's foot, m (Skate's own board)

struct Board {
    Vec at, nose, up, v;  // Leonida's world
    bool down = false;    // wheels on the ground
};
struct Feet {
    std::array<Vec, 4> wheel{};   // nose left, nose right, tail left, tail right: where they touch
    std::array<Vec, 2> truck{};   // nose, tail
    std::array<bool, 2> on{};     // which trucks touch
    Vec normal{0, 0, 1};
    float slip = 0;               // m/s across the wheels
};
inline Feet feet(const Board& b) {
    Feet f;
    const float speed = length(b.v);
    f.normal = b.up;
    if (speed > 1) {  // it moves along the ground: a manual tips the board, not the ground
        const Vec way = b.v * (1 / speed), n = b.up - way * dot(b.up, way);
        if (length(n) > .5f) f.normal = n * (1 / length(n));
    }
    const float tip = dot(b.nose, f.normal);  // > 0: the nose is up
    f.on = {b.down && tip < .08f, b.down && tip > -.08f};
    const Vec side = cross(b.nose, b.up);
    for (int i = 0; i < 2; ++i) {
        f.truck[i] = b.at + b.nose * (i ? -kAxle : kAxle) - b.up * kUnder;
        f.wheel[i * 2] = f.truck[i] - side * kSide, f.wheel[i * 2 + 1] = f.truck[i] + side * kSide;
    }
    f.slip = std::fabs(dot(b.v, side));
    return f;
}

// How strong a track is, 0 = none. A car presses one into ground that gives way as it rolls (the table asks for little weight there); on
// hard ground it takes a slide. The board weighs less: its rolling track is half as strong as the full one.
constexpr float kGivesWay = 10000;
inline float strength(const Record& r, float slip) {
    float s = r.weight_from <= kGivesWay ? .5f : 0;
    if (r.slip_from > 0 && slip > r.slip_from) s += std::max(.35f, (slip - r.slip_from) / std::max(.1f, r.slip_full - r.slip_from));
    return std::min(s, 1.0f);
}

// ---- what it looks like
// The board's wheels are narrow and smooth, a car's tyres are neither: of the game's own pictures the ones without a tread, scaled so that
// what is seen of them (not all of a picture is) comes to a wheel's width. The picture of dug up grass and the faint one on wet roads
// have no tread anyone could tell at this width and stay. (data/effects: 0x65BA9393 looks, textures in ttdb_vfx.)
constexpr float kWheel = .035f;                          // m
constexpr uint32_t kSkid = 0xE8FBFF90, kRut = 0x2659EFBD, kGrass = 0x7C56796D, kFaint = 0x7F9F85CA;
struct Style { uint32_t look = 0; float width = 0; uint32_t colour = 0; uint8_t alpha = 0; };
inline Style style(const Record& r) {
    if (r.look == kGrass || r.look == kFaint) return {r.look, kWheel / .75f, r.colour, r.thin[0]};
    if (r.weight_from > kGivesWay) return {kSkid, kWheel / .66f, 0x323232, 220};  // rubber on hard ground, its colour as the game has it
    return {kRut, kWheel / .85f, r.colour, r.thin[0]};
}
// The same width of the ground's own picture, if the game does not have the other at hand.
inline Style plain_style(const Record& r) { return {r.look, kWheel / .85f, r.colour, r.thin[0]}; }

// Whether the game can draw this look now, asked as its own function does: it takes no point otherwise.
template <class Read>
bool look_ready(Read&& read, uintptr_t image, uint32_t look) {
    uint32_t size = 0;
    uint64_t table = 0;
    if (!image || !look || !read(image + kLooks, &size, 4) || !read(image + kLooks + 8, &table, 8) || !size || size > 0x10000 || (size & (size - 1)) || table < 0x10000u) return false;
    for (uint32_t i = 0, at = look & (size - 1); i < size; ++i, at = (at + 1) & (size - 1)) {
        struct { uint32_t key, pad; uint64_t to; } e{};
        if (!read(static_cast<uintptr_t>(table) + uintptr_t{at} * 16, &e, 16) || !e.key) return false;
        if (e.key != look) continue;
        uint64_t set = 0, pictures[4]{};
        if (e.to < 0x10000u || !read(static_cast<uintptr_t>(e.to), &set, 8) || set < 0x10000u || !read(static_cast<uintptr_t>(set), pictures, 32)) return false;
        return pictures[0] && pictures[1] && pictures[2] && pictures[3];
    }
    return false;
}

// ---- a point of a track, as the game takes it
struct alignas(32) Point { uint8_t raw[0x200]; };
inline void put(Point& p, size_t at, const void* v, size_t n) { std::memcpy(p.raw + at, v, n); }
template <class T> void put(Point& p, size_t at, T v) { std::memcpy(p.raw + at, &v, sizeof v); }

inline void fill(Point& p, const Record& r, const Style& s, const Ground& g, uint64_t id, Vec at, Vec normal, float strong) {
    std::memset(p.raw, 0, sizeof p.raw);
    const float where[4] = {at.x, at.y, at.z, 0}, up[4] = {normal.x, normal.y, normal.z, 0};
    const auto alpha = static_cast<uint32_t>(std::clamp(strong, 0.0f, 1.0f) * static_cast<float>(s.alpha));
    put(p, 0x00, id), put(p, 0x08, s.look), put(p, 0x0C, uint8_t{2});
    put(p, 0x20, where, 16), put(p, 0x30, up, 16);
    put(p, 0x40, s.width), put(p, 0x44, 1.0f), put(p, 0x48, alpha << 24 | (s.colour & 0xFFFFFF));
    put(p, 0x50, uint32_t{0x1FFFF}), put(p, 0x88, ~uint64_t{0}), put(p, 0x90, uint32_t{0xFFFF00FF}), put(p, 0xC0, uint64_t{0xBF800000FFFF0000});
    put(p, 0xD0, uint64_t{g.row}), put(p, 0xD8, r.life);
    put(p, 0xEC, 1.0f), put(p, 0xF0, 1.0f), put(p, 0xF4, r.a), put(p, 0xF8, r.b), put(p, 0xFC, uint8_t{0xFF});
    put(p, 0x100, uint64_t{0x0001FFFF0001FFFF}), put(p, 0x108, uint64_t{0xFFFFFFFF00000000}), put(p, 0x160, ~uint32_t{0});
}

// One track per wheel: a new one each time the wheel comes down, on other ground and after a jump.
struct Trail {
    uint64_t id = 0;
    uint32_t look = 0;
    Vec last{};
    // Whether a point is due at `at`; ids come from `next`.
    bool due(bool on, uint32_t ground, Vec at, uint64_t& next) {
        if (!on) return id = 0, false;
        const float gone = length(at - last);
        if (!id || ground != look || gone > 1.5f) return id = next++, look = ground, last = at, true;
        if (gone < .08f) return false;
        return last = at, true;
    }
};

// ---- the page Dynamic Weather & Seasons reads (written there from `turn` on)
struct Page {
    uint32_t magic, version, snow, turn;  // turn: odd while it is written
    uint64_t snow_at, at_ms;
    uint32_t touch;                       // bit 0 nose, bit 1 tail
    float at[2][3];
    uint32_t rest;
};
static_assert(sizeof(Page) == 64 && offsetof(Page, at_ms) == 24 && offsetof(Page, at) == 36);
}  // namespace btracks
