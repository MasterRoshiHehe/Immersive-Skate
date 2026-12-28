#include "../src/fetch_core.hpp"

#include <cstdio>

static int bad = 0;
#define CK(x) ((x) ? (void)0 : (void)(++bad, std::printf("FAIL %d: %s\n", __LINE__, #x)))
using namespace fetch;

int main() {
    // force pull: Skate's own runtime took 0.33 s over 5.3 m; never slower than its longest, the way there only goes on
    std::printf("pull: 5.3 m in %.2f s, 30 m in %.2f s\n", pull_seconds(5.3f), pull_seconds(30));
    CK(pull_seconds(0) > 0.1f && pull_seconds(5.3f) > 0.3f && pull_seconds(5.3f) < 0.5f && pull_seconds(300) == pull_seconds(kReturnM));
    for (Way w : {Way::glide, Way::pull, Way::kick}) {
        float last = 0;
        CK(share(w, 0) == 0 && std::fabs(share(w, 1) - 1) < 1e-5f && lift(w, 0) == 0 && std::fabs(lift(w, 1)) < 1e-5f);
        for (float t = 0; t <= 1; t += 0.01f) CK(share(w, t) >= last), last = share(w, t);
    }
    CK(std::fabs(lift(Way::kick, 0.5f) - kKickUp) < 1e-5f && lift(Way::pull, 0.5f) == 0);

    // the jump: with the take-off it gives, her feet come down on the deck where the board is by then
    auto lands = [](const Lock& l, const Vec& f, const Vec& b, const Vec& bv) {
        const float x = f.x + l.v.x * l.s - b.x - bv.x * l.s, y = f.y + l.v.y * l.s - b.y - bv.y * l.s, z = f.z + l.v.z * l.s - 0.5f * kG * l.s * l.s - b.z - kDeckZ;
        return std::sqrt(x * x + y * y + z * z) < 0.01f;
    };
    const Vec feet{10, 20, 5}, run{0, 5, 3.9f};
    int hits = 0;
    for (float ahead : {2.5f, 3.5f, 4.5f, 5.5f})
        for (float side : {-0.8f, 0.0f, 0.8f})
            for (float roll : {0.0f, 1.0f}) {
                const Vec b{10 + side, 20 + ahead, 5}, bv{0, roll, 0};
                const Lock l = lock(feet, run, b, bv, 1);
                if (l.ok) ++hits, CK(lands(l, feet, b, bv) && l.off < kMaxChange && l.s > 0.3f && l.s < 1.4f);
            }
    std::printf("jumps that end on the deck: %d of 24\n", hits);
    CK(hits >= 18);
    CK(!lock(feet, run, {10, 16.5f, 5}, {}, 1).ok);         // behind her
    CK(!lock(feet, run, {10, 23.5f, 5}, {}, 0.3f).ok);      // on its side
    CK(!lock(feet, {0, 0.2f, 3.9f}, {10, 21, 5}, {}, 1).ok);  // on the spot
    CK(!lock(feet, run, {10, 32, 5}, {}, 1).ok && !lock(feet, run, {10, 23.5f, 8}, {}, 1).ok);  // too far, too high
    CK(!lock(feet, run, {NAN, 23, 5}, {}, 1).ok);

    Rest r;
    uint64_t t = 1000;
    Rest::Is is = Rest::Is::rolling;
    float y = 0;
    for (int i = 0; i < 60; ++i) y += 0.05f, is = r.tick({0, y, 0}, t += 33), CK(is == Rest::Is::rolling);
    int n = 0;
    while (is == Rest::Is::rolling && n < 60) is = r.tick({0, y, 0}, t += 33), ++n;
    CK(is == Rest::Is::still && n * 33 >= 350 && n * 33 < 450);
    r.reset();
    r.tick({0, 0, 0}, 1000);
    CK(r.tick({0, 4, 0}, 1033) == Rest::Is::gone && r.tick({0, NAN, 0}, 1066) == Rest::Is::gone);
    return bad;
}
