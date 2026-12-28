#include "waypoint.hpp"

#include "waypoint_core.hpp"

#include <cstdarg>
#include <cstring>
#include <cwchar>
#include <mutex>

namespace waypoint {
namespace {

constexpr uint64_t IS_WAYPOINT_ACTIVE = 0x3954A11BDFD4E440ull;              // -> b
constexpr uint64_t GET_WAYPOINT_COORDS = 0x3C0878C4D64CF2F8ull;             // -> v3
constexpr uint64_t GET_FINAL_RENDERED_CAM_ROT = 0x7A22D9359FD97A42ull;      // i32 order -> v3 (radians)
constexpr uint64_t HAS_ROUTE_IN_GPS_SLOT = 0xA62271C0366ECBA9ull;           // i32 -> b
constexpr uint64_t GET_POINTS_COUNT_OF_ROUTE = 0x5A9D873E78161EBAull;       // i32 -> i32
constexpr int kPlayerRouteSlot = 0;                                         // the map waypoint's own slot
constexpr ULONGLONG kStaleMs = 300;

struct State {
    const vise_host_api_v1* host = nullptr;
    bool on = false, imperial = false;
    float x = 0.5f, y = 0.05f, scale = 1.0f;
    ULONGLONG next_poll = 0;
    bool active = false, shown = false;
    vise::Vec3 at{};
    int told_route = -1;  // last logged: skating * 2 + has route
};
State g;

struct Snap {
    float turn = 0.0f;
    char text[24] = {};
    ULONGLONG ms = 0;
};
std::mutex g_mx;
Snap g_snap;

void logf(const char* fmt, ...) {
    char b[320];
    std::va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    vise::Host(g.host).log(VISE_LOG_INFO, std::string("[skate] waypoint: ") + b);
}
bool call(uint64_t hash, vise::NativeCall& c) { return vise::Host(g.host).invoke_native(hash, c) == VISE_OK; }

void poll(bool skating) {
    vise::NativeCall on, at;
    g.active = call(IS_WAYPOINT_ACTIVE, on) && on.return_bool(0) && call(GET_WAYPOINT_COORDS, at);
    if (g.active) {
        g.at = at.return_vec3(0);
        g.active = std::isfinite(g.at.x + g.at.y) && (g.at.x != 0.0f || g.at.y != 0.0f);
    }
    if (!g.active) {
        g.told_route = -1;
        return;
    }
    vise::NativeCall has;
    has.push_i32(kPlayerRouteSlot);
    if (!call(HAS_ROUTE_IN_GPS_SLOT, has)) return;
    const bool route = has.return_bool(0);
    const int now = (skating ? 2 : 0) + (route ? 1 : 0);
    if (now == g.told_route) return;
    g.told_route = now;
    int points = 0;
    if (route) {
        vise::NativeCall n;
        n.push_i32(kPlayerRouteSlot);
        if (call(GET_POINTS_COUNT_OF_ROUTE, n)) points = static_cast<int32_t>(n.ctx.returns[0]);
    }
    logf("set at (%.0f, %.0f); %s, the game holds %s (%d points)", g.at.x, g.at.y, skating ? "skating" : "not skating",
         route ? "a route to it" : "NO route to it", points);
}

}  // namespace

void init(const vise_host_api_v1* host, const std::wstring& ini) {
    g = State{};
    g.host = host;
    g.on = GetPrivateProfileIntW(L"skate", L"waypoint_arrow", 1, ini.c_str()) != 0;
    const auto num = [&](const wchar_t* key, float def, float lo, float hi) {
        wchar_t b[32] = {};
        GetPrivateProfileStringW(L"skate", key, L"", b, 32, ini.c_str());
        wchar_t* end = b;
        const float v = std::wcstof(b, &end);
        return end != b && std::isfinite(v) ? std::clamp(v, lo, hi) : def;
    };
    g.x = num(L"waypoint_x", 0.5f, 0.0f, 1.0f);
    g.y = num(L"waypoint_y", 0.05f, 0.0f, 1.0f);
    g.scale = num(L"waypoint_scale", 1.0f, 0.3f, 4.0f);
    wchar_t units[16] = {};
    GetPrivateProfileStringW(L"skate", L"waypoint_units", L"auto", units, 16, ini.c_str());
    DWORD us = 0;
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IMEASURE | LOCALE_RETURN_NUMBER, reinterpret_cast<wchar_t*>(&us),
                    sizeof(us) / sizeof(wchar_t));
    g.imperial = _wcsicmp(units, L"imperial") == 0 || (_wcsicmp(units, L"metric") != 0 && us == 1);
    logf("arrow %s while skating (ini waypoint_arrow), at (%.2f, %.2f) scale %.2f, %s", g.on ? "on" : "off", g.x, g.y,
         g.scale, g.imperial ? "feet / miles" : "metres / km");
}

