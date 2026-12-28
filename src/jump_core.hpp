// Skate 3's on-foot jump while Leonida walks her with the board in hand. Leonida keeps its own jump task: it alone decides between
// a jump, a vault and a climb, and it still grabs ledges in the air. Only the take-off is Skate's: BipedAir's launch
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
    bool climbing = false;  // vaulting, climbing, on a ledge or ladder: hands off
    Vec v{};                // her velocity
    float z = 0;
};

class Jump {
public:
    static constexpr float kG = 9.8f, kLeaves = 1.0f;  // m/s2; upwards speed at which she has left the ground
    static constexpr uint64_t kDriveMs = 200, kWaitMs = 900;
    enum class Phase { ground, crouch, drive, air };

    // True: give her `out` as her velocity this tick.
    bool tick(const In& in, const Settings& s, uint64_t now, Vec& out) {
        const float flat = std::hypot(in.v.x, in.v.y);
        if (!in.jumping || in.climbing || !std::isfinite(flat + in.v.z)) {
            ended = std::exchange(ours, false), climbed = ended && in.climbing;
            // Leonida may slow her for the take-off before it says so: the fastest of the last moments counts
            run = in.jumping || in.climbing || !std::isfinite(flat) ? 0.0f : std::max(flat, run - 0.4f);
            phase = in.jumping ? Phase::air : Phase::ground;  // a jump that became a climb stays Leonida's
            return false;
        }
        ended = climbed = false;
        top = std::max(top, in.z);
        if (phase == Phase::ground) phase = Phase::crouch, since = now, top = in.z;
        if (phase == Phase::crouch) {
            if (now - since > kWaitMs) return phase = Phase::air, false;
            if (in.v.z < kLeaves) return false;
            left = now, from_z = in.z, gta = in.v;
            up = std::max(in.v.z, std::sqrt(2.0f * kG * s.height));
            const float want = std::max(flat, run * s.speed_scalar), k = flat > 0.3f ? want / flat : 1.0f;
            set = {in.v.x * k, in.v.y * k, up};
            phase = Phase::drive, ours = true;
            out = set;
            return true;
        }
        if (phase != Phase::drive) return false;
        const float t = static_cast<float>(now - left) * 0.001f, vz = up - kG * t;
        const float want = std::hypot(set.x, set.y);
        // a wall or a ceiling stopped her, or it is done
        if (now - left >= kDriveMs || (want > 1.0f && flat < want * 0.4f) || in.v.z < 0.3f) return phase = Phase::air, false;
        out = {set.x, set.y, std::max(vz, in.v.z)};
        return true;
    }

    Phase phase = Phase::ground;
    uint64_t since = 0, left = 0;
    float run = 0, up = 0, from_z = 0, top = 0;
    Vec gta{}, set{};
    bool ours = false;                    // she left the ground our way and is still in that jump
    bool ended = false, climbed = false;  // this tick: a jump of ours is over
};
}  // namespace jump
