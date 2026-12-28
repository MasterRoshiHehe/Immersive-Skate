#include "../src/hold_menu.hpp"

#include <cstdio>

static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

int main() {
    using namespace hold_menu;
    CK(slowed(.0033f, .0315f) && slowed(.0037f, .0358f));                             // from the chain27 log
    CK(!slowed(.0333f, .0333f) && !slowed(.0667f, .28f) && !slowed(.0333f, 10.3f) && !slowed(0, .03f) && !slowed(.0165f, .0167f));

    Menu m;
    In i;
    i.can = i.lb_menu = true, i.now = 1000;
    auto step = [&](int ms) { i.now += ms; return m.tick(i); };
    CK(!step(33).on);
    i.buttons = 8;  // a tap on right: Skate keeps the pad
    CK(!step(33).on);
    Out o = step(150);
    CK(!o.on && !o.hide && !o.hide_stick);
    i.buttons = 0;
    CK(!step(33).closed);

    i.buttons = 8;  // held: Leonida's, all but LB, D-pad and Create hidden
    step(33);
    o = step(200);
    CK(o.on && o.opened && !o.lb && o.hide == static_cast<uint16_t>(~kOurs) && o.hide_lt && o.hide_rt && o.hide_stick);
    CK(!step(33).opened);
    i.slow = true, i.buttons = 0x1000, i.rx = 20000;  // let go of the D-pad, the menu is still up
    CK(step(33).on);
    i.slow = false;  // closed with A and the stick still held: neither may start a trick
    o = step(33);
    CK(!o.on && o.closed && o.hide == 0x1000 && o.hide_stick && !o.hide_lt);
    i.buttons = 0x3000;  // B is new: Skate's
    o = step(33);
    CK(o.hide == 0x1000 && !o.closed);
    i.buttons = 0, i.rx = 0;
    o = step(33);
    CK(!o.hide && !o.hide_stick);
    i.buttons = 0x1000;
    CK(!step(33).hide);

    i.buttons = 1, step(33), i.buttons = 4;  // from one direction to the next: counts anew
    CK(!step(190).on);
    CK(step(200).on);
    i.can = false;  // a bail or the phone takes over
    o = step(33);
    CK(!o.on && o.closed);
    i.can = true, i.buttons = 0, step(33);

    i.buttons = kLb, step(33);
    CK(!step(150).on);
    o = step(100);
    CK(o.on && o.lb);
    i.buttons = kLb | 8;  // the wheel's own D-pad: still the wheel
    CK(step(33).lb);
    i.buttons = 0;
    CK(step(33).closed);
    step(33);
    i.buttons = kLb, step(33), o = step(200);  // the marker's D-pad until the wheel is up, then the wheel's
    CK(o.lb && !o.wheel && !(o.hide & kDpad));
    i.slow = true, i.buttons = kLb | 2, o = step(33);
    CK(o.wheel && (o.hide & kDpad) == kDpad && !(o.hide & kLb));
    i.slow = false, i.buttons = 2, step(33), i.can = false, o = step(33);  // closed, down still held: not a chord later
    CK(!o.wheel && (o.hide & kDpad) == 2);
    i.can = true, i.buttons = 0, o = step(33);
    CK(!o.hide);
    i.buttons = kDown, step(33), o = step(200);  // the camera list; its LB / RB (markers) are not Skate's marker
    CK(o.list && !o.lb && (o.hide & (kLb | kRb | kDown)) == (kLb | kRb | kDown));
    i.slow = true, i.buttons = 0x4000, o = step(33);
    CK(o.list && (o.hide & 0x4000));
    i.slow = false, i.buttons = 0, step(33);
    i.buttons = 8, step(33), o = step(200);
    CK(o.on && !o.list);
    i.buttons = 0, step(33);
    i.lb_menu = false, i.buttons = kLb, step(33);  // the old LB buttons (skate_menu_phone=0)
    CK(!step(500).on);
    i.buttons = 0, i.slow = true;  // slow motion of another kind (focus mode): the pad stays Skate's
    CK(!step(33).on);
    std::printf(bad ? "%d failed\n" : "ok\n", bad);
    return bad != 0;
}
