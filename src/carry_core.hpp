// Walking with the board as Leonida walks: she keeps the game's own movement and camera, the board is in her hand, dropped or
// thrown. The pure part (buttons, when Skate starts and ends, where the board is drawn and heard from), tested in
// tests/carry_test.cpp.
#pragma once
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <system_error>

namespace carry {

enum class Where { off, hand, loose, left, ride };  // loose: Skate's physics has the board; left: lying where she left it
enum class Do { nothing, ride, other, drop, toss, fetch, pick };  // other: Triangle is for what she stands at (car, door); pick: up from the ground

struct Keys {
    bool y = false;           // Triangle
    uint8_t lt = 0, rt = 0;
    bool busy = false;        // a menu, LB, a fall: presses belong to something else
    bool board_near = true;   // Where::left: the board is within reach
    bool lt_ours = true;      // LT is for the board, too; false: it is Leonida's, always
    bool x = false;           // Square
    bool x_throws = false;    // LT + Square throws, RT does not
    bool free_target = false; // LT is held and there is no one she targets
    bool triggers = true;     // false: neither is the board's now (something else in her hands)
};

// LT is Leonida's way to target people. While she does, and a moment longer, every button is Leonida's: Triangle robs, RT attacks.
struct Target {
    static constexpr uint64_t kAfterMs = 250;
    bool on = false, held = false;
    uint64_t until = 0;
    bool tick(uint8_t lt, uint64_t now) {
        held = lt >= (held ? 20 : 30);
        if (held) until = now + kAfterMs;
        return on = held || now < until;
    }
};

// Triangle: a tap is the board (on release: onto it, or up from the ground when it lies there), holding it is the car, door or whatever else she stands at. LT / RT: drop
// / throw, or get the board back. A press that began while busy never counts.
struct Buttons {
    static constexpr uint64_t kHoldMs = 350;
    bool x_was = true;
    bool y_was = true, lt_was = true, rt_was = true;  // true: what is down when this begins is not a press
    uint64_t y_since = 0;                             // a press that is not decided yet

