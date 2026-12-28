// Tracks from the board (src/board_tracks_core.hpp).
#include "../src/board_tracks_core.hpp"
#include <cstdio>
#include <string>
#include <vector>
using namespace btracks;
static int bad = 0;
#define CK(...) do { if (!(__VA_ARGS__)) { ++bad; std::printf("FAIL %d: %s\n", __LINE__, #__VA_ARGS__); } } while (0)
static bool near(Vec a, Vec b) { return length(a - b) < 1e-3f; }
static std::vector<uint8_t> mem(0x20000);
constexpr uintptr_t kMem = 0x50000000, kImage = kMem + 0x10000 - kMaterials;
static bool rd(uintptr_t at, void* to, size_t n) {
    if (at < kMem || at + n > kMem + mem.size()) return false;
    return std::memcpy(to, &mem[at - kMem], n), true;
}
template <class T> static void set(uintptr_t at, T v) { std::memcpy(&mem[at - kMem], &v, sizeof v); }
static uint32_t name_hash(const char* s) { uint32_t h = 7; for (; *s; ++s) h = h * 31 + static_cast<uint8_t>(*s); return h; }

int main() {
    // Rolling straight, north, on the flat.
    Board b{{10, 20, 5}, {0, 1, 0}, {0, 0, 1}, {0, 6, 0}, true};
    Feet f = feet(b);
    CK(f.on[0] && f.on[1] && f.slip < 1e-4f && near(f.normal, {0, 0, 1}));
    CK(near(f.truck[0], {10, 20.243f, 4.9125f}) && near(f.truck[1], {10, 19.757f, 4.9125f}));
    CK(near(f.wheel[0], {9.905f, 20.243f, 4.9125f}) && near(f.wheel[3], {10.095f, 19.757f, 4.9125f}));
    // Powerslide: across the wheels.
    b.v = {6, 0, 0};
    CK(std::fabs(feet(b).slip - 6) < 1e-4f);
    // Uphill, both trucks touch; in a manual there, the tail only; in a nose manual, the nose only.
    const float s = std::sin(.35f), c = std::cos(.35f);
    b.v = {0, 6 * c, 6 * s}, b.nose = {0, c, s}, b.up = {0, -s, c};
    f = feet(b);
    CK(f.on[0] && f.on[1] && near(f.normal, b.up));
    const float s2 = std::sin(.6f), c2 = std::cos(.6f);
    b.nose = {0, c2, s2}, b.up = {0, -s2, c2};
    f = feet(b);
    CK(!f.on[0] && f.on[1] && near(f.normal, {0, -s, c}));
    b.nose = {0, 1, 0}, b.up = {0, 0, 1};
    f = feet(b);
    CK(f.on[0] && !f.on[1]);
    b.down = false;
    CK(!feet(b).on[0] && !feet(b).on[1]);

    // The game's own numbers of the table: sand and mud take a track from rolling, asphalt and grass only from sliding.
    Record sand{0x0FD390C5, .5f, 3, 5500, 27000, 1.6f, 0, 0xFFFFFF, {240, 255}, {255, 255}, 300, .05f, 2};
    Record road{0x118E7357, 1, 3, 30000, 42000, 1.2f, 0, 0xFFFFFF, {240, 255}, {255, 255}, 300, .05f, 2};
    CK(strength(sand, 0) == .5f && strength(sand, 3) == 1 && strength(sand, .6f) > .8f);
    CK(strength(road, 0) == 0 && strength(road, 1) == 0 && std::fabs(strength(road, 1.1f) - .35f) < 1e-3f && strength(road, 5) == 1);

    // The point.
    Point p;
    fill(p, sand, plain_style(sand), {77, 13}, 0x123456789ull, {1, 2, 3}, {0, 0, 1}, .5f);
    auto u32 = [&](size_t at) { uint32_t v; std::memcpy(&v, p.raw + at, 4); return v; };
    auto f32 = [&](size_t at) { float v; std::memcpy(&v, p.raw + at, 4); return v; };
    CK(u32(0) == 0x23456789 && u32(4) == 1 && u32(8) == 0x0FD390C5 && u32(12) == 2 && f32(0x20) == 1 && f32(0x28) == 3 && f32(0x38) == 1);
    CK(std::fabs(f32(0x40) - .0412f) < 1e-3f && f32(0x44) == 1 && u32(0x48) == 0x78FFFFFF && u32(0xC0) == 0xFFFF0000 && u32(0xC4) == 0xBF800000);
    CK(u32(0xD0) == 77 && f32(0xD8) == 300 && f32(0xF4) == .05f && f32(0xF8) == 2 && p.raw[0xFC] == 0xFF && p.raw[0xFD] == 0 && u32(0x160) == 0xFFFFFFFF);

    // What it looks like: no tyre's tread, and never wider than a wheel is.
    const Record grass{0x7C56796D, .5f, 10, 8000, 27000, 1.6f, 0, 0x5F4120, {200, 255}, {255, 255}, 300, .05f, 2};
    const Style on_road = style(road), on_sand = style(sand), on_grass = style(grass);
    CK(on_road.look == kSkid && on_road.colour == 0x323232 && on_road.alpha == 220 && on_sand.look == kRut && on_sand.colour == 0xFFFFFF && on_sand.alpha == 240);
    CK(on_grass.look == grass.look && on_grass.colour == 0x5F4120 && on_grass.alpha == 200);
    for (const Style& s : {on_road, on_sand, on_grass}) CK(s.width > .039f && s.width < .054f);
    fill(p, road, on_road, {5, 3}, 9, {1, 2, 3}, {0, 0, 1}, 1);
    CK(u32(8) == kSkid && f32(0x40) == on_road.width && u32(0x48) == 0xDC323232 && u32(0xD0) == 5 && f32(0xD8) == 300);

    // Trails.
    Trail t;
    uint64_t next = 100;
    CK(!t.due(false, 1, {0, 0, 0}, next) && next == 100);
    CK(t.due(true, 1, {0, 0, 0}, next) && t.id == 100);
    CK(!t.due(true, 1, {0, .05f, 0}, next) && t.due(true, 1, {0, .1f, 0}, next) && t.id == 100);
    CK(t.due(true, 2, {0, .12f, 0}, next) && t.id == 101);
    CK(t.due(true, 2, {0, 5, 0}, next) && t.id == 102);
    CK(!t.due(false, 2, {0, 5, 0}, next) && t.due(true, 2, {0, 5.01f, 0}, next) && t.id == 103);

    // The table of the grounds.
    Ground g;
    const uint32_t beach = name_hash("sand_dry_deep");
    CK(!find_ground(rd, name_hash, kImage, beach, g));
    set<uint64_t>(kImage + kMaterials, kMem + 0x100);
    CK(!find_ground(rd, name_hash, kImage, beach, g));
    set<uint32_t>(kMem + 0x118, 3), set<uint32_t>(kMem + 0x11C, 0xA0), set<uint64_t>(kMem + 0x120, kMem + 0x1000);
    const char* names[] = {"asphalt", "sand_dry_deep", "deform_mud"};
    for (int i = 0; i < 3; ++i) {
        const uintptr_t row = kMem + 0x1000 + i * 0xA0;
        std::memcpy(&mem[0x4000 + i * 0x40], names[i], std::strlen(names[i]) + 1);
        set<uint64_t>(row + 0x18, kMem + 0x4000 + i * 0x40), set<int32_t>(row + 0x40, 10 + i), set<uint32_t>(row + 0x88, i == 2 ? 8 : 0);
    }
    CK(find_ground(rd, name_hash, kImage, beach, g) && g.row == 1 && g.group == 11);
    CK(find_ground(rd, name_hash, kImage, name_hash("deform_mud"), g) && g.row == 2 && g.group == -1);
    CK(find_ground(rd, name_hash, kImage, name_hash("cheese"), g) && g.group == -1);

    // The table of looks: one that is there, one whose pictures are not all loaded, one that is not there (a full table ends the search).
    constexpr uintptr_t kThere = kMem + 0x12000 - kLooks;
    CK(!look_ready(rd, kThere, kSkid));
    set<uint32_t>(kThere + kLooks, 4), set<uint64_t>(kThere + kLooks + 8, kMem + 0x5000);
    const uint32_t keys[] = {4, kSkid, kRut, 7};  // kSkid belongs in the first place, which is taken
    for (int i = 0; i < 4; ++i) {
        set<uint32_t>(kMem + 0x5000 + i * 16, keys[i]), set<uint64_t>(kMem + 0x5008 + i * 16, kMem + 0x5100 + i * 8);
        set<uint64_t>(kMem + 0x5100 + i * 8, kMem + 0x5200 + i * 32);
        for (int k = 0; k < 4; ++k) set<uint64_t>(kMem + 0x5200 + i * 32 + k * 8, i == 2 && k == 1 ? 0 : 0x20000);
    }
    CK(look_ready(rd, kThere, kSkid) && !look_ready(rd, kThere, kRut) && !look_ready(rd, kThere, 12) && !look_ready(rd, kThere, 0));
    std::printf(bad ? "%d bad\n" : "board tracks ok\n", bad);
    return bad != 0;
}
