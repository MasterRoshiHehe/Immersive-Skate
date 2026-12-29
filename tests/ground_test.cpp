// The ground under the board (src/ground_core.hpp): names -> kinds, and how far she rolls on each.
#include "../src/ground_core.hpp"
#include <cstdio>
#include <cstring>
using namespace ground;
static int bad = 0;
#define CK(c) do { if (!(c)) { ++bad; std::printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)

struct Ride { float metres, seconds, end, worst; };
// Coasting (or pushing: Skate adds 2.2 m/s over 0.3 s, every 0.9 s, up to 8.5 m/s) on `k`, from v0. `keeps`: Skate gives back what is
// taken, up to that many m/s2 (its speed_model.rs; the user's log of chain36 shows 1.5 to 2, more while she pushes).
static Ride roll(Kind k, float v0, bool push, float for_s, float fps, float strength = 1, float keeps = 0, float hold = 0) {
    Slow s;
    for (float& x : s.strength) x = strength;
    for (float& x : s.hold) x = hold > 0 ? hold : strength;
    float v = v0, m = 0, t = 0, worst = 0, target = v0;
    constexpr float kBound = .2f;
    float hist[64] = {};
    int n = 0;
    const float dt = 1 / fps;
    for (; t < for_s && (push || keeps > 0 || v > .01f); t += dt) {
        const bool stroke = push && std::fmod(t, .9f) < .3f;
        if (stroke && v < 8.5f) v += 2.2f / .3f * dt, target = std::max(target, v);
        if (keeps > 0) {
            target = std::clamp(target, v - kBound, v + kBound);
            v += (target - v) * (1 - std::exp(-keeps / kBound * dt));
        }
        In in;
        in.wheels_down = in.known = true, in.kind = k, in.pushing = push, in.vx = v;
        const float by = s.tick(in, dt);
        CK(by <= 0 && v + by >= -1e-5f);
        v += by;
        const int back = static_cast<int>(.14f * fps + .5f);
        if (n >= back && !push && hist[(n - back) % 64] >= 4.5f) worst = std::max(worst, 1 - v / hist[(n - back) % 64]);
        hist[n++ % 64] = v;
        m += v * dt;
    }
    return {m, t, v, worst};
}