    void reset() { *this = {}; }
    Do tick(const Keys& k, Where w, uint64_t now) {
        auto down = [](uint8_t v, bool was) { return v >= (was ? 100 : 200); };
        const bool lt = down(k.lt, lt_was), rt = down(k.rt, rt_was);
        const bool y_press = k.y && !y_was, lt_press = lt && !lt_was, rt_press = rt && !rt_was;
        y_was = k.y, lt_was = lt, rt_was = rt;
        const bool x_press = k.x && !x_was;
        x_was = k.x;
        if (x_press && k.x_throws && k.free_target && k.triggers && w == Where::hand) return y_since = 0, Do::toss;
        if (k.busy || w == Where::off || w == Where::ride) {
            y_since = 0;
            return Do::nothing;
        }
        if (y_since) {
            if (now - y_since >= kHoldMs) return y_since = 0, Do::other;
            if (!k.y) return y_since = 0, w == Where::hand ? Do::ride : Do::pick;
            return Do::nothing;
        }
        if (y_press && (w != Where::left || k.board_near)) {
            y_since = now ? now : 1;
            return Do::nothing;
        }
        if (!k.triggers) return Do::nothing;
        if (lt_press && k.lt_ours) return w == Where::hand ? Do::drop : Do::fetch;
        if (rt_press && !(k.x_throws && w == Where::hand)) return w == Where::hand ? Do::toss : Do::fetch;
        return Do::nothing;
    }
};

// What the runtime says about her this tick.
struct Skate {
    bool riding = false;    // on the board (rolling, in the air, on a rail)
    bool standing = false;  // on foot, board in hand
    bool apart = false;     // on foot, the board rolls or lies somewhere
    bool down = false;      // the board has gone from her hand to the ground: she is getting on
};

// Skate 3 has a mount for every way she moves (MotionGraphIncludes/mount.xml, Mount.Ground.IntoMount): from standing, off
// her first step (board down, dragged along, foot on it), walking, running and sprinting. It picks by how its own skater
// moves at the press, so that skater is brought to the same gait first. Times and distances measured with Skate's own
// runtime and data, stick from tick 10 on: Y at tick 10 / 31 / 76 / 30 / 40 / 50. Skate knows no jog: below a full stick it
// uses the walking mount, so a jog gets the running one, taken early while its skater is still slower.
enum class Gait { plain, stand, step, walk, jog, run, sprint };
struct Plan {
    const char* name;
    float stick;        // forward, 0..1
    bool sprint;        // with the sprint button
    uint64_t walk_ms;   // from the stick to Y
    float rate;         // how much faster than the game Skate runs meanwhile
    float goes;         // m her stand-in covers until Y
};
constexpr Plan kPlans[] = {
    {"straight on", 0, false, 0, 1, 0},              {"from standing", 0, false, 0, 3, 0},
    {"off her first step", 0.4f, false, 350, 3, 0.75f}, {"walking", 0.4f, false, 1100, 4.2f, 2.4f},
    {"jogging", 1.0f, false, 330, 4.2f, 1.1f},       {"running", 1.0f, false, 500, 4.2f, 2.0f},
    {"sprinting", 1.0f, true, 660, 4.2f, 3.4f}};
constexpr const Plan& plan(Gait g) { return kPlans[static_cast<int>(g)]; }

// `mps` = how fast Leonida moves her, `moving_ms` = since when, `stick` = pushed or not
inline Gait gait(float mps, uint64_t moving_ms, bool stick) {
    if (!(mps > 0.5f)) return stick ? Gait::step : Gait::stand;
    if (mps < 2.4f) return moving_ms < 450 ? Gait::step : Gait::walk;
    return mps < 4.5f ? Gait::jog : mps < 5.2f ? Gait::run : Gait::sprint;
}
// Where her stand-in starts, m along her way (behind her if below zero), so that it is where she is at the press.
inline float head_start(Gait g, float mps) {
    const Plan& p = plan(g);
    const float real = 0.06f + (0.16f + static_cast<float>(p.walk_ms) * 0.001f) / p.rate;
    return std::clamp(mps * real + 0.3f - p.goes, -4.0f, 2.6f);
}

// Skate starts her on foot with the board in hand; its own mount (Y) puts her on it.
struct Mount {
    static constexpr uint64_t kPressMs = 100, kAgainMs = 350, kRetryMs = 1000, kGiveUpMs = 4000;
    static constexpr uint64_t kStandMs = 100;  // she stands from 4 ticks on
    enum class Do { nothing, wait, press, done, failed };  // wait / press: the pad is ours
    bool on = false;
    uint64_t since = 0, pressed = 0;
    int presses = 0;
    Gait how = Gait::plain;   // plain: Y as soon as she stands
    uint64_t stood = 0;       // standing since
    bool push = false;        // the stick has to be pushed forward now
    void begin(uint64_t now, Gait g = Gait::plain) { *this = {true, now, 0, 0, g}; }
    void cancel() { *this = {}; }
    Do tick(const Skate& s, uint64_t now) {
        if (!on) return Do::nothing;
        if (s.riding) return on = false, Do::done;
        if (now - since >= kGiveUpMs) return cancel(), Do::failed;
        push = false;
        const bool led = how != Gait::plain;
        if (led && !s.standing && !stood) return Do::wait;
        if (led) {
            if (!stood) stood = now ? now : 1;
            push = plan(how).stick > 0 && now - stood >= kStandMs && (!pressed || now - pressed < kPressMs);
            if (now - stood < kStandMs + plan(how).walk_ms) return Do::wait;
        }
        if (pressed && now - pressed < kPressMs) return Do::press;
        // Skate does not take a press in the first moments after it was started: again soon, until the board goes down
        if (s.standing && (!pressed || now - pressed >= (s.down ? kRetryMs : kAgainMs)))
            return ++presses, pressed = now ? now : 1, Do::press;
        return Do::wait;
    }
};

// She got off by herself (Triangle on the board, or off a trick): Leonida takes over once she stands.
struct Dismount {
    static constexpr uint64_t kStandMs = 100, kApartMs = 400;
    enum class Do { nothing, hand, loose };
    bool rode = false;
    uint64_t stood = 0, apart = 0;
    void reset() { *this = {}; }
    Do tick(const Skate& s, bool allowed, uint64_t now) {
        if (s.riding) rode = true;
        if (!rode || !allowed || !s.standing) stood = 0;
        else if (!stood) stood = now ? now : 1;
        if (!rode || !allowed || !s.apart) apart = 0;
        else if (!apart) apart = now ? now : 1;
        if (stood && now - stood >= kStandMs) return reset(), Do::hand;
        if (apart && now - apart >= kApartMs) return reset(), Do::loose;
        return Do::nothing;
    }
};

// The trigger pulse for Skate's drop / throw: it reads the edge to a fully pressed trigger.
struct Pulse {
    static constexpr uint64_t kUpMs = 40, kDownMs = 80, kRetryMs = 900;
    static constexpr int kTries = 3;
    uint64_t since = 0;
    int tries = 0;
    void begin(uint64_t now) { since = now ? now : 1, tries = 0; }
    // 0..255 to feed; `failed` once all tries passed without the board leaving the hand.
    uint8_t tick(uint64_t now, bool& failed) {
        failed = false;
        const uint64_t t = now - since;
        if (t >= kRetryMs) {
            if (++tries >= kTries) return failed = true, uint8_t(0);
            since = now;
            return 0;
        }
        return t >= kUpMs && t < kUpMs + kDownMs ? 255 : 0;
    }
};

// Skate lets go where its own skater stands; the board is drawn from her real hand onto Skate's path.
struct Ease {
    static constexpr float kMs = 350.0f, kMax = 6.0f;
    float d[3] = {};
    uint64_t at = 0;
    void begin(const float from[3], const float to[3], uint64_t now) {
        float n = 0;
        for (int k = 0; k < 3; ++k) d[k] = from[k] - to[k], n += d[k] * d[k];
        at = std::isfinite(n) && n < kMax * kMax ? (now ? now : 1) : 0;
    }
    void offset(uint64_t now, float o[3]) const {
        const float t = at ? static_cast<float>(now - at) / kMs : 1.0f, w = t < 1.0f ? 1.0f - t * t * (3.0f - 2.0f * t) : 0.0f;
        for (int k = 0; k < 3; ++k) o[k] = d[k] * w;
    }
};

// Where Skate's skater has to stand for the board to come to lie at a spot when she puts it down (measured in the real engine: 0.70 m
// beside her, on the side of the hand that has it, its tail to the front).
struct Beside {
    float x = 0, y = 0, heading = 0;  // from the spot; radians
};
inline Beside beside(float nose, bool goofy) {
    constexpr float kPi = 3.14159265f, kAside = 0.70f, kTurned = 4.0f * kPi / 180.0f;
    const float h = std::remainder(nose - kPi + (goofy ? -kTurned : kTurned), 2 * kPi), a = goofy ? -kAside : kAside;
    return {std::cos(h) * a, std::sin(h) * a, h};
}

// {"x":1,"y":2,"z":3,"heading":90,...} -> x, y, z, heading. False: one is missing or no number.
inline bool spot_of(std::string_view json, double out[4]) {
    constexpr std::string_view kNames[4] = {"\"x\"", "\"y\"", "\"z\"", "\"heading\""};
    for (int k = 0; k < 4; ++k) {
        const size_t at = json.find(kNames[k]);
        if (at == json.npos) return false;
        size_t i = json.find_first_not_of(" \t\r\n", at + kNames[k].size());
        if (i == json.npos || json[i] != ':') return false;
        i = json.find_first_not_of(" \t\r\n", i + 1);
        if (i == json.npos) return false;
        const auto r = std::from_chars(json.data() + i, json.data() + json.size(), out[k]);
        if (r.ec != std::errc() || !std::isfinite(out[k])) return false;
    }
    return true;
}

// {"held":true} -> true
inline bool says_held(std::string_view json) {
    const size_t at = json.find("\"held\"");
    if (at == json.npos) return false;
    size_t i = json.find_first_not_of(" \t\r\n", at + 6);
    if (i == json.npos || json[i] != ':') return false;
    i = json.find_first_not_of(" \t\r\n", i + 1);
    return i != json.npos && json.substr(i, 4) == "true";
}

// How loud the board is on each side when she is not on it. d = board - camera, yaw = the camera's heading (radians).
struct Heard {
    float left = 0, right = 0;
};
inline Heard heard(float dx, float dy, float dz, float yaw) {
    constexpr float kNear = 3.0f, kFade = 35.0f, kGone = 60.0f, kWidth = 0.85f;
    const float flat = std::hypot(dx, dy), d = std::hypot(flat, dz);
    if (!std::isfinite(d) || !std::isfinite(yaw) || d >= kGone) return {};
    float g = kNear / std::max(d, kNear);
    if (d > kFade) g *= (kGone - d) / (kGone - kFade);
    const float side = (dx * std::cos(yaw) + dy * std::sin(yaw)) / std::max(d, 1.0f);
    const float a = (std::clamp(side, -1.0f, 1.0f) * kWidth + 1.0f) * 0.78539816f;
    return {g * std::cos(a) * 1.41421356f, g * std::sin(a) * 1.41421356f};
}

// 1 = Skate's pose, 0 = the game's: how much of Skate's last pose is left `ms` after getting off.
inline float fade_out(uint64_t since, uint32_t ms) {
    if (!ms || since >= ms) return 0.0f;
    const float t = static_cast<float>(since) / static_cast<float>(ms);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

}  // namespace carry
