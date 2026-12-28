// Skate's LB actions around Leonida's own LB wheel, so both show as one menu (ini skate_ring=1; needs lb_wheel=1). It replaces
// the key list while the board is out. VISE's overlay draws it.
#pragma once

#include <vise.hpp>

#include <string>

namespace skate_ring {

struct Item {
    char button[12] = {};
    char text[48] = {};
    bool dim = false;   // not usable now
    bool left = false;  // left of the wheel, else right
};
struct Frame {
    Item items[12];
    int n = 0;
    void add(bool left, const char* button, const char* text, bool dim);
};

void init(const vise_host_api_v1* host, const std::wstring& ini);
void shutdown();
// False while VISE's overlay is not drawing: the key list stays then.
bool ready();
// Every tick with LB held; it hides when the calls stop.
void show(const Frame& f);

}  // namespace skate_ring
