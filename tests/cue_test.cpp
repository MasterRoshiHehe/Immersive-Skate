#include "../src/cue_core.hpp"

#include <cstdio>

static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

static std::vector<uint8_t> file(uint32_t rate, uint16_t ch, const std::vector<int16_t>& pcm, bool extra) {
    std::vector<uint8_t> d;
    auto p = [&](const void* v, size_t n) { d.insert(d.end(), static_cast<const uint8_t*>(v), static_cast<const uint8_t*>(v) + n); };
    auto w = [&](uint32_t v) { p(&v, 4); };
    auto h = [&](uint16_t v) { p(&v, 2); };
    const uint32_t n = static_cast<uint32_t>(pcm.size() * 2);
    p("RIFF", 4), w(36 + n), p("WAVE", 4);
    if (extra) p("LIST", 4), w(3), p("abc\0", 4);  // an odd chunk before the format
    p("fmt ", 4), w(16), h(1), h(ch), w(rate), w(rate * ch * 2), h(static_cast<uint16_t>(ch * 2)), h(16);
    p("data", 4), w(n), p(pcm.data(), n);
    return d;
}

int main() {
    std::vector<int16_t> pcm;  // a second of 440 Hz, left at half, right silent
    for (int i = 0; i < 22050; ++i) pcm.push_back(static_cast<int16_t>(16384 * std::sin(6.2831853 * 440 * i / 22050))), pcm.push_back(0);
    for (const bool extra : {false, true}) {
        const auto m = cue::wav(file(22050, 2, pcm, extra));
        CK(m.size() == 48000);
        float worst = 0;
        for (size_t i = 100; i + 100 < m.size(); ++i) worst = std::max(worst, std::fabs(m[i] - 0.25f * static_cast<float>(std::sin(6.2831853 * 440 * static_cast<double>(i) / 48000))));
        CK(worst < 0.002f);
    }
    CK(cue::wav(file(48000, 1, {0, 16384, -32768}, false)) == (std::vector<float>{0, .5f, -1}));
    CK(cue::wav({}).empty() && cue::wav(std::vector<uint8_t>(64, 'x')).empty());
    auto cut = file(48000, 1, {1, 2, 3, 4}, false);
    cut.resize(cut.size() - 4);
    CK(cue::wav(cut).size() == 2);  // shorter than it says
    auto odd = file(48000, 1, {1, 2}, false);
    odd[20] = 85;  // mp3 inside a wav
    CK(cue::wav(odd).empty());
    if (!bad) std::puts("cue_test ok");
    return bad != 0;
}
