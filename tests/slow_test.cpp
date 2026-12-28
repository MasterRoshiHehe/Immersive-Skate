// The stretched jump animation (skeleton.cpp slow_pass) on a made-up animation frame.
#include "../src/skeleton.cpp"

static int fails;
#define CK(x) do { const bool ok_ = (x); std::printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); fails += !ok_; } while (0)

int main() {
    using namespace skel;
    constexpr uint32_t kBones = 6;
    static char s[0x200];
    std::memcpy(s + 0x1D4, &kBones, 4);
    static uint16_t table[4 + kBones * 6];
    const uint32_t bytes = kBones * 12;
    std::memcpy(table, &bytes, 4);
    float* const src = static_cast<float*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    for (uint16_t b = 0; b < kBones; ++b) {
        table[4 + b * 6] = b * 12, table[4 + b * 6 + 1] = b * 12 + 4, table[4 + b * 6 + 2] = b * 12 + 8;
    }
    g_h.decode_ok = true;
    const uint64_t t0 = 100000;
    // the game's animation: a turn of 100 deg/s about z and 1 m/s of movement; bone 4 has no value
    auto frame = [&](uint64_t now) {
        const float t = float(now - t0) * 0.001f, a = t * 100.0f * 0.0174532925f * 0.5f;
        for (uint32_t b = 0; b < kBones; ++b) {
            float* o = src + b * 12;
            o[0] = t, o[1] = o[2] = 0;
            o[4] = o[5] = 0, o[6] = std::sin(a), o[7] = std::cos(a);
            if (b == 4) std::memset(o, 0xFF, 32);
        }
    };
    auto deg = [&](uint32_t b) { return 2.0f * std::atan2(src[b * 12 + 6], src[b * 12 + 7]) * 57.29578f; };
    auto pass = [&](uint64_t now) { slow_pass(uintptr_t(s), uintptr_t(src), uintptr_t(table + 4), now); };
    frame(t0), pass(t0);
    CK(deg(2) == 0.0f);
    slow_begin(t0, 0.5f);
    float worst = 0;
    for (uint64_t t = t0; t <= t0 + 800; t += 33) {
        frame(t), pass(t);
        worst = std::max(worst, std::fabs(deg(2) - float(t - t0) * 0.05f));
        worst = std::max(worst, 50.0f * std::fabs(src[2 * 12] - float(t - t0) * 0.0005f));
        CK(std::fabs(deg(0) - float(t - t0) * 0.1f) < 0.01f);
    }
    std::printf("   off by at most %.3f\n", worst);
    CK(worst < 0.1f);
    const float before = deg(2);
    pass(t0 + 793);  // twice in one frame: the same again
    CK(std::fabs(deg(2) - before) < 0.1f && std::isnan(src[4 * 12]));
    g_slow.end_ms = 130, g_slow.end_at = t0 + 825;
    float last = 0;
    for (uint64_t t = t0 + 825; t <= t0 + 990; t += 33) {
        frame(t), pass(t);
        CK(deg(2) > last);
        last = deg(2);
    }
    CK(std::fabs(last - 99.0f) < 0.01f);
    // the next jump starts afresh
    frame(t0 + 2000), slow_begin(t0 + 2000, 0.5f), pass(t0 + 2000);
    CK(std::fabs(deg(2) - 200.0f) < 0.1f || std::fabs(deg(2) + 160.0f) < 0.1f);
    for (uint64_t t = t0 + 2000; t < t0 + 6000; t += 16) frame(t), pass(t);  // longer than what is kept
    CK(std::isfinite(deg(2)));
    std::printf("%d failed\n", fails);
    return fails != 0;
}
