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
#include <iterator>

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

// Is Leonida's own camera on screen: no arguments. The wheel's state refuses to start, and ends, on a no.
constexpr uint64_t kCamRva = 0x03CD4260;
constexpr uint8_t kCamFirst[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00};
// _IS_PED_ACTIVE(ped, i32 flags): the wheel's state asks it with 1026.
constexpr uint64_t kActiveRva = 0x04BCFBB0;
constexpr uint8_t kActiveFirst[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x38, 0x83, 0x79, 0x10, 0x00};
constexpr int32_t kActiveFlags = 1026;

// "Is this weapon only for the hands": a weapon without flag 0x81 in its info. Asked wherever the game puts weapons away,
// throws them down or counts them (about 30 callers). Three kinds of desc, told apart as the game's 0x050E13C0 does:
// +8 a weapon object (+0x28 its row), else +0x10 an inventory item (+0x78 its row), else +0x18 the row. Row +0x20 = hash.
constexpr uint64_t kHandsOnlyRva = 0x01138050;
constexpr uint8_t kHandsOnlyFirst[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x01, 0x48, 0x89, 0xCE, 0x48, 0x85, 0xC0};
constexpr uint32_t kBoardWeapon = 0x470A611A;  // weaponspec_melee_skateboard
using HandsOnly = uint32_t (*)(void* desc);
void* g_hands_only = nullptr;
bool g_stays = false;
std::atomic<uint32_t> g_stays_said{0};

// The game's screens: *(image + this) = their keeper, +0x20 the list of {u32 name hash, screen*}, +0x28 u16 how many.
// A screen's byte +0x3A: 2 = shown (the game's own test for its menus, 0x027899B0 and 0x04EC8AB0).
constexpr uint64_t kScreensRva = 0x0999ABD8;
struct Screen {
    uint32_t hash;
    const char* name;
};
constexpr Screen kMenus[] = {{0x4CE02008, "shop_menu"}, {0x01C46AD2, "pause_menu"}, {0xD18A333E, "help_menu"}, {0x7B28CD27, "menu 7B28CD27"}, {0x40F57733, "menu 40F57733"}};  // the ones those tests name

const vise_host_api_v1* g_host = nullptr;
bool g_on = false;
void* g_native[kAsks] = {};
void* g_may_use = nullptr;

std::atomic<uint64_t> g_until{0};  // riding until this time: a tick that stops coming ends it
std::atomic<uint64_t> g_lo{0}, g_hi{0};
std::atomic<uint32_t> g_said[kAsks] = {}, g_refused{0}, g_cam_said{0}, g_active_said{0};
Native g_cam = nullptr, g_active = nullptr;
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

bool ours() { return g_asking.load(std::memory_order_relaxed) == GetCurrentThreadId(); }

void cam_asked(Call* c) {
    const bool look = c && c->out && c->count >= 0 && riding_now() && !ours();
    g_cam(c);
    if (!look || (c->out[0] & 0xFF)) return;
    g_cam_said.fetch_add(1, std::memory_order_relaxed);
    c->out[0] = 1;
}

void active_asked(Call* c) {
    const bool look = c && c->args && c->out && c->count >= 0 && riding_now() && !ours() && static_cast<int32_t>(c->args[2]) == kActiveFlags &&
                      c->args[0] == g_lo.load(std::memory_order_relaxed) && c->args[1] == g_hi.load(std::memory_order_relaxed);
    g_active(c);
    if (!look || (c->out[0] & 0xFF)) return;
    g_active_said.fetch_add(1, std::memory_order_relaxed);
    c->out[0] = 1;
}

template <int I>
void asked(Call* c) {
    const bool look = c && c->args && c->out && c->count >= 0 && riding_now() && !ours();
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
    if (ours()) {
        g_ped.store(ped, std::memory_order_relaxed);
        g_raw.store(yes & 0xFF ? 1 : 0, std::memory_order_relaxed);
        return yes;
    }
    if ((yes & 0xFF) || !ped || ped != g_ped.load(std::memory_order_relaxed) || (state != kPhoneState && state > 0) || !riding_now()) return yes;
    g_refused.fetch_add(1, std::memory_order_relaxed);
    return 1;
}

