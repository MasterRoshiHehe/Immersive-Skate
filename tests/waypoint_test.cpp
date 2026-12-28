// The minimap route: when it starts and stops, with a made-up game (no VISE, no game).
#include "../src/waypoint.hpp"

#include <Windows.h>

#include <cstdio>
#include <cstring>
#include <string>

static int fails;
#define CK(x) do { const bool ok_ = (x); std::printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); fails += !ok_; } while (0)

static bool active = true, has = false, gives = true, foreign = false;
static float wx = 100, wy = 200;
static int starts, stops, enables, bad;
static uint64_t arg[7];
static std::string logs;
static uint32_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

static vise_status_t VISE_CALL native(void*, uint64_t h, vise_native_ctx_v1* c) {
    c->return_count = 2;
    c->returns[0] = c->returns[1] = 0;
    const auto slot = [&] { bad += c->args[0] != 3; };
    switch (h) {
        case 0x3954A11BDFD4E440ull: c->returns[0] = active; break;
        case 0x3C0878C4D64CF2F8ull: c->returns[0] = bits(wx) | uint64_t(bits(wy)) << 32, c->returns[1] = bits(5); break;
        case 0x5649534547505331ull:
            bad += c->arg_count != 7 || has;
            std::memcpy(arg, c->args, sizeof(arg)), slot(), ++starts, has = gives, c->returns[0] = 1;
            break;
        case 0xA62271C0366ECBA9ull: slot(), c->returns[0] = has || foreign; break;
        case 0x985F76BAEAD4B959ull: slot(); break;
        case 0x8831E3130CC3E2F3ull: slot(), c->returns[0] = bits(432); break;
        case 0x6EE1E720B7892B16ull: slot(), bad += c->args[1] != 1, ++enables; break;
        case 0xFD65655FBAC675BEull: slot(), ++stops, bad += stops > starts, has = false; break;
        default: ++bad;
    }
    return VISE_OK;
}
static void VISE_CALL log_(void*, vise_log_level_t, vise_str_view_t m) { logs.append(m.data, m.len), logs += '\n'; }
static void run(int ms, bool playable, bool skating) {
    for (int i = 0; i < ms; i += 50) waypoint::tick(playable, skating), Sleep(50);
}
static bool said(const char* s) { return logs.find(s) != std::string::npos; }

int main() {
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    const std::wstring ini = std::wstring(dir) + L"waypoint_test.ini", trying = ini + L".route-trying";
    DeleteFileW(ini.c_str());
    DeleteFileW(trying.c_str());
    const auto exists = [&] { return GetFileAttributesW(trying.c_str()) != INVALID_FILE_ATTRIBUTES; };
    vise_host_api_v1 host{};
    host.size = sizeof(host);
    host.abi_major = 1;
    host.log = log_;
    host.invoke_native = native;
    waypoint::init(&host, ini);

    run(300, true, false);
    CK(starts == 0 && stops == 0);
    run(600, true, true);
    CK(starts == 1 && enables == 1 && exists());
    CK(arg[1] == 0x2799C363u && !(arg[2] & 2u) && (arg[2] & 1u) && arg[5] == 0 && arg[6] == 0);
    CK(arg[3] == (bits(100) | uint64_t(bits(200)) << 32) && arg[4] == bits(5));
    CK(said("the game has it, 432 m"));
    run(600, false, true);  // the map is open
    CK(starts == 1 && stops == 0);
    wx = 300;
    run(600, true, true);
    CK(starts == 2 && stops == 1);
    active = false;
    run(600, true, true);
    CK(starts == 2 && stops == 2 && !exists());
    active = true;
    run(300, true, true);
    run(300, true, false);
    run(600, true, false);
    CK(starts == 3 && stops == 3);
    run(5600, true, true);
    CK(starts == 4 && !exists());
    run(100, true, false);
    foreign = true;
    run(600, true, true);
    CK(starts == 4 && stops == 4 && said("left alone"));
    foreign = false, gives = false, wx = 500;
    run(10700, true, true);
    CK(said("none after 10 s") && starts >= 5 && starts <= 6);
    run(100, true, false);
    CK(stops == starts && bad == 0);

    CloseHandle(CreateFileW(trying.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));  // a crash last run
    const int before = starts;
    gives = true;
    waypoint::init(&host, ini);
    run(600, true, true);
    CK(starts == before && !exists() && said("off for this run"));
    WritePrivateProfileStringW(L"skate", L"minimap_route", L"0", ini.c_str());
    waypoint::init(&host, ini);
    run(300, true, true);
    CK(starts == before);
    DeleteFileW(ini.c_str());
    if (fails) std::printf("%s", logs.c_str());
    std::printf("%d failed\n", fails);
    return fails != 0;
}
