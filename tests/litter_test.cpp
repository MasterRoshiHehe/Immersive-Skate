// Checks of litter_core.hpp (small litter under the board). No VISE, no game.
#include "../src/litter_core.hpp"

#include <cstdio>
#include <cstring>

static int g_fail = 0;
#define CHECK(c)                                                     \
    do {                                                             \
        if (!(c)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++g_fail;                                                \
        }                                                            \
    } while (0)

int main() {
    using namespace litter;
    // the table: sorted, every piece in range, nothing big
    uint64_t last = 0;
    size_t sum = 0;
    for (const Model& m : kModels) {
        CHECK(m.key > last);
        last = m.key;
        CHECK(m.n >= 1 && m.first == sum);
        sum += m.n;
        CHECK(find(m.key) == &m);
        for (int i = 0; i < m.n; ++i) {
            const Piece& p = kPieces[m.first + i];
            CHECK(p.half(2) * 2 <= 0.371f);
            CHECK(p.reach() * 2 <= 0.8f || p.half(2) * 2 <= 0.2f);
            CHECK(std::hypot(p.mid(0), p.mid(1)) < 4.0f);
        }
    }
    CHECK(sum == std::size(kPieces));
    // the alley's piles (vise.log 2026-12-26: the board stood still on the first)
    const Model* pile = find(0xA2706F65BF531252ull);
    CHECK(pile && pile->pile && pile->n == 33 && !std::strcmp(pile->name, "prop_am_rub_litter_02d"));
    CHECK(find(0x19779AD7C1AA0513ull) && find(0xDA81260EAA7F92F5ull));
    CHECK(!find(0x28CBDAB914602AC6ull));  // prop_am_bin_10a stays solid
    CHECK(!find(0) && !find(~0ull));
    int cups = 0, chips = 0, bags = 0;
    for (const Model& m : kModels) {
        cups += std::strstr(m.name, "cup") != nullptr, chips += std::strstr(m.name, "eat_chips") != nullptr;
        bags += std::strstr(m.name, "binbag") != nullptr;
    }
    CHECK(cups > 20 && chips == 6 && bags == 0);

    // in the way or not, heading +y at 8 m/s
    const V3 b{10, 20, 3}, v{0, 8, 0};
    auto at = [&](float x, float y, float z) { return seen(b, v, {10 + x, 20 + y, 3 + z}); };
    CHECK(std::fabs(at(-0.3f, 1, 0).left - 0.3f) < 1e-4f && std::fabs(at(-0.3f, 1, 0).ahead - 1) < 1e-4f);
    CHECK(meets(at(0, 1.5f, 0), 8, 0.05f, 0.15f));
    CHECK(!meets(at(0, 2.5f, 0), 8, 0.05f, 0.15f));   // too far yet
    CHECK(!meets(at(0.5f, 0.5f, 0), 8, 0.05f, 0.15f));  // beside the board
    CHECK(!meets(at(0, -1, 0), 8, 0.05f, 0.15f));     // behind it
    CHECK(!meets(at(0, 0.5f, -0.6f), 8, 0.05f, 0.15f));  // she jumps over it
    CHECK(!meets(at(0, 0.5f, 0.8f), 8, 0.05f, 0.15f));   // on a table

    // the knock: with the board, out to its own side, up, never faster than the board
    uint32_t seed = 7;
    for (int i = 0; i < 2000; ++i) {
        const float x = (i & 1) ? 0.1f : -0.1f;
        const Kick k = kick(v, at(x, 0.4f, 0), seed);
        CHECK(k.v.y > 3 && k.v.y < 8 && k.v.x * x > 0 && k.v.z > 0.3f && k.v.z < 2.5f);
        CHECK(std::hypot(k.v.x, k.v.y) < 8.1f && std::fabs(k.spin.x) < 10.1f);
    }
    int hit = 0;
    for (int i = 0; i < 200000; ++i) hit += roll(seed) < 0.02f;
    CHECK(hit > 3600 && hit < 4400);
    std::printf(g_fail ? "litter_test: %d FAILED\n" : "litter_test: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
