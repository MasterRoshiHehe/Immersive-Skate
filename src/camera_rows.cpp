#include "camera_rows.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace camera_rows {
namespace {

std::atomic<bool> g_on{true};
std::mutex g_mx;
View g_view;
ULONGLONG g_at = 0;

constexpr ULONGLONG kStaleMs = 300, kFadeMs = 120;
// Measured in a picture of the game's own list, 1437 high: rows 69 apart, the last one's middle 55 from the bottom, the
// buttons 34 wide and 51 from the right edge, the text 18 left of them, capitals 26 high.
constexpr float kHigh = 1437, kPitch = 69, kLast = 55, kBox = 34, kRight = 51, kGap = 18, kCaps = 26, kLine = 3;

}  // namespace

void init(bool on) { g_on.store(on); }
bool enabled() { return g_on.load(); }
void publish(const View& v) {
    std::lock_guard<std::mutex> lock(g_mx);
    g_view = v;
    g_at = GetTickCount64();
}

struct Painter::Impl {
    HDC dc = nullptr, mdc = nullptr;
    HBITMAP bmp = nullptr, mbmp = nullptr;
    HGDIOBJ old = nullptr, mold = nullptr, fold = nullptr;
    HFONT font = nullptr, letter = nullptr;
    int font_h = 0, w = 0, h = 0;
    uint8_t *px = nullptr, *mpx = nullptr;
    View drawn;
    int cw = 0, ch = 0;
    POINT pos{};
    ULONGLONG shown_at = 0;