uint32_t hands_only(void* desc) {
    if (desc) {
        auto at = [](const void* p, size_t n) { return *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(p) + n); };
        const uint8_t *object = at(desc, 8), *item = at(desc, 0x10);
        const uint8_t* row = object ? at(object, 0x28) : item ? at(item, 0x78) : at(desc, 0x18);
        if (row && *reinterpret_cast<const uint32_t*>(row + 0x20) == kBoardWeapon) {
            g_stays_said.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
    }
    return reinterpret_cast<HandsOnly>(g_hands_only)(desc);
}

template <class T>
bool peek(uint64_t at, T* to, size_t n = 1) {  // the game may take a screen away meanwhile: no pointer of its is trusted
    SIZE_T got = 0;
    return at > 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), to, n * sizeof(T), &got) && got == n * sizeof(T);
}
struct Entry {
    uint32_t hash, pad;
    uint64_t screen;
};
int screens(Entry* to, int most) {
    static const uint64_t image = reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
    uint64_t keeper = 0, list = 0;
    uint16_t n = 0;
    if (!peek(image + kScreensRva, &keeper) || !peek(keeper + 0x20, &list) || !peek(keeper + 0x28, &n) || !n || n > most || !peek(list, to, n)) return 0;
    return n;
}
bool shown(const Entry& e) {
    uint8_t state = 0;
    return peek(e.screen + 0x3A, &state) && state == 2;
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

// The questions the wheel's and the phone's own code ask (the wheel: 973ba46b f_3bb6a2 with 947d f_18ca62; the phone:
// 973ba46b f_7ee9ea, f_792ff5, f_441ac2). `want` = the answer that lets them open.
enum class Form { none, ped, ped_i32, ped_state, hash };
struct Condition {
    const char* name;
    uint64_t hash;
    Form form;
    int32_t arg;
    bool want;
};
constexpr Condition kConditions[] = {
    {"GTA camera", 0xB7CB1BED799F158Eull, Form::none, 0, true},
    {"active", 0x2E7315027B8AAD03ull, Form::ped_i32, kActiveFlags, true},
    {"dead", 0x7736AFC7CCE82124ull, Form::ped_i32, 1, false},
    {"ragdoll", 0xA7E3A4AAB81B1688ull, Form::ped, 0, false},
    {"falling", 0x0E3B205C046D5EFDull, Form::ped, 0, false},
    {"melee", 0xE152AEA6B1DF64D3ull, Form::ped, 0, false},
    {"cinematic", 0xCE552407408387F8ull, Form::none, 0, false},
    {"may enter phone", kCanPhone, Form::ped_state, -1, true},
    {"may use phone", 0xC8FCA87ACD4A3FA2ull, Form::ped, 0, true},
    {"phone out", 0x7D0DA88AD501AD08ull, Form::ped, 0, false},
    {"phone key on", 0xDFE5F354C7FB0E05ull, Form::hash, 0x05FA5BA2, true},
    {"running", 0xE890D75D3AD79003ull, Form::ped, 0, false},
    {"sprinting", 0xD3F03E97A81BA832ull, Form::ped, 0, false},
    {"aiming", 0x4A3021953243129Dull, Form::ped, 0, false},
    {"carrying", 0xC422CF44DBFC497Full, Form::ped, 0, false},
    {"swimming", 0xED6A4B3D621CD89Cull, Form::ped, 0, false},
};
constexpr int kConditionCount = static_cast<int>(std::size(kConditions));
vise::NativeHandle g_player{};

// One bit a condition: `yes` = what the game itself says, `failed` = the call did not go through.
void ask_all(uint32_t& yes, uint32_t& failed) {
    yes = failed = 0;
    const Raw raw;
    for (int i = 0; i < kConditionCount; ++i) {
        const Condition& q = kConditions[i];
        vise::NativeCall c;
        if (q.form == Form::ped || q.form == Form::ped_i32 || q.form == Form::ped_state) c.push_handle(g_player);
        if (q.form == Form::ped_i32 || q.form == Form::ped_state) c.push_i32(q.arg);
        if (q.form == Form::ped_state) c.push_bool(false);
        if (q.form == Form::hash) c.push_u32(static_cast<uint32_t>(q.arg));
        if (vise::Host(g_host).invoke_native(q.hash, c) != VISE_OK) failed |= 1u << i;
        else if (c.return_bool(0)) yes |= 1u << i;
    }
}
void say_all(const char* what, uint32_t yes, uint32_t failed) {
    char against[400] = "", all[400] = "";
    int a = 0, b = 0;
    for (int i = 0; i < kConditionCount; ++i) {
        const Condition& q = kConditions[i];
        const bool on = yes >> i & 1, bad = failed >> i & 1;
        if (b < 360) b += std::snprintf(all + b, sizeof(all) - b, "%s %s=%s", b ? "," : "", q.name, bad ? "?" : on ? "1" : "0");
        if (!bad && on != q.want && a < 360) a += std::snprintf(against + a, sizeof(against) - a, "%s %s", a ? "," : "", q.name);
    }
    logf(VISE_LOG_INFO, "%s:%s", what, all);
    logf(VISE_LOG_INFO, "%s: against the wheel or the phone:%s", what, a ? against : " nothing");
}

}  // namespace

