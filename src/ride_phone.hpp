// Her phone while she rides. The phone's own view needs Leonida's camera, so the screen is given to it from the D-pad up press
// on, for as long as the phone is out; the pad only once the phone is there. The phone's task blinks while it comes up
// (2026-12-25: there for one tick, gone the next, then back), so a short gap is not the end of it.
// No Windows, no VISE: tests/ride_phone_test.cpp.
#pragma once

#include <cstdint>

namespace ride_phone {

inline constexpr unsigned long long kComesMs = 1500;    // from the press: this long for the phone to come
inline constexpr unsigned long long kGapMs = 700;       // and this long without it before it counts as away
inline constexpr unsigned long long kStateOnlyMs = 2500;  // its state without its task: trusted this long

struct In {
    bool can = false;    // riding, no menu of ours, no gun
    bool press = false;  // D-pad up is down and is Leonida's
    bool task = false;   // the game: her phone task runs
    bool state = false;  // the game: her phone is in some state
    unsigned long long now = 0;
};
struct Out {
    bool out = false;     // the pad is Leonida's
    bool camera = false;  // the screen is Leonida's
};

class Phone {
public:
    Out tick(const In& in) {
        if (!in.can) {
            until_ = seen_ = task_ = 0, out_ = false;
            return {};
        }
        if (in.press) until_ = in.now + kComesMs;
        if (out_ || in.now < until_) {
            if (in.task) task_ = in.now;
            if (in.task || (in.state && in.now - (task_ ? task_ : until_ - kComesMs) < kStateOnlyMs)) seen_ = in.now, out_ = true;
        }
        if (out_ && in.now - seen_ >= kGapMs) out_ = false, until_ = task_ = 0;
        return {out_, out_ || in.now < until_};
    }

private:
    bool out_ = false;
    unsigned long long until_ = 0, seen_ = 0, task_ = 0;
};

}  // namespace ride_phone
