#include "../src/gains_core.hpp"
#include <cstdio>
static int bad = 0, good = 0;
#define CK(x) ((x) ? (void)++good : (void)(++bad, std::printf("FAIL %d: %s\n", __LINE__, #x)))
using namespace gains;
static bool is(float a, float b) { return std::fabs(a - b) < 1e-4f; }
int main() {
    Day d;
    for (int i = 0; i < 500; ++i) d.add(push, 1, 4);
    CK(is(d.owed[thighs], .06f) && is(d.owed[butt], .05f) && is(d.owed[calves], .05f) && d.owed[gains::abs] == 0);  // never past the row
    for (int i = 0; i < 50; ++i) d.add(landing, 1, 4), d.add(invert, 1, 4);
    for (int i = 0; i < 9000; ++i) d.rode(.1f, 4);
    CK(is(d.owed[thighs], .1f) && is(d.owed[butt], .08f) && is(d.owed[calves], .1f) && is(d.owed[shoulders], .1f) && is(d.owed[triceps], .08f));
    CK(is(d.owed[forearms], .05f) && is(d.owed[gains::abs], .05f) && is(d.owed[obliques], .05f) && d.cardio);  // the plan's last row
    CK(event("lucia", d).ends_with("},\"cardio\":true}") && !d.any && d.owed[thighs] == 0);
    d.add(push, 3, 4);
    CK(!d.any);  // the day is full
    d.add(push, 3, 5);
    CK(event("jason", d) == "{\"source\":\"skate\",\"who\":\"jason\",\"muscles\":{\"thighs\":0.0006000,\"butt\":0.0005000,\"calves\":0.0005000},\"cardio\":false}");
    d.add(push, 1, -1), d.add(push, NAN, 5);
    CK(!d.any);
    for (int i = 0; i < 7000; ++i) d.rode(.1f, 5);
    CK(d.cardio);
    d.cardio = false;
    for (int i = 0; i < 7000; ++i) d.rode(.1f, 5);
    CK(!d.cardio);  // once a day

    Moves m;
    auto run = [&](std::initializer_list<std::array<float, 3>> parts) {  // state, seconds, height at its end
        Moves::Out all;
        float z = 0;
        for (auto& p : parts) {
            const int n = static_cast<int>(p[1] / .02f + .5f);
            const float from = z;
            for (int i = 1; i <= n; ++i) { z = from + (p[2] - from) * i / n; const auto o = m.tick(true, static_cast<uint32_t>(p[0]), z, .02f); all.landings += o.landings, all.inverts += o.inverts; }
        }
        return all;
    };
    auto o = run({{100, 1, 0}, {200, .3f, .5f}, {200, .3f, 0}, {100, 1, 0}});
    CK(o.landings == 1 && o.inverts == 0);
    o = run({{200, .1f, .1f}, {100, 1, 0}});
    CK(o.landings == 0);  // a kerb
    o = run({{201, .4f, .5f}, {201, .8f, -3}, {100, 1, -3}});
    CK(o.landings == 3);
    o = run({{200, .4f, .5f}, {401, 2, .5f}, {200, .4f, 0}, {100, 1, 0}});
    CK(o.landings == 1);  // on and off a rail is one landing
    o = run({{200, .4f, 1}, {600, 1, 1}, {201, .4f, 0}, {100, 1, 0}});
    CK(o.inverts == 1 && o.landings == 0);
    o = run({{200, .4f, 1}, {600, 1, 1}, {300, .4f, 0}, {100, 1, 0}});
    CK(o.inverts == 0 && o.landings == 0);  // fell
    o = run({{200, .5f, 1}});
    m.tick(false, 200, 0, .02f);
    CK(m.tick(true, 100, 0, .02f).landings == 0);
    std::printf("%d ok, %d failed\n", good, bad);
    return bad != 0;
}
