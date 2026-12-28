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
    float top(uint64_t now) const {
        float m = 0;
        for (int i = 0; i < kN; ++i)
            if (t[i] && now - t[i] <= 700) m = std::max(m, v[i]);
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
