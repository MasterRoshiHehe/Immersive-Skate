// What the board rolls on: Leonida's name of the surface -> how it slows the board and which of Skate's own sounds it has.
// Pure: no Windows, no VISE (tests/ground_test.cpp).
//
// The map's collision files (world_cache) name a surface by 15 bits of its name's hash; Skate's runtime wants a byte per
// triangle, a Leonida V surface number (runtime/skatev-runtime/src/materials.rs), and picks its sounds by it. sv_ground_at gives that
// byte back for the ground under the board, so one number carries both. Placed ramps, cars and rails keep their own.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace ground {

enum class Kind : uint8_t { smooth, rough, loose, grass, sand };
inline constexpr int kKinds = 5;
inline constexpr const char* kNames[] = {"smooth", "rough", "loose", "grass", "sand"};

// The runtime's surface numbers, one per way of rolling and sounding.
enum Id : uint8_t {
    kUnknown = 0, kConcrete = 1, kStone = 2, kAsphalt = 4, kStrip = 7, kCobble = 12, kBrick = 13, kSlabs = 15,
    kLoose = 18, kSand = 19, kDeep = 40, kGrass = 47, kLawn = 48, kMetal = 55, kGrate = 64, kManhole = 68, kWood = 69, kPlanks = 70,
    kTiles = 82, kPlastic = 84, kGlass = 120
};

inline constexpr std::string_view kSurfaces[] = {
#include "ground_names.inl"
};

// First match counts. kLawn: golf greens, cut short; kDeep: mud, marsh and the like, as bad as grass.
inline uint8_t id_of(std::string_view name) {
    struct Rule { std::string_view word; uint8_t id; };
    static constexpr Rule kRules[] = {
        {"MINI_GOLF", kConcrete}, {"FRICTIONLESS", kConcrete}, {"GOLF", kLawn}, {"PHYS_", kUnknown}, {"LIQ_", kUnknown},
        {"TREE_TRUNK", kWood}, {"CORAL", kStone}, {"PERIPHYTON_HARD", kStone},
        {"MUD_HARD", kLoose}, {"MUD_DRY", kLoose}, {"MUD", kDeep}, {"MARSH", kDeep}, {"QUICKSAND", kDeep}, {"ALGAE", kDeep},
        {"TAR_PIT", kDeep}, {"SNOW_LOOSE", kDeep}, {"DEFORM_SNOW", kDeep}, {"SLUSH", kDeep}, {"PERIPHYTON", kDeep},
        {"SANDSTONE", kStone}, {"MIXED_", kLoose}, {"DIRT", kLoose}, {"GRAVEL", kLoose}, {"SAND", kSand}, {"SCREE", kLoose},
        {"CLAY", kLoose}, {"SOIL", kLoose}, {"MULCH", kLoose}, {"TWIGS", kLoose}, {"PINE_NEEDLES", kLoose}, {"LEAVES", kLoose},
        {"LEAFY", kLoose}, {"WOODCHIPS", kLoose}, {"SEAWEED", kLoose}, {"SNOW", kLoose}, {"BAGASSE", kLoose}, {"RUBBISH", kLoose},
        {"COAL", kLoose}, {"OBJ_ASH", kLoose}, {"RAILROAD_SLEEPER", kPlanks}, {"RAILROAD_RAIL", kMetal}, {"ROAD_DAMAGE", kStone},
        {"GRASS", kGrass}, {"MOSS", kGrass}, {"VEG_", kGrass},
        {"GRATING", kGrate}, {"CHAINLINK", kGrate}, {"CHICKEN_WIRE", kGrate}, {"MANHOLE", kManhole}, {"COBBLESTONE", kCobble},
        {"BRICK", kBrick}, {"RUMBLE_STRIP", kStrip}, {"PAVING_STONE", kSlabs}, {"CONCRETE_SLABS", kSlabs},
        {"ROOFING_TILE", kTiles}, {"ROOFING_SLATE", kTiles}, {"ROOFING_WOOD", kPlanks}, {"ROOFING_FELT", kStone},
        {"CONCRETE_ROUGH", kStone}, {"CONCRETE_GROOVED", kStone}, {"ROCK", kStone}, {"LIMESTONE", kStone}, {"STUCCO", kStone},
        {"DECKING", kPlanks}, {"PIER", kPlanks}, {"DILAPIDATED", kPlanks}, {"ROTTEN", kPlanks}, {"LATTICE", kPlanks},
        {"TARMAC", kAsphalt}, {"POTHOLE", kAsphalt}, {"EXPANSION_JOINT", kAsphalt}, {"REFLECTOR", kAsphalt}, {"OIL", kAsphalt},
        {"SPEEDBUMP", kAsphalt}, {"METAL", kMetal}, {"WOOD", kWood}, {"PLASTIC", kPlastic}, {"FIBREGLASS", kPlastic},
        {"RUBBER", kPlastic}, {"GLASS", kGlass}, {"CERAMIC", kGlass}, {"MARBLE", kGlass}, {"ICE", kGlass},
        {"CONCRETE", kConcrete}, {"STONE", kConcrete}, {"BLOCK", kConcrete}, {"PLASTER", kConcrete}, {"LAMINATE", kWood},
        {"LINOLEUM", kPlastic}, {"DEFAULT", kConcrete},
    };
    for (const Rule& r : kRules)
        if (name.find(r.word) != std::string_view::npos) return r.id;
    return kUnknown;
}

