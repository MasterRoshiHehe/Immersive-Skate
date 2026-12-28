#include "../src/view_core.hpp"

#include <cstdio>

static int bad = 0;
#define CK(x) do { if (!(x)) std::printf("FAIL %d: %s\n", __LINE__, #x), ++bad; } while (0)
static bool near(float a, float b, float e) { return std::fabs(a - b) < e; }

int main() {
    using namespace view;
    const float dt = 1 / 60.0f;
    {  // turns from the view before the ride to where she rides, and stays level through a spin and a flip of her body
        Look l;
        l.start(1.2f);
        l.tick(0, 6, 0, 0, dt);
        CK(l.yaw < 1.2f && l.yaw > 1.0f);
        for (int i = 0; i < 90; ++i) l.tick(0, 6, 0, i * .2f, dt);
        CK(near(l.yaw, 0, .02f) && near(l.pitch, kDown, .01f));
        for (int i = 0; i < 90; ++i) l.tick(-6, 0, 0, 0, dt);
        CK(near(l.yaw, kPi / 2, .03f));  // Leonida: heading 90 looks along -x
    }
    {  // turning round goes the short way, across the seam, and never faster than the limit
        Look l;
        l.start(3.0f);
        float most = 0;
        for (int i = 0; i < 120; ++i) {
            const float was = l.yaw;
            l.tick(.8f, -6, 0, 0, dt);
            most = std::max(most, std::fabs(wrap(l.yaw - was)));
        }
        CK(near(wrap(l.yaw - std::atan2(-.8f, -6.0f)), 0, .02f) && most < .2f);
        l.start(0);
        l.tick(0, -9, 0, 0, dt);
        CK(std::fabs(l.yaw) <= kMaxTurn * dt + 1e-4f);
    }
    {  // slow: where she faces; downhill: down, but never at her feet; a bad number changes nothing
        Look l;
        l.start(0);
        for (int i = 0; i < 120; ++i) l.tick(.2f, .2f, 0, 1, dt);
        CK(near(l.yaw, 1, .02f));
        for (int i = 0; i < 180; ++i) l.tick(0, 6, -30, 0, dt);
        CK(near(l.pitch, kDown - kSlopeMax, .02f));
        const float y = l.yaw;
        l.tick(NAN, NAN, NAN, NAN, dt);
        CK(l.yaw == y && std::isfinite(l.pitch));
    }
    {  // the eyes: in front of her head, no lag at speed, from the view before the ride in a quarter second
        Eyes e;
        float out[3], up[3] = {0, 0, 1}, last = 0;
        const float from[3] = {.3f, 0, 1.6f};
        for (int i = 0; i < 120; ++i) {
            const float root[3] = {0, i * 12 * dt, 1}, head[3] = {0, root[1], 1.6f};
            e.tick(root, head, up, 0, i ? nullptr : from, dt, out);
            if (!i) CK(near(out[0], .3f, .001f) && near(out[1], 0, .001f));
            if (i > 60) CK(near(out[1] - root[1], kAhead, .005f) && near(out[1] - last, 12 * dt, .002f) && near(out[2], 1.6f + kUp, .005f));
            last = out[1];
        }
        CK(near(out[0], 0, .01f));
        e.reset();
        const float root[3] = {0, 0, 0}, head[3] = {0, 0, .6f}, far_[3] = {0, -5, 2};
        e.tick(root, head, up, 0, far_, dt, out);
        CK(near(out[1], kAhead, .001f));  // the view was behind her: a cut, no flight through her
        for (float yaw = 0; yaw < 6; yaw += .5f) {  // outside her head whichever way she looks
            e.reset();
            e.tick(root, head, up, yaw, nullptr, dt, out);
            CK(std::hypot(out[0] - head[0], out[1] - head[1], out[2] - head[2]) > .12f);
        }
    }
    {  // upside down
        Over o;
        for (int i = 0; i < 3; ++i) CK(!o.tick(-.5f, dt));
        CK(!o.tick(.6f, dt));
        for (int i = 0; i < 10; ++i) o.tick(-.8f, dt);
        CK(o.on);
        for (int i = 0; i < 30; ++i) o.tick(.3f, dt);
        CK(o.on);
        for (int i = 0; i < 12; ++i) o.tick(.9f, dt);
        CK(!o.on);
    }
    {  // rough ground: under a twentieth of a degree
        float most = 0;
        for (int i = 0; i < 3000; ++i) {
            float y = 0, p = 0;
            rattle(1, i * .011f, y, p);
            most = std::max({most, std::fabs(y), std::fabs(p)});
        }
        CK(most > .02f * kDeg && most < .05f * kDeg);
        float y = 1, p = 2;
        rattle(0, 1, y, p);
        CK(y == 1 && p == 2);
    }
    {  // look behind: R3 held, stick at rest
        const float dt = 1 / 60.f;
        const auto hold = [&](Behind& b, unsigned buttons, int x, int y, bool ok, int n) {
            bool on = false;
            for (int i = 0; i < n; ++i) on = b.tick(buttons, x, y, ok, dt);
            return on;
        };
        Behind b;
        CK(!hold(b, 0x80, 0, 0, true, 2) && hold(b, 0x80, 3000, -2000, true, 6));  // within a tenth of a second
        CK(hold(b, 0x80 | 0x1000, 0, 32767, true, 5));                             // tricks and pushes go on meanwhile
        CK(!hold(b, 0, 0, 0, true, 1));
        CK(!hold(b, 0x80, 0, -30000, true, 5) && !hold(b, 0x80, 0, 0, true, 60));  // clicked in a flick: not until the next click
        CK(!hold(b, 0, 0, 0, true, 1) && hold(b, 0x80, 0, 0, true, 10));
        CK(!hold(b, 0x80 | 0x40, 0, 0, true, 1) && !hold(b, 0x80, 0, 0, true, 60));  // L3 + R3 is something else
        for (unsigned other : {0x40u, 0x100u, 0x200u}) {
            hold(b, 0, 0, 0, true, 1);
            CK(!hold(b, 0x80 | other, 0, 0, true, 60));
        }
        hold(b, 0, 0, 0, true, 1);
        CK(!hold(b, 0x80, 0, 0, false, 60) && !hold(b, 0x80, 0, 0, true, 60));  // a menu was up when it was clicked
        float x = 10, y = 4, yaw = 3;
        behind(12, 5, x, y, yaw);
        CK(x == 14 && y == 6 && std::fabs(yaw - (3 - kPi)) < 1e-5f);
    }
    std::printf("view_test: %d failed\n", bad);
    return bad != 0;
}
