#include "../src/cine_core.hpp"

#include <cstdio>
#include <set>

static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

int main() {
    using namespace cine;
    World w;
    w.ground = [](float, float, float, float& g) { return g = 5, true; };
    w.clear = [](const float*, const float*) { return true; };
    const auto sees = [](const View& v, const In& i) {  // she is in the middle, near enough to see
        const float d[3] = {i.at[0] - v.at[0], i.at[1] - v.at[1], i.at[2] + kChest - v.at[2]}, n = std::hypot(d[0], d[1], d[2]), c = std::cos(v.pitch);
        const float dot = (-std::sin(v.yaw) * c * d[0] + std::cos(v.yaw) * c * d[1] + std::sin(v.pitch) * d[2]) / n;
        return dot > .99f && n < 26 && n > .9f && v.at[2] >= 5 + kClear - .001f && v.fov >= 20 && v.fov <= 60;
    };
    In i;
    i.at[2] = 5, i.dt = 1 / 30.f, i.vel[1] = 8;
    Camera c;
    std::set<int> seen;
    uint32_t most = 0;
    for (int n = 0; n < 30 * 60; ++n) {  // a minute down the road, a hop now and then
        i.at[1] += i.vel[1] * i.dt;
        i.at[2] = 5 + std::max(0.f, std::sin(n * .1f)) * .8f;
        const View v = c.tick(i, w);
        if (!sees(v, i)) { ++bad, std::printf("FAIL not seen, shot %s tick %d\n", name(c.shot), n); break; }
        seen.insert(c.shot), most = c.cuts;
    }
    CK(seen.size() == 5 && !seen.count(kOrbit));
    CK(most >= 10 && most <= 25);

    i.vel[1] = 0, i.at[2] = 5;  // stands: around her
    for (int n = 0; n < 60; ++n) CK(sees(c.tick(i, w), i));
    CK(c.shot == kOrbit);
    const View a = c.tick(i, w);
    for (int n = 0; n < 60; ++n) c.tick(i, w);
    const View b = c.tick(i, w);
    CK(std::hypot(a.at[0] - b.at[0], a.at[1] - b.at[1]) > .5f);
    i.vel[1] = 6;
    i.at[1] += .2f, c.tick(i, w);
    CK(c.shot != kOrbit);

    // a wall on her right all along: only shots from the left, and no flicker of cuts
    w.clear = [&](const float*, const float* to) { return to[0] < i.at[0] + .5f; };
    c.reset();
    for (int n = 0; n < 30 * 40; ++n) {
        i.at[1] += i.vel[1] * i.dt;
        CK(c.tick(i, w).at[0] < i.at[0] + .5f);
    }
    CK(c.cuts <= 16);
    // boxed in, no ground known: still a picture, cuts bounded
    w.clear = [](const float*, const float*) { return false; };
    w.ground = [](float, float, float, float&) { return false; };
    c.reset();
    for (int n = 0; n < 300; ++n) {
        i.at[1] += i.vel[1] * i.dt;
        const View v = c.tick(i, w);
        CK(std::isfinite(v.at[0] + v.at[1] + v.at[2] + v.yaw + v.pitch));
    }
    CK(c.shot == kLow && c.cuts <= 9);
    // Leonida's own shot: has her, looks away, too far
    CK(look({0, -5, 1}, 0, 0, {0, 0, 1}).sees && look({0, -5, 1}, 0, 0, {0, 0, 1}).off < .01f);
    CK(look({5, 0, 6}, kPi / 2, -kPi / 4, {0, 0, 1}).off < .01f);
    CK(!look({0, -5, 1}, kPi, 0, {0, 0, 1}).sees && !look({0, -95, 1}, 0, 0, {0, 0, 1}).sees);
    std::puts(bad ? "cine: FAILED" : "cine: ok");
    return bad != 0;
}
