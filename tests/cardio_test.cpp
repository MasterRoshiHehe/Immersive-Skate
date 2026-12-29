// cardio_core.hpp rules, and cardio.cpp against a made-up game image and story memory (no VISE, no game).
#include "../src/cardio.hpp"
#include "../src/cardio_core.hpp"
#include "../src/strength_core.hpp"
#include "../src/third_party/training_levels.hpp"

#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

namespace tr = vise_menu::training;
static uintptr_t image;
namespace board { uintptr_t game_image() { return image; } }

static int fails;
#define CK(x) do { const bool o = (x); std::printf("%s %s\n", o ? "ok  " : "FAIL", #x); fails += !o; } while (0)

static uint32_t who = tr::kCharacterHashes[1];
static int day = 5;
static std::string logs;
static vise_status_t VISE_CALL native(void*, uint64_t h, vise_native_ctx_v1* c) {
    c->returns[0] = h == 0x6BB683FC651CCE47ull ? who : h == 0x3ABB7F5A20D02869ull ? static_cast<uint64_t>(day) : 0;
    return VISE_OK;
}
static void VISE_CALL log(void*, vise_log_level_t, vise_str_view_t m) { logs.append(m.data, m.len); logs += '\n'; }

static vise_status_t VISE_CALL emit(void*, vise_str_view_t n, vise_str_view_t p, uint32_t) { logs += "EVENT " + std::string(n.data, n.len) + " " + std::string(p.data, p.len) + "\n"; return VISE_OK; }

static void ride(float seconds, float speed = 5.0f, bool board = true, bool playable = true) {
    for (float t = 0; t < seconds; t += 0.05f) cardio::tick(playable, board, speed, 0.05f);
}

