#include "../src/muffle_core.hpp"

#include <cstdio>
#include <algorithm>
#include <vector>

static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

// Level of a tone after the first half second, against what went in.
static float through(float hz, bool worn) {
    muffle::Filter f;
    std::vector<float> b(2 * 48000);
    for (int i = 0; i < 48000; ++i) b[2 * i] = b[2 * i + 1] = std::sin(6.2831853f * hz * i / 48000.0f);
    for (int at = 0; at < 48000; at += 480) f.run(b.data() + 2 * at, 480, worn);
    float top = 0;
    for (int i = 24000; i < 48000; ++i) top = std::fmax(top, std::fmax(std::fabs(b[2 * i]), std::fabs(b[2 * i + 1])));
    return top;
}

int main() {
    CK(through(100, false) > .99f && through(6000, false) > .99f);  // nothing in her ears: untouched
    CK(through(100, true) > .55f && through(100, true) < .61f);     // low: only quieter
    CK(through(6000, true) < .03f);                                 // high: gone
    muffle::Filter f;  // no jump when they go in
    std::vector<float> b(2 * 480, .5f);
    for (int i = 0; i < 20; ++i) std::fill(b.begin(), b.end(), .5f), f.run(b.data(), 480, false);
    std::fill(b.begin(), b.end(), .5f), f.run(b.data(), 480, true);
    float last = .5f, step = 0;
    for (int i = 0; i < 480; ++i) step = std::fmax(step, std::fabs(b[2 * i] - last)), last = b[2 * i];
    CK(step < .001f && b[958] < .5f);
    b[0] = NAN, f.run(b.data(), 480, true);
    CK(std::isfinite(b[958]));
    if (!bad) std::puts("muffle: all passed");
    return bad != 0;
}
