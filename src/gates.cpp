#include "gates.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <Windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace gates {
namespace {

// What a native's handler gets (read from the handlers themselves): the arguments, where the answer goes, their number
// (negative = "tell me your hash", no arguments).
struct Call {
    const uint64_t* args;
    uint64_t* out;
    int32_t count;
};
using Native = void (*)(Call*);
using MayUse = uint32_t (*)(void* ped, int32_t state, uint32_t flag);

struct Ask {
    const char* name;
    uint64_t rva;
    uint8_t first[5];
};
constexpr int kAsks = 4;
constexpr Ask kAsk[kAsks] = {
    {"IS_PED_FALLING", 0x04BD0500, {0x56, 0x48, 0x83, 0xEC, 0x30}},
    {"IS_PED_FALLING_OVER", 0x04BD0480, {0x56, 0x48, 0x83, 0xEC, 0x30}},
    {"IS_ENTITY_IN_AIR", 0x03C0DED0, {0x56, 0x57, 0x48, 0x83, 0xEC}},
    {"IS_PED_JUMPING", 0x04BD0EA0, {0x56, 0x48, 0x83, 0xEC, 0x30}},
};
// The engine's "may this ped have this item state now": the phone's own task ends when it says no (0x036A9620), and
// _CAN_PED_ENTER_MOBILE_PHONE_STATE answers with it. State 9 = the phone, -1 / 0 = in general.
constexpr uint64_t kMayUseRva = 0x018D5A50;
constexpr uint8_t kMayUseFirst[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC};
constexpr uint64_t kCanPhone = 0x6F1311684178A291ull;  // (h, i32 state, b) -> b
constexpr int32_t kPhoneState = 9;

const vise_host_api_v1* g_host = nullptr;
bool g_on = false;
void* g_native[kAsks] = {};
void* g_may_use = nullptr;

std::atomic<uint64_t> g_until{0};  // riding until this time: a tick that stops coming ends it
std::atomic<uint64_t> g_lo{0}, g_hi{0};
std::atomic<uint32_t> g_said[kAsks] = {}, g_refused{0};
std::atomic<void*> g_ped{nullptr};       // the game's object of the player, seen during our own question
std::atomic<uint32_t> g_asking{0};       // the thread that asks it
std::atomic<int> g_raw{-1};

void logf(vise_log_level_t level, const char* f, ...) {
    if (!g_host || !g_host->log) return;
    char b[500];
    va_list a;
    va_start(a, f);
    int n = std::snprintf(b, sizeof(b), "[skate] checks: ");
    std::vsnprintf(b + n, sizeof(b) - n, f, a);
    va_end(a);
    vise::Host(g_host).log(level, b);
}

bool riding_now() { return GetTickCount64() < g_until.load(std::memory_order_relaxed); }

template <int I>
void asked(Call* c) {
    const bool look = c && c->args && c->out && c->count >= 0 && riding_now();
    const uint64_t lo = look ? c->args[0] : 0, hi = look ? c->args[1] : 0;  // before: the answer may go in the same place
    reinterpret_cast<Native>(g_native[I])(c);
    if (!look || lo != g_lo.load(std::memory_order_relaxed) || hi != g_hi.load(std::memory_order_relaxed)) return;
    if (!(c->out[0] & 0xFF)) return;
    g_said[I].fetch_add(1, std::memory_order_relaxed);
    c->out[0] = 0;
}
constexpr Native kDetour[kAsks] = {&asked<0>, &asked<1>, &asked<2>, &asked<3>};

uint32_t may_use(void* ped, int32_t state, uint32_t flag) {
    const uint32_t yes = reinterpret_cast<MayUse>(g_may_use)(ped, state, flag);
    if (g_asking.load(std::memory_order_relaxed) == GetCurrentThreadId()) {
        g_ped.store(ped, std::memory_order_relaxed);
        g_raw.store(yes & 0xFF ? 1 : 0, std::memory_order_relaxed);
        return yes;
    }
    if ((yes & 0xFF) || !ped || ped != g_ped.load(std::memory_order_relaxed) || (state != kPhoneState && state > 0) || !riding_now()) return yes;
    g_refused.fetch_add(1, std::memory_order_relaxed);
    return 1;
}

bool hook(const char* name, uint64_t rva, void* detour, void** original, const uint8_t* first, uint32_t n) {
    vise_hook_desc_v1 d{};
    d.size = sizeof(d);
    d.target_rva = rva;
    d.detour = detour;
    d.original = original;
    d.expected = first;
    d.expected_len = n;
    vise_handle_t h{};
    const vise_status_t st = vise::Host(g_host).register_hook(&d, &h);
    if (st != VISE_OK) logf(VISE_LOG_WARN, "%s at image+0x%08llX not taken over: %s", name, static_cast<unsigned long long>(rva), vise_status_name(st));
    return st == VISE_OK;
}

}  // namespace

