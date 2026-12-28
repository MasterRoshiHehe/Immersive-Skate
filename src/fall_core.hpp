// Leonida-style falls cost a little health. The pure part, tested in tests/skating_fits_test.cpp.
// Small on purpose, with a floor: health may not come back by itself (the "I'm Bleeding" script), and a bad session on
// the board must not send her to the hospital.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fall {

struct Cost {
    float low = 0.02f, high = 0.08f;        // part of full health at slow_mps / fast_mps
    float slow_mps = 4.0f, fast_mps = 20.0f;
    float floor = 0.5f;                     // never takes her below this part
};

inline int loss(const Cost& c, int full, float speed) {
    const float t = std::clamp((speed - c.slow_mps) / (c.fast_mps - c.slow_mps), 0.0f, 1.0f);
    return static_cast<int>(std::lround(static_cast<float>(full) * (c.low + (c.high - c.low) * t)));
}
inline int least(const Cost& c, int full) { return static_cast<int>(std::ceil(static_cast<float>(full) * c.floor)); }

// The health to set after a fall at `speed`, or -1 to leave it alone. `before` = at the start of the fall, `now` = after
// it: what the game took by itself counts.
inline int health_after(const Cost& c, int before, int now, int full, float speed) {
    if (before <= 0 || now <= 0 || full <= 0 || !std::isfinite(speed)) return -1;
    const int want = std::max(before - loss(c, full, speed), least(c, full));
    return want < now ? want : -1;
}

// Leonida's own damage from hitting the ground in an ordinary fall, held to the same cost (a crash at full speed keeps Leonida's
// damage: the caller passes it as `other`). Fed the health every tick of the fall, it gives back
// what the ground took beyond that, at once, so several knocks can not add up. Anything else that took health (`other`:
// a person, a car, a bullet, fire, or not known) is left as it is, and so is a loss of 1: that is how the "I'm
// Bleeding" script bleeds her.
struct Cap {
    int base = 0;  // the health she would have without the ground's damage; 0 = off
    int seen = 0, full = 0;
    int low = 0;  // what she had before the last give-back
    uint64_t raised = 0;
    int ground = 0, others = 0, given = 0;  // for the log

    void start(int hp, int max) {
        *this = {};
        if (hp > 0 && max > 0) base = seen = hp, full = max;
    }
    // The health to set, or -1. `speed` = the fastest of this fall so far.
    int step(const Cost& c, int now, int max, float speed, bool other, uint64_t t) {
        if (base <= 0) return -1;
        if (now <= 0 || max <= 0 || !std::isfinite(speed)) return base = 0, -1;
        if (max != full || now >= seen) {  // the bar itself changed (food, adrenaline), or she healed
            base = std::min(base + now - seen, max);
            seen = now, full = max;
            return -1;
        }
        const int drop = seen - now;
        // Just after a give-back: it may show up a moment later, or "I'm Bleeding" holds healing at 65 %. Never fight it.
        const bool back = raised && (now == low || now == static_cast<int>(static_cast<float>(full) * 0.65f));
        if (!other && back && t - raised < 300) return -1;
        if (other || drop == 1 || (back && t - raised < 600)) {
            base -= drop, others += drop, seen = now;
            return -1;
        }
        ground += drop;
        const int keep = base - std::min(loss(c, full, speed), std::max(0, base - least(c, full)));
        seen = now;
        if (now >= keep) return -1;
        low = now, raised = t, given += keep - now, seen = keep;
        return keep;
    }
};

// The fastest she went in the last 700 ms before a fall: a car she rides into has already stopped her when it begins.
struct Recent {
    static constexpr int kN = 64;
    float v[kN] = {};
    uint64_t t[kN] = {};
    int at = 0;
    void add(float speed, uint64_t now) {
        if (!std::isfinite(speed)) return;
        v[at] = speed, t[at] = now, at = (at + 1) % kN;
    }
    float top(uint64_t now, uint64_t within = 700) const {
        float m = 0;
        for (int i = 0; i < kN; ++i)
            if (t[i] && now - t[i] <= within) m = std::max(m, v[i]);
        return m;
    }
};

