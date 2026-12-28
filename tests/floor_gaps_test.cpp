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
    V many;  // the size of the real world
    for (int i = 0; i < 288; ++i) for (int j = 0; j < 288; ++j) quad(many, X - 72 + i * .5f, Y - 72 + j * .5f, X - 71.5f + i * .5f, Y - 71.5f + j * .5f, -1.7f);
    const auto t = std::chrono::steady_clock::now();
    const uint32_t m = gaps::fill(many, ground);
    std::printf("%zu triangles: %u filled in %.2f ms\n", many.size(), m, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
    CK(m == ground.size());
    std::printf("%d ok, %d failed\n", good, bad);
    return bad != 0;
}