bool enabled() { return g.on; }

void tick(bool playable, bool skating, const vise::Vec3& pos) {
    if (!g.on || !g.host || !playable) return;
    const ULONGLONG now = GetTickCount64();
    if (now >= g.next_poll) {
        g.next_poll = now + (skating ? 250 : 1000);
        poll(skating);
    }
    vise::NativeCall rot;
    rot.push_i32(2);
    const bool show = skating && g.active && std::isfinite(pos.x + pos.y) && call(GET_FINAL_RENDERED_CAM_ROT, rot) &&
                      std::isfinite(rot.return_vec3(0).z);
    if (show != g.shown) {
        g.shown = show;
        logf("arrow %s", show ? "shown" : "hidden");
    }
    if (!show) return;
    const float dx = g.at.x - pos.x, dy = g.at.y - pos.y;
    Snap s;
    s.turn = turn_left(dx, dy, rot.return_vec3(0).z);
    distance_text(std::hypot(dx, dy), g.imperial, s.text, sizeof(s.text));
    s.ms = now;
    std::lock_guard<std::mutex> lk(g_mx);
    g_snap = s;
}

// ---- overlay thread ----

struct Painter::Impl {
    HDC dc = nullptr, mdc = nullptr;  // picture, text mask
    HBITMAP bmp = nullptr, mbmp = nullptr;
    HGDIOBJ old = nullptr, mold = nullptr, fold = nullptr;
    HFONT font = nullptr;
    uint8_t *px = nullptr, *mask = nullptr;
    int w = 0, h = 0, drawn_deg = 9999;
    char drawn[24] = {};

