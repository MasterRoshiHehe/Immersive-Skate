// The board goes away by itself when she draws a weapon or a mission starts (never because she is wanted). The pure
// part: when to ask for it. Tested in tests/skating_fits_test.cpp.
#pragma once
#include <cstdint>

namespace stow {

constexpr uint32_t kUnarmed = 0x5595784Fu;
enum class Why { none, weapon, mission };

struct In {
    bool board_out = false;   // skating, or a fall that ends back on the board
    bool weapon_ok = false;   // riding or standing: not during a fall, gun mode or while Leonida's wheel is still open
    uint32_t weapon = 0;      // what she holds; 0 or kUnarmed = nothing
    int mission = -1;         // 1 running, 0 not, -1 not known
};

struct Watch {
    static constexpr uint64_t kSettleMs = 1500, kDrawnMs = 200, kMissionMs = 500, kInsistMs = 2500;
    uint64_t out_since = 0, weapon_since = 0, mission_since = 0, asked = 0;
    uint32_t held = 0, candidate = 0;
    bool have_held = false, mission_was = false, mission_known = false;
    Why asked_why = Why::none;

    // Returns why the board should go now. Asks a second time when it is still out after kInsistMs (the first ask lets
    // her step off, the second one doesn't wait).
    Why tick(const In& in, uint64_t now) {
        bool started = false;
        if (in.mission >= 0) {
            const bool on = in.mission == 1;
            if (!mission_known) mission_known = true, mission_was = on;  // already in one at load: nothing started
            if (on == mission_was) mission_since = 0;
            else if (!mission_since) mission_since = now ? now : 1;
            else if (now - mission_since >= kMissionMs) mission_was = on, mission_since = 0, started = on;
        }
        if (!in.board_out) {
            out_since = 0, have_held = false, candidate = 0, asked = 0;
            return Why::none;
        }
        if (!out_since) out_since = now ? now : 1;
        if (asked) {
            if (now - asked < kInsistMs) return Why::none;
            asked = now;
            return asked_why;
        }
        if (started) return ask(Why::mission, now);
        if (!in.weapon_ok || now - out_since < kSettleMs) {
            have_held = false, candidate = 0;  // what she holds afterwards is where she starts from
            return Why::none;
        }
        const uint32_t w = in.weapon == kUnarmed ? 0 : in.weapon;
        if (!have_held) have_held = true, held = w;
        if (w == held) candidate = 0;
        else if (w == 0) held = 0, candidate = 0;  // put away
        else if (w != candidate) candidate = w, weapon_since = now;
        else if (now - weapon_since >= kDrawnMs) {
            held = w, candidate = 0;
            return ask(Why::weapon, now);
        }
        return Why::none;
    }

private:
    Why ask(Why w, uint64_t now) {
        asked = now ? now : 1;
        return asked_why = w;
    }
};

}  // namespace stow
