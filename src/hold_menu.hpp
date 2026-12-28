// Leonida's own hold menus over the ride: a D-pad direction held (phone shortcut, partner, player, quick navigation) or LB
// (the wheel). While one is held or still slows the game, the buttons and the right stick are Leonida's; what is still down
// when it closes stays hidden from Skate until it is let go. No Windows, no VISE: tests/hold_menu_test.cpp.
#pragma once

#include <cstdint>

namespace hold_menu {

inline constexpr unsigned long long kHoldMs = 200;  // shorter is a tap, and the ride keeps the pad
inline constexpr int kCentre = 8000;                // the right stick counts as let go inside this

inline constexpr uint16_t kLb = 0x0100, kRb = 0x0200, kDpad = 0x000F, kDown = 0x0002, kBack = 0x0020;  // XInput bits
inline constexpr uint16_t kOurs = kLb | kDpad | kBack;                   // read elsewhere with their own rules

// The game's frame is much shorter than the real one: its slow motion. A hitch never looks like this, its frame is long.
inline bool slowed(float frame, float wall) { return frame > 0 && frame < .02f && frame < .6f * wall; }

struct In {
    bool can = false;  // riding, and nothing else (Skate's menus, the phone, a replay, a bail) has the pad
    bool lb_menu = false;  // LB alone opens the wheel
    uint16_t buttons = 0;
    int lt = 0, rt = 0, rx = 0, ry = 0;
    bool slow = false;
    unsigned long long now = 0;
};

struct Out {
    bool on = false, lb = false;     // Leonida has the pad; it is the LB wheel
    bool wheel = false;              // the wheel is really up (slow motion): LB + D-pad is its own, not the marker's
    bool list = false;               // D-pad down's list: cinematic, first person, markers, camera
    bool opened = false, closed = false;
    uint16_t hide = 0;               // buttons Skate must not see
    bool hide_lt = false, hide_rt = false, hide_stick = false;
};

class Menu {
public:
    Out tick(const In& in) {
        Out o;
        const uint16_t dir = in.buttons & kDpad;
        const bool lb = in.buttons & kLb;
        const uint16_t key = lb ? (in.lb_menu ? kLb : 0) : dir;
        if (!in.can || !key) since_ = 0;
        else if (!since_ || key != key_) since_ = in.now ? in.now : 1;
        const bool held = since_ && in.now - since_ >= kHoldMs;
        key_ = key;
        const bool was = on_;
        on_ = in.can && (held || (was && (in.slow || key)));
        if (on_ && held) lb_ = lb, down_ = dir == kDown;
        o.on = on_, o.lb = on_ && lb_;
        wheel_ = o.lb && (in.slow || wheel_);
        o.wheel = wheel_, o.list = on_ && !lb_ && down_;
        o.opened = on_ && !was, o.closed = was && !on_;
        const bool stick = in.rx > kCentre || in.rx < -kCentre || in.ry > kCentre || in.ry < -kCentre;
        const uint16_t down = in.buttons & ~kOurs;
        if (on_) hide_ = 0xFFFF & ~kOurs, lt_ = rt_ = stick_ = true;
        else hide_ &= down, lt_ = lt_ && in.lt > 30, rt_ = rt_ && in.rt > 30, stick_ = stick_ && stick;
        if (wheel_) dpad_ = kDpad;  // the list reads LB and RB too: with the D-pad they would be the marker's
        else if (o.list) dpad_ = kDpad | kLb | kRb;
        else dpad_ &= in.buttons;
        o.hide = hide_ | dpad_, o.hide_lt = lt_, o.hide_rt = rt_, o.hide_stick = stick_;
        return o;
    }

private:
    bool wheel_ = false, down_ = false;
    bool on_ = false, lb_ = false, lt_ = false, rt_ = false, stick_ = false;
    uint16_t hide_ = 0, dpad_ = 0, key_ = 0;
    unsigned long long since_ = 0;
};

}  // namespace hold_menu
