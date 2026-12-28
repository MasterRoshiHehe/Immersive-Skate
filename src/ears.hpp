// Does she wear something over or in her ears? Game build 1.0.2.1. Tick only.
// The game asks "is any worn item of the category Headphones" from a list only its scripts can take, and
// _IS_PED_WEARING_ITEM_IN_CATEGORY is another kind of category (it said no with the ear plugs in, 2026-12-25). So: a copy of
// her outfit in an outfit collection of our own, its items read from that collection, and each item's category from the game.
#pragma once

#include <cstdint>

namespace ears {

inline constexpr uint32_t kHeadphones = 0xBCC9A791u;  // the category; ear plugs are in it too
inline constexpr uintptr_t kPoolRva = 0x078A34D0;     // the collections: u32 count at +4, entries of 0x80 bytes from +8
inline constexpr uint32_t kMostItems = 128;

// The items of collection `id` into `out`: how many, or -1 when something does not look as it should.
// rd(address, void* to, size) -> bool.
template <class Rd>
int items_of(uintptr_t image, uint32_t id, Rd&& rd, uint32_t (&out)[kMostItems]) {
    uint32_t slots = 0, n = 0;
    uint16_t age = 0;
    uint64_t at = 0;
    if (!image || (id & 0xFFFF) == 0xFFFF || !rd(image + kPoolRva + 4, &slots, 4) || (id & 0xFFFF) >= slots) return -1;
    const uintptr_t entry = image + kPoolRva + 8 + (id & 0xFFFF) * uintptr_t{0x80};
    if (!rd(entry + 0x78, &age, 2) || age != id >> 16) return -1;
    if (!rd(entry + 0x4C, &n, 4) || n > kMostItems || !rd(entry + 0x50, &at, 8)) return -1;
    for (uint32_t i = 0; i < n; ++i)
        if (!rd(static_cast<uintptr_t>(at) + i * 8, &out[i], 4)) return -1;
    return static_cast<int>(n);
}

}  // namespace ears