int wmain(int, wchar_t** argv) {
    {
        cardio::Rules r;
        cardio::Progress p;
        CK(cardio::step(p, r, true, 0.5f, 0.1f, 1, 0) == cardio::Due::no && p.ridden_s == 0.0f);
        CK(cardio::step(p, r, false, 9.0f, 0.1f, 1, 0) == cardio::Due::no && p.ridden_s == 0.0f);
        CK(cardio::step(p, r, true, NAN, 0.1f, 1, 0) == cardio::Due::no && p.ridden_s == 0.0f);
        cardio::step(p, r, true, 5.0f, 30.0f, 1, 0);
        CK(p.ridden_s <= 0.11f);  // a long hitch is not a long ride
        p.ridden_s = r.need_s;
        CK(cardio::step(p, r, false, 0, 0.1f, 1, 3) == cardio::Due::level_full);
        CK(cardio::step(p, r, false, 0, 0.1f, 1, 2) == cardio::Due::workout);
        cardio::finished(p, 1);
        p.ridden_s = r.need_s;
        CK(cardio::step(p, r, false, 0, 0.1f, 1, 2) == cardio::Due::already_today);
        CK(cardio::step(p, r, false, 0, 0.1f, 2, 2) == cardio::Due::workout);
    }
    auto grab = [](size_t n) { return static_cast<char*>(VirtualAlloc(nullptr, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)); };
    image = reinterpret_cast<uintptr_t>(grab(0xABD0000));
    const size_t size = 3u << 20;
    char* arena = grab(size);
    *reinterpret_cast<char**>(image + tr::kArenaBaseRva) = arena;
    *reinterpret_cast<size_t*>(image + tr::kArenaSizeRva) = size;
    tr::Record* rec[2];
    {
        char* map = arena + 0x210000;
        auto* h = reinterpret_cast<tr::MapHeader*>(map);
        *h = {image + tr::kMapTypeRva, 2, 4, sizeof(tr::MapEntry), 0, 0};
        auto* e = reinterpret_cast<tr::MapEntry*>(h + 1);
        for (int i = 0; i < 2; ++i) {
            auto* o = reinterpret_cast<tr::Owner*>(arena + 0x1000 + i * 0x1000);
            char* ph = arena + 0x8000 + i * 0x1000;
            e[i] = {1, tr::kCharacterHashes[i], reinterpret_cast<uintptr_t>(o)};
            o->character = tr::kCharacterHashes[i];
            o->index = static_cast<uint32_t>(i);
            o->scope = tr::kScopeHashes[i];
            o->physique = reinterpret_cast<uintptr_t>(ph);
            rec[i] = reinterpret_cast<tr::Record*>(ph + 8);
            rec[i]->character = tr::kCharacterHashes[i];
            rec[i]->cardio = {1, 40, 1};
            rec[i]->update_stamp = 77;
        }
    }
    const std::vector<char> before(arena, arena + size);
    vise_host_api_v1 h{};
    h.size = sizeof(h);
    h.abi_major = 1;
    h.log = log;
    h.invoke_native = native;
    h.emit_event = emit;
    cardio::init(&h, argv[1]);  // cardio_minutes=1

    auto same_but = [&](int sessions) {  // the whole story memory is untouched, except Lucia's workout count
        std::vector<char> now(arena, arena + size);
        auto* s = reinterpret_cast<int32_t*>(now.data() + (reinterpret_cast<char*>(&rec[1]->cardio.sessions) - arena));
        if (*s != sessions) return false;
        *s = 1;
        return now == before;
    };
    ride(50);
    CK(same_but(1));
    ride(40, 0.2f);
    ride(40, 5, false);
    ride(40, 5, true, false);
    CK(same_but(1));  // standing, off the board and paused do not count
    who = tr::kCharacterHashes[0];
    ride(90);
    CK(same_but(1));  // Jason: nothing stored
    int w = -1, lv = -1, n = -1;
    CK(cardio::record(w, lv, n) && w == 0 && lv == 1 && n == 1 && logs.find("Jason's record: level 2") != std::string::npos);
    who = tr::kCharacterHashes[1];
    ride(20);
    CK(same_but(2));
    CK(cardio::record(w, lv, n) && w == 1 && n == 2);
    who = 0x1234;
    ride(2);
    CK(cardio::playing(&h) == -1 && !cardio::record(w, lv, n));
    who = tr::kCharacterHashes[1];
    ride(90);
    CK(same_but(2));  // same in-game day
    day = 6;
    ride(3);
    CK(same_but(3));
    day = 7;
    ride(90);
    CK(same_but(3));  // full level: never past the record's limit, level untouched
    rec[1]->cardio = {2, 0, 0};  // the game raises the level itself; the record is read every 10 s
    ride(12);
    CK(rec[1]->cardio.level == 2 && rec[1]->cardio.sessions == 1);
    *reinterpret_cast<char**>(image + tr::kArenaBaseRva) = nullptr;  // story memory gone (loading)
    day = 8;
    ride(90);
    CK(rec[1]->cardio.sessions == 1);
    // strength from pushing over hard ground
    {
        using ground::Kind;
        strength::Rules r;
        strength::Progress p;
        CK(!strength::push(p, r, Kind::smooth, 5, 1) && !strength::push(p, r, Kind::grass, 5, 1) && p.part == 0);
        CK(!strength::push(p, r, Kind::sand, .1f, 1) && !strength::push(p, r, Kind::sand, NAN, 1) && !strength::push(p, r, Kind::sand, .8f, -1));
        int n = 0;
        while (strength::push(p, r, Kind::rough, 4, 1)) ++n;
        CK(n >= 299 && n <= 301 && std::fabs(p.part - .1f) < 1e-4f);  // a tenth of a workout, then no more that day
        n = 0;
        while (strength::push(p, r, Kind::sand, .8f, 2)) ++n;
        CK(n >= 149 && n <= 151 && std::fabs(p.part - .2f) < 1e-4f);
        for (int d = 3; d < 14; ++d) while (strength::push(p, r, Kind::loose, 3, d)) {}
        CK(p.part == 1);  // never more than one workout waits
        CK(strength::due(p, r, 1, 2) && !strength::due(p, r, 1, 3) && !strength::due(p, r, 3, 0) && !strength::due(p, r, 4, 0));
    }
    *reinterpret_cast<char**>(image + tr::kArenaBaseRva) = arena;
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    const std::wstring file = std::wstring(dir) + L"vise_strength_test.ini";
    DeleteFileW(file.c_str());
    cardio::init_strength(argv[1], file);  // strength_pushes=100, strength_day_percent=50
    rec[1]->strength = {1, 5, 1}, rec[1]->body = 4;  // as the game keeps it: 4 x level + weight
    rec[0]->strength = {1, 0, 0};
    day = 10;
    ride(40, 0);
    const std::vector<char> before2(arena, arena + size);
    auto only = [&](int workouts) {
        std::vector<char> now(arena, arena + size);
        auto* s = reinterpret_cast<int32_t*>(now.data() + (reinterpret_cast<char*>(&rec[1]->strength.sessions) - arena));
        if (*s != workouts) return false;
        *s = 1;
        return now == before2;
    };
    auto pushes = [&](int k, ground::Kind kind, float v) { for (int i = 0; i < k; ++i) cardio::pushed(kind, v), ride(.1f, 0); };
    pushes(300, ground::Kind::smooth, 5);
    pushes(300, ground::Kind::rough, 0);
    CK(only(1));
    pushes(300, ground::Kind::rough, 4);
    ride(25, 0);
    CK(only(1) && logs.find("50.0% of a workout so far") != std::string::npos && logs.find("enough for today") != std::string::npos);
    cardio::init_strength(argv[1], file);  // the game started again: the same day stays used up
    CK(logs.find("50% so far") != std::string::npos);
    pushes(100, ground::Kind::sand, .8f);
    ride(12, 0);
    CK(only(1));
    day = 11;
    ride(2, 0);
    pushes(26, ground::Kind::sand, .8f);
    ride(12, 0);
    CK(only(2));  // one more workout, nothing else in the story memory touched
    who = tr::kCharacterHashes[0], day = 12;
    ride(12, 0);
    pushes(200, ground::Kind::sand, .8f);
    ride(12, 0);
    CK(only(2) && rec[0]->strength.sessions == 0);
    who = tr::kCharacterHashes[1];
    rec[1]->strength = {3, 0, 0};  // the game's top level: only the gym from here
    ride(12, 0);
    for (day = 13; day < 17; ++day) ride(2, 0), pushes(60, ground::Kind::sand, .8f);
    ride(12, 0);
    CK(rec[1]->strength.level == 3 && rec[1]->strength.sessions == 0 && logs.find("kept until") != std::string::npos);
    {   // the tiny gains: Jason too, one landing and one hand plant, to the gym script
        who = tr::kCharacterHashes[0], day = 20, ride(12, 0), logs.clear();
        cardio::moves(200, 1), ride(.5f), cardio::moves(100, 0), ride(.1f);
        cardio::moves(600, 1), ride(.5f), cardio::moves(100, 0), ride(.1f);
        cardio::pushed(ground::Kind::smooth, 4);
        ride(11, 0);
        CK(logs.find("EVENT training.small {\"source\":\"skate\",\"who\":\"jason\",\"muscles\":{\"thighs\":0.0012000,") != std::string::npos && logs.find("\"shoulders\":0.0100000") != std::string::npos);
        CK(logs.find("today 1 pushes, 1 landings, 1 s of riding, 1 inverts") != std::string::npos);
        logs.clear(), cardio::pushed(ground::Kind::smooth, 4), who = tr::kCharacterHashes[1], ride(2, 0);
        CK(logs.find("\"who\":\"jason\"") != std::string::npos);  // sent before she takes over
        logs.clear(), ride(20, 0);
        CK(logs.find("EVENT") == std::string::npos);
    }
    DeleteFileW(file.c_str());
    std::puts(logs.c_str());
    std::printf("failures %d\n", fails);
    return fails;
}
