// litter.cpp against a made-up game: a pile whose pieces break off as objects of their own, and handles that are only
// good for the tick of the scan.
#include "../src/entity_bounds.hpp"
#include "../src/litter.hpp"
#include "../src/litter_core.hpp"
#include "../src/reactions.hpp"
#include "../src/world_cache.hpp"
#include "../src/world_cache_core.hpp"

#include <cstdio>
#include <map>
#include <set>

static int g_fail = 0;
#define CHECK(c)                                                     \
    do {                                                             \
        if (!(c)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++g_fail;                                                \
        }                                                            \
    } while (0)

struct Thing {
    uint64_t model;
    vise::Vec3 at{}, v{};
    std::set<int> gone;  // bones that are not on it (any more)
    bool dynamic = false, awake = false, fixed = false;
};
static std::map<uint64_t, Thing> world;  // id -> thing; handle = {id, tick}
static uint64_t g_tick = 1, g_next = 100;
static int breaks, stale, forces;
static bool deaf;  // SET_ENTITY_VELOCITY does nothing

static Thing* get(uint64_t lo, uint64_t hi) {
    if (hi != g_tick) return ++stale, nullptr;
    auto it = world.find(lo);
    return it == world.end() ? nullptr : &it->second;
}
static vise_status_t VISE_CALL native(void*, uint64_t h, vise_native_ctx_v1* c) {
    Thing* t = get(c->args[0], c->args[1]);
    auto f = [&](int i) { return std::bit_cast<float>(static_cast<uint32_t>(c->args[i])); };
    (void)f;
    c->return_count = 1;
    c->returns[0] = 0;
    if (!t) return VISE_OK;
    switch (h) {
        case 0x4F1ED7B7E7660CD7ull: {
            vise::Vec3 o;
            std::memcpy(&o, &c->args[2], sizeof o);
            const vise::Vec3 r{t->at.x + o.x, t->at.y + o.y, t->at.z + o.z};
            std::memcpy(&c->returns[0], &r, sizeof r);
            c->return_count = 2;
            break;
        }
        case 0xD336C4798690C1D2ull: c->returns[0] = t->gone.count(static_cast<int>(c->args[2])); break;
        case 0x6794003CE830F2E7ull: {
            const int bone = static_cast<int>(c->args[2]);
            CHECK(c->args[3] == 0);
            const litter::Model* m = litter::find(t->model);
            if (t->gone.count(bone)) break;
            ++breaks;
            Thing p{t->model, t->at};
            for (int i = 0; i < m->n; ++i)
                if (const int b = litter::kPieces[m->first + i].bone; b != bone) p.gone.insert(b);
            t->gone.insert(bone);
            world[g_next++] = p;
            break;
        }
        case 0x09931CBB0403BB8Cull: t->dynamic = true; break;
        case 0x0F1DF8CF8EFCEE52ull: t->awake = true; break;
        case 0xCCC0F63B0EA170A2ull: {
            ++forces;
            vise::Vec3 v;
            std::memcpy(&v, &c->args[3], sizeof v);
            if (t->awake && !t->fixed) t->v = v;
            break;
        }
        default: break;
    }
    return VISE_OK;
}
static void VISE_CALL say(void*, vise_log_level_t, vise_str_view_t s) { std::printf("  %.*s\n", static_cast<int>(s.len), s.data); }

namespace ebounds {
bool scan_objects(const vise::Vec3& at, float r, int, std::vector<Obj>& out, int*, bool*) {
    for (const auto& [id, t] : world)
        if (std::hypot(t.at.x - at.x, t.at.y - at.y) < r) out.push_back({{id, g_tick}, t.model, t.at, false, true});
    return true;
}
bool marked(uint64_t) { return false; }
}  // namespace ebounds
static std::vector<wcache_core::Stud> road;
namespace wcache {
void studs_near(float x, float y, float, float reach, std::vector<wcache_core::Stud>& out) {
    out.clear();
    for (const auto& s : road)
        if (std::max(std::fabs(s.at.x - x), std::fabs(s.at.y - y)) <= s.r + reach) out.push_back(s);
}
}  // namespace wcache
namespace react {
bool set_velocity(const vise::NativeHandle& h, const vise::Vec3& v) {
    if (Thing* t = get(h.lo, h.hi); t && t->dynamic && t->awake && !t->fixed && !deaf) t->v = v;
    return true;
}
bool set_spin(const vise::NativeHandle&, const vise::Vec3&) { return true; }
float speed(const vise::NativeHandle& h) {
    const Thing* t = get(h.lo, h.hi);
    return t ? std::hypot(t->v.x, t->v.y) : 0.0f;
}
}  // namespace react

// Rides along +x at y = 0 from x0; true when something caught the board.
static int ride(float x0, float x1, float speed, float z) {
    int caught = 0;
    static ULONGLONG now = 10000;
    now += 20000;
    for (float x = x0; x < x1; x += speed / 30) {
        ++g_tick, now += 33;
        for (auto& [id, t] : world) t.at.x += t.v.x / 30, t.at.y += t.v.y / 30, t.v.x *= 0.95f, t.v.y *= 0.95f;
        std::vector<SvDynamicBody> out;
        litter::set_board({x, 0, z}, {speed, 0, 0}, true);
        litter::tick(now, out);
        caught += !out.empty();
        for (const SvDynamicBody& b : out) CHECK(b.size == sizeof b && b.model_hash == 0 && (b.flags & 1));
    }
    return caught;
}

