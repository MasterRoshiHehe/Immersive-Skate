// The camera rows of Leonida's D-pad down list while she rides. The game leaves its own out, because its own camera is not on
// screen then: CINEMATIC, FIRST PERSON and CAMERA (Skate's two cameras), drawn above the rows the game still shows (MARKERS, and
// REMOVE DESTINATION when there is one) in the same style, with the pad's button on each.
//  - tick: publish() while the list is up. - overlay thread (hud_overlay.cpp): Painter, no natives.
// ini [skate]: camera_rows=1.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <Windows.h>

#include <cstdint>

namespace camera_rows {

enum class Button : uint8_t { square, circle, triangle, cross };  // X, B, Y, A

struct View {
    bool on = false;
    bool ps = true;            // PlayStation's shapes, else Xbox letters
    bool destination = false;  // the game shows one more row, and Square / X is that row's
    int camera = 0;            // 0, 1
    bool operator==(const View&) const = default;
};
// Square like Leonida's own Camera row; with a destination set the game uses that one to remove it.
inline Button camera_button(bool destination) { return destination ? Button::circle : Button::square; }

inline Button cinematic_button(bool destination) { return destination ? Button::cross : Button::circle; }

void init(bool on);
bool enabled();
void publish(const View& v);

struct PaintOut {
    bool repainted = false;
    POINT pos{};
    SIZE size{};
    HDC dc = nullptr;
    BYTE alpha = 255;
};

class Painter {
public:
    Painter();
    ~Painter();
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;
    bool frame(int client_w, int client_h, PaintOut& out);
    void release();

private:
    struct Impl;
    Impl* p_;
};

}  // namespace camera_rows