// What throws her in a fall. Skate stops the board and her together and only then calls it a wipeout, so the speed at
// that moment is what the obstacle left, not what she came in with. A body goes on: this keeps the last velocities and
// gives the ragdoll the one from before the impact, less what a wall in front of her really stops.
struct Vel {
    float x = 0, y = 0, z = 0;
};
struct Rot {
    float x = 0, y = 0, z = 0, w = 1;
};
inline float flat(const Vel& v) { return std::hypot(v.x, v.y); }

struct Before {
    static constexpr int kN = 64;
    static constexpr uint64_t kMs = 600;
    static constexpr float kBrake = 4;  // m/s2: slowing down by herself is not an impact
    Vel v[kN];
    Rot q[kN];
    uint64_t t[kN] = {};
    int at = 0;
    void add(const Vel& w, uint64_t now, const Rot& r = {}) {
        if (!std::isfinite(w.x + w.y + w.z)) return;
        v[at] = w, q[at] = r, t[at] = now, at = (at + 1) % kN;
    }
    // The velocity just before she was stopped: the fastest, older ones counting for less. Nothing from before `since`.
    // `turn` = how she was turning then, rad/s about the world's axes, over the 80 ms or more before it.
    bool get(uint64_t now, uint64_t since, Vel& out, Vel* turn = nullptr) const {
        float best = -1;
        int k = 0;
        for (int i = 0; i < kN; ++i) {
            if (!t[i] || t[i] < since || now < t[i] || now - t[i] > kMs) continue;
            const float s = flat(v[i]) - kBrake * static_cast<float>(now - t[i]) * 0.001f;
            if (s > best) best = s, out = v[i], k = i;
        }
        if (turn) *turn = best >= 0 ? turning(k, since) : Vel{};
        return best >= 0;
    }

private:
    Vel turning(int k, uint64_t since) const {
        for (int n = 1; n < 12; ++n) {
            const int i = (k + kN - n) % kN;
            if (!t[i] || t[i] < since || t[i] >= t[k] || t[k] - t[i] > 250) return {};
            if (t[k] - t[i] < 80) continue;
            const Rot &a = q[i], &b = q[k];  // b * conj(a)
            float x = -b.w * a.x + b.x * a.w - b.y * a.z + b.z * a.y, y = -b.w * a.y + b.y * a.w - b.z * a.x + b.x * a.z,
                  z = -b.w * a.z + b.z * a.w - b.x * a.y + b.y * a.x, w = b.w * a.w + b.x * a.x + b.y * a.y + b.z * a.z;
            if (w < 0) x = -x, y = -y, z = -z, w = -w;
            const float sn = std::sqrt(x * x + y * y + z * z);
            if (!(sn > 1e-4f)) return {};
            const float s = 2 * std::atan2(sn, w) / sn / (static_cast<float>(t[k] - t[i]) * 0.001f);
            return {x * s, y * s, z * s};
        }
        return {};
    }
};

// How long Skate's own run-out takes, by the speed she comes off at: it has three (SS_RUNOUT_GROUND, measured with Skate's
// own runtime and data: 82, 157 and 93 ticks), after that she runs or walks on.
constexpr float kRunOutFrom = 2.0f;
inline uint64_t run_out_ms(float mps) { return mps < 4.6f ? 1370 : mps < 6.8f ? 2620 : 1550; }

