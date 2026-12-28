// Stop skating from the board: press Skate's own dismount (Y / Triangle) first, stop once she stands with the board in
// hand. The pure part, tested in tests/step_off_test.cpp.
#pragma once
#include <cstdint>

namespace step_off {

struct View {
    bool standing = false;  // off the board, board in hand
    bool wheels_down = false;  // riding on the ground: Skate takes the dismount here
};
enum class Do { nothing, wait, press, stop };  // wait / press: the pad is ours (press = Y down)

struct Exit {
    static constexpr uint64_t kPressMs = 120, kRetryMs = 1200, kSettleMs = 250, kGiveUpMs = 6000;
    bool on = false;
    uint64_t since = 0, pressed = 0, stood = 0;

    void begin(uint64_t now) { *this = {true, now, 0, 0}; }
    void cancel() { *this = {}; }

    Do tick(const View& v, uint64_t now) {
        if (!on) return Do::nothing;
        if (!v.standing) stood = 0;
        else if (!stood) stood = now;
        if ((stood && now - stood >= kSettleMs) || now - since >= kGiveUpMs) {
            cancel();
            return Do::stop;
        }
        if (pressed && now - pressed < kPressMs) return Do::press;
        // in the air, on a rail or in a fall: wait for the ground; not taken: once more
        if (v.wheels_down && !v.standing && (!pressed || now - pressed >= kRetryMs)) {
            pressed = now;
            return Do::press;
        }
        return Do::wait;
    }
};

}  // namespace step_off
