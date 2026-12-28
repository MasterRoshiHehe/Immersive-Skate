// Pushing in rhythm (rhythm_core.hpp) on a made-up stride: her foot is down for the first quarter of each push.
#include "../src/rhythm_core.hpp"

#include <cstdio>

static int fails;
#define CK(x) do { const bool ok_ = (x); std::printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); fails += !ok_; } while (0)

namespace {
constexpr float kDt = 1.0f / 60;

struct Ride {
    rhythm::Beat beat;
    float speed = 7, phase = .5f, steady = 8.55f, top = rhythm::top(0, 0);
    int hits = 0, landings = 0;
    float added = 0, dragged = 0, fastest = 0;
    bool roll = true, down = true, fit = true, foot = true;

    rhythm::Out tick(bool button) {
        rhythm::In in;
        in.button = button, in.roll = roll, in.down = down, in.fit = fit, in.foot = foot, in.speed = speed, in.steady = steady, in.top = top;
        in.height = phase < .25f ? -.05f : .08f;
        const rhythm::Out o = beat.tick(in, kDt);
        hits += o.hit, added += o.add, dragged += o.drag * kDt;
        speed += o.add - o.drag * kDt;
        fastest = std::max(fastest, speed);
        phase += kDt * o.pace;
        if (phase >= 1) phase -= 1, ++landings;
        return o;
    }
    // Taps of three ticks, `after` ticks behind each landing (before it, below 0), for so many seconds.
    void taps(float seconds, int after) {
        int left = 0, wait = -1, seen = landings;
        for (int i = 0; i < static_cast<int>(seconds / kDt); ++i) {
            rhythm::In now;
            now.steady = steady, now.top = top;
            const float pace = rhythm::Beat::stride(beat.step(), now);
            if (after >= 0 && landings != seen) wait = after;
            if (after < 0 && wait < 0 && left == 0 && phase < 1 && phase + kDt * pace * static_cast<float>(-after) >= 1) wait = 0;
            seen = landings;
            if (wait == 0) left = 3;
            if (wait >= 0) --wait;
            tick(left > 0);
            left = std::max(0, left - 1);
        }
    }
    void hold(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds / kDt); ++i) tick(true);
    }
};
}  // namespace

int main() {
    using namespace rhythm;
    auto near = [](float a, float b) { return std::fabs(a - b) < .05f; };
    CK(near(top(0, 0) / kMph, 21) && near(top(1, 0) / kMph, 23) && near(top(1, .5f) / kMph, 25) && near(top(1, 1) / kMph, 25));
    CK(near(top(0, 1) / kMph, 21));  // strength alone does nothing
    {
        Ride r;  // holding is what it was
        r.hold(20);
        CK(r.hits == 0 && r.added == 0 && r.dragged == 0 && !r.beat.going());
    }
    {
        Ride r;  // just after each landing: up to the top, no faster
        r.taps(20, 4);
        CK(r.hits > 12 && r.beat.step() == kSteps);
        CK(near(r.fastest, r.top));
    }
    {
        Ride r;  // just before it
        r.taps(20, -4);
        CK(r.hits > 12 && r.beat.step() == kSteps && near(r.fastest, r.top));
    }
    {
        Ride r;  // far from it: nothing given, nothing taken
        r.taps(20, 28);
        CK(r.hits == 0 && r.added == 0 && r.dragged == 0);
    }
    {
        Ride r;  // hammering the button is no rhythm
        for (int i = 0; i < 1200; ++i) r.tick(i % 8 < 4);
        CK(r.beat.step() <= 2 && r.fastest < r.steady + .3f);
    }
    {
        Ride r;  // one landing missed: one step back, no speed taken
        r.taps(6, 4);
        const int step = r.beat.step(), seen = r.landings;
        const float was = r.speed, took = r.dragged;
        while (r.landings == seen) r.tick(false);
        for (int i = 0; i < 27; ++i) r.tick(false);
        CK(step > 2 && r.beat.step() == step - 1);
        CK(r.speed == was && r.dragged == took);
    }
    {
        Ride r;  // from the rhythm to holding: back to the steady pace softly, not below it
        r.top = top(1, 1);
        r.taps(20, 4);
        const float was = r.speed;
        r.hold(1.5f);
        CK(was - r.speed < kEase * 1.5f + .01f);
        r.hold(10);
        CK(!r.beat.going() && r.speed <= r.steady && r.speed > r.steady - .02f);
    }
    {
        Ride r;  // tapping alone: the tap that starts a push does not spoil the one at its landing
        r.phase = .7f;
        r.taps(12, 3);
        const int had = r.hits;
        CK(had > 9);
    }
    {
        Ride r;  // a tap in the middle of a push gives nothing, but the next push follows, on rough ground too
        for (const bool smooth : {true, false}) {
            r.beat.stop(), r.down = smooth, r.phase = .7f;
            for (int i = 0; i < 55; ++i) r.tick(i < 3);
            CK(!r.tick(false).hold);
            CK(r.tick(true).hold && r.tick(false).hold);
            const int seen = r.landings;
            while (r.landings == seen) CK(r.tick(false).hold);
            r.tick(false), r.tick(false);
            CK(!r.tick(false).hold && r.hits == 0 && r.added == 0);
        }
    }
    {
        Ride r;  // out of breath: her pushes stay as slow as they are
        r.fit = false, r.phase = .99f;
        for (int i = 0; i < 60; ++i) CK(!r.tick(i % 20 < 3).hold);
    }
    {
        Ride r;  // rough ground, the air or no breath end it at once
        r.taps(8, 4);
        CK(r.beat.going());
        r.fit = false;
        const rhythm::Out o = r.tick(true);
        CK(!r.beat.going() && o.pace == 1 && o.add == 0 && !o.hold);
        r.fit = true, r.down = false;
        const float was = r.added;
        r.taps(5, 4);
        CK(r.added == was);
    }
    {
        Ride r;  // her feet are not known: nothing
        r.foot = false;
        r.taps(8, 4);
        CK(r.hits == 0 && r.added == 0);
    }
    {
        Ride r;  // no push when the button was never touched
        for (int i = 0; i < 600; ++i) if (r.tick(false).hold) ++fails;
        CK(r.hits == 0);
    }
    for (const float cardio : {0.0f, 1.0f}) {  // how long she keeps the top up: a calm push (1.2 %) and the rest per tap, a quarter left ends it
        Ride r;
        r.top = top(cardio, cardio);
        float have = 1, full = 0, all = 0;
        for (int i = 0, seen = 0, left = 0; have >= .25f && i < 60 * 120; ++i) {
            if (r.landings != seen) seen = r.landings, left = 3;
            if (r.tick(left-- > 0).hit) have -= .012f + cost(r.beat.step(), cardio);
            all += r.beat.going() ? kDt : 0, full += r.beat.step() == kSteps ? kDt : 0;
        }
        std::printf("cardio %.0f: %.1f s in rhythm, %.1f s of it at the top\n", cardio, all, full);
        CK(cardio > 0 ? full > 17 && full < 23 : full > 8 && full < 12);
    }
    {
        In in;  // her legs go as much faster as the board does
        in.steady = 8.55f, in.top = 8.55f * 1.2f;
        CK(near(Beat::stride(kSteps, in), 1.2f) && near(Beat::stride(kSteps / 2, in), 1.1f) && Beat::stride(0, in) == 1);
        in.top = 8;
        CK(Beat::stride(kSteps, in) == 1);
    }
    CK(cost(1, 0) > 0 && cost(8, 0) > cost(4, 0) && cost(8, 1) < cost(8, .3f));
    std::printf("%d failed\n", fails);
    return fails != 0;
}
