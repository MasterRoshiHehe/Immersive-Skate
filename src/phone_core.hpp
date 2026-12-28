// vise-skate: the text side of the Skate phone app (pad_menu.cpp fills it, scripts\phone_kit\apps\skate shows it).
// No Windows, no VISE: tests/phone_core_test.cpp.
#pragma once

#include <cstdio>
#include <string>
#include <string_view>

namespace phone_core {

inline std::string quote(std::string_view t) {
    std::string out = "\"";
    for (const char ch : t) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') out += '\\', out += ch;
        else if (c < 0x20) {
            char u[8];
            std::snprintf(u, sizeof(u), "\\u%04x", c);
            out += u;
        } else out += ch;
    }
    return out + "\"";
}

// A menu row's words, taken apart for the phone: "Trucks  loose [---|-------] tight" = label, low, high, bar 3 of 0..10;
// "Speed boost: 4 m/s  < >" = label and value; "Physics  >" = label.
struct Words {
    std::string label, value, low, high;
    int bar = -1, bar_max = 0;
};

inline std::string trim(std::string_view t) {
    while (!t.empty() && t.front() == ' ') t.remove_prefix(1);
    while (!t.empty() && t.back() == ' ') t.remove_suffix(1);
    return std::string(t);
}

inline Words words(std::string_view t) {
    Words w;
    for (const std::string_view tail : {std::string_view("  < >"), std::string_view("  >")})
        if (t.size() > tail.size() && t.substr(t.size() - tail.size()) == tail) t.remove_suffix(tail.size());
    const size_t open = t.find('['), mark = t.find('|', open), close = t.find(']', open);
    if (open != t.npos && close != t.npos && mark > open && mark < close) {
        w.bar = static_cast<int>(mark - open - 1);
        w.bar_max = static_cast<int>(close - open - 2);
        const std::string_view head = t.substr(0, open);
        const size_t gap = head.find("  ");  // "Trucks  loose "
        w.label = trim(head.substr(0, gap));
        if (gap != head.npos) w.low = trim(head.substr(gap));
        (w.low.empty() ? w.value : w.high) = trim(t.substr(close + 1));
        return w;
    }
    const size_t colon = t.find(": ");
    w.label = trim(t.substr(0, colon));
    if (colon != t.npos) w.value = trim(t.substr(colon + 2));
    return w;
}

// The phone goes away before anything that needs the screen or the world: Back is pressed every other tick until the
// game says the phone is gone, then the pick runs once the player is free again.
class Leave {
public:
    enum class Do { nothing, press_back, run, give_up };
    void start(unsigned long long now) { on_ = true, press_ = false, since_ = now, away_ = 0; }
    void stop() { on_ = false; }
    bool on() const { return on_; }
    Do tick(bool phone_out, bool free, unsigned long long now) {
        if (!on_) return Do::nothing;
        if (now - since_ > kGiveUpMs) return on_ = false, Do::give_up;
        if (phone_out) return away_ = 0, press_ = !press_, press_ ? Do::press_back : Do::nothing;
        if (!away_) away_ = now ? now : 1;
        if (now - away_ < kSettleMs || !free) return Do::nothing;
        return on_ = false, Do::run;
    }

private:
    static constexpr unsigned long long kGiveUpMs = 6000;
    static constexpr unsigned long long kSettleMs = 500;  // phone-kit keeps the pad for 0.3 s after its app closes
    bool on_ = false, press_ = false;
    unsigned long long since_ = 0, away_ = 0;
};

}  // namespace phone_core
