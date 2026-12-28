#include "../src/ears.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

int main() {
    std::vector<uint8_t> pool(8 + 0x80 * 4);
    uint32_t list[6] = {0x3009898D, 1, 0x3EC3CB62, 2, 0x6ACD0B77, 3};
    constexpr uintptr_t kImage = 0x140000000;
    auto put = [&](size_t at, auto v) { std::memcpy(&pool[at], &v, sizeof(v)); };
    put(4, uint32_t{4});
    const size_t e = 8 + 0x80 * 2;
    put(e + 0x4C, uint32_t{3}), put(e + 0x50, uint64_t{0x9000}), put(e + 0x78, uint16_t{7});
    auto rd = [&](uintptr_t a, void* to, size_t n) {
        const uint8_t* from = nullptr;
        if (a >= kImage + ears::kPoolRva && a + n <= kImage + ears::kPoolRva + pool.size()) from = &pool[a - kImage - ears::kPoolRva];
        if (a >= 0x9000 && a + n <= 0x9000 + sizeof(list)) from = reinterpret_cast<uint8_t*>(list) + (a - 0x9000);
        if (from) std::memcpy(to, from, n);
        return from != nullptr;
    };
    uint32_t out[ears::kMostItems];
    CK(ears::items_of(kImage, 7u << 16 | 2, rd, out) == 3 && out[0] == 0x3009898D && out[1] == 0x3EC3CB62 && out[2] == 0x6ACD0B77);
    CK(ears::items_of(kImage, 8u << 16 | 2, rd, out) == -1);  // an older handle of the same place
    CK(ears::items_of(kImage, 7u << 16 | 9, rd, out) == -1);
    CK(ears::items_of(kImage, 0xFFFFFFFF, rd, out) == -1 && ears::items_of(0, 7u << 16 | 2, rd, out) == -1);
    put(e + 0x4C, uint32_t{4});  // one more than can be read
    CK(ears::items_of(kImage, 7u << 16 | 2, rd, out) == -1);
    put(e + 0x4C, uint32_t{5000});
    CK(ears::items_of(kImage, 7u << 16 | 2, rd, out) == -1);
    put(e + 0x4C, uint32_t{0});
    CK(ears::items_of(kImage, 7u << 16 | 2, rd, out) == 0);
    std::printf(bad ? "%d failed\n" : "ok\n", bad);
    return bad != 0;
}
