#include "cardio.hpp"

#include "board.hpp"  // board::game_image()
#include "cardio_core.hpp"
#include "third_party/training_levels.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace cardio {
namespace {

namespace tr = vise_menu::training;
constexpr uint64_t GET_PLAYER_CHARACTER_HASH = 0x6BB683FC651CCE47ull;  // i32 -> u32
constexpr uint64_t GET_CLOCK_DAY_OF_MONTH = 0x3ABB7F5A20D02869ull;     // -> i32
constexpr int kLucia = 1;  // workouts are stored for her only

struct State {
    const vise_host_api_v1* host = nullptr;
    bool enabled = false;
    Rules rules;
    Progress progress;
    tr::ArenaScanner scanner;
    bool ready = false, seen = false;
    tr::SkillValue last{};
    double clock = 0.0, next_poll = 0.0, next_record = 0.0;
    int who = -1;  // 0 Jason, 1 Lucia
    int day = -1;
    Due told = Due::no;
};
State& S() {
    static State s;
    return s;
}

void logf(vise_log_level_t lvl, const char* fmt, ...) {
    if (!S().host) return;
    char buf[512];
    std::va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    vise::Host(S().host).log(lvl, std::string("[skate] cardio: ") + buf);
}

tr::ArenaQueryCache& cache() {
    static tr::ArenaQueryCache c;
    return c;
}

// The memory access below is VISE Menu's (training_levels.cpp, MIT, from ACDevkit/Kerosene).
bool read_bytes(void*, std::uintptr_t a, void* out, std::size_t n) noexcept {
    if (a < 0x10000u || !out || !n) return false;
    SIZE_T got = 0;
    const bool ok = ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(a), out, n, &got) && got == n;
    if (!ok) cache().note_read_fault(a, n);
    return ok;
}
bool replace_bytes(void*, std::uintptr_t a, const void* before, const void* after, std::size_t n) noexcept {
    unsigned char cur[sizeof(tr::SkillValue)]{};
    if (!before || !after || !n || n > sizeof(cur) || !read_bytes(nullptr, a, cur, n)) return false;
    SIZE_T got = 0;
    return std::memcmp(before, cur, n) == 0 &&
           WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(a), after, n, &got) && got == n;
}
tr::ArenaBounds query_arena(void*) noexcept {
    const std::uintptr_t image = board::game_image();
    std::uintptr_t base = 0;
    std::size_t size = 0;
    tr::ArenaBounds want{};
    if (image && read_bytes(nullptr, image + tr::kArenaBaseRva, &base, sizeof(base)) &&
        read_bytes(nullptr, image + tr::kArenaSizeRva, &size, sizeof(size)))
        want = {base, size, image + tr::kMapTypeRva};
    try {
        return cache().poll(want, GetTickCount64(), [](std::uintptr_t at) noexcept {
            tr::ArenaRegionProbe p{};
            MEMORY_BASIC_INFORMATION m{};
            if (!VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof(m)) || m.State != MEM_COMMIT ||
                (m.Type != MEM_PRIVATE && m.Type != MEM_MAPPED) ||
                (m.Protect != PAGE_READWRITE && m.Protect != PAGE_WRITECOPY))
                return p;
            p.begin = reinterpret_cast<std::uintptr_t>(m.BaseAddress);
            p.end = p.begin + m.RegionSize;
            p.acceptable = p.begin <= at && p.end > at;
            return p;
        });
    } catch (...) {
        cache().invalidate();
        return {};
    }
}
tr::ArenaOps ops() noexcept {
    tr::ArenaOps o{};
    o.query_arena = &query_arena;
    o.read_bytes = &read_bytes;
    o.replace_bytes = &replace_bytes;
    return o;
}

int game_day() {
    vise::NativeCall c;
    if (vise::Host(S().host).invoke_native(GET_CLOCK_DAY_OF_MONTH, c) != VISE_OK) return -1;
    const int d = static_cast<int32_t>(c.ctx.returns[0]);
    return d >= 0 && d <= 31 ? d : -1;
}

}  // namespace