// Falls Skate does not call one, so its own wipeout never comes: it lets her run a bail out on her feet at any speed
// (the board goes its own way, nobody pressed the button), or something stops the board dead and she stays on it.
struct Uncalled {
    enum class Why { none, ran_out, stopped };
    struct In {
        Vel v;
        Vel at;             // her place: a jump in it is a teleport, not an impact
        uint64_t t = 0;
        bool rolls = false;    // on the board on the ground or in the air; not in a grind, a plant, a skitch
        bool on_board = false;  // rolls, or any of those
        bool on_foot = false, loose = false;  // walking; the board is not in her hand
        bool asked = false;     // the step-off button is down
    };
    static constexpr int kN = 64;
    static constexpr uint64_t kAskedMs = 1200, kLooseMs = 250;
    static constexpr uint64_t kWithin = 140, kGap = 100, kStays = 50;  // stopped within, frames at most apart, for at least
    static constexpr float kKeeps = 0.45f;  // of her speed: what is left after a stop. Braking takes a second, not 0.14 s

    float from = 4.5f;  // m/s: slower than this she keeps her feet. A little faster than a jog
    // The speed she had before what tick() reported.
    float before = 0;

    void reset() { *this = Uncalled{from}; }
    Why tick(const In& in) {
        if (!std::isfinite(in.v.x + in.v.y + in.v.z + in.at.x + in.at.y + in.at.z)) return Why::none;
        if (in.asked) asked = in.t;
        if (last && (in.t < last || in.t - last > kGap || jumped(in))) forget(), ride_top = {}, boarded = 0;
        last = in.t, at = in.at;
        const bool wanted = asked && in.t - asked <= kAskedMs;
        if (in.on_foot) {
            forget();
            if (!boarded || wanted || in.t - boarded > kLooseMs) return Why::none;
            if (!in.loose) return Why::none;
            boarded = 0;
            before = ride_top.top(in.t, 300);  // the end of a long grind may be a slow one
            return before >= kRunOutFrom ? Why::ran_out : Why::none;
        }
        if (!in.on_board) return boarded = 0, forget(), Why::none;
        boarded = in.t;
        ride_top.add(flat(in.v), in.t);
        if (!in.rolls) return forget(), Why::none;
        if (hit && still(in.v)) {
            if (in.t - hit < kStays) return Why::none;
            before = flat(was);
            return forget(), wanted ? Why::none : Why::stopped;
        }
        hit = 0;
        for (int i = 0; i < kN; ++i) {
            if (!t[i] || in.t - t[i] > kWithin || flat(v[i]) < from) continue;
            const Vel keep = was;
            was = v[i];
            if (still(in.v)) return hit = in.t, Why::none;  // the older samples stay out: this one is the ride
            was = keep;
        }
        v[n] = in.v, t[n] = in.t, n = (n + 1) % kN;
        return Why::none;
    }

private:
    Vel v[kN], was, at;
    uint64_t t[kN] = {};
    int n = 0;
    uint64_t last = 0, asked = 0, boarded = 0, hit = 0;
    Recent ride_top;

    void forget() {
        for (uint64_t& x : t) x = 0;
        hit = 0;
    }
    bool jumped(const In& in) const {
        const float s = static_cast<float>(in.t - last) * 0.001f;
        return std::hypot(in.at.x - at.x, in.at.y - at.y) > 2.0f + 30.0f * s;
    }
    // What `now_` keeps of `was` along its own way: over the ground (a landing only loses the drop) and in space (a
    // steep ramp only turns her speed upwards).
    bool still(const Vel& now_) const {
        const float a = was.x * was.x + was.y * was.y, b = a + was.z * was.z;
        const float d = now_.x * was.x + now_.y * was.y;
        return d < kKeeps * a && d + now_.z * was.z < kKeeps * b;
    }

public:
    Uncalled() = default;
    explicit Uncalled(float from_) : from(from_) {}
};

