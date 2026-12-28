#include "../src/phone_view.hpp"

#include <cstdio>

static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

int main() {
    using namespace phone_view;
    // chain34 in the game: 5627 of its log, her on the board with Leonida's body
    In i;
    i.out = i.task = i.known = true, i.now = 5000;
    const float head[3] = {1666.49f, 1774.58f, 3.71f}, cam[3] = {.27f, .32f, .08f}, left[3] = {.01f, -.26f, -.72f}, right[3] = {-.28f, .12f, -.07f};
    for (int k = 0; k < 3; ++k) i.head[k] = head[k], i.cam[k] = head[k] + cam[k], i.hand[0].at[k] = head[k] + left[k], i.hand[1].at[k] = head[k] + right[k];
    i.hand[0].known = i.hand[1].known = true;
    i.yaw = 112.8f * kDeg, i.pitch = -16 * kDeg, i.fov = 22, i.heading = 111.2f * kDeg;
    Seen s = look(i);
    CK(s.hand == 1 && s.fine && s.reach < kReach);
    Watch w;
    for (int n = 0; n < 200; ++n) { i.now += 33; CK(!w.tick(i, look(i))); }
    // ours goes to the same place
    const View v = aim(i, 1, 0);
    CK(std::fabs(v.yaw - i.yaw) < .02f && v.fov == kFov);
    CK(std::hypot(v.at[0] - i.cam[0], v.at[1] - i.cam[1], v.at[2] - i.cam[2]) < .11f);

    // the hand 10 cm lower: gone through a long lens, still there for a wide one
    In low = i;
    low.hand[1].at[2] -= .1f;
    CK(!look(low).fine);
    low.fov = 60;
    CK(look(low).fine);

    // Leonida's camera misses it: ours, once, and the hand is where it belongs
    low.fov = 22, w = {};
    int took = 0;
    uint64_t t0 = low.now += 33, at_ms = 0;
    for (int n = 0; n < 100; ++n) {
        if (w.tick(low, look(low))) ++took, at_ms = low.now - t0;
        low.now += 33;
    }
    CK(took == 1 && w.ours && at_ms >= kRaiseMs + kMissMs && at_ms < kRaiseMs + kMissMs + 100);
    for (const float turn : {0.0f, 1.1f, -.6f}) {
        In o = low;
        o.turn = turn;
        const View m = aim(o, 1, 19);
        for (int k = 0; k < 3; ++k) o.cam[k] = m.at[k];
        o.yaw = m.yaw, o.pitch = m.pitch, o.fov = m.fov;
        s = look(o);
        CK(s.fine && s.off < .01f && m.fov == 19 && std::fabs(s.dist - std::hypot(kAhead, kRight)) < .001f);
    }
    low.task = false, w.tick(low, look(low)), low.out = false;
    CK(!w.tick(low, look(low)) && !w.ours && w.lost == 0);
    // the next time it comes sooner
    low.out = low.task = true, t0 = low.now, took = 0;
    for (int n = 0; n < 60 && !took; ++n) {
        low.now += 33;
        if (w.tick(low, look(low))) ++took, at_ms = low.now - t0;
    }
    CK(took == 1 && at_ms < kRaiseKnownMs + kMissMs + 100);
    // twice the phone went away right after it: never again
    for (int round = 0; round < 2; ++round) {
        for (int n = 0; n < 60 && !w.ours; ++n) low.now += 33, low.out = low.task = true, w.tick(low, look(low));
        CK(w.ours);
        low.now += 200, low.task = false, w.tick(low, look(low)), low.out = false, w.tick(low, look(low));
    }
    CK(w.lost == 2);
    low.out = low.task = true;
    for (int n = 0; n < 200; ++n) { low.now += 33; CK(!w.tick(low, look(low))); }

    i.task = false, i.yaw = 0, w = {};  // put away: Leonida's camera is behind her again already
    for (int n = 0; n < 100; ++n) { i.now += 33; CK(!w.tick(i, look(i))); }
    i.task = true;
    w = {};  // a glance away is nothing
    for (int n = 0; n < 200; ++n) {
        i.now += 33, i.yaw = (n % 8 < 4 ? 20 : 112.8f) * kDeg;
        CK(!w.tick(i, look(i)));
    }
    i.yaw = 0, i.hand[1].at[2] -= .6f, w = {};  // arms down: no phone to look for
    for (int n = 0; n < 200; ++n) { i.now += 33; CK(!w.tick(i, look(i))); }
    i.hand[1].known = i.hand[0].known = false;
    CK(look(i).hand < 0 && !w.tick(i, look(i)));
    std::puts(bad ? "phone_view: FAILED" : "phone_view: ok");
    return bad != 0;
}
