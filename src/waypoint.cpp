#include "waypoint.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <Windows.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace waypoint {
namespace {

constexpr uint64_t IS_WAYPOINT_ACTIVE = 0x3954A11BDFD4E440ull;         // -> b
constexpr uint64_t GET_WAYPOINT_COORDS = 0x3C0878C4D64CF2F8ull;        // -> v3
constexpr uint64_t VISE_START_GPS_ROUTE = 0x5649534547505331ull;       // i32 slot, u32 colour, u32 flags, v3, h -> i32
constexpr uint64_t HAS_ROUTE_IN_GPS_SLOT = 0xA62271C0366ECBA9ull;      // i32 -> b
constexpr uint64_t IS_PENDING_ROUTE = 0x985F76BAEAD4B959ull;           // i32 -> b
constexpr uint64_t GET_ROUTE_LENGTH = 0x8831E3130CC3E2F3ull;           // i32 -> f32
constexpr uint64_t SET_ROUTE_ENABLED = 0x6EE1E720B7892B16ull;          // i32, b
constexpr uint64_t STOP_ROUTE_IN_GPS_SLOT = 0xFD65655FBAC675BEull;     // i32

// 1.0.2.1 has four slots (0 the waypoint, 1 missions, 2 Street Scene and the Contractor's plugin); a higher number
// writes past the array and crashes the game.
constexpr int kSlot = 3;
constexpr uint32_t kColour = 0x2799C363u;  // what the game gives the waypoint's route
// The waypoint route's flags are 0xFFFFFFFB; bit 1 hides a route on foot (image+0x2A5D026).
constexpr uint32_t kFlags = 0xFFFFFFFBu & ~2u;
constexpr ULONGLONG kPollMs = 250, kRetryMs = 10000;
constexpr int kTries = 3;

struct State {
    const vise_host_api_v1* host = nullptr;
    bool on = false;
    std::wstring trying;  // exists only while the first route starts: found at launch = the game went down there
    ULONGLONG next_poll = 0, started_at = 0;
    bool started = false, told = false, proven = false;
    int tries = 0;
    vise::Vec3 to{};
};
State g;

void logf(const char* fmt, ...) {
    char b[320];
    std::va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    vise::Host(g.host).log(VISE_LOG_INFO, std::string("[skate] minimap route: ") + b);
}
bool call(uint64_t hash, vise::NativeCall& c) { return vise::Host(g.host).invoke_native(hash, c) == VISE_OK; }
bool slot_is(uint64_t hash) {
    vise::NativeCall c;
    c.push_i32(kSlot);
    return call(hash, c) && c.return_bool(0);
}

// Once per start: the game flips the slot's "in use" bit here, so stopping a free slot would mark it used.
void stop(const char* why) {
    if (!g.started) return;
    g.started = g.told = false;
    vise::NativeCall c;
    c.push_i32(kSlot);
    const bool ok = call(STOP_ROUTE_IN_GPS_SLOT, c);
    if (!g.proven) DeleteFileW(g.trying.c_str());  // started and stopped without going down
    logf("off (%s)%s", why, ok ? "" : ": the call failed");
}

void start(const vise::Vec3& to, ULONGLONG now) {
    ++g.tries;
    if (!g.proven) {
        const HANDLE f = CreateFileW(g.trying.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    }
    vise::NativeCall c;
    c.push_i32(kSlot);
    c.push_u32(kColour);
    c.push_u32(kFlags);
    c.push_vec3(to);
    c.push_handle({});
    g.to = to;
    g.started_at = now;
    g.told = false;
    const bool ok = call(VISE_START_GPS_ROUTE, c) && c.return_i32(0) == 1;
    g.started = ok;
    if (!ok) DeleteFileW(g.trying.c_str());
    if (ok) {
        vise::NativeCall e;
        e.push_i32(kSlot);
        e.push_bool(true);
        call(SET_ROUTE_ENABLED, e);
    }
    logf("to (%.0f, %.0f, %.0f), slot %d: %s", to.x, to.y, to.z, kSlot, ok ? "asked for" : "the start call failed");
}

}  // namespace

void init(const vise_host_api_v1* host, const std::wstring& ini) {
    g = State{};
    g.host = host;
    g.on = GetPrivateProfileIntW(L"skate", L"minimap_route", 1, ini.c_str()) != 0;
    g.trying = ini + L".route-trying";
    if (g.on && GetFileAttributesW(g.trying.c_str()) != INVALID_FILE_ATTRIBUTES) {
        DeleteFileW(g.trying.c_str());
        g.on = false;
        logf("off for this run: the game stopped while the last run started its first route");
        return;
    }
    logf("%s while skating (ini minimap_route)", g.on ? "on" : "off");
}

void tick(bool playable, bool skating) {
    if (!g.on || !g.host || !playable) return;
    const ULONGLONG now = GetTickCount64();
    if (skating && now < g.next_poll) return;
    g.next_poll = now + kPollMs;

    vise::NativeCall active, at;
    if (!skating) {
        g.tries = 0;
        return stop("not skating");
    }
    if (!call(IS_WAYPOINT_ACTIVE, active)) return;
    const vise::Vec3 to = active.return_bool(0) && call(GET_WAYPOINT_COORDS, at) ? at.return_vec3(0) : vise::Vec3{};
    if (!std::isfinite(to.x + to.y + to.z) || (to.x == 0.0f && to.y == 0.0f)) {
        g.tries = 0;
        return stop("no waypoint");
    }
    const bool moved = std::hypot(to.x - g.to.x, to.y - g.to.y) > 1.0f;
    if (moved) g.tries = 0;
    if (g.started && moved) stop("the waypoint moved");

    if (!g.started) {
        if (g.tries >= kTries || (g.tries && now - g.started_at < kRetryMs)) return;
        if (slot_is(HAS_ROUTE_IN_GPS_SLOT)) {
            if (!g.told) logf("slot %d holds another mod's route: left alone", kSlot);
            g.told = true;
            return;
        }
        return start(to, now);
    }
    if (!g.proven && now - g.started_at >= 5000) {
        DeleteFileW(g.trying.c_str());
        g.proven = true;
    }
    if (slot_is(HAS_ROUTE_IN_GPS_SLOT)) {
        if (!g.told) {
            vise::NativeCall len;
            len.push_i32(kSlot);
            logf("the game has it, %.0f m, after %llu ms", call(GET_ROUTE_LENGTH, len) ? len.return_f32(0) : -1.0f,
                 now - g.started_at);
        }
        g.told = true;
    } else if (!g.told && now - g.started_at >= kRetryMs) {
        logf("none after %llu s (%s), try %d of %d", kRetryMs / 1000,
             slot_is(IS_PENDING_ROUTE) ? "still working on it" : "not being worked out", g.tries, kTries);
        stop("no route");
    }
}

}  // namespace waypoint