int playing(const vise_host_api_v1* host) {
    vise::NativeCall c;
    c.push_i32(0);
    if (vise::Host(host).invoke_native(GET_PLAYER_CHARACTER_HASH, c) != VISE_OK) return -1;
    for (int i = 0; i < tr::kCharacterCount; ++i)
        if (static_cast<uint32_t>(c.ctx.returns[0]) == tr::kCharacterHashes[i]) return i;
    return -1;
}

bool record(int& who, int& level, int& workouts) {
    const State& s = S();
    if (!s.enabled || !s.ready || !s.seen || s.who < 0) return false;
    who = s.who, level = s.last.level, workouts = s.last.sessions;
    return true;
}

void init(const vise_host_api_v1* host, const std::wstring& ini) {
    State& s = S();
    s.host = host;
    s.enabled = GetPrivateProfileIntW(L"skate", L"cardio", 1, ini.c_str()) != 0;
    const int min = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"skate", L"cardio_minutes", 10, ini.c_str())), 1, 120);
    s.rules.need_s = 60.0f * static_cast<float>(min);
    if (s.enabled)
        logf(VISE_LOG_INFO, "on: %d min of moving on the board = one cardio workout for Lucia, at most one per in-game day "
                            "(ini cardio, cardio_minutes)", min);
    else
        logf(VISE_LOG_INFO, "off (ini cardio=0)");
}

void tick(bool playable, bool on_board, float speed, float dt) {
    State& s = S();
    if (!s.enabled || !s.host) return;
    if (std::isfinite(dt) && dt > 0.0f) s.clock += std::min(dt, 1.0f);
    if (!playable) return;

    if (s.clock >= s.next_poll) {
        s.next_poll = s.clock + 1.0;
        const int who = playing(s.host);
        if (who != s.who) s.who = who, s.ready = s.seen = false, s.next_record = s.clock;
        s.day = who == kLucia ? game_day() : -1;
    }
    if (s.who < 0) return;
    const char* name = tr::kCharacterNames[s.who];
    if (s.clock >= s.next_record) {
        // Checking the story memory may be slow (it is large): rarely once the record is found, and more rarely on foot.
        s.ready = (s.scanner.poll(s.clock, 1u << s.who, true, ops()) & (1u << s.who)) != 0;
        s.next_record = s.clock + (!s.ready ? 0.1 : on_board ? 10.0 : 30.0);
        tr::SkillValue now{};
        if (s.ready && s.scanner.read_skill(s.who, tr::Skill::Cardio, now, ops())) {
            if (!s.seen)
                logf(VISE_LOG_INFO, "%s's record: level %d of 4, points %d, workouts %d", name, now.level + 1, now.points, now.sessions);
            else if (!(now == s.last))
                logf(VISE_LOG_INFO, "the game changed %s's record: level %d -> %d, points %d -> %d, workouts %d -> %d (%s)",
                     name, s.last.level + 1, now.level + 1, s.last.points, now.points, s.last.sessions, now.sessions,
                     on_board ? "on the board" : "off the board");
            s.seen = true;
            s.last = now;
        } else {
            s.ready = false;
        }
    }
    if (!s.ready || s.day < 0 || s.who != kLucia) return;

    const Due due = step(s.progress, s.rules, on_board, speed, dt, s.day, s.last.sessions);
    if (due != s.told && (due == Due::already_today || due == Due::level_full))
        logf(VISE_LOG_INFO, "%s", due == Due::already_today ? "ride done, but today's workout already counted: it counts tomorrow"
                                                          : "ride done, but this level has all its workouts: nothing added");
    s.told = due;
    if (due != Due::workout) return;

    tr::SkillValue before{};
    if (!s.scanner.read_skill(kLucia, tr::Skill::Cardio, before, ops()) || before.sessions >= s.rules.max_sessions) return;
    tr::SkillValue want = before;
    ++want.sessions;
    const tr::WriteResult w = s.scanner.write_skill(kLucia, tr::Skill::Cardio, want, ops());
    if (w.ok) {
        s.last = want;
        logf(VISE_LOG_INFO, "workout finished on the board: workouts %d -> %d (level %d, points %d unchanged)", before.sessions,
             want.sessions, want.level + 1, want.points);
    } else {
        logf(VISE_LOG_WARN, "workout NOT stored: the record changed or could not be written; the next ride tries again");
    }
    finished(s.progress, s.day);  // also after a failure: no retry every tick
}

}  // namespace cardio
