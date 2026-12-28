#include "skate_ring.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>

namespace skate_ring {
namespace {

constexpr ULONGLONG kGoneMs = 120;    // no show() for this long = LB is up
constexpr ULONGLONG kDelayMs = 150;   // a quick LB chord shows nothing
constexpr float kFadeMs = 120.0f;

struct State {
    const vise_host_api_v1* host = nullptr;
    bool on = false;
    float radius = 0.5f;
    vise_handle_t hud{};
    std::atomic<ULONGLONG> drew{0};  // the overlay's last frame
    std::mutex mx;                   // the rest
    Frame frame;
    ULONGLONG since = 0, last = 0;
};
State g;

vise_str_view_t view(const char* s) { return {s, std::strlen(s)}; }

void text(const vise_draw_api_v1* d, float x, float y, const char* s, float px, float a, int weight, int align) {
    if (d->size >= offsetof(vise_draw_api_v1, draw_text_px) + sizeof(d->draw_text_px) && d->draw_text_px) {
        d->draw_text_px(d->ctx, x + 1.5f, y + 1.5f, view(s), px, weight, 0, 0, 0, 0.7f * a, align);
        d->draw_text_px(d->ctx, x, y, view(s), px, weight, 1, 1, 1, a, align);
    } else {
        d->draw_text(d->ctx, x, y, view(s), px / 16.0f, 1, 1, 1, a, align);
    }
}

void VISE_CALL draw(void*, const vise_draw_api_v1* d) {
    const ULONGLONG now = GetTickCount64();
    g.drew = now;
    Frame f;
    float alpha;
    {
        std::lock_guard<std::mutex> lk(g.mx);
        if (!g.frame.n || now - g.last > kGoneMs || now < g.since + kDelayMs) return;
        f = g.frame;
        alpha = std::min(1.0f, static_cast<float>(now - g.since - kDelayMs + 16) / kFadeMs);
    }
    const float w = d->viewport_width, h = d->viewport_height;
    if (!(w > 0 && h > 0)) return;
    const float k = h / 1080, r = g.radius * h, tall = 52 * k;
    int count[2] = {}, at[2] = {};
    for (int i = 0; i < f.n; ++i) ++count[f.items[i].left];
    for (int i = 0; i < f.n; ++i) {
        const Item& it = f.items[i];
        // evenly spaced heights on the circle, first item at the top
        const float y = (static_cast<float>(at[it.left]++) - static_cast<float>(count[it.left] - 1) * 0.5f) * 74 * k;
        const float side = it.left ? -1.0f : 1.0f, a = alpha * (it.dim ? 0.4f : 1.0f), cy = h / 2 + y;
        const float cap = std::max(tall, (22 + 13 * static_cast<float>(std::strlen(it.button))) * k), wide = cap + 235 * k;
        const float out = std::min(std::sqrt(std::max(0.0f, r * r - y * y)), w / 2 - wide - 8 * k);  // never off the screen
        const float inner = w / 2 + side * out;  // the button sits next to the wheel, its text outside
        d->draw_rect(d->ctx, it.left ? inner - wide : inner, cy - tall / 2, wide, tall, 0.04f, 0.04f, 0.06f, 0.62f * a, tall / 2);
        d->draw_rect(d->ctx, it.left ? inner - cap : inner, cy - tall / 2, cap, tall, 0.13f, 0.13f, 0.17f, 0.95f * a, tall / 2);
        d->draw_rect_outline(d->ctx, it.left ? inner - cap : inner, cy - tall / 2, cap, tall, 1, 1, 1, 0.4f * a, tall / 2, 2 * k);
        text(d, inner + side * cap / 2, cy - 11 * k, it.button, 20 * k, a, VISE_TEXT_WEIGHT_BOLD, VISE_TEXT_ALIGN_CENTER);
        text(d, inner + side * (cap + 14 * k), cy - 13 * k, it.text, 24 * k, a, VISE_TEXT_WEIGHT_SEMIBOLD,
             it.left ? VISE_TEXT_ALIGN_RIGHT : VISE_TEXT_ALIGN_LEFT);
    }
}

}  // namespace

void Frame::add(bool left, const char* button, const char* label, bool dim) {
    if (n >= static_cast<int>(std::size(items))) return;
    Item& it = items[n++];
    std::snprintf(it.button, sizeof(it.button), "%s", button);
    std::snprintf(it.text, sizeof(it.text), "%s", label);
    it.dim = dim, it.left = left;
}

void init(const vise_host_api_v1* host, const std::wstring& ini) {
    g.host = host;
    wchar_t b[32] = {};
    GetPrivateProfileStringW(L"skate", L"skate_ring_radius", L"0.5", b, 32, ini.c_str());
    g.radius = std::clamp(static_cast<float>(std::wcstod(b, nullptr)), 0.3f, 0.6f);
    g.on = GetPrivateProfileIntW(L"skate", L"skate_ring", 1, ini.c_str()) && GetPrivateProfileIntW(L"skate", L"lb_wheel", 1, ini.c_str());
    const vise_status_t st = g.on ? vise::Host(host).register_hud(&draw, nullptr, &g.hud) : VISE_OK;
    char line[160];
    std::snprintf(line, sizeof(line), !g.on ? "[skate] ring: off (ini skate_ring, lb_wheel)" : st == VISE_OK
        ? "[skate] ring: LB on the board = GTA's wheel with Skate's actions around it, radius %.2f of the screen height"
        : "[skate] ring: VISE's overlay refused it (%.2f), the key list stays", g.radius);
    vise::Host(host).log(VISE_LOG_INFO, line);
    if (st != VISE_OK) g.on = false;
}

void shutdown() {
    if (g.on) vise::Host(g.host).unregister_hud(g.hud);
    g.on = false;
}

bool ready() { return g.on && GetTickCount64() - g.drew < 1000; }

void show(const Frame& f) {
    const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> lk(g.mx);
    if (now - g.last > kGoneMs) g.since = now;
    g.last = now;
    g.frame = f;
}

}  // namespace skate_ring
