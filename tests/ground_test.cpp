// The ground under the board (src/ground_core.hpp): names -> kinds, and how far she rolls on each.
#include "../src/ground_core.hpp"
#include <cstdio>
#include <cstring>
using namespace ground;
static int bad = 0;
#define CK(c) do { if (!(c)) { ++bad; std::printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)

struct Ride { float metres, seconds, end, worst; };
// coasting (or pushing: Skate adds 2.2 m/s over 0.3 s, every 0.9 s, up to 8.5 m/s) on `k`, from v0
static Ride roll(Kind k, float v0, bool push, float for_s, float fps, float strength = 1) {
    Slow s;
    for (float& x : s.strength) x = strength;
    float v = v0, m = 0, t = 0, worst = 0;
    float hist[64] = {};
    int n = 0;
    const float dt = 1 / fps;
    for (; t < for_s && (push || v > .01f); t += dt) {
        const bool stroke = push && std::fmod(t, .9f) < .3f;
        if (stroke && v < 8.5f) v += 2.2f / .3f * dt;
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
    int counts[4] = {}, unknown = 0;
    for (std::string_view n : kSurfaces) {
        CK(from_script(joaat(n)) == n);
        CK(from_tile(tile_key(n)) == id_of(n));  // no two names share a number with another kind
        CK(from_tile(tile_key(n) | (1ull << 40) | (1ull << 28)) == id_of(n));  // flags above it do not matter
        ++counts[static_cast<int>(kind_of(id_of(n)))], unknown += id_of(n) == kUnknown;
    }
    std::printf("%zu names: %d smooth (%d without a sound of their own), %d rough, %d loose, %d grass\n", std::size(kSurfaces),
                counts[0], unknown, counts[1], counts[2], counts[3]);
    const auto k = [](const char* n) { return kind_of(id_of(n)); };
    for (const char* n : {"DEFAULT", "ROAD_TARMAC", "ROAD_TARMAC_OLD", "ROAD_CONCRETE", "PATH_CONCRETE", "PATH_TARMAC", "PATH_PAVING_STONE",
                          "ROAD_CONCRETE_SLABS", "STRUCT_CONCRETE", "STRUCT_MARBLE", "STRUCT_STONE", "METAL_SOLID_GENERIC", "WOOD_PLYWOOD", "METAL_TREAD_PLATE",
                          "ROAD_REFLECTOR", "OBJ_CONCRETE_SPEEDBUMP", "TERRAIN_CONCRETE_MINI_GOLF", "ROAD_METAL_MANHOLE_COVER", "INT_TILE_CERAMIC"})
        if (k(n) != Kind::smooth) ++bad, std::printf("FAIL %s is not smooth\n", n);
    for (const char* n : {"ROAD_COBBLESTONE", "ROAD_BRICK", "PATH_BRICK", "METAL_GRATING", "WOOD_PIER", "WOOD_DECKING", "TERRAIN_ROCK_HARD", "ROAD_TARMAC_RUMBLE_STRIP", "ROAD_DAMAGE"})
        if (k(n) != Kind::rough) ++bad, std::printf("FAIL %s is not rough\n", n);
    for (const char* n : {"TERRAIN_DIRT_COMPACT", "TERRAIN_GRAVEL_SMALL", "PATH_GRAVEL", "TERRAIN_SAND_LOOSE", "DEFORM_SAND_DRY", "ROAD_DIRT_TRACK",
                          "TERRAIN_MIXED_DIRT_GRASS", "TERRAIN_WOODCHIPS", "TERRAIN_MUD_HARD", "TERRAIN_GRASS_GOLF_GREEN", "RAILROAD_GRAVEL", "TERRAIN_SOIL"})
        if (k(n) != Kind::loose) ++bad, std::printf("FAIL %s is not loose\n", n);
    for (const char* n : {"TERRAIN_GRASS_SHORT", "TERRAIN_GRASS_LUSH", "TRACK_GRASS_DEAD", "STUNT_GRASS_LONG", "TERRAIN_MUD_SOFT", "TERRAIN_MARSH", "VEG_FLOWER_BED"})
        if (k(n) != Kind::grass) ++bad, std::printf("FAIL %s is not grass\n", n);

    for (float fps : {30.f, 60.f, 144.f}) {
        const Ride g6 = roll(Kind::grass, 6, false, 60, fps), g12 = roll(Kind::grass, 12, false, 60, fps), l6 = roll(Kind::loose, 6, false, 60, fps),
                   r6 = roll(Kind::rough, 6, false, 5, fps), s6 = roll(Kind::smooth, 6, false, 5, fps);
        const Ride gp = roll(Kind::grass, 0, true, 20, fps), lp = roll(Kind::loose, 0, true, 20, fps), rp = roll(Kind::rough, 0, true, 20, fps);
        std::printf("%3.0f fps: from 6 m/s grass stops in %.1f m / %.1f s (from 12: %.1f m), loose in %.1f m / %.1f s, rough %.1f m/s left after 5 s | pushing: grass %.1f m in 20 s, loose %.1f, rough %.1f m/s\n",
                    fps, g6.metres, g6.seconds, g12.metres, l6.metres, l6.seconds, r6.end, gp.metres, lp.end, rp.end);
        CK(g6.metres > 2.5f && g6.metres < 6 && g12.metres < 14);
        CK(l6.metres > 9 && l6.metres < 22);
        CK(r6.end > 3.5f && r6.end < 5.5f && s6.end == 6);
        CK(lp.end > 2 && lp.end < 7.5f && gp.metres > 3 && gp.metres < 40 && rp.end > 7);
        CK(g12.worst < .4f && g6.worst < .4f && roll(Kind::grass, 25, false, 60, fps).worst < .4f);  // never "stopped dead" (0.55)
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
    {  // rolling down a dirt hill is not a push
        Slow a, b;
        In in;
        in.known = in.wheels_down = true, in.kind = Kind::loose;
        float va = 5, vb = 5;
        for (int i = 0; i < 60; ++i) {
            const float dt = 1 / 30.f, sn = .2f;
            va += kGravity * sn * dt, vb += kGravity * sn * dt;
            in.vx = va * std::sqrt(1 - sn * sn), in.vz = -va * sn, in.pushing = true, va += a.tick(in, dt);
            in.vx = vb * std::sqrt(1 - sn * sn), in.vz = -vb * sn, in.pushing = false, vb += b.tick(in, dt);
        }
        CK(std::fabs(va - vb) < .2f);
        std::printf("down a dirt hill: %.2f with the button, %.2f without\n", va, vb);
    }
    std::printf(bad ? "%d FAILED\n" : "ok\n", bad);
    return bad != 0;
}
