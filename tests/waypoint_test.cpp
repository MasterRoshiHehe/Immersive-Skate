// Waypoint arrow: direction and text rules, then waypoint.cpp with a made-up game (no VISE, no game).
// waypoint_test [file.bmp] also writes the painted arrow over grey.
#include "../src/waypoint.hpp"
#include "../src/waypoint_core.hpp"

#include <cstdio>
#include <cstring>
#include <string>

static int fails;
#define CK(x) do { const bool ok_ = (x); std::printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); fails += !ok_; } while (0)

static bool active = true, route = false, broken = false;
static float wx = 0, wy = 1000, yaw = 0;
static int foreign;
static std::string logs;
static uint32_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static vise_status_t VISE_CALL native(void*, uint64_t h, vise_native_ctx_v1* c) {
    if (broken) return VISE_ERR_UNAVAILABLE;
    c->return_count = 2;
    c->returns[0] = c->returns[1] = 0;
    switch (h) {
        case 0x3954A11BDFD4E440ull: c->returns[0] = active; break;
        case 0x3C0878C4D64CF2F8ull: c->returns[0] = bits(wx) | (uint64_t(bits(wy)) << 32); break;
        case 0x7A22D9359FD97A42ull: c->returns[1] = bits(yaw); break;
        case 0xA62271C0366ECBA9ull: c->returns[0] = route; break;
        case 0x5A9D873E78161EBAull: c->returns[0] = 42; break;
        default: ++foreign;
    }
    return VISE_OK;
}
static void VISE_CALL log(void*, vise_log_level_t, vise_str_view_t m) { logs.append(m.data, m.len); logs += '\n'; }

// The arrow points along (dx, dy), y up: white near the tip, clear in the notch at the other end.
static bool points(const waypoint::PaintOut& o, float dx, float dy) {
    const float cx = o.size.cx * 0.5f, cy = o.size.cy * 34.0f / 104.0f, r = o.size.cy * 27.0f / 104.0f;
    const auto grey = [&](float k) { return GetRValue(GetPixel(o.dc, int(cx + dx * r * k), int(cy - dy * r * k))); };
    return grey(0.8f) > 200 && grey(-0.75f) < 60;
}

int main(int argc, char** argv) {
    using namespace waypoint;
    const float pi = 3.14159265f;
    CK(std::fabs(turn_left(0, 100, 0)) < 1e-4f);                 // north, camera north: ahead
    CK(std::fabs(turn_left(100, 0, 0) + pi / 2) < 1e-4f);        // east: right
    CK(std::fabs(turn_left(-100, 0, 0) - pi / 2) < 1e-4f);       // west: left
    CK(std::fabs(turn_left(100, 0, -pi / 2)) < 1e-4f);           // camera east: ahead
    CK(std::fabs(turn_left(0, 100, 3 * pi) ) > 3.0f);            // behind, whatever the turn count
    char b[24];
    const auto txt = [&](float m, bool imp) { distance_text(m, imp, b, sizeof(b)); return std::string(b); };
    CK(txt(42.4f, false) == "42 m" && txt(437, false) == "440 m" && txt(994, false) == "990 m");
    CK(txt(996, false) == "1.0 km" && txt(2340, false) == "2.3 km");
    CK(txt(100, true) == "330 ft" && txt(1609.344f, true) == "1.0 mi");

    vise_host_api_v1 h{};
    h.size = sizeof(h);
    h.abi_major = 1;
    h.log = log;
    h.invoke_native = native;
    init(&h, L"Z:\\no-such.ini");
    CK(enabled());
    Painter p;
    PaintOut o;
    CK(!p.frame(1920, 1080, o));  // nothing published yet
    tick(true, false, {0, 0, 0});
    CK(!p.frame(1920, 1080, o));  // not skating
    Sleep(1050);
    tick(true, true, {0, 0, 0});
    CK(p.frame(1920, 1080, o) && o.repainted && o.pos.x + o.size.cx / 2 == 960 && o.pos.y == 54);
    CK(points(o, 0, 1));
    if (argc > 1) {
        BITMAPFILEHEADER f{0x4D42, 0, 0, 0, 54};
        BITMAPINFOHEADER i{40, o.size.cx, o.size.cy, 1, 32};
        if (FILE* fp = std::fopen(argv[1], "wb")) {
            HDC c = CreateCompatibleDC(nullptr);
            BITMAPINFO bi{};
            bi.bmiHeader = i;
            void* px = nullptr;
            HBITMAP bm = CreateDIBSection(c, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
            SelectObject(c, bm);
            RECT r{0, 0, o.size.cx, o.size.cy};
            FillRect(c, &r, CreateSolidBrush(RGB(120, 140, 150)));
            GdiAlphaBlend(c, 0, 0, r.right, r.bottom, o.dc, 0, 0, r.right, r.bottom, {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA});
            GdiFlush();
            std::fwrite(&f, 14, 1, fp);
            std::fwrite(&i, 40, 1, fp);
            std::fwrite(px, size_t(r.right) * r.bottom * 4, 1, fp);
            std::fclose(fp);
        }
    }
    CK(p.frame(1920, 1080, o) && !o.repainted);  // same picture: not painted again
    yaw = pi / 2;                                 // camera west: a waypoint to the north is on the right
    tick(true, true, {0, 0, 0});
    CK(p.frame(1920, 1080, o) && o.repainted);
    CK(points(o, 1, 0) && !points(o, -1, 0));
    yaw = -pi / 2;
    tick(true, true, {0, 0, 0});
    p.frame(1920, 1080, o);
    CK(points(o, -1, 0));
    CK(p.frame(2560, 1440, o) && o.size.cx == 200 && o.pos.x == 1180);  // the user's screen size
    Sleep(350);
    CK(!p.frame(1920, 1080, o));  // paused: no fresh tick, so it goes away
    route = true;
    tick(true, true, {0, 0, 0});
    active = false;
    Sleep(260);
    tick(true, true, {0, 0, 0});
    Sleep(350);
    CK(!p.frame(1920, 1080, o));  // waypoint cleared
    active = true;
    broken = true;
    Sleep(260);
    tick(true, true, {0, 0, 0});
    CK(!p.frame(1920, 1080, o));  // natives missing: no arrow, no crash
    CK(foreign == 0);             // only the five reads above
    CK(logs.find("not skating, the game holds NO route") != std::string::npos);
    CK(logs.find("skating, the game holds a route to it (42 points)") != std::string::npos);
    p.release();
    std::puts(logs.c_str());
    std::printf("failures %d\n", fails);
    return fails;
}