inline Kind kind_of(uint32_t id) {
    switch (id) {
        case kStone: case kStrip: case kCobble: case kBrick: case kGrate: case kPlanks: case kTiles: return Kind::rough;
        case kLoose: case kLawn: return Kind::loose;
        case kSand: return Kind::sand;
        case kDeep: case kGrass: return Kind::grass;
        default: return Kind::smooth;
    }
}

// The game's own number of a surface in its collision (0x15C9830 on 0x5523250): the ELF hash of the name in capitals.
constexpr uint16_t tile_key(std::string_view name) {
    uint32_t h = 0;
    for (char c : name) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
        const uint32_t e = (h << 4) + static_cast<uint8_t>(c);
        h = (e & 0x0FFFFFFFu) ^ ((e >> 24) & 0xF0u);
    }
    return static_cast<uint16_t>(h % 0x7FEDu + 0x12u);
}
// What the script native answers: joaat of the name.
constexpr uint32_t joaat(std::string_view name) {
    uint32_t h = 0;
    for (char c : name) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        h += static_cast<uint8_t>(c), h += h << 10, h ^= h >> 6;
    }
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}

// 0 = not a surface of this list.
inline uint8_t from_tile(uint64_t material) {
    static const auto table = [] {
        std::array<uint8_t, 0x8000> t{};
        for (std::string_view n : kSurfaces) t[tile_key(n)] = id_of(n);
        return t;
    }();
    return table[material & 0x7FFF];
}
inline std::string_view from_script(uint32_t hash) {
    for (std::string_view n : kSurfaces)
        if (joaat(n) == hash) return n;
    return {};
}