int main() {
    vise_host_api_v1 api{};
    api.size = sizeof api, api.abi_major = VISE_ABI_MAJOR;
    api.log = say;
    api.invoke_native = native;
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    const std::wstring ini = std::wstring(dir) + L"litter_play_test.ini";
    auto chance = [&](const wchar_t* pc) {
        WritePrivateProfileStringW(L"skate", L"litter_stop_chance", pc, ini.c_str());
        litter::init(&api, ini);
    };
    constexpr uint64_t kPile = 0xA2706F65BF531252ull;
    const litter::Model* m = litter::find(kPile);
    uint64_t can = 0;
    for (const litter::Model& e : litter::kModels)
        if (!std::strcmp(e.name, "prop_am_drinkable_ecola_can_01a")) can = e.key;
    CHECK(litter::is(kPile) && litter::is(can) && !litter::is(0x28CBDAB914602AC6ull));

    std::puts("through the alley's pile at 7 m/s");
    chance(L"0");
    world = {{1, {kPile}}, {2, {can, {5, 0.05f, 0}}}, {3, {can, {6, 1.5f, 0}}}, {4, {can, {7, 0, 0.9f}}}};
    CHECK(ride(-4, 10, 7, 0) == 0);
    int in_way = 0, left = 0, beside = 0;
    for (int i = 1; i < m->n; ++i) {
        const litter::Piece& p = litter::kPieces[m->first + i];
        const bool off = world[1].gone.count(p.bone) != 0, way = std::fabs(p.mid(1)) < 0.14f + p.reach();
        in_way += way, left += way && !off, beside += !way && off;
    }
    std::printf("  %d pieces in the way, %d of them left, %d taken from beside it\n", in_way, left, beside);
    CHECK(in_way >= 5 && left == 0 && beside == 0 && breaks == in_way);
    int moved = 0;
    for (const auto& [id, t] : world) moved += id >= 100 && std::hypot(t.at.x, t.at.y) > 0.3f;
    CHECK(moved == in_way);
    CHECK(std::hypot(world[2].at.x - 5, world[2].at.y) > 0.5f);  // the can in the way
    CHECK(world[3].at.x == 6 && world[4].at.x == 7);              // the one beside it, and the one on a table
    CHECK(!world[1].dynamic && world[1].at.x == 0);               // the pile itself lies still
    CHECK(stale == 0);

    std::puts("over it in the air, and standing on it");
    world = {{1, {kPile}}};
    breaks = 0;
    ride(-4, 4, 7, 1.0f);
    ride(-0.5f, 0.5f, 0.5f, 0);
    CHECK(breaks == 0 && world.size() == 1);

    std::puts("litter_stop_chance 100");
    chance(L"100");
    world = {{2, {can, {5, 0.05f, 0}}}, {3, {can, {9, 0, 0}}}};
    const int caught = ride(0, 12, 7, 0);
    std::printf("  caught for %d ticks\n", caught);
    CHECK(caught >= 18 && caught <= 24);               // 0.7 s, once
    CHECK(world[2].at.x == 5 && world[3].at.x != 9);   // the next one is knocked away again

    std::puts("road studs");
    world.clear();
    road = {{{5, 0.05f, 0}, 0.095f, 0.02f}, {{9, 1, 0}, 0.095f, 0.02f}};
    const int held = ride(0, 12, 7, 0);
    std::printf("  caught for %d ticks\n", held);
    CHECK(held >= 18 && held <= 24);  // the one in the way, once; not the one beside it
    CHECK(ride(0, 12, 7, 1) == 0);    // over it in the air
    chance(L"0");
    CHECK(ride(0, 12, 7, 0) == 0);
    chance(L"2");
    int falls = 0;
    for (int i = 0; i < 5000; ++i) falls += ride(4, 6.5f, 7, 0) > 0;
    std::printf("  %d of 5000 studs caught her\n", falls);
    CHECK(falls > 60 && falls < 145);
    road.clear();

    std::puts("ground that catches the wheels");
    litter::set_ground(0.01f, "gravel");
    falls = 0;
    for (int i = 0; i < 5000; ++i) falls += ride(0, 10, 7, 0) > 0;
    std::printf("  caught on %d of 5000 stretches of 10 m, once in %.0f m\n", falls, falls ? 50000.0 / falls : 0.0);
    CHECK(falls > 25 && falls < 80);
    CHECK(ride(0, 200, 0.5f, 0) == 0);  // too slow for it
    chance(L"0");
    for (int i = 0; i < 1000; ++i) CHECK(ride(0, 10, 7, 0) == 0);
    chance(L"2");
    litter::set_ground(0, "");
    for (int i = 0; i < 1000; ++i) CHECK(ride(0, 10, 7, 0) == 0);

    std::puts("a game that does not take the speed");
    chance(L"0");
    deaf = true;
    world.clear();
    for (int i = 0; i < 6; ++i) world[10 + i] = {can, {3.0f + 4 * i, 0, 0}};
    ride(0, 30, 7, 0);
    std::printf("  %d pushed with force, the last lies at %.2f\n", forces, world[15].at.x);
    CHECK(forces >= 2 && world[15].at.x != 23);

    std::puts("litter=0");
    deaf = false;
    WritePrivateProfileStringW(L"skate", L"litter", L"0", ini.c_str());
    litter::init(&api, ini);
    world = {{1, {kPile}}};
    breaks = 0;
    ride(-4, 4, 7, 0);
    CHECK(breaks == 0 && !litter::is(kPile));
    DeleteFileW(ini.c_str());
    std::printf(g_fail ? "litter_play_test: %d FAILED\n" : "litter_play_test: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
