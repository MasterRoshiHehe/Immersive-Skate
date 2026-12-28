// Skate's actions around Leonida's wheel: when they show, and that they fit the screen (made-up overlay). With an argument it
// prints the draw calls, one per line.
#include "../src/skate_ring.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

static int fails;
#define CK(x) do { const bool ok_ = (x); if (!print) std::printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); fails += !ok_; } while (0)

static bool print;
static vise_hud_fn hud;
static int rects, texts;
static float lo_x, hi_x, lo_y, hi_y, nearest, W, H;
static std::string words;

static void VISE_CALL log_(void*, vise_log_level_t, vise_str_view_t) {}
static vise_status_t VISE_CALL reg(void*, vise_hud_fn fn, void*, vise_handle_t*) { hud = fn; return VISE_OK; }
static void VISE_CALL rect(void*, float x, float y, float w, float h, float r, float g, float b, float a, float round) {
    ++rects;
    lo_x = std::min(lo_x, x), hi_x = std::max(hi_x, x + w), lo_y = std::min(lo_y, y), hi_y = std::max(hi_y, y + h);
    const float inner = x > W / 2 ? x : x + w;
    nearest = std::min(nearest, std::hypot(inner - W / 2, y + h / 2 - H / 2));
    if (print) std::printf("rect %g %g %g %g %g %g %g %g %g\n", x, y, w, h, r, g, b, a, round);
}
static void VISE_CALL outline(void*, float x, float y, float w, float h, float, float, float, float a, float round, float) {
    if (print) std::printf("line %g %g %g %g 1 1 1 %g %g\n", x, y, w, h, a, round);
}
static void VISE_CALL text(void*, float x, float y, vise_str_view_t s, float px, int32_t weight, float r, float, float, float a,
                           int32_t align) {
    ++texts;
    words.append(s.data, s.len) += '|';
    if (print) std::printf("text %g %g %g %d %g %g %d %.*s\n", x, y, px, weight, r, a, align, int(s.len), s.data);
}
static void frame(float w, float h) {
    rects = texts = 0, words.clear(), W = w, H = h, lo_x = lo_y = nearest = 1e9f, hi_x = hi_y = -1e9f;
    vise_draw_api_v1 d{};
    d.size = sizeof(d), d.viewport_width = w, d.viewport_height = h;
    d.draw_rect = rect, d.draw_rect_outline = outline, d.draw_text_px = text;
    hud(nullptr, &d);
}

int main(int argc, char**) {
    print = argc > 1;
    vise_host_api_v1 host{};
    host.size = sizeof(host), host.abi_major = 1, host.log = log_, host.register_hud = reg;
    skate_ring::init(&host, L"Z:\\no-such.ini");
    CK(hud && !skate_ring::ready());  // the key list stays until the overlay draws
    if (!hud) return 1;
    skate_ring::Frame f;
    f.add(false, "Cross", "Speed", false), f.add(false, "Square", "Jump", false), f.add(false, "Circle", "Aim gun: Off", true);
    f.add(false, "L3", "Camera: Low", false), f.add(false, "R3", "Stance: Regular", false);
    f.add(true, "Up", "Return to marker", false), f.add(true, "Down", "Place marker", false);
    f.add(true, "Left", "Step off / stop", false), f.add(true, "Right", "Skate menu", false);
    auto hold = [&](int ms) { for (int i = 0; i < ms; i += 15) skate_ring::show(f), Sleep(15); };

    frame(2560, 1440);
    CK(skate_ring::ready() && !rects);
    hold(60);
    frame(2560, 1440);
    CK(!rects);  // a quick chord
    hold(450);
    for (const auto& size : {std::pair{1920.f, 1080.f}, {3440.f, 1440.f}, {1280.f, 800.f}, {2560.f, 1440.f}}) {
        skate_ring::show(f);
        if (print && size.first != 2560.f) continue;
        frame(size.first, size.second);
        CK(rects == 18 && texts == 36 && lo_x >= 0 && hi_x <= W && lo_y >= 0 && hi_y <= H);
        CK(nearest > 0.45f * H);  // clear of Leonida's wheel
    }
    CK(words.find("Cross|") != std::string::npos && words.find("Step off / stop|") != std::string::npos);
    Sleep(200);
    frame(2560, 1440);
    CK(!rects);  // LB up
    if (!print) std::printf("%d failed\n", fails);
    return fails != 0;
}
