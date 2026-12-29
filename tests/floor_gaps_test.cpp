#include "../src/floor_gaps.hpp"
#include <chrono>
#include <cstdio>
static int bad = 0, good = 0;
#define CK(x) ((x) ? (void)++good : (void)(++bad, std::printf("FAIL %d: %s\n", __LINE__, #x)))
using V = std::vector<SvHostTri>;
static void quad(V& v, float x0, float y0, float x1, float y1, float z) {
    v.push_back({{x0, y0, z}, {x1, y0, z}, {x1, y1, z}, 0});
    v.push_back({{x0, y0, z}, {x1, y1, z}, {x0, y1, z}, 0});
}
static bool floor_at(const V& v, float x, float y, float z) {
    float h;
    for (auto& t : v) if (gaps::height(t, x, y, h) && std::fabs(h - z) < 0.3f) return true;
    return false;
}
int main() {
    // the log's place: road at 5.9 up to x -1505.3, river bed at -1.7 below, Leonida's ground 5.9 all along
    const float X = -1505.3f, Y = 484;
    V world, ground;
    quad(world, X - 40, Y - 20, X, Y + 20, 5.9f);
    quad(world, X - 60, Y - 60, X + 60, Y + 60, -1.7f);
    for (int i = 0; i < 48; ++i) for (int j = 0; j < 48; ++j) quad(ground, -1514.5f + i * .5f, Y - 12 + j * .5f, -1514 + i * .5f, Y - 11.5f + j * .5f, 5.88f);
    CK(!floor_at(world, -1501.6f, 483.5f, 5.9f));
    const size_t before = world.size();
    const uint32_t n = gaps::fill(world, ground);
    CK(n == world.size() - before && n > 2500 && n < 3200);
    for (float x = -1514.4f; x < -1490.6f; x += 0.07f) for (float y = 473; y < 495; y += 1.3f) if (!floor_at(world, x, y, 5.9f)) { CK(!"gap"); x = 0; break; }
    uint32_t over = 0;  // no second floor on the road
    for (size_t i = before; i < world.size(); ++i) over += std::max({world[i].a.x, world[i].b.x, world[i].c.x}) < X - 0.6f;
    CK(over == 0);
    CK(gaps::fill(world, ground) == 0);  // nothing left to fill
    V steep{{{0, 0, 0}, {0.5f, 0, 2}, {0, 0.5f, 0}, 0}}, none;
    CK(gaps::fill(none, steep) == 0 && gaps::fill(none, V{}) == 0);
    {   // a shop: its floor .3 above the map's ground, a street outside level with the map but for a kerb of .15
        V map, gta, w;
        quad(map, -10, -10, 10, 10, 2.0f);
        for (int i = -16; i < 16; ++i) for (int j = -16; j < 16; ++j) quad(gta, i * .5f, j * .5f, i * .5f + .5f, j * .5f + .5f, i < 0 ? 2.3f : 2.15f);
        const auto in = [](float x, float, float) { return x < 0; };
        V a = map, b = map;
        CK(gaps::fill(a, gta) == 0);  // what the mod did before: within a metre is the same floor
        CK(gaps::fill(b, gta, -1, in) == 16 * 32 * 2 && floor_at(b, -3, 1, 2.3f));
        for (size_t i = 2; i < b.size(); ++i) if (b[i].a.x > 0) { CK(!"the street too"); break; }
        // a wall of the shop facing the room (x -6, normal +x), one facing the street, a counter top
        std::vector<uint8_t> k, wk{0, 0, 1};
        w.push_back({{-6, 0, 2}, {-6, 1, 2}, {-6, 1, 7}, 0});
        w.push_back({{.1f, 1, 2}, {.1f, 2, 2}, {.1f, 2, 7}, 0});
        w.push_back({{-3, 0, 3}, {-2, 0, 3}, {-2, .3f, 3}, 0});
        V c;
        CK(gaps::walls_inside(c, k, w, wk, 3.3f, in) == 2 && k.size() == 2 && k[1] == 1 && c[0].a.x == -6);
    }
    V many;  // the size of the real world
    for (int i = 0; i < 288; ++i) for (int j = 0; j < 288; ++j) quad(many, X - 72 + i * .5f, Y - 72 + j * .5f, X - 71.5f + i * .5f, Y - 71.5f + j * .5f, -1.7f);
    const auto t = std::chrono::steady_clock::now();
    const uint32_t m = gaps::fill(many, ground);
    std::printf("%zu triangles: %u filled in %.2f ms\n", many.size(), m, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
    CK(m == ground.size());
    std::printf("%d ok, %d failed\n", good, bad);
    return bad != 0;
}
