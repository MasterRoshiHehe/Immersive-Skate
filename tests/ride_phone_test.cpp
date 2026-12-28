#include "../src/ride_phone.hpp"

#include <cstdio>

static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

int main() {
    using namespace ride_phone;
    Phone p;
    In i;
    i.can = true, i.now = 50000;
    auto step = [&](int ms) { i.now += ms; return p.tick(i); };
    i.task = true;  // a phone nobody asked for here (a call): not ours to follow
    Out o = step(33);
    CK(!o.out && !o.camera);
    i.task = false, i.press = true;
    o = step(33);
    CK(!o.out && o.camera);  // the camera first
    i.press = false;
    o = step(200);
    CK(!o.out && o.camera);
    i.task = true;
    o = step(33);
    CK(o.out && o.camera);
    i.task = false;  // chain30's log: away on the very next tick
    o = step(33);
    CK(o.out && o.camera);
    o = step(400);
    CK(o.out);
    i.task = true;
    for (int k = 0; k < 200; ++k) o = step(33);
    CK(o.out && o.camera);
    i.task = false;  // put away
    CK(step(600).out);
    o = step(200);
    CK(!o.out && !o.camera);
    i.press = true, step(33), i.press = false;  // no phone comes: the board's camera again, the pad never left
    for (int k = 0; k < 40; ++k) { o = step(33); CK(!o.out); }
    CK(o.camera);
    o = step(400);
    CK(!o.camera && !o.out);
    i.press = true, step(33), i.press = false, i.state = true;  // a state that never ends does not keep the pad
    CK(step(33).out);
    for (int k = 0; k < 120; ++k) o = step(33);
    CK(!o.out && !o.camera);
    i.state = false, i.press = true, step(33), i.press = false, i.task = true, step(33);
    i.can = false;  // a bail
    o = step(33);
    CK(!o.out && !o.camera);
    i.can = true;
    o = step(33);
    CK(!o.out && !o.camera);
    std::printf(bad ? "%d failed\n" : "ok\n", bad);
    return bad != 0;
}
