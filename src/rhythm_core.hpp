// Pushing in rhythm: a tap of the push button as her pushing foot comes down carries her a step faster, and her stride quickens, so the
// next tap comes sooner. Only a reward: holding the button stays what it is, and any tap during a push leads to the next push, in time
// or not (Skate forgets a tap that comes before the push is over). Pure (tests/rhythm_test.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rhythm {

constexpr int kSteps = 8;
constexpr float kLands = -.03f, kLifts = .01f;     // m, her foot against the deck: the ground is 5 cm below it
constexpr float kEarly = .24f, kLate = .42f;       // s around the landing, at the first step; two thirds of her stride, a little less long as she quickens
constexpr float kTwice = .2f;                      // s: a tap sooner after another is hammering, and so is a third one within a stride
constexpr float kGoes = 1.6f;                      // s after a landing her push still goes on, at most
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

// What a tap in time costs on top of a calm push, a share of her full stamina: more with each step, so the top speed is for a short
// while. About 10 s at the top untrained, twice that with the best cardio (tests/rhythm_test.cpp), from full stamina.
constexpr float kDear = .034f, kFitter = .63f;
inline float cost(int step, float cardio) {
    return kDear * static_cast<float>(step) / kSteps * (1 - kFitter * std::clamp(cardio, 0.0f, 1.0f));
}

struct In {
    bool button = false;   // a push button is down
    bool roll = false;     // all wheels on the ground, nothing else going on
    bool down = false;     // and it is smooth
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
    bool hold = false;  // Skate is to see the button down still: a tap leads to the next push, however short and early it was
    bool tap = false, land = false;
    float late = 9;  // s from the last landing to this tap
};

class Beat {
public:
    int step() const { return step_; }
    // How fast her stride goes at a step: as much faster as the board does, no more. 60 pushes a minute at first, 66 to 74 at the last.
    static float stride(int step, const In& in) {
        return 1 + std::clamp(in.top / in.steady - 1, 0.0f, .5f) * static_cast<float>(step) / kSteps;
    }
    bool going() const { return step_ > 0; }

    Out tick(const In& in, float dt) {
        Out o;
        dt = std::clamp(dt, 0.0f, .1f);
        hold_ -= dt, landed_ += dt, pressed_ += dt;
        for (float& t : taps_) t += dt;
        o.tap = in.button && !was_, o.late = landed_;
        was_ = in.button;
        held_ = in.button ? held_ + dt : 0;
        if (in.button) pressed_ = 0;
        if (!in.roll || !in.fit) return stop(), o;
        const bool counts = in.down;
        if (!counts) pace_ = 1, step_ = 0, given_ = 0, open_ = false;
        const float pace = stride(step_, in), narrow = std::sqrt(pace * std::sqrt(pace)), early = kEarly / narrow, late = kLate / narrow;

        if (o.tap) {
            clean_ = taps_[0] > kTwice && taps_[1] > 1 / pace;
            taps_[1] = taps_[0], taps_[0] = 0;
            if (landed_ < kGoes) hold_ = kHold / pace;
            if (open_ && clean_ && landed_ <= late) hit(in, o);  // just after her foot came down
        }
        const bool low = in.foot && (low_ ? in.height < kLifts : in.height < kLands);
        if (low && !low_ && pressed_ < 1.5f && landed_ > kApart) {  // it comes down
            if (open_) miss();                                      // the one before was never answered
            landed_ = hold_ = 0, open_ = counts, o.land = true;
            if (open_ && clean_ && taps_[0] <= early) hit(in, o);   // the tap came just before
        }
        low_ = low;
        if (open_ && landed_ > late) open_ = false, miss();
        if (landed_ > kGoes || held_ > kHolding) step_ = 0, open_ = false;

        if (given_ > 0 && !step_ && in.button) {          // only holding again: back to the steady pace, softly
            if (in.speed <= in.steady) given_ = 0;
            else o.drag = kEase, given_ = std::max(0.0f, given_ - kEase * dt);
        }
        pace_ = std::max(stride(step_, in), pace_ - kCalm * dt);
        if (pressed_ < 1.2f) o.pace = pace_;
        o.hold = hold_ > 0;
        return o;
    }
    void stop() { pace_ = 1, hold_ = 0, step_ = 0, given_ = 0, landed_ = taps_[0] = taps_[1] = 9, open_ = clean_ = low_ = false; }

private:
    int step_ = 0;
    float pace_ = 1, held_ = 0, hold_ = 0, landed_ = 9, taps_[2] = {9, 9}, pressed_ = 9, given_ = 0;
    bool was_ = false, low_ = false;
    bool open_ = false;     // the last landing still waits for its tap
    bool clean_ = false;    // the last tap was no hammering

    void miss() { step_ = std::max(0, step_ - 1); }
    void hit(const In& in, Out& o) {
        open_ = false, o.hit = true;
        step_ = std::min(step_ + 1, kSteps);
        const float want = in.steady + std::max(0.0f, in.top - in.steady) * static_cast<float>(step_) / kSteps;
        o.add = std::clamp(want - in.speed, 0.0f, kPush);
        given_ += o.add;
        hold_ = kHold / stride(step_, in);
    }
};
}  // namespace rhythm
