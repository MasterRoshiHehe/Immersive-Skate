// Where the game keeps how sweaty a ped is, build 1.0.2.1: its getter 0x04E726B0 read by hand (entity id -> table of component
// slots -> the component). Every step is checked, the component has to name the ped it belongs to. Tested in
// tests/effort_test.cpp.
#pragma once
#include <cstdint>

namespace sweat {

constexpr uintptr_t kIdRow = 0xABBEECC, kSlots = 0xABBEED8, kPools = 0xABBEEE8;
constexpr uintptr_t kExertion = 0x384, kSweat = 0x374;

// rd(address, value&) -> bool. Returns null and the component `c`, or what is wrong.
template <class Rd>
const char* find(uintptr_t base, uintptr_t ped, Rd rd, uintptr_t& c, float& exertion, float& level) {
    uint32_t id = 0, row = 0;
    uint16_t slot = 0xFFFF;
    uintptr_t table = 0, pools = 0, start = 0, size = 0, back = 0;
    if (!rd(ped + 0x9C, id) || (id & 0x3E0000u) != 0x60000u) return "not a ped id";
    if (!rd(base + kIdRow, row) || !rd(base + kSlots, table) || !rd(base + kPools, pools)) return "component tables unreadable";
    if (!rd(table + 2 * uintptr_t((id & 0x1FFFFu) * row + 0x22u), slot) || slot == 0xFFFF) return "she has no such component";
    if (!rd(pools + 0x228, size) || !rd(pools + 0x220, start) || size < 0x3C8 || size > 0x4000) return "component size not sane";
    c = start + slot * size;
    if (!rd(c + 8, back) || (back & ~uintptr_t(15)) != ped) return "the component is not hers";
    if (!rd(c + kExertion, exertion) || !rd(c + kSweat, level) || !(exertion >= 0.0f && exertion <= 1.0f) || !(level >= 0.0f && level <= 1.0f))
        return "values not sane";
    return nullptr;
}

}  // namespace sweat
