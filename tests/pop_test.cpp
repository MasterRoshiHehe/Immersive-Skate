// No arguments: a made-up bank. With the audio folder of converted Skate 3 data: that too.
#include "../src/pop_core.hpp"

#include <cstdio>
#include <string>

static int bad = 0;
#define CK(x) do { if (!(x)) std::printf("FAIL %d: %s\n", __LINE__, #x), ++bad; } while (0)

static pop::Bytes file(const std::string& p) {
    pop::Bytes d;
    if (FILE* f = std::fopen(p.c_str(), "rb")) {
        std::fseek(f, 0, SEEK_END);
        d.resize(static_cast<size_t>(std::ftell(f)));
        std::fseek(f, 0, SEEK_SET);
        if (std::fread(d.data(), 1, d.size(), f) != d.size()) d.clear();
        std::fclose(f);
    }
    return d;
}

int main(int n, char** v) {
    pop::Bytes b(0x3C + 2 * 36 + 72 + 3 * (12 + 72), 0);
    auto p32 = [&](size_t o, uint32_t x) { for (int k = 0; k < 4; ++k) b[o + k] = uint8_t(x >> (24 - 8 * k)); };
    auto pf = [&](size_t o, float x) { uint32_t u; std::memcpy(&u, &x, 4); p32(o, u); };
    std::memcpy(b.data(), "SPLC", 4);
    p32(8, uint32_t(b.size() - 0x3C)), p32(12, 2), p32(16, 1);
    b[0x3C + 7] = 1, pf(0x3C + 8, 1.0f);
    b[0x3C + 36 + 7] = 2, pf(0x3C + 36 + 8, 0.5f);
    const size_t g = 0x3C + 72;
    b[g + 0x44] = 1, b[g + 5] = 1;  // the group: sound 1
    for (size_t k = 0, o = g + 72; k < 3; ++k, o += 84) {
        b[o + 8] = 1, b[o + 12 + 1] = uint8_t(40 + k);
        pf(o + 12 + 4, 1.0f), pf(o + 12 + 8, 1.0f), pf(o + 12 + 0x14, k == 2 ? 0.05f : 0.0f), pf(o + 12 + 0x1C, 0.1f);
    }
    auto s = pop::sounds(b, 2);
    CK(s.size() == 1 && s[0].gain == 0.5f && s[0].layers.size() == 2 && s[0].layers[0].sample == 41 && s[0].layers[1].delay == 0.05f);
    CK(pop::sounds(b, 0).size() == 1 && pop::sounds(b, 3).empty() && pop::sounds(b, -1).empty());
    auto cut = b;
    cut.resize(cut.size() - 10);
    CK(pop::sounds(cut, 2).empty() && pop::sounds({}, 2).empty());
    if (!s.empty()) {
        const auto m = pop::mix(s[0], [](int) { pop::Bytes d(2 * (384 + 4800), 0); for (size_t i = 0; i < d.size(); i += 2) d[i] = i < 768 ? 0x7F : 0x40; return d; });
        CK(m.size() > 7100 && m.size() <= 7200 && std::fabs(m[100] - 0.25f) < 1e-3f && std::fabs(m[3000] - 0.5f) < 1e-3f && std::fabs(m[6000] - 0.25f) < 1e-3f);
        CK(pop::mix(s[0], [](int) { return pop::Bytes(); }).empty());
    }
    if (n > 1) {
        const std::string dir = v[1];
        const auto real = pop::sounds(file(dir + "/raw/audiofiles/Skate_Collisions.bnk"), pop::kId);
        CK(real.size() == 6);
        for (size_t i = 0; i < real.size(); ++i) {
            const auto m = pop::mix(real[i], [&](int k) { return file(dir + "/pcm/audiofiles/Skate_Collisions_" + std::to_string(k) + ".xma16"); });
            float peak = 0;
            size_t at = 0;
            for (size_t k = 0; k < m.size(); ++k) if (std::fabs(m[k]) > peak) peak = std::fabs(m[k]), at = k;
            std::printf("sound %zu: %zu layers, %.2f s, peak %.2f at %.3f s\n", i, real[i].layers.size(), m.size() / 48000.0, peak, at / 48000.0);
        }
    }
    std::printf("failures %d\n", bad);
    return bad;
}
