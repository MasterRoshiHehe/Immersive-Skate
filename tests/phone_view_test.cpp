#include "../src/phone_view.hpp"

#include <cstdio>

static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

int main() {
    using namespace phone_view;
    In i;
    i.out = i.task = i.known = true, i.now = 5000;
    const float head[3] = {100, 200, 5.6f};
    for (int k = 0; k < 3; ++k) i.head[k] = i.cam[k] = head[k];
    i.pitch = -40 * kDeg;                                       // she faces north, looks down
    i.hand[0] = {true, {99.7f, 200, 4.8f}};                     // hangs
    i.hand[1] = {true, {100.05f, 200.3f, 5.35f}};               // holds it
    Seen s = look(i);
    CK(s.hand == 1 && s.fine && s.reach < kReach);
    Watch w;
    for (int n = 0; n < 200; ++n) { i.now += 33; CK(!w.tick(i, look(i))); }

    // her body turned a quarter to the left, the camera still north: chain32
    i.hand[1] = {true, {99.7f, 200.05f, 5.35f}};
    s = look(i);
    CK(s.hand == 1 && !s.fine);
    w = {};
    int took = 0;
    uint64_t t0 = i.now += 33, at_ms = 0;
    for (int n = 0; n < 100; ++n) {
        if (w.tick(i, look(i))) ++took, at_ms = i.now - t0;
        i.now += 33;
    }
    CK(took == 1 && w.ours && at_ms >= kRaiseMs + kMissMs && at_ms < kRaiseMs + kMissMs + 100);
    float at[3], yaw = 0, pitch = 0;
    aim(i, 1, at, yaw, pitch);
    In o = i;
    for (int k = 0; k < 3; ++k) o.cam[k] = at[k];
    o.yaw = yaw, o.pitch = pitch;
    s = look(o);
    CK(s.fine && s.off < .01f && std::hypot(at[0] - head[0], at[1] - head[1], at[2] - head[2]) < .15f);
    i.out = false;
    CK(!w.tick(i, look(i)) && !w.ours);

    i.out = true, i.task = false, w = {};  // put away: Leonida's camera is behind her again already
    for (int n = 0; n < 100; ++n) { i.now += 33; CK(!w.tick(i, look(i))); }
    i.task = true;

    // a glance away is nothing; arms down: no phone to look for; right under her chin
    i.out = true, w = {};
    for (int n = 0; n < 200; ++n) {
        i.now += 33, i.yaw = n % 8 < 4 ? 90 * kDeg : 0;
        CK(!w.tick(i, look(i)));
    }
    i.yaw = 0, i.hand[1] = {true, {100.3f, 200, 4.8f}}, w = {};
    for (int n = 0; n < 200; ++n) { i.now += 33; CK(!w.tick(i, look(i))); }
    i.hand[1] = {true, {100, 200, 5.3f}};
    aim(i, 1, at, yaw, pitch);
    CK(std::isfinite(at[0] + at[1] + at[2] + yaw + pitch) && pitch < -70 * kDeg);
    i.hand[1].known = i.hand[0].known = false;
    CK(look(i).hand < 0 && !w.tick(i, look(i)));
    std::puts(bad ? "phone_view: FAILED" : "phone_view: ok");
    return bad != 0;
}
