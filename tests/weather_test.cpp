// Wet ground and wind (src/weather_core.hpp): the game's numbers -> grip and pull.
#include "../src/weather_core.hpp"
#include <cstdio>
#include <cstring>
#include <map>
using namespace weather;
static int bad = 0;
#define CK(...) do { if (!(__VA_ARGS__)) { ++bad; std::printf("FAIL %d: %s\n", __LINE__, #__VA_ARGS__); } } while (0)

static std::map<uintptr_t, uint32_t> mem;  // 4 bytes each
static bool rd(uintptr_t at, void* to, size_t n) {
    for (size_t i = 0; i < n; i += 4) {
        const auto it = mem.find(at + i);
        if (it == mem.end()) return false;
        std::memcpy(static_cast<char*>(to) + i, &it->second, 4);
    }
    return true;
}
static void put(uintptr_t at, float v) { std::memcpy(&mem[at], &v, 4); }
static void put4(uintptr_t at, float x, float y, float z) { put(at, x), put(at + 4, y), put(at + 8, z), put(at + 12, 0); }
static Ride after(In in, float s = 3, float wet_by = 1, float wind_by = 1) {
    Ride r;
    r.wet_by = wet_by, r.wind_by = wind_by;
    for (float t = 0; t < s; t += 1 / 60.f) r.tick(in, 1 / 60.f);
    return r;
}