int main() {
    CK(tile_key("ROAD_TARMAC") == tile_key("road_tarmac"));
    // numbers met in the map's own files, most triangles first
    CK(tile_key("SUBMERGED_ROCK") == 29902 && tile_key("TERRAIN_ROCK_HARD") == 12371 && tile_key("TERRAIN_GRASS_LUSH") == 24047);
    int counts[kKinds] = {}, unknown = 0;
    for (std::string_view n : kSurfaces) {
        CK(from_script(joaat(n)) == n);
        CK(from_tile(tile_key(n)) == id_of(n));  // no two names share a number with another kind
        CK(from_tile(tile_key(n) | (1ull << 40) | (1ull << 28)) == id_of(n));  // flags above it do not matter
        ++counts[static_cast<int>(kind_of(id_of(n)))], unknown += id_of(n) == kUnknown;
    }
    std::printf("%zu names: %d smooth (%d without a sound of their own), %d rough, %d loose, %d grass, %d sand\n", std::size(kSurfaces),
                counts[0], unknown, counts[1], counts[2], counts[3], counts[4]);
    const auto k = [](const char* n) { return kind_of(id_of(n)); };
    for (const char* n : {"DEFAULT", "ROAD_TARMAC", "ROAD_TARMAC_OLD", "ROAD_CONCRETE", "PATH_CONCRETE", "PATH_TARMAC", "PATH_PAVING_STONE",
                          "ROAD_CONCRETE_SLABS", "STRUCT_CONCRETE", "STRUCT_MARBLE", "STRUCT_STONE", "METAL_SOLID_GENERIC", "WOOD_PLYWOOD", "METAL_TREAD_PLATE",
                          "ROAD_REFLECTOR", "OBJ_CONCRETE_SPEEDBUMP", "TERRAIN_CONCRETE_MINI_GOLF", "ROAD_METAL_MANHOLE_COVER", "INT_TILE_CERAMIC"})
        if (k(n) != Kind::smooth) ++bad, std::printf("FAIL %s is not smooth\n", n);
    for (const char* n : {"ROAD_COBBLESTONE", "ROAD_BRICK", "PATH_BRICK", "METAL_GRATING", "WOOD_PIER", "WOOD_DECKING", "TERRAIN_ROCK_HARD", "ROAD_TARMAC_RUMBLE_STRIP", "ROAD_DAMAGE"})
        if (k(n) != Kind::rough) ++bad, std::printf("FAIL %s is not rough\n", n);
    for (const char* n : {"TERRAIN_DIRT_COMPACT", "TERRAIN_GRAVEL_SMALL", "PATH_GRAVEL", "TERRAIN_MIXED_SAND_GRASS", "ROAD_DIRT_TRACK",
                          "TERRAIN_MIXED_DIRT_GRASS", "TERRAIN_WOODCHIPS", "TERRAIN_MUD_HARD", "TERRAIN_GRASS_GOLF_GREEN", "RAILROAD_GRAVEL", "TERRAIN_SOIL"})
        if (k(n) != Kind::loose) ++bad, std::printf("FAIL %s is not loose\n", n);
    for (const char* n : {"TERRAIN_SAND_LOOSE", "TERRAIN_SAND_WET", "DEFORM_SAND_DRY", "PATH_SAND_TRACK", "TRACK_SAND_COMPACT"})
        if (k(n) != Kind::sand) ++bad, std::printf("FAIL %s is not sand\n", n);
    for (const char* n : {"TERRAIN_GRASS_SHORT", "TERRAIN_GRASS_LUSH", "TRACK_GRASS_DEAD", "STUNT_GRASS_LONG", "TERRAIN_MUD_SOFT", "TERRAIN_MARSH", "VEG_FLOWER_BED"})
        if (k(n) != Kind::grass) ++bad, std::printf("FAIL %s is not grass\n", n);

    for (float fps : {30.f, 60.f, 144.f}) for (float keeps : {0.f, 2.f, 4.f}) {
        const auto go = [&](Kind k, float v0, bool push, float secs, float strength = 1) { return roll(k, v0, push, secs, fps, strength, keeps); };
        const Ride s8 = go(Kind::sand, 8.5f, false, 1.5f), sp = go(Kind::sand, 0, true, 20), l8 = go(Kind::loose, 8.5f, false, 4), lp = go(Kind::loose, 0, true, 20),
                   r8 = go(Kind::rough, 8.5f, false, 5), rp = go(Kind::rough, 8.5f, true, 20), o8 = go(Kind::smooth, 8.5f, false, 5);
        std::printf("%3.0f fps, Skate gives back %.0f m/s2: from 8.5 m/s sand %.2f m/s after 1.5 s (%.1f m), pushing on it %.2f m/s | dirt %.2f after 4 s, pushing %.2f | cobbles %.2f after 5 s, pushing %.2f\n",
                    fps, keeps, s8.end, s8.metres, sp.end, l8.end, lp.end, r8.end, rp.end);
        CK(s8.end < 1.2f && s8.metres < 7 && sp.end < 1.3f && sp.metres < 24);
        CK(l8.end > 3 && l8.end < 4 && lp.end < 4.2f && lp.end > 2);
        CK(r8.end > 4.5f && r8.end < 5.5f && rp.end < 5.8f && rp.end > 4.5f && o8.end > 8.4f);
        CK(s8.worst < .4f && go(Kind::sand, 25, false, 5).worst < .4f && l8.worst < .4f);  // never "stopped dead" (0.55)
        CK(go(Kind::sand, 8.5f, false, 3, 0).end > 8.4f && go(Kind::sand, 8.5f, false, 3, .5f).end > 1.4f && go(Kind::sand, 0, true, 20, 1.6f).end < 1);
    }
    for (float fps : {30.f, 60.f, 144.f}) {  // grass: as in chain36, which the user liked
        const Ride g6 = roll(Kind::grass, 6, false, 60, fps), g12 = roll(Kind::grass, 12, false, 60, fps), gp = roll(Kind::grass, 0, true, 20, fps);
        std::printf("%3.0f fps: from 6 m/s grass stops in %.1f m / %.1f s (from 12: %.1f m), pushing %.1f m in 20 s\n", fps, g6.metres, g6.seconds, g12.metres, gp.metres);
        CK(g6.metres > 2.5f && g6.metres < 6 && g12.metres < 14 && gp.metres > 3 && gp.metres < 40);
        CK(g12.worst < .4f && g6.worst < .4f && roll(Kind::grass, 25, false, 60, fps).worst < .4f);
        CK(roll(Kind::grass, 6, false, 5, fps, 0).end == 6);
        CK(roll(Kind::grass, 6, false, 60, fps, 2).metres < g6.metres);
    }
    {  // in the air nothing happens; no answer for half a second = smooth again
        Slow s;
        In in;
        in.known = true, in.kind = Kind::grass, in.vx = 6;
        CK(s.tick(in, .033f) == 0);
        in.wheels_down = true;
        for (int i = 0; i < 30; ++i) s.tick(in, .033f);
        CK(s.now.drag > 1.8f);
        in.known = false;
        for (int i = 0; i < 90; ++i) s.tick(in, .033f);
        CK(s.now.drag < .01f && s.now.push > .99f);
        in.vx = NAN;
        CK(s.tick(in, .033f) == 0);
    }
    for (float fps : {30.f, 144.f}) {  // standing on sand, then thrown at 8 m/s: braked, not stopped dead
        Slow s;
        In in;
        in.wheels_down = in.known = true, in.kind = Kind::sand;
        float v = 0;
        for (int i = 0; i < 20; ++i) in.vx = v, v += s.tick(in, 1 / fps);
        v = 8;
        for (float t = 0; t < .139f; t += 1 / fps) in.vx = v, v += s.tick(in, 1 / fps);
        CK(v > 8 * .6f && v < 7);
        for (float t = 0; t < 2; t += 1 / fps) in.vx = v, v += s.tick(in, 1 / fps);
        CK(v < 1);
    }
    {  // cobbles on Strong: a little less slow than they were (1.6)
        const Ride was = roll(Kind::rough, 8.5f, false, 8, 60, 1.6f, 2), is = roll(Kind::rough, 8.5f, false, 8, 60, 1.6f, 2, hold_level(3, Kind::rough));
        std::printf("cobbles on Strong: %.2f m/s (was %.2f)\n", is.end, was.end);
        CK(std::fabs(was.end - 3.125f) < .2f && std::fabs(is.end - 4) < .2f);
        for (int l = 0; l < 4; ++l) for (int k = 0; k < kKinds; ++k) CK(hold_level(l, static_cast<Kind>(k)) == kLevels[l] || (l == 3 && k == int(Kind::rough)));
        CK(bite(id_of("ROAD_COBBLESTONE")) > 0 && bite(id_of("PATH_GRAVEL")) > bite(id_of("PATH_BRICK")) && bite(id_of("TERRAIN_DIRT_COMPACT")) > 0);
        CK(!bite(id_of("ROAD_TARMAC")) && !bite(id_of("WOOD_PIER")) && !bite(id_of("TERRAIN_GRASS_LUSH")) && !bite(id_of("TERRAIN_SAND_LOOSE")) && !bite(kUnknown));
    }
    {  // rolling down a grass hill is not a push
        Slow a, b;
        In in;
        in.known = in.wheels_down = true, in.kind = Kind::grass;
        float va = 5, vb = 5;
        for (int i = 0; i < 60; ++i) {
            const float dt = 1 / 30.f, sn = .2f;
            va += kGravity * sn * dt, vb += kGravity * sn * dt;
            in.vx = va * std::sqrt(1 - sn * sn), in.vz = -va * sn, in.pushing = true, va += a.tick(in, dt);
            in.vx = vb * std::sqrt(1 - sn * sn), in.vz = -vb * sn, in.pushing = false, vb += b.tick(in, dt);
        }
        CK(std::fabs(va - vb) < .2f);
        std::printf("down a grass hill: %.2f with the button, %.2f without\n", va, vb);
    }
    std::printf(bad ? "%d FAILED\n" : "ok\n", bad);
    return bad != 0;
}