void init(const vise_host_api_v1* host, const std::wstring& ini_path) {
    g_host = host;
    if (GetPrivateProfileIntW(L"skate", L"board_checks", 1, ini_path.c_str()) == 0) return logf(VISE_LOG_INFO, "off (ini board_checks=0)");
    if (!vise::Host(host).has_hooks()) return logf(VISE_LOG_WARN, "this VISE has no hooks: the phone may close by itself on the board");
    int n = 0;
    for (int i = 0; i < kAsks; ++i)
        n += hook(kAsk[i].name, kAsk[i].rva, reinterpret_cast<void*>(kDetour[i]), &g_native[i], kAsk[i].first, sizeof(kAsk[i].first));
    const bool phone = hook("the phone's check", kMayUseRva, reinterpret_cast<void*>(&may_use), &g_may_use, kMayUseFirst, sizeof(kMayUseFirst));
    g_on = n || phone;
    logf(VISE_LOG_INFO, "%d of %d questions and the phone's check (%s) answered for her while she rides (ini board_checks)", n, kAsks, phone ? "yes" : "no");
}

void tick(bool riding, const vise::NativeHandle& ped) {
    if (!g_on) return;
    static bool was = false;
    static ULONGLONG next_ask = 0, next_log = 0;
    static uint32_t shown[kAsks + 1] = {};
    static int raw = -1;
    const ULONGLONG now = GetTickCount64();
    if (!riding) {
        g_until.store(0, std::memory_order_relaxed);
        if (was) g_ped.store(nullptr, std::memory_order_relaxed), raw = -1;
        was = false;
        return;
    }
    g_lo.store(ped.lo, std::memory_order_relaxed);
    g_hi.store(ped.hi, std::memory_order_relaxed);
    if (!was) next_ask = 0, next_log = now + 1000;
    was = true;
    if (g_may_use && now >= next_ask) {  // whose object it is, and what the game itself would say
        next_ask = now + 1000;
        vise::NativeCall c;
        c.push_handle(ped);
        c.push_i32(kPhoneState);
        c.push_bool(true);
        g_asking.store(GetCurrentThreadId(), std::memory_order_relaxed);
        const vise_status_t st = vise::Host(g_host).invoke_native(kCanPhone, c);
        g_asking.store(0, std::memory_order_relaxed);
        if (st == VISE_OK && g_raw.load() != raw) {
            raw = g_raw.load();
            logf(VISE_LOG_INFO, "the phone on the board: the game itself says %s", raw ? "yes" : "no");
        }
    }
    g_until.store(now + 400, std::memory_order_relaxed);
    if (now < next_log) return;
    next_log = now + 5000;
    char b[300] = "";
    int n = 0;
    bool more = false;
    for (int i = 0; i <= kAsks; ++i) {
        const uint32_t v = i < kAsks ? g_said[i].load() : g_refused.load();
        more |= v && !shown[i];
        shown[i] = v;
        if (v && n < 250) n += std::snprintf(b + n, sizeof(b) - n, " %s %u", i < kAsks ? kAsk[i].name : "phone refused", v);
    }
    if (more) logf(VISE_LOG_INFO, "answered for her so far:%s", b);
}

}  // namespace gates
