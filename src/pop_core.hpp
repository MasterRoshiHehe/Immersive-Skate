// The pop of an ollie, for the kick-up: Skate 3 builds it from six short recordings, each with its own level, pitch and
// start. The runtime only plays it for a skater who leaves the ground, so this reads the same bank and recordings from the
// user's converted data and mixes them once. The pure part, tested in tests/pop_test.cpp. Layout as
// runtime/skate-aems/src/splice.rs; every number in the bank is big-endian.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace pop {

constexpr int kRate = 48000;
constexpr int kId = 1104;       // hard ground, the middle one of three: tuning 84DFABF76D821DEC, index 1
constexpr int kLeadIn = 384;    // decoder frames before the recording starts
constexpr float kClickS = 0.07f;  // the crack comes this long after the start

struct Layer {
    int sample = 0;
    float gain = 1, pitch = 1, delay = 0, end = 0, fade_in = 0, fade_out = 0;
    int curve = 0;
};
struct Sound {
    float gain = 1;
    std::vector<Layer> layers;
};
using Bytes = std::vector<uint8_t>;

namespace detail {
inline uint32_t u32(const Bytes& d, size_t o) {
    return o + 4 <= d.size() ? uint32_t(d[o]) << 24 | uint32_t(d[o + 1]) << 16 | uint32_t(d[o + 2]) << 8 | d[o + 3] : 0;
}
inline uint32_t u16(const Bytes& d, size_t o) { return o + 2 <= d.size() ? uint32_t(d[o]) << 8 | d[o + 1] : 0; }
inline uint8_t u8(const Bytes& d, size_t o) { return o < d.size() ? d[o] : uint8_t(0); }
inline float f32(const Bytes& d, size_t o) {
    const uint32_t u = u32(d, o);
    float f = 0;
    std::memcpy(&f, &u, 4);
    return std::isfinite(f) ? f : 0.0f;
}
inline float curve(int kind, float x) {
    constexpr float kQuarter = 1.5707963f;
    x = std::clamp(x, 0.0f, 1.0f);
    const float a = 1 - std::cos(x * kQuarter), b = std::cos((x - 1) * kQuarter);
    return kind == 0 ? a : kind == 1 ? a * a : kind == 3 ? b : kind == 4 ? b * b : x;
}
}  // namespace detail

// The sounds the game picks from for `id`; empty when the bank is not what it should be.
inline std::vector<Sound> sounds(const Bytes& d, int id) {
    using namespace detail;
    constexpr size_t kData = 0x3C, kSound = 36, kGroup = 72, kVariant = 72, kHeader = 12, kExtra = 24;
    std::vector<Sound> out;
    if (d.size() < kData || std::memcmp(d.data(), "SPLC", 4) != 0) return out;
    const size_t end = kData + u32(d, 8), n = u32(d, 12), groups = u32(d, 16), extra = u32(d, 20);
    if (end > d.size() || n > 65535 || groups > 65535 || extra > 65535 || kData + n * kSound + groups * kGroup + extra * kExtra > end) return out;
    std::vector<size_t> want;
    if (id >= 0 && static_cast<size_t>(id) < n) want.push_back(static_cast<size_t>(id));
    else if (id >= 0 && static_cast<size_t>(id) < n + groups) {
        const size_t g = kData + n * kSound + (static_cast<size_t>(id) - n) * kGroup;
        for (size_t k = 0; k < std::min<size_t>(u8(d, g + 0x44), 32); ++k) want.push_back(u16(d, g + 4 + 2 * k));
    }
    size_t at = kData + n * kSound + groups * kGroup + extra * kExtra;
    for (size_t i = 0; i < n; ++i) {
        const size_t o = kData + i * kSound;
        const bool take = std::find(want.begin(), want.end(), i) != want.end();
        Sound s;
        s.gain = f32(d, o + 8);
        for (int l = u8(d, o + 7); l > 0; --l) {
            if (at + kHeader > end) return {};
            const size_t count = u8(d, at + 8), v = at + kHeader;
            if (v + count * kVariant > end) return {};
            if (take && count)
                s.layers.push_back({static_cast<int>(u16(d, v)), f32(d, v + 4), f32(d, v + 8), f32(d, v + 0x14), f32(d, v + 0x1C),
                                    f32(d, v + 0x20), f32(d, v + 0x24), u8(d, v + 0x28) & 0x0F});
            at = v + count * kVariant;
        }
        if (take && !s.layers.empty()) out.push_back(std::move(s));
    }
    return out;
}

// One sound mixed to mono 48 kHz. `load(sample)` gives a recording's file: big-endian PCM16.
template <class Load>
std::vector<float> mix(const Sound& s, Load load) {
    std::vector<float> out;
    for (const Layer& l : s.layers) {
        const Bytes d = load(l.sample);
        if (d.size() / 2 <= static_cast<size_t>(kLeadIn) + 1 || !(l.pitch > 0.1f) || l.pitch > 8 || l.delay < 0 || l.delay > 2) continue;
        const size_t have = d.size() / 2 - kLeadIn;
        const auto at = [&](size_t i) { return static_cast<float>(static_cast<int16_t>(detail::u16(d, 2 * (i + kLeadIn)))) / 32768.0f; };
        const float secs = std::min(l.end > 0 ? l.end : 5.0f, 5.0f);
        const size_t first = static_cast<size_t>(l.delay * kRate);
        for (size_t k = 0;; ++k) {
            const float t = static_cast<float>(k) / kRate, x = static_cast<float>(k) * l.pitch;
            const size_t i = static_cast<size_t>(x);
            if (t >= secs || i + 1 >= have) break;
            float g = s.gain * l.gain;
            if (l.fade_in > 0 && t < l.fade_in) g *= detail::curve(l.curve, t / l.fade_in);
            else if (l.fade_out > 0 && t > l.fade_out) g *= detail::curve(l.curve, 1 - (t - l.fade_out) / std::max(secs - l.fade_out, 1e-3f));
            if (out.size() <= first + k) out.resize(first + k + 1, 0.0f);
            const float f = x - static_cast<float>(i);
            out[first + k] += g * (at(i) + (at(i + 1) - at(i)) * f);
        }
    }
    return out;
}

}  // namespace pop
