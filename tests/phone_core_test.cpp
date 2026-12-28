// The Skate phone app's words and the "phone away first" step (src/phone_core.hpp).
#include "../src/phone_core.hpp"

#include <cstdio>

namespace {
int fails = 0;
void check(bool ok, const char* what) {
    if (!ok) ++fails, std::printf("FAIL %s\n", what);
}
}  // namespace

int main() {
    using namespace phone_core;
    check(quote("a \"b\" \\ \n") == "\"a \\\"b\\\" \\\\ \\u000a\"", "quote");

    Words w = words("Physics  >");
    check(w.label == "Physics" && w.value.empty() && w.bar < 0, "a list");
    w = words("Speed boost: 4.5 m/s  < >");
    check(w.label == "Speed boost" && w.value == "4.5 m/s", "a value");
    w = words("Trucks  loose [---|-------] tight");
    check(w.label == "Trucks" && w.low == "loose" && w.high == "tight" && w.bar == 3 && w.bar_max == 10, "a bar with two ends");
    w = words("Grind Assist   [-----|------]   1.5x");
    check(w.label == "Grind Assist" && w.value == "1.5x" && w.low.empty() && w.bar == 5 && w.bar_max == 11, "a bar with a value");
    w = words("Instant replay / Return to ride");
    check(w.label == "Instant replay / Return to ride" && w.value.empty(), "plain words");

    using Do = Leave::Do;
    Leave l;
    check(l.tick(true, true, 1) == Do::nothing, "idle");
    l.start(1000);
    check(l.tick(true, false, 1010) == Do::press_back && l.tick(true, false, 1020) == Do::nothing &&
              l.tick(true, false, 1030) == Do::press_back, "Back every other tick");
    check(l.tick(false, true, 1100) == Do::nothing && l.tick(false, true, 1500) == Do::nothing, "waits after the phone went");
    check(l.tick(false, false, 1700) == Do::nothing, "waits for the player");
    check(l.tick(false, true, 1710) == Do::run && !l.on() && l.tick(false, true, 1720) == Do::nothing, "runs once");
    l.start(5000);
    check(l.tick(true, true, 11001) == Do::give_up && !l.on(), "gives up");
    std::printf("phone_core_test: %d failures\n", fails);
    return fails != 0;
}
