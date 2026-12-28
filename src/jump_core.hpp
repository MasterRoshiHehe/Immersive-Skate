// Skate 3's on-foot jump while Leonida walks her with the board in hand. Leonida keeps its own jump task: it alone decides between
// a jump, a vault and a climb, and it still grabs ledges in the air. Only her way through the air is Skate's: BipedAir's launch
// (runtime air_launch/jump.rs) leaves the ground at sqrt(19.6 * JumpHeight) with JumpSpeedScalar of the running speed.
// Pure part, tested in tests/jump_test.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>

namespace jump {

struct Settings {
    float height = 0.9f, speed_scalar = 0.8f;  // the runtime's test values, until Skate's own are read
    bool from_skate = false;
};

// AttribSys lookup8: the converted data names some classes and fields by hash.
inline uint64_t attrib_hash(std::string_view t) {
    uint64_t a = 0xabcdef0011223344ull, b = a, c = 0x9e3779b97f4a7c13ull;
    auto mix = [&] {
        constexpr int k[4][3] = {{43, 9, 8}, {38, 23, 5}, {35, 49, 11}, {12, 18, 22}};
        for (const auto& s : k) {
            a = (a - b - c) ^ (c >> s[0]);
            b = (b - c - a) ^ (a << s[1]);
            c = (c - a - b) ^ (b >> s[2]);
        }
    };
    const size_t len = t.size();
    for (; t.size() >= 24; t.remove_prefix(24)) {
        uint64_t w[3];
        std::memcpy(w, t.data(), 24);
        a += w[0], b += w[1], c += w[2];
        mix();
    }
    c += len;
    for (size_t i = 0; i < t.size(); ++i) {
        const uint64_t v = static_cast<uint8_t>(t[i]);
        if (i < 8) a += v << (i * 8);
        else if (i < 16) b += v << ((i - 8) * 8);
        else c += v << ((i - 15) * 8);
    }
    mix();
    return c;
}

// The float `field` of the first collection of class `klass` in skater-collections.json; NAN when it is not there.
inline float stock_float(std::string_view json, std::string_view klass, std::string_view field) {
    auto same = [](std::string_view name, std::string_view want) {
        if (name == want) return true;
        if (name.substr(0, 5) == "Hash_") name.remove_prefix(5);
        else if (name.substr(0, 2) == "0x") name.remove_prefix(2);
        else return false;
        uint64_t v = 0;
        if (name.empty() || name.size() > 16) return false;
        for (char ch : name) {
            const int d = ch >= '0' && ch <= '9' ? ch - '0' : (ch | 32) >= 'a' && (ch | 32) <= 'f' ? (ch | 32) - 'a' + 10 : -1;
            if (d < 0) return false;
            v = v * 16 + static_cast<uint64_t>(d);
        }
        return v == attrib_hash(want);
    };
    // the next string at or after `at` (names and values here hold no escapes); npos when there is none
    auto next = [&](size_t& at, std::string_view& out) {
        const size_t q = json.find('"', at);
        const size_t e = q == json.npos ? q : json.find('"', q + 1);
        if (e == json.npos) return false;
        out = json.substr(q + 1, e - q - 1), at = e + 1;
        return true;
    };
    bool inside = false;
    std::string_view s;
    for (size_t at = 0; next(at, s);) {
        const size_t colon = json.find_first_not_of(" \t\r\n", at);
        if (colon == json.npos || json[colon] != ':') continue;  // a value
        if (s == "class") {
            if (!next(at, s)) break;
            inside = same(s, klass);
        } else if (inside && same(s, field)) {
            const size_t end = json.find('}', at);
            while (next(at, s) && at < end) {
                if (s != "data") continue;
                if (!next(at, s) || at > end) return NAN;
                uint32_t bits = 0;
                int digits = 0;
                for (char ch : s) {
                    if (ch == ' ') continue;
                    const int d = ch >= '0' && ch <= '9' ? ch - '0' : (ch | 32) >= 'a' && (ch | 32) <= 'f' ? (ch | 32) - 'a' + 10 : -1;
                    if (d < 0 || ++digits > 8) return NAN;
                    bits = bits * 16 + static_cast<uint32_t>(d);
                }
                float v = NAN;
                if (digits == 8) std::memcpy(&v, &bits, 4);
                return std::isfinite(v) ? v : NAN;
            }
            return NAN;
        }
    }
    return NAN;
}

inline Settings read(std::string_view json) {
    Settings s;
    const float h = stock_float(json, "physics_biped", "JumpHeight"), v = stock_float(json, "physics_biped", "JumpSpeedScalar");
    if (h > 0.1f && h < 5.0f && v > 0.1f && v < 3.0f) s = {h, v, true};
    return s;
}

struct Vec {
    float x = 0, y = 0, z = 0;
};

struct In {
    bool jumping = false;   // Leonida's jump task
    bool climbing = false;  // vaulting, climbing, on a ledge or ladder, a ragdoll: hands off
    Vec v{};                // her velocity
    float z = 0;
    float dt = 0.033f;
};

// The whole way through the air is one parabola from Skate's take-off. Leonida pulls her down much harder than that during its
// jump (about 31 m/s2), so her velocity is given every tick, with what the game takes away in between added to it.
class Jump {
public:
    static constexpr float kG = 9.8f, kGtaG = 31.0f, kLeaves = 1.0f;  // m/s2; upwards speed at which she has left the ground
    static constexpr uint64_t kWaitMs = 900;
    enum class Phase { ground, crouch, fly, gta };  // gta: the rest of this jump is the game's
    enum class Over { none, landed, below, wall, ceiling, climb, late };