Raw::Raw() { g_asking.store(GetCurrentThreadId(), std::memory_order_relaxed); }
Raw::~Raw() { g_asking.store(0, std::memory_order_relaxed); }

void note(const char* what) {
    static int left = 40;
    if (!g_on || !g_player.valid() || left <= 0) return;
    --left;
    uint32_t yes = 0, failed = 0;
    ask_all(yes, failed);
    say_all(what, yes, failed);
}

void init(const vise_host_api_v1* host, const std::wstring& ini_path) {
    g_host = host;
    if (GetPrivateProfileIntW(L"skate", L"board_in_wheel", 1, ini_path.c_str()) != 0 && vise::Host(host).has_hooks()) {
        g_stays = hook("the hands-only weapon check", kHandsOnlyRva, reinterpret_cast<void*>(&hands_only), &g_hands_only, kHandsOnlyFirst, sizeof(kHandsOnlyFirst));
        logf(g_stays ? VISE_LOG_INFO : VISE_LOG_WARN, "her skateboard %s", g_stays ? "stays in the weapon wheel when she puts it away" : "can't stay in the weapon wheel: the game drops it as before");
    }
    if (GetPrivateProfileIntW(L"skate", L"board_checks", 1, ini_path.c_str()) == 0) return logf(VISE_LOG_INFO, "off (ini board_checks=0)");
    if (!vise::Host(host).has_hooks()) return logf(VISE_LOG_WARN, "this VISE has no hooks: the phone may close by itself on the board");
    int n = 0;
    for (int i = 0; i < kAsks; ++i)
        n += hook(kAsk[i].name, kAsk[i].rva, reinterpret_cast<void*>(kDetour[i]), &g_native[i], kAsk[i].first, sizeof(kAsk[i].first));
    const bool phone = hook("the phone's check", kMayUseRva, reinterpret_cast<void*>(&may_use), &g_may_use, kMayUseFirst, sizeof(kMayUseFirst));
    const bool cam = hook("the camera's check", kCamRva, reinterpret_cast<void*>(&cam_asked), reinterpret_cast<void**>(&g_cam), kCamFirst, sizeof(kCamFirst));
    const bool active = hook("_IS_PED_ACTIVE", kActiveRva, reinterpret_cast<void*>(&active_asked), reinterpret_cast<void**>(&g_active), kActiveFirst, sizeof(kActiveFirst));
    g_on = n || phone || cam || active;
    logf(VISE_LOG_INFO, "%d of %d questions, the phone's check (%s), the camera's (%s) and the active one (%s) answered for her while she rides (ini board_checks)",
         n, kAsks, phone ? "yes" : "no", cam ? "yes" : "no", active ? "yes" : "no");
}

