// Pushing in rhythm: a tap of the push button as her pushing foot comes down carries her a step faster, and her stride quickens, so the
// next tap comes sooner. Only a reward: holding the button and tapping anyhow stay exactly what they are. Pure (tests/rhythm_test.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rhythm {

constexpr int kSteps = 8;
constexpr float kPacePerStep = .09f;               // her stride: 60 pushes a minute at first, about 100 at the last step
constexpr float kLands = -.03f, kLifts = .01f;     // m, her foot against the deck: the ground is 5 cm below it
constexpr float kEarly = .16f, kLate = .25f;       // s around the landing, at the first step; a little shorter as she quickens
constexpr float kPush = .55f;                      // m/s a tap in time gives at most
constexpr float kHold = 1.4f;                      // s at the first step: longer than from one landing to the next
constexpr float kEase = .5f;                       // m/s2, how the extra speed goes once the rhythm is over and she only holds
constexpr float kApart = .3f;                      // s: a foot that comes down again sooner only shifted its weight
constexpr float kHolding = 1.1f;                   // s the button stays down before it is plain holding again, not a slow tap
constexpr float kCalm = .5f;                       // 1/s, how fast her stride calms down
constexpr float kMph = .44704f;

// The fastest she gets in rhythm, m/s. cardio and strength 0..1 of the game's own training: about 21 mph untrained, 23 with the best
// cardio, 25 only with that and at least half the strength.
inline float top(float cardio, float strength) {
    const float c = std::clamp(cardio, 0.0f, 1.0f), s = std::clamp(strength * 2, 0.0f, 1.0f);
    return (21 + 2 * c + 2 * c * s) * kMph;
}

struct In {
    bool button = false;   // a push button is down
    bool down = false;     // all wheels on smooth, about flat ground, nothing else going on
    bool fit = true;       // enough stamina left
    bool foot = false;     // `height` is known
    float height = 0;      // of the lower foot against the deck
    float speed = 0;       // m/s
    float steady = 8.55f;  // what holding the button comes to
    float top = 9.4f;
};
struct Out {
    float pace = 1;  // how fast her stride goes
    float add = 0;   // m/s along her way, now
    float drag = 0;  // m/s2, back to the steady pace
    bool hit = false;
    bool hold = false;  // Skate is to see the button down still: a tap in time leads to the next push, however short it was
};

class Beat {
public:
    int step() const { return step_; }
    bool going() const { return step_ > 0; }

    Out tick(const In& in, float dt) {
        Out o;
        dt = std::clamp(dt, 0.0f, .1f);
        hold_ -= dt, landed_ += dt, tapped_ += dt, pressed_ += dt;
        const bool tap = in.button && !was_;
        was_ = in.button;
        held_ = in.button ? held_ + dt : 0;
        if (in.button) pressed_ = 0;
        if (!in.down || !in.fit) return stop(), o;
        const float pace = 1 + kPacePerStep * static_cast<float>(step_), easy = std::sqrt(pace), early = kEarly / easy, late = kLate / easy;

        if (tap) {
            if (open_ && landed_ <= late) hit(in, o);     // just after her foot came down
            else if (landed_ < 2) stray_ = tapped_ < 2 && waiting_, waiting_ = true, tapped_ = 0;
        }
        const bool low = in.foot && (low_ ? in.height < kLifts : in.height < kLands);
        if (low && !low_ && pressed_ < 1.2f && landed_ > kApart) {  // it comes down
            const bool ready = waiting_ && !stray_ && tapped_ <= early;
            const bool off = waiting_ && !ready;
            if (open_) miss();                            // the one before was never answered
            waiting_ = stray_ = false, landed_ = hold_ = 0, open_ = !off;
            if (ready) hit(in, o);
            else if (off) miss();                         // taps all over the place are no rhythm
        }
        low_ = low;
        if (open_ && landed_ > late) open_ = false, miss();
        if (landed_ > 1.6f || held_ > kHolding) step_ = 0, open_ = false;

        if (given_ > 0 && !step_ && in.button) {          // only holding again: back to the steady pace, softly
            if (in.speed <= in.steady) given_ = 0;
            else o.drag = kEase, given_ = std::max(0.0f, given_ - kEase * dt);
        }
        pace_ = std::max(1 + kPacePerStep * static_cast<float>(step_), pace_ - kCalm * dt);
        if (pressed_ < 1.2f) o.pace = pace_;
        o.hold = hold_ > 0;
        return o;
    }
    void stop() { pace_ = 1, hold_ = 0, step_ = 0, given_ = 0, landed_ = tapped_ = 9, open_ = waiting_ = stray_ = low_ = false; }

private:
    int step_ = 0;
    float pace_ = 1, held_ = 0, hold_ = 0, landed_ = 9, tapped_ = 9, pressed_ = 9, given_ = 0;
    bool was_ = false, low_ = false;
    bool open_ = false;     // the last landing still waits for its tap
    bool waiting_ = false;  // a tap came before the landing it may belong to
    bool stray_ = false;    // more than one

    void miss() { step_ = std::max(0, step_ - 1); }
    void hit(const In& in, Out& o) {
        open_ = false, o.hit = true;
        step_ = std::min(step_ + 1, kSteps);
        const float want = in.steady + std::max(0.0f, in.top - in.steady) * static_cast<float>(step_) / kSteps;
        o.add = std::clamp(want - in.speed, 0.0f, kPush);
        given_ += o.add;
        hold_ = kHold / (1 + kPacePerStep * static_cast<float>(step_));
    }
};
}  // namespace rhythm