    void release() {
        if (dc && old) SelectObject(dc, old);
        if (mdc && mold) SelectObject(mdc, mold);
        if (mdc && fold) SelectObject(mdc, fold);
        for (HGDIOBJ o : {HGDIOBJ(bmp), HGDIOBJ(mbmp), HGDIOBJ(font)})
            if (o) DeleteObject(o);
        if (dc) DeleteDC(dc);
        if (mdc) DeleteDC(mdc);
        *this = Impl{};
    }
    bool ensure(int nw, int nh, int font_px) {
        if (bmp && w == nw && h == nh) return true;
        release();
        const auto dib = [&](HDC d, uint8_t*& bits) {
            BITMAPINFO bi{};
            bi.bmiHeader = {sizeof(bi.bmiHeader), nw, -nh, 1, 32, BI_RGB};
            void* p = nullptr;
            HBITMAP b = CreateDIBSection(d, &bi, DIB_RGB_COLORS, &p, nullptr, 0);
            bits = static_cast<uint8_t*>(p);
            return b;
        };
        dc = CreateCompatibleDC(nullptr);
        mdc = CreateCompatibleDC(nullptr);
        if (dc) bmp = dib(dc, px);
        if (mdc) mbmp = dib(mdc, mask);
        font = CreateFontW(-font_px, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        if (!bmp || !mbmp || !font) return release(), false;
        old = SelectObject(dc, bmp);
        mold = SelectObject(mdc, mbmp);
        fold = SelectObject(mdc, font);
        SetBkMode(mdc, TRANSPARENT);
        SetTextColor(mdc, RGB(255, 255, 255));
        w = nw;
        h = nh;
        return true;
    }
    void over(int x, int y, float grey, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.0f) return;
        uint8_t* p = px + (static_cast<size_t>(y) * w + x) * 4u;
        for (int i = 0; i < 4; ++i)
            p[i] = static_cast<uint8_t>(std::lround((i == 3 ? 1.0f : grey) * a * 255.0f + p[i] * (1.0f - a)));
    }
    void arrow(float cx, float cy, float r, float turn) {
        static constexpr float kShape[4][2] = {{0.0f, 1.0f}, {0.72f, -0.80f}, {0.0f, -0.42f}, {-0.72f, -0.80f}};
        float v[4][2];
        const float c = std::cos(turn), s = std::sin(turn);
        for (int i = 0; i < 4; ++i) {  // y up, left = positive turn; screen y goes down
            v[i][0] = cx + r * (kShape[i][0] * c - kShape[i][1] * s);
            v[i][1] = cy - r * (kShape[i][0] * s + kShape[i][1] * c);
        }
        const float edge = std::max(1.5f, r * 0.09f);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const float qx = x + 0.5f, qy = y + 0.5f;
                float d2 = 1e9f;
                bool in = false;
                for (int i = 0, j = 3; i < 4; j = i++) {
                    const float ex = v[j][0] - v[i][0], ey = v[j][1] - v[i][1], wx = qx - v[i][0], wy = qy - v[i][1];
                    const float t = std::clamp((wx * ex + wy * ey) / (ex * ex + ey * ey), 0.0f, 1.0f);
                    const float bx = wx - ex * t, by = wy - ey * t;
                    d2 = std::min(d2, bx * bx + by * by);
                    if ((v[i][1] > qy) != (v[j][1] > qy) && qx < ex * (qy - v[i][1]) / ey + v[i][0]) in = !in;
                }
                const float d = in ? -std::sqrt(d2) : std::sqrt(d2);
                over(x, y, 0.04f, 0.85f * std::clamp(0.5f - (d - edge), 0.0f, 1.0f));
                over(x, y, 1.0f, std::clamp(0.5f - d, 0.0f, 1.0f));
            }
    }
    void text(const char* s, int top, int off) {
        std::memset(mask, 0, static_cast<size_t>(w) * h * 4u);
        const std::wstring t(s, s + std::strlen(s));  // digits and ASCII units only
        RECT r{0, top, w, h};
        DrawTextW(mdc, t.c_str(), static_cast<int>(t.size()), &r, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        GdiFlush();
        const auto lay = [&](int ox, int oy, float grey, float a) {
            for (int y = top; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    if (const uint8_t m = mask[(static_cast<size_t>(y) * w + x) * 4u]) over(x + ox, y + oy, grey, a * m / 255.0f);
        };
        for (int oy = -off; oy <= off; oy += off)
            for (int ox = -off; ox <= off; ox += off)
                if (ox || oy) lay(ox, oy, 0.04f, 0.6f);
        lay(0, 0, 1.0f, 1.0f);
    }
};

Painter::Painter() : p_(std::make_unique<Impl>()) {}
Painter::~Painter() { release(); }
void Painter::release() { p_->release(); }

bool Painter::frame(int cw, int ch, PaintOut& out) {
    out = PaintOut{};
    Snap s;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        s = g_snap;
    }
    if (!g.on || cw < 64 || ch < 64 || !s.ms || GetTickCount64() - s.ms > kStaleMs) return false;
    const float k = g.scale * static_cast<float>(ch) / 1080.0f;
    const auto pxl = [&](float v) { return std::max(1, static_cast<int>(std::lround(v * k))); };
    Impl& m = *p_;
    if (!m.ensure(pxl(150), pxl(104), pxl(24))) return false;
    const int deg = static_cast<int>(std::lround(s.turn * 57.29578f));
    if (deg != m.drawn_deg || std::strcmp(s.text, m.drawn) != 0) {
        std::memset(m.px, 0, static_cast<size_t>(m.w) * m.h * 4u);
        m.arrow(m.w * 0.5f, 34.0f * k, 27.0f * k, deg / 57.29578f);
        m.text(s.text, pxl(68), pxl(1));
        m.drawn_deg = deg;
        std::memcpy(m.drawn, s.text, sizeof(m.drawn));
        out.repainted = true;
    }
    out.size = {m.w, m.h};
    out.pos = {std::clamp<LONG>(std::lround(g.x * cw) - m.w / 2, 0, std::max(0, cw - m.w)),
               std::clamp<LONG>(std::lround(g.y * ch), 0, std::max(0, ch - m.h))};
    out.dc = m.dc;
    return true;
}

}  // namespace waypoint
