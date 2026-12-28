// A sound of the player's own from a .wav file (plugins\skate\sounds): read, made mono (it is heard from a place in the
// world) and brought to the mixer's rate. Tested in tests/cue_test.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace cue {

constexpr uint32_t kRate = 48000;
constexpr float kMaxS = 20.0f;

// 8 / 16 / 24 / 32 bit whole numbers or 32 bit float, any channels; empty = not such a file.
inline std::vector<float> wav(const std::vector<uint8_t>& d) {
    auto u16 = [&](size_t o) { return static_cast<uint32_t>(d[o] | d[o + 1] << 8); };
    auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4)) return {};
    uint32_t kind = 0, ch = 0, rate = 0, bits = 0;
    for (size_t o = 12; o + 8 <= d.size();) {
        const size_t at = o + 8, left = d.size() - at, n = std::min<size_t>(u32(o + 4), left);
        if (!std::memcmp(&d[o], "fmt ", 4) && n >= 16) {
            kind = u16(at), ch = u16(at + 2), rate = u32(at + 4), bits = u16(at + 14);
            if (kind == 0xFFFE && n >= 26) kind = u16(at + 24);
        } else if (!std::memcmp(&d[o], "data", 4)) {
            const bool whole = kind == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32), real = kind == 3 && bits == 32;
            if (!(whole || real) || !ch || ch > 8 || rate < 8000 || rate > 192000) return {};
            const size_t b = bits / 8, frames = std::min<size_t>(n / (b * ch), static_cast<size_t>(kMaxS * static_cast<float>(rate)));
            std::vector<float> m(frames);
            for (size_t i = 0; i < frames; ++i) {
                float sum = 0;
                for (size_t c = 0; c < ch; ++c) {
                    const size_t p = at + (i * ch + c) * b;
                    float v = 0;
                    if (real) std::memcpy(&v, &d[p], 4);
                    else if (b == 1) v = (static_cast<float>(d[p]) - 128.0f) / 128.0f;
                    else {
                        uint32_t w = 0;
                        for (size_t k = 0; k < b; ++k) w |= static_cast<uint32_t>(d[p + k]) << (8 * (4 - b + k));
                        v = static_cast<float>(static_cast<int32_t>(w)) / 2147483648.0f;
                    }
                    sum += std::isfinite(v) ? v : 0.0f;
                }
                m[i] = sum / static_cast<float>(ch);
            }
            if (rate == kRate || m.empty()) return m;
            std::vector<float> out(static_cast<size_t>(static_cast<double>(frames) * kRate / rate));
            auto s = [&](ptrdiff_t i) { return m[static_cast<size_t>(std::clamp<ptrdiff_t>(i, 0, static_cast<ptrdiff_t>(frames) - 1))]; };
            for (size_t i = 0; i < out.size(); ++i) {  // cubic
                const double x = static_cast<double>(i) * rate / kRate;
                const ptrdiff_t k = static_cast<ptrdiff_t>(x);
                const float t = static_cast<float>(x - static_cast<double>(k)), p0 = s(k - 1), p1 = s(k), p2 = s(k + 1), p3 = s(k + 2);
                out[i] = p1 + 0.5f * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0)));
            }
            return out;
        }
        o = at + n + (n & 1);
    }
    return {};
}

}  // namespace cue