    // True: give her `out` as her velocity this tick.
    bool tick(const In& in, const Settings& s, uint64_t now, Vec& out) {
        const float flat = std::hypot(in.v.x, in.v.y);
        ended = false;
        if (!std::isfinite(flat + in.v.z + in.z)) return stop(Over::late);
        if (in.climbing) return stop(Over::climb);
        if (phase == Phase::fly) return fly(in, flat, now, out);
        if (!in.jumping) {
            // Leonida may slow her for the take-off before it says so: the fastest of the last moments counts
            run = std::max(flat, phase == Phase::ground ? run - 0.4f : 0.0f);
            phase = Phase::ground;
            return false;
        }
        if (phase == Phase::ground) phase = Phase::crouch, since = now;
        if (phase != Phase::crouch) return false;
        if (now - since > kWaitMs) return phase = Phase::gta, false;
        if (in.v.z < kLeaves) return false;
        phase = Phase::fly, over = Over::none;
        left = now, from_z = top = in.z, gta = in.v;
        up = std::max(in.v.z, std::sqrt(2.0f * kG * s.height));
        const float want = std::max(flat, run * s.speed_scalar), k = flat > 0.3f ? want / flat : 1.0f;
        set = {in.v.x * k, in.v.y * k, up};
        lost = kGtaG * in.dt;
        out = last = {set.x, set.y, up + 0.5f * lost};
        return true;
    }
    // Another way through the air, from the take-off this tick (out = tick's).
    void steer(const Vec& v, Vec& out) {
        set = v, up = v.z;
        out = last = {v.x, v.y, up + 0.5f * lost};
    }
    void give_up() { phase = Phase::gta, run = 0; }  // this jump is the game's
    float air_s() const { return 2.0f * up / kG; }  // from the take-off back to the same height
    bool flying() const { return phase == Phase::fly; }

    Phase phase = Phase::ground;
    Over over = Over::none;
    uint64_t since = 0, left = 0;
    float run = 0, up = 0, from_z = 0, top = 0, lost = 0;
    Vec gta{}, set{}, last{};
    bool ended = false;  // this tick: a jump of ours is over, `over` says how

private:
    bool stop(Over why) {
        if (phase == Phase::fly) ended = true, over = why;
        phase = Phase::gta, run = 0;
        return false;
    }
    bool fly(const In& in, float flat, uint64_t now, Vec& out) {
        const float t = static_cast<float>(now - left) * 0.001f, vz = up - kG * t, z = from_z + up * t - 0.5f * kG * t * t;
        const float want = std::hypot(set.x, set.y);
        top = std::max(top, in.z);
        if (vz > 1.0f && (in.v.z < 0.2f * vz - lost || in.z < z - 0.35f)) return stop(Over::ceiling);
        if (vz < 0.0f && ((in.v.z > -0.3f && last.z < -1.2f) || in.z > z + 0.25f)) return stop(Over::landed);
        if (want > 1.0f && flat < want * 0.4f) return stop(Over::wall);
        if (vz < 0.0f && in.z < from_z - 0.1f) return stop(Over::below);
        if (t > air_s() + 0.3f) return stop(Over::late);
        lost += 0.5f * (std::clamp(last.z - in.v.z, 0.0f, 3.0f) - lost);
        out = last = {set.x, set.y, vz - 0.5f * kG * in.dt + 0.5f * lost + std::clamp(4.0f * (z - in.z), -1.0f, 1.0f)};
        return true;
    }
};
inline const char* over_name(Jump::Over o) {
    constexpr const char* n[] = {"", "landed", "lower ground", "a wall", "something above her", "GTA climbs", "no landing seen"};
    return n[static_cast<int>(o)];
}
}  // namespace jump