    void free_bmp() {
        if (dc && old) SelectObject(dc, old);
        if (mdc && mold) SelectObject(mdc, mold);
        if (bmp) DeleteObject(bmp);
        if (mbmp) DeleteObject(mbmp);
        old = mold = nullptr, bmp = mbmp = nullptr, px = mpx = nullptr, w = h = 0;
    }
    void release() {
        free_bmp();
        if (mdc && fold) SelectObject(mdc, fold);
        if (font) DeleteObject(font);
        if (letter) DeleteObject(letter);
        if (dc) DeleteDC(dc);
        if (mdc) DeleteDC(mdc);
        fold = nullptr, font = letter = nullptr, dc = mdc = nullptr, font_h = 0;
        drawn = {}, cw = ch = 0;
    }
    HBITMAP dib(HDC d, int nw, int nh, uint8_t*& bits) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = nw;
        bi.bmiHeader.biHeight = -nh;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* p = nullptr;
        HBITMAP b = CreateDIBSection(d, &bi, DIB_RGB_COLORS, &p, nullptr, 0);
        bits = static_cast<uint8_t*>(p);
        return b;
    }
    bool ensure(int nw, int nh) {
        if (!dc) dc = CreateCompatibleDC(nullptr);
        if (!mdc) mdc = CreateCompatibleDC(nullptr);
        if (!dc || !mdc) return false;
        if (bmp && w == nw && h == nh) return true;
        free_bmp();
        bmp = dib(dc, nw, nh, px), mbmp = dib(mdc, nw, nh, mpx);
        if (!px || !mpx) return free_bmp(), false;
        old = SelectObject(dc, bmp), mold = SelectObject(mdc, mbmp);
        w = nw, h = nh;
        return true;
    }
    HFONT make(int height, const wchar_t* face) {
        return CreateFontW(-height, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    }
    // The narrow bold face nearest the game's that Windows has, so high that its capitals are `caps` pixels.
    bool fonts(int caps) {
        if (font && font_h == caps) return true;
        HFONT f = nullptr;
        for (const wchar_t* face : {L"Bahnschrift Condensed", L"Bahnschrift SemiBold Condensed", L"Arial Narrow", L"Arial"}) {
            if (f) DeleteObject(f);
            f = make(100, face);
            if (!f) return false;
            HGDIOBJ was = SelectObject(mdc, f);
            if (!fold) fold = was;
            wchar_t got[64] = {};
            GetTextFaceW(mdc, 64, got);
            GLYPHMETRICS gm{};
            const MAT2 id{{0, 1}, {0, 0}, {0, 0}, {0, 1}};
            const bool ok = GetGlyphOutlineW(mdc, L'H', GGO_METRICS, &gm, 0, nullptr, &id) != GDI_ERROR && gm.gmBlackBoxY > 20;
            SelectObject(mdc, fold);
            if (_wcsicmp(got, face) && wcscmp(face, L"Arial")) continue;  // not on this PC
            DeleteObject(f);
            f = make(static_cast<int>(std::lround(100.0 * caps / (ok ? gm.gmBlackBoxY : 71))), face);
            break;
        }
        HFONT l = make(static_cast<int>(std::lround(caps * 1.05)), L"Segoe UI");
        if (!f || !l) return false;
        SelectObject(mdc, f);
        if (font) DeleteObject(font);
        if (letter) DeleteObject(letter);
        font = f, letter = l, font_h = caps;
        return true;
    }
    int width(const wchar_t* t) {
        SIZE s{};
        GetTextExtentPoint32W(mdc, t, static_cast<int>(wcslen(t)), &s);
        return s.cx;
    }
    // Text into `cover`, its capitals' middle at y.
    void text(std::vector<float>& cover, HFONT f, int x, float y, int caps, const wchar_t* t) {
        SelectObject(mdc, f);
        TEXTMETRICW tm{};
        GetTextMetricsW(mdc, &tm);
        std::memset(mpx, 0, static_cast<size_t>(w) * h * 4);
        SetBkMode(mdc, TRANSPARENT);
        SetTextColor(mdc, RGB(255, 255, 255));
        TextOutW(mdc, x, static_cast<int>(std::lround(y + caps * .5f)) - tm.tmAscent, t, static_cast<int>(wcslen(t)));
        GdiFlush();
        for (size_t i = 0; i < cover.size(); ++i) cover[i] = std::max(cover[i], mpx[i * 4 + 1] / 255.f);
    }
    // cover(x, y) = 1 inside (distance d < 0), soft over one pixel.
    template <class D>
    void shape(std::vector<float>& cover, float cx, float cy, float r, D d) {
        for (int y = std::max(0, int(cy - r) - 1); y <= std::min(h - 1, int(cy + r) + 1); ++y)
            for (int x = std::max(0, int(cx - r) - 1); x <= std::min(w - 1, int(cx + r) + 1); ++x) {
                float& c = cover[static_cast<size_t>(y) * w + x];
                c = std::max(c, std::clamp(.5f - d(x + .5f - cx, y + .5f - cy), 0.f, 1.f));
            }
    }
    void symbol(std::vector<float>& ink, float cx, float cy, float k, Button b, bool ps, int caps) {
        if (!ps) {
            const wchar_t* t = b == Button::square ? L"X" : b == Button::circle ? L"B" : b == Button::cross ? L"A" : L"Y";
            SelectObject(mdc, letter);
            text(ink, letter, static_cast<int>(std::lround(cx - width(t) * .5f)), cy, static_cast<int>(caps * .74f), t);
            return;
        }
        const float line = 1.9f * k;
        if (b == Button::circle) shape(ink, cx, cy, 14 * k, [&](float x, float y) { return std::fabs(std::hypot(x, y) - 9 * k) - line; });
        if (b == Button::cross)
            shape(ink, cx, cy, 14 * k, [&](float x, float y) {
                const float u = std::fabs(x + y) * .7071068f, w_ = std::fabs(x - y) * .7071068f;  // along its two strokes
                return std::max(std::min(u, w_) - line, std::max(u, w_) - 11 * k);
            });
        if (b == Button::square)
            shape(ink, cx, cy, 14 * k, [&](float x, float y) { return std::fabs(std::max(std::fabs(x), std::fabs(y)) - 8 * k) - line; });
        if (b == Button::triangle)
            shape(ink, cx, cy, 15 * k, [&](float x, float y) {
                y -= 2.6f * k;  // equal sides; as much of it above the middle as below
                return std::fabs(std::max(y, std::fabs(x) * .8660254f - y * .5f) - 5.2f * k) - line;
            });
    }

    bool paint(const View& v, int cw_, int ch_) {
        const float k = std::clamp(ch_ / kHigh, .3f, 4.f);
        const int caps = std::max(8, static_cast<int>(std::lround(kCaps * k)));
        const int nw = static_cast<int>(std::ceil(400 * k)), nh = static_cast<int>(std::ceil(kPitch * 3 * k));
        if (!ensure(nw, nh) || !fonts(caps)) return false;
        const size_t n = static_cast<size_t>(w) * h;
        std::vector<float> white(n), grey(n), ink(n);
        const float edge = 6 * k, box = kBox * k, cx = w - edge - box * .5f;
        for (int row = 0; row < 3; ++row) {
            const float cy = (row + .5f) * kPitch * k;
            const float r = 6 * k, half = box * .5f - r;
            shape(white, cx, cy, box * .5f, [&](float x, float y) {
                const float qx = std::fabs(x) - half, qy = std::fabs(y) - half;
                return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
            });
            const float right = cx - box * .5f - kGap * k;
            SelectObject(mdc, font);
            if (row == 0) {
                text(white, font, static_cast<int>(right) - width(L"CINEMATIC"), cy, caps, L"CINEMATIC");
                symbol(ink, cx, cy, k, cinematic_button(v.destination), v.ps, caps);
            } else if (row == 1) {
                text(white, font, static_cast<int>(right) - width(L"FIRST PERSON"), cy, caps, L"FIRST PERSON");
                symbol(ink, cx, cy, k, Button::triangle, v.ps, caps);
            } else {
                int x = static_cast<int>(right) - width(L"CAMERA 1/2");
                for (const auto& [t, lit] : {std::pair{L"CAMERA ", true}, {L"1", v.camera == 0}, {L"/", false}, {L"2", v.camera == 1}}) {
                    text(lit ? white : grey, font, x, cy, caps, t);
                    SelectObject(mdc, font);
                    x += width(t);
                }
                symbol(ink, cx, cy, k, camera_button(v.destination), v.ps, caps);
            }
        }
        // a dark line around everything, then the letters and buttons, then the buttons' signs
        const float reach = kLine * k;
        const int ri = static_cast<int>(std::ceil(reach));
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                float line = 0;
                for (int dy = -ri; dy <= ri; ++dy)
                    for (int dx = -ri; dx <= ri; ++dx) {
                        const int sx = x + dx, sy = y + dy;
                        if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                        const size_t s = static_cast<size_t>(sy) * w + sx;
                        const float near_by = std::clamp(reach + .5f - std::hypot(float(dx), float(dy)), 0.f, 1.f);
                        line = std::max(line, near_by * std::max(white[s], grey[s]));
                    }
                const size_t i = static_cast<size_t>(y) * w + x;
                const float a = std::max(line, std::max(white[i], grey[i]));
                const float level = std::max(white[i] * .98f, grey[i] * .5f) * (1 - ink[i]);
                uint8_t* p = px + i * 4;
                p[0] = p[1] = p[2] = static_cast<uint8_t>(std::lround(std::min(level, a) * 255));
                p[3] = static_cast<uint8_t>(std::lround(a * 255));
            }
        const int above = v.destination ? 2 : 1;  // the game's own rows below ours
        pos.x = std::max(0, static_cast<int>(std::lround(cw_ - kRight * k + edge)) - w);
        pos.y = std::max(0, static_cast<int>(std::lround(ch_ - (kLast + (above - .5f) * kPitch) * k)) - h);
        return true;
    }
};

Painter::Painter() : p_(new Impl) {}
Painter::~Painter() {
    p_->release();
    delete p_;
}
void Painter::release() { p_->release(); }

bool Painter::frame(int cw, int ch, PaintOut& out) {
    out = {};
    View v;
    ULONGLONG at = 0;
    {
        std::lock_guard<std::mutex> lock(g_mx);
        v = g_view, at = g_at;
    }
    Impl& m = *p_;
    const ULONGLONG now = GetTickCount64();
    if (!enabled() || !v.on || now - at > kStaleMs || cw < 64 || ch < 64) {
        m.shown_at = 0;
        return false;
    }
    if (!m.shown_at) m.shown_at = now;
    out.repainted = !(v == m.drawn) || cw != m.cw || ch != m.ch || !m.bmp;
    if (out.repainted) {
        if (!m.paint(v, cw, ch)) return false;
        m.drawn = v, m.cw = cw, m.ch = ch;
    }
    out.pos = m.pos, out.size = {m.w, m.h}, out.dc = m.dc;
    out.alpha = static_cast<BYTE>(std::min<ULONGLONG>(255, 40 + (now - m.shown_at) * 215 / kFadeMs));
    return true;
}

}  // namespace camera_rows