int main() {
    constexpr uintptr_t image = 0x140000000, object = 0x20000000;
    float w = 9;
    Air a;
    CK(!read_wet(rd, 0, w) && !read_wet(rd, image, w) && !read_wind(rd, image, a));
    put(image + kRoadWet, .7f);
    CK(read_wet(rd, image, w) && w == .7f);
    put(image + kRoadWet, 40), w = 9;
    CK(!read_wet(rd, image, w) && w == 9);
    put(image + kRoadWet, NAN);
    CK(!read_wet(rd, image, w));
    mem[image + kWindFixed] = 0, mem[image + kWindObject] = 0, mem[image + kWindObject + 4] = 0;
    CK(!read_wind(rd, image, a));
    mem[image + kWindObject] = static_cast<uint32_t>(object);
    put4(object + kWindMain, 3, 4, 0), put4(object + kWindGust, 1, 0, 0);
    CK(read_wind(rd, image, a) && a.x == 4 && a.y == 4 && a.z == 0);
    CK(agrees(a, 5.66f) && !agrees(a, 12) && !agrees(a, NAN));
    mem[image + kWindFixed] = 0x80, put4(image + kWindSet, 0, 1, 0), put(image + kWindSetBy, 14);
    CK(read_wind(rd, image, a) && a.x == 0 && a.y == 14);

    // Dry and calm: exactly nothing, whatever way and speed.
    for (float v = 0; v < 15; v += .5f)
        for (float t = 0; t < 6.3f; t += .3f) {
            In in;
            in.vx = v, in.air = {4.9f * std::cos(t), 4.9f * std::sin(t), 0}, in.wet = .04f;
            const Ride r = after(in, .5f);
            CK(r.grip == 1 && r.pull == 0);
        }
    In storm;
    storm.vx = 8, storm.air = {-15, 0, 0};
    CK(std::fabs(after(storm).pull + .78f) < .01f);
    storm.air = {15, 0, 0};
    const float behind = after(storm).pull;
    CK(behind > .01f && behind < .1f);
    storm.vx = 3;
    CK(after(storm).pull > .25f && after(storm).pull <= .4f);
    storm.vx = 0;
    CK(after(storm).pull == 0);
    storm.vx = 8, storm.air = {0, 18, 0};
    CK(after(storm).pull == 0);
    storm.air = {-60, 0, 0};
    CK(after(storm).pull == -1.5f && after(storm, 3, 1, 0).pull == 0);
    storm.roof = true, storm.wet = 1;
    CK(after(storm).pull == 0 && after(storm).grip == 1);
    // Harder against stronger wind, never forward by a headwind.
    float before = 0;
    for (float s = 5; s < 30; ++s) {
        const Air head{-s, 0, 0};
        const float p = push(head, 8, 0);
        CK(p <= before);
        before = p;
    }
    In rain;
    rain.vx = 8, rain.wet = 1;
    CK(std::fabs(after(rain).grip - .45f) < 1e-4f && std::fabs(after(rain).pull + .25f) < 1e-4f);
    CK(after(rain, 3, 0).grip == 1 && after(rain, 3, 0).pull == 0 && after(rain, 3, 9).grip == .2f);
    CK(after(rain, .5f).grip > .6f);  // eased in
    rain.wet = .525f;
    CK(std::fabs(after(rain).grip - .661f) < .01f);  // half wet is felt
    rain.wet = 1;
    // Out of the rain, into a garage: dry again, exactly.
    Ride r = after(rain);
    rain.roof = true;
    for (int i = 0; i < 90; ++i) r.tick(rain, 1 / 60.f);
    CK(r.grip == 1 && r.pull == 0);
    // Snow: seen only while it lies all over and its cover is built.
    constexpr uintptr_t snow = 0x30000000;
    bool lies = true;
    CK(!read_snow(rd, image, lies));
    mem[image + kSnow] = 0, mem[image + kSnow + 4] = 0;
    CK(read_snow(rd, image, lies) && !lies);
    mem[image + kSnow] = snow;
    CK(!read_snow(rd, image, lies));
    mem[snow + kSnowBuilt] = 77, mem[snow + kSnowState] = 2, mem[snow + kSnowOn] = 0xABCD0001;
    CK(read_snow(rd, image, lies) && lies);
    mem[snow + kSnowBuilt] = 0;
    CK(read_snow(rd, image, lies) && !lies);
    mem[snow + kSnowBuilt] = 77, mem[snow + kSnowState] = 1;
    CK(read_snow(rd, image, lies) && !lies);
    mem[snow + kSnowState] = 2, mem[snow + kSnowOn] = 0;
    CK(read_snow(rd, image, lies) && !lies);
    // Far more slippery than the wettest road, and wet snow no less than dry snow.
    In white;
    white.vx = 8, white.snow = true;
    CK(std::fabs(after(white).grip - .35f) < 1e-4f && std::fabs(after(white).pull + .3f) < 1e-4f);
    white.wet = 1;
    CK(std::fabs(after(white).grip - .35f) < 1e-4f);
    white.roof = true;
    CK(after(white).grip == 1 && after(white).pull == 0);
    // The grip gives out in a powerslide: never dry, damp, slow or at once; as often as said when soaked.
    const auto falls = [](float wet, float v, float by, float s) {
        int n = 0;
        SlideOut o{0, 1, 12345};
        for (int i = 0; i < 20000; ++i) {
            o.tick(false, wet, v, by, 1 / 60.f);
            for (float t = 0; t < s; t += 1 / 60.f)
                if (o.tick(true, wet, v, by, 1 / 60.f)) { ++n; break; }
        }
        return n / 20000.f;
    };
    CK(falls(0, 9, 1, 3) == 0 && falls(.04f, 9, 1, 3) == 0 && falls(1, 1.4f, 1, 3) == 0 && falls(1, 9, 0, 3) == 0 && falls(1, 9, 1, .18f) == 0);
    CK(!SlideOut{}.tick(true, 1, NAN, 1, .016f));
    const float short_ = falls(1, 8, 1, .4f), usual = falls(1, 8, 1, .8f), long_ = falls(1, 8, 1, 1.3f), half = falls(.65f, 8, 1, .8f);
    std::printf("soaked: %.0f %% in .4 s, %.0f %% in .8 s, %.0f %% in 1.3 s; 65 %% wet: %.0f %% in .8 s\n", short_ * 100, usual * 100, long_ * 100, half * 100);
    CK(short_ > .15f && short_ < .21f && usual > .42f && usual < .48f && long_ > .63f && long_ < .7f && std::fabs(half - usual) < .02f);
    // The slides of a run in a young storm, 12-29: .7 to 1.2 s at 3 to 4 m/s on a road 14 to 39 % wet
    const auto felt = [](float road) { return (road - .05f) / .95f; };
    const float young = falls(felt(.14f), 3.5f, 1, 1), stormy = falls(felt(.24f), 3.5f, 1, 1), later = falls(felt(.39f), 3.5f, 1, 1);
    std::printf("1 s at 3.5 m/s: %.0f %% on a road 14 %% wet, %.0f %% at 24 %%, %.0f %% at 39 %%\n", young * 100, stormy * 100, later * 100);
    CK(young > .06f && young < .15f && stormy > .2f && stormy < .35f && later > .4f && later < .55f);
    std::printf(bad ? "%d bad\n" : "weather ok\n", bad);
    return bad != 0;
}
