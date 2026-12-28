#include "../src/step_off_core.hpp"

#include <cstdio>

using namespace step_off;
static int fails;
#define CK(x) do { const bool ok_ = (x); std::printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); fails += !ok_; } while (0)

// Skate made up: a press while the wheels are down starts a dismount of `takes` ms (`deaf` presses are ignored).
struct Run { int presses = 0; uint64_t stopped = 0; bool y_when_standing = false; };
static Run run(uint64_t land_at, uint64_t takes, int deaf = 0) {
    Exit e;
    Run r;
    uint64_t off_at = 0;
    bool y = false;
    e.begin(1000);
    for (uint64_t t = 1000; t < 12000; t += 33) {
        const bool standing = off_at && t >= off_at;
        const Do d = e.tick({standing, !standing && !off_at && t >= land_at}, t);
        if (d == Do::stop) { r.stopped = t - 1000; break; }
        const bool now_y = d == Do::press;
        if (now_y && !y) {
            ++r.presses;
            r.y_when_standing |= standing;
            if (deaf-- <= 0 && t >= land_at) off_at = t + takes;
        }
        y = now_y;
    }
    return r;
}

int main() {
    Exit idle;
    CK(idle.tick({true, true}, 5) == Do::nothing);
    Run r = run(0, 900);
    CK(r.presses == 1 && r.stopped >= 1150 && r.stopped < 1300 && !r.y_when_standing);
    r = run(3000, 900);  // asked for in the air: steps off after landing
    CK(r.presses == 1 && r.stopped > 2900 && r.stopped < 3400);
    r = run(0, 900, 1);  // the first press was not taken
    CK(r.presses == 2 && r.stopped < 2600);
    r = run(99999, 900);  // never lands: stops anyway
    CK(r.presses == 0 && r.stopped >= 6000 && r.stopped < 6100);
    r = run(0, 99999);  // the dismount never finishes: stops anyway
    CK(r.stopped >= 6000 && r.stopped < 6100);
    Exit e;
    e.begin(10);
    e.cancel();
    CK(e.tick({}, 20) == Do::nothing);
    std::printf("failures %d\n", fails);
    return fails;
}