bool board_stays() { return g_stays; }

const char* menu_up() {
    static Entry e[1024];
    const int n = screens(e, static_cast<int>(std::size(e)));
    for (int i = 0; i < n; ++i)
        for (const Screen& m : kMenus)
            if (e[i].hash == m.hash && shown(e[i])) return m.name;
    return nullptr;
}

void watch_screens(bool on) {
    static ULONGLONG next = 0;
    static int left = 60;
    static uint32_t was[64] = {};
    static int was_n = -1;
    const ULONGLONG now = GetTickCount64();
    if (!on || left <= 0 || now < next) return;
    next = now + 500;
    static Entry e[1024];
    const int n = screens(e, static_cast<int>(std::size(e)));
    if (!n && was_n <= 0) return;
    uint32_t is[64];
    int k = 0;
    for (int i = 0; i < n && k < 64; ++i)
        if (shown(e[i])) is[k++] = e[i].hash;
    if (k == was_n && !std::memcmp(is, was, k * sizeof(is[0]))) return;
    char b[400] = "";
    int at = 0;
    for (int i = 0; i < k && at < 380; ++i) at += std::snprintf(b + at, sizeof(b) - at, " %08X", is[i]);
    logf(VISE_LOG_INFO, "the game's screens up now, %d of %d:%s", k, n, b);
    std::memcpy(was, is, k * sizeof(is[0]));
    was_n = k;
    --left;
}

void tick(bool riding, bool board, const vise::NativeHandle& ped) {
    if (static uint32_t told = 0; g_stays && !told && (told = g_stays_said.load()) != 0) logf(VISE_LOG_INFO, "the game asked about her skateboard and was told that it can be put away");
    if (!g_on) return;
    g_player = ped;
    {  // twice a second; one line when an answer changes, on foot only for the first few (what they are when it does work)
        static ULONGLONG next = 0;
        static uint32_t last[2] = {~0u, ~0u};
        static int left[2] = {8, 60};
        const ULONGLONG at = GetTickCount64();
        if (at >= next && left[board] > 0 && ped.valid()) {
            next = at + 500;
            uint32_t yes = 0, failed = 0;
            ask_all(yes, failed);
            if (yes != last[board]) --left[board], say_all(riding ? "riding" : board ? "board out" : "on foot", yes, failed);
            last[board] = yes;
        }
    }
    static bool was = false;
    static ULONGLONG next_ask = 0, next_log = 0;
    static uint32_t shown[kAsks + 3] = {};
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
        vise_status_t st;
        {
            const Raw own;
            st = vise::Host(g_host).invoke_native(kCanPhone, c);
        }
        if (st == VISE_OK && g_raw.load() != raw) {
            raw = g_raw.load();
            logf(VISE_LOG_INFO, "the phone on the board: the game itself says %s", raw ? "yes" : "no");
        }
    }
    g_until.store(now + 400, std::memory_order_relaxed);
    if (now < next_log) return;
    next_log = now + 5000;
    char b[400] = "";
    int n = 0;
    bool more = false;
    for (int i = 0; i < kAsks + 3; ++i) {
        const uint32_t v = i < kAsks ? g_said[i].load() : (i == kAsks ? g_refused : i == kAsks + 1 ? g_cam_said : g_active_said).load();
        more |= v && !shown[i];
        shown[i] = v;
        if (v && n < 340) n += std::snprintf(b + n, sizeof(b) - n, " %s %u", i < kAsks ? kAsk[i].name : i == kAsks ? "phone refused" : i == kAsks + 1 ? "GTA camera not on screen" : "not active", v);
    }
    if (more) logf(VISE_LOG_INFO, "answered for her so far:%s", b);
}

}  // namespace gates