// Where she was over the last second. Skate's body can be inside or behind a wall by the time Leonida takes over; back along
// this is where she really was. A jump in it is a teleport: nothing from before one.
struct Trail {
    static constexpr int kN = 64;
    Vel at[kN];
    uint64_t t[kN] = {};
    int n = 0;
    void add(const Vel& p, uint64_t now) {
        if (!std::isfinite(p.x + p.y + p.z)) return;
        const int last = (n + kN - 1) % kN;
        if (t[last]) {
            const float s = static_cast<float>(now - t[last]) * 0.001f;
            if (now < t[last] || now - t[last] > 250 || std::hypot(p.x - at[last].x, p.y - at[last].y) > 2.0f + 30.0f * s)
                for (uint64_t& x : t) x = 0;
        }
        at[n] = p, t[n] = now, n = (n + 1) % kN;
    }
    // The k-th newest, 0 = the last one; false = no more, or older than `within` ms.
    bool back(int k, uint64_t now, uint64_t within, Vel& out) const {
        if (k >= kN) return false;
        const int i = (n + 2 * kN - 1 - k) % kN;
        if (!t[i] || now - t[i] > within) return false;
        return out = at[i], true;
    }
};
constexpr float kOffWall = 0.45f;  // m from the wall to her middle

enum class Ahead { clear, low, wall };  // nothing at her chest or hips; a car's hood or a ledge at the hips; a wall
struct Throw {
    Vel vel, spin;       // m/s; rad/s, world axes
    float before = 0;    // flat speed before the impact
    bool carried = false;
};
constexpr float kLost = 1.0f;      // m/s she must have lost at once
constexpr float kWallKeeps = 0.3f;  // of the speed into a wall: enough to hit it, Leonida's own collision does the rest
constexpr float kLowKeeps = 0.85f;
constexpr float kOver = 0.3f, kOverMax = 2.5f;  // tripped at the hips: up and over, by her speed
constexpr float kTumble = 0.45f, kTumbleMax = 3.5f;  // rad/s forward per m/s the board lost: feet stop, chest goes on
constexpr float kTurnMin = 1.5f, kSpinMax = 4.5f;  // rad/s: steering is less than the first

// `now_` = the velocity after the impact, `n` = the wall's normal (only for Ahead::wall).
inline Throw thrown(const Vel& now_, const Vel& before, const Vel& turn, Ahead ahead, const Vel& n) {
    Throw r;
    const auto len = [](const Vel& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };
    if (const float w = len(turn); w > kTurnMin) {
        const float k = std::min(1.0f, kSpinMax / w);
        r.spin = {turn.x * k, turn.y * k, turn.z * k};
    }
    r.vel = now_;
    r.before = flat(before);
    const float lx = before.x - now_.x, ly = before.y - now_.y, lost = std::hypot(lx, ly);
    if (r.before < flat(now_) + kLost || lost < kLost) return r;
    r.carried = true;
    float x = before.x, y = before.y;
    if (ahead == Ahead::wall) {
        const float nl = flat(n);
        // no usable normal: straight against her way
        const float nx = nl > 0.3f ? n.x / nl : -before.x / r.before, ny = nl > 0.3f ? n.y / nl : -before.y / r.before;
        const float into = x * nx + y * ny;
        if (into < 0) x -= into * nx * (1 - kWallKeeps), y -= into * ny * (1 - kWallKeeps);
        if (std::hypot(x, y) < flat(now_)) x = now_.x, y = now_.y;
    } else {
        if (ahead == Ahead::low) {
            x *= kLowKeeps, y *= kLowKeeps;
            r.vel.z = std::max(now_.z, std::min(kOverMax, kOver * r.before));
        }
        const float w = std::min(kTumbleMax, kTumble * lost) / r.before;
        r.spin.x -= before.y * w, r.spin.y += before.x * w;  // up x her way: the head goes forward
        if (const float a = len(r.spin); a > kSpinMax) r.spin.x *= kSpinMax / a, r.spin.y *= kSpinMax / a, r.spin.z *= kSpinMax / a;
    }
    r.vel.x = x, r.vel.y = y;
    return r;
}

}  // namespace fall
