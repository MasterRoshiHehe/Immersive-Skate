// Skate's sounds through ear plugs or headphones: duller and quieter, eased in and out. Two one-pole low-passes on the
// stereo mix. No Windows, no VISE: tests/muffle_test.cpp.
#pragma once

#include <cmath>

namespace muffle {

constexpr float kRate = 48000.0f;
constexpr float kEaseS = 0.15f;

struct Filter {
    float cutoff = 900.0f, level = 0.6f;  // Hz, gain
    float mix = 0, l1 = 0, l2 = 0, r1 = 0, r2 = 0;

    void run(float* lr, unsigned frames, bool worn) {
        const float a = 1.0f - std::exp(-6.2831853f * cutoff / kRate), step = 1.0f / (kEaseS * kRate);
        for (unsigned i = 0; i < frames; ++i, lr += 2) {
            if (!std::isfinite(lr[0]) || !std::isfinite(lr[1])) lr[0] = lr[1] = 0;
            l1 += a * (lr[0] - l1), l2 += a * (l1 - l2);  // always, so that it starts from the sound there is
            r1 += a * (lr[1] - r1), r2 += a * (r1 - r2);
            mix = worn ? std::fmin(1.0f, mix + step) : std::fmax(0.0f, mix - step);
            if (mix <= 0) continue;
            lr[0] += mix * (level * l2 - lr[0]);
            lr[1] += mix * (level * r2 - lr[1]);
        }
    }
};

}  // namespace muffle