// Skate keeps the board at the speed it rolled at and gives back up to 2-4 m/s2 of what is taken from it (speed_model.rs,
// target_speed), so a plain drag is only felt when it is stronger than that. Grass brakes that way.
struct Feel { float drag, more, push; };  // m/s2 at a standstill, more per m/s, what a push keeps
inline constexpr Feel kGrassFeel{2.0f, .85f, .7f};
// The others hold her speed instead: above `top` it goes down by `brake` whatever Skate and her pushing do, below it she rolls
// and pushes as ever.
struct Hold { float top, brake; };  // m/s, m/s2; brake 0 = none
inline constexpr Hold kHold[kKinds] = {{0, 0}, {5, 1}, {3.5f, 2}, {0, 0}, {.8f, 7}};
// The settings Light, Normal and Strong: everything above times this, but Strong holds the rough grounds less (it was 1.6 there, too).
inline constexpr float kLevels[] = {0, .5f, 1, 1.6f};
inline float hold_level(int level, Kind k) { return level == 3 && k == Kind::rough ? 1.25f : kLevels[level]; }
// How often the ground catches the wheels, per 10 m rolled on it at Normal: cobbles and brick, dirt and gravel.
inline float bite(uint8_t id) { return id == kCobble || id == kBrick ? .006f : id == kLoose ? .010f : 0; }
inline constexpr float kShake[kKinds] = {0, .5f, 1, .8f, 1};
inline constexpr float kMost = 8;       // m/s2: far from "stopped dead" (fall_core.hpp: over half her speed in 0.14 s)
inline constexpr float kCatch = 14;     // m/s2: most of all, when she got much speed at once; still far from "stopped dead"
inline constexpr float kSlack = .15f;   // m/s: this far under the held speed counts as rolling at it (two ticks can overlap)
inline constexpr float kEase = .25f;    // s: from one ground to the next
inline constexpr float kSeen = .5f;     // s: this long the last answer counts when nothing answers
inline constexpr float kGravity = 9.8f;

struct In {
    bool wheels_down = false;  // rolling on the ground: no air, no grind
    bool pushing = false;      // the push button
    bool known = false;        // `kind` is an answer from this tick
    Kind kind = Kind::smooth;
    float vx = 0, vy = 0, vz = 0;
};

struct Slow {
    float strength[kKinds] = {1, 1, 1, 1, 1};  // per kind; 0 = no effect
    float hold[kKinds] = {1, 1, 1, 1, 1};      // the same for kHold
    Feel now{0, 0, 1};
    float shakes = 0;
    Kind kind = Kind::smooth;
    float since = 0, was = 0, given = 0, held = 0;
    bool had = false, holds = false;

    // What to add to her speed along her way, m/s (never above 0, never past a standstill).
    float tick(const In& in, float dt) {
        if (in.known) kind = in.kind, since = 0;
        else if ((since += dt) > kSeen) kind = Kind::smooth;
        const float v = std::sqrt(in.vx * in.vx + in.vy * in.vy + in.vz * in.vz);
        if (!in.wheels_down || !std::isfinite(v) || !(dt > 0)) return had = holds = false, 0.0f;
        const int k = static_cast<int>(kind);
        const Feel f = kind == Kind::grass ? kGrassFeel : Feel{0, 0, 1};
        const float s = strength[k], a = 1 - std::exp(-dt / kEase);
        now.drag += (f.drag * s - now.drag) * a, now.more += (f.more * s - now.more) * a;
        now.push += (std::max(0.0f, 1 - (1 - f.push) * s) - now.push) * a, shakes += (kShake[k] * s - shakes) * a;
        float by = std::min(now.drag + now.more * v, kMost) * dt;
        // The part of a push that grass swallows: what she gained since the last tick beyond what the slope gave.
        if (had && in.pushing && v > .1f) {
            const float slope = -kGravity * in.vz / v * dt;
            by += std::clamp(v - was - std::max(slope, 0.0f), 0.0f, 1.5f) * (1 - now.push);
        }
        if (const Hold h = kHold[k]; h.brake > 0 && hold[k] > 0) {
            held = holds ? std::min(held, v + kSlack) : v;
            held = std::max(h.top / hold[k], held - std::min(h.brake * hold[k], kMost) * dt);
            holds = true;
            by = std::max(by, std::min(v - held, kCatch * dt));
        } else {
            holds = false;
        }
        by = by < 1e-4f ? 0 : std::min(by, v);
        was = v - by, had = true, given += by;
        return -by;
    }
    // 0..1: how much the ground shakes her, by speed.
    float shake(float v) const { return had ? shakes * std::clamp((v - 1) / 7, 0.0f, 1.0f) : 0; }
};

}  // namespace ground
