// Waypoint guide while skating (ini waypoint_arrow=1): an arrow and the straight-line distance to the waypoint set on
// the game's map. Skating counts as on foot for the game, which draws no route line then. Reads the waypoint only;
// never starts, stops or changes a GPS route. Logs whether the game itself holds a route, on and off the board.
//
// Threads: tick() runs the natives and publishes a snapshot; the Painter runs on the overlay thread (hud_overlay.cpp)
// and calls no natives. Needs legend=overlay and a borderless / windowed game, like the trick display.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <Windows.h>

#include <vise.hpp>

#include <memory>
#include <string>

namespace waypoint {

void init(const vise_host_api_v1* host, const std::wstring& ini);
bool enabled();

// Tick only. `playable`: no pause, menu, replay or photo mode. `skating`: Skate has the player, at `pos` (world).
void tick(bool playable, bool skating, const vise::Vec3& pos);

struct PaintOut {
    bool repainted = false;
    POINT pos{};       // window top-left, client pixels
    SIZE size{};
    HDC dc = nullptr;  // premultiplied 32-bit DIB
};

class Painter {
public:
    Painter();
    ~Painter();
    bool frame(int client_w, int client_h, PaintOut& out);  // false = nothing to show
    void release();

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

}  // namespace waypoint
