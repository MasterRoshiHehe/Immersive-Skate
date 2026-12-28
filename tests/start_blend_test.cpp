#include "../src/start_blend.hpp"
#include <cstdio>
using namespace blend;
static int bad = 0, good = 0;
#define CK(x) ((x) ? (void)++good : (void)(++bad, std::printf("FAIL %d: %s\n", __LINE__, #x)))
static Xf at(float x, float y, float z, float yaw, float pitch = 0) {
    Xf o;
    const float a[4] = {0, 0, std::sin(yaw / 2), std::cos(yaw / 2)}, b[4] = {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
    mul(a, b, o.q);
    o.t[0] = x, o.t[1] = y, o.t[2] = z;
    return o;
}
static float dist(const Xf& a, const Xf& b) { return std::hypot(a.t[0] - b.t[0], a.t[1] - b.t[1], a.t[2] - b.t[2]); }
static float turn(const Xf& a, const Xf& b) {
    float d = 0;
    for (int k = 0; k < 4; ++k) d += a.q[k] * b.q[k];
    return 2 * std::acos(std::min(1.0f, std::fabs(d)));
}
int main() {
    // pelvis 0 -> helper 1 (not posed) -> thigh 2 -> shin 3
    const std::vector<int> order{0, 1, 2, 3}, parent{-1, 0, 1, 2};
    const std::vector<uint8_t> ok{1, 0, 1, 1};
    auto body = [&](Xf pelvis, float thigh, float shin) {
        std::vector<Xf> v(4);
        v[0] = pelvis;
        v[2] = under(v[0], at(0.1f, 0, -0.05f, 0, thigh));
        v[3] = under(v[2], at(0, 0, -0.45f, 0, shin));
        return v;
    };
    const Xf ent0 = at(-1006, 58, 4.31f, 1.0f), ent1 = at(-1006.1f, 58.2f, 4.37f, 0.3f);  // the ped is moved and turned at the start
    const auto game = body(at(0, 0, 0, 0), 0.1f, -0.2f), skate = body(at(0.05f, 0.1f, -0.1f, 0.4f), 0.9f, -1.2f);
    Start s;
    s.begin(1000, order, parent, game, ok, ent0);
    CK(s.ancestor[2] == 0 && s.ancestor[3] == 2);
    std::vector<Xf> prev;
    float worst = 0, worst_turn = 0;
    for (uint64_t t = 1000; t <= 1400; t += 33) {
        auto p = skate;
        s.apply(t, 350, order, p, ok, ent1);
        std::vector<Xf> w(4);
        for (int i : {0, 2, 3}) w[i] = under(ent1, p[i]);
        if (t == 1000)
            for (int i : {0, 2, 3}) CK(dist(w[i], under(ent0, game[i])) < 2e-3f), CK(turn(w[i], under(ent0, game[i])) < 2e-3f);
        else
            for (int i : {0, 2, 3}) worst = std::max(worst, dist(w[i], prev[i])), worst_turn = std::max(worst_turn, turn(w[i], prev[i]));
        CK(std::fabs(dist(p[2], p[3]) - 0.45f) < 1e-3f);  // no stretched legs on the way
        prev = w;
        if (t >= 1350)
            for (int i : {0, 2, 3}) CK(dist(p[i], skate[i]) == 0);
    }
    CK(!s.on);
    const float jump = dist(under(ent0, game[3]), under(ent1, skate[3]));
    std::printf("shin: %.2f m in one frame before, at most %.2f m a frame now; turn %.2f rad\n", jump, worst, worst_turn);
    CK(worst < jump * 0.3f);
    // another place: no slide across the map
    s.begin(0, order, parent, game, ok, ent0);
    auto p = skate;
    s.apply(10, 350, order, p, ok, at(-1000, 58, 4, 0));
    CK(!s.on && dist(p[3], skate[3]) == 0);
    // running at 3 m/s when it starts: the first frames go on at that speed, the end is Skate's place
    s = {};
    s.speed[0] = 3.0f;
    s.begin(0, order, parent, game, ok, ent0);
    float x0 = 0, x1 = 0;
    for (uint64_t t = 0; t <= 360; t += 10) {
        auto q = game;
        s.apply(t, 350, order, q, ok, ent0);
        const float x = under(ent0, q[0]).t[0];
        if (t == 0) x0 = x;
        if (t == 20) x1 = x;
        CK(std::fabs(x - under(ent0, game[0]).t[0] - s.drift[0]) < 2e-3f);
    }
    std::printf("running start: %.1f m/s in the first frame, left at the end %.3f m\n", (x1 - x0) / 0.02f, s.drift[0]);
    CK((x1 - x0) / 0.02f > 2.4f && s.drift[0] == 0.0f);
    // far away before the start's first output near it = old; after it = she ran there
    OldPlace o;
    o.start();
    CK(o.stale(5.7f, 4, 0, 1500) && !o.stale(0.1f, 4, 33, 1500) && !o.stale(4.1f, 4, 900, 1500));
    o.start();
    CK(!o.stale(9.0f, 4, 1600, 1500));
    // the old fall
    OldFall f;
    CK(!f.stale("WipeoutGround", 0, 1500));  // no start: a real fall
    f.start();
    CK(f.stale("WipeoutGround", 0, 1500) && f.stale("WipeoutAir", 66, 1500));
    CK(!f.stale("BipedGround", 99, 1500));
    CK(!f.stale("WipeoutGround", 200, 1500));  // a new fall counts
    f.start();
    CK(!f.stale("WipeoutGround", 1500, 1500));
    std::printf("%d ok, %d failed\n", good, bad);
    return bad != 0;
}
