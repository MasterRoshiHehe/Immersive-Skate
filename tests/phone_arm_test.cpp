#include "../src/phone_arm.hpp"

#include <cstdio>

using namespace phone_arm;
static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)
static float gap(const float* a, const float* b) {
    float d[3];
    sub(a, b, d);
    return length(d);
}
static float same(const float* a, const float* b) { return std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]); }

int main() {
    // Leonida: she stands facing ahead (+y), the phone in her right hand, up by her face (chain34's log)
    Game g;
    g.head.t[2] = .55f;
    g.upper.t[0] = .17f, g.upper.t[2] = .33f;
    g.hand.t[0] = .21f, g.hand.t[1] = .22f, g.hand.t[2] = .48f;
    g.fore.t[0] = .24f, g.fore.t[1] = .03f, g.fore.t[2] = .07f;
    const float x[3] = {1, 0, 0};
    float d[3];
    sub(g.fore.t, g.upper.t, d), between(x, d, g.upper.q);  // the bones lie along their x
    sub(g.hand.t, g.fore.t, d), between(x, d, g.fore.q);
    about_z(.7f, g.hand.q);
    const float l1 = gap(g.fore.t, g.upper.t), l2 = gap(g.hand.t, g.fore.t);
    const float want[3] = {.21f, .22f, -.07f};

    for (const int goofy : {0, 1}) {  // riding: low, her chest to the right (regular) or to the left
        Body b;
        b.head[0] = goofy ? -.05f : .05f, b.head[1] = .05f, b.head[2] = .30f;
        b.shoulder[0] = 0, b.shoulder[1] = goofy ? .20f : -.14f, b.shoulder[2] = .08f;
        b.chest[0] = goofy ? -1.0f : 1.0f, b.chest[1] = 0;
        Turn t;
        for (int n = 0; n < 60; ++n) t.tick(g, b, .033f);
        CK(front(g, b, t.at) >= kKeep);
        CK(goofy ? t.at > 20 * kDeg && t.at < 90 * kDeg : t.at == 0);
        Arm a;
        CK(solve(g, b, t.at, a) && a.full);
        float z[4], w[3], e[3], h[3];
        about_z(t.at, z), blend::rotate(z, want, w);
        for (int k = 0; k < 3; ++k) w[k] += b.head[k];
        CK(gap(a.wrist, w) < .001f);  // the same place from her head as in Leonida, turned with the rest
        const float u[3] = {l1, 0, 0}, f[3] = {l2, 0, 0};
        blend::rotate(a.upper, u, e), blend::rotate(a.fore, f, h);
        for (int k = 0; k < 3; ++k) e[k] += b.shoulder[k], h[k] += e[k];
        CK(gap(e, a.elbow) < .001f && gap(h, a.wrist) < .001f);  // the bones really get there
        CK(a.elbow[2] < a.wrist[2]);
        float q[4];
        blend::mul(z, g.hand.q, q);
        CK(same(q, a.hand) > .9999f);
        // she leans: no jump from one tick to the next
        Arm was = a;
        for (int n = 0; n < 200; ++n) {
            b.head[0] += .001f * (n % 80 < 40 ? 1 : -1), b.shoulder[2] -= .0005f;
            t.tick(g, b, .033f);
            CK(solve(g, b, t.at, a));
            CK(gap(a.wrist, was.wrist) < .06f && same(a.upper, was.upper) > .97f && same(a.fore, was.fore) > .97f);
            was = a;
        }
    }
    // the same body as Leonida's: nothing changes
    Body b;
    std::memcpy(b.head, g.head.t, sizeof(b.head)), std::memcpy(b.shoulder, g.upper.t, sizeof(b.shoulder));
    Arm a;
    CK(solve(g, b, 0, a) && a.full && gap(a.wrist, g.hand.t) < .001f && gap(a.elbow, g.fore.t) < .03f && same(a.upper, g.upper.q) > .995f);
    // too far: straight towards it, never past the arm's length
    b.head[1] = 1.2f;
    CK(solve(g, b, 0, a) && !a.full && std::fabs(gap(a.wrist, b.shoulder) - (l1 + l2) * kReach) < .001f);
    // the arm hangs: no turn is picked for it
    Game low = g;
    low.hand.t[0] = .25f, low.hand.t[1] = 0, low.hand.t[2] = -.15f;
    b.chest[0] = -1, b.chest[1] = 0, b.head[1] = 0;
    Turn t;
    for (int n = 0; n < 60; ++n) t.tick(low, b, .033f);
    CK(t.at == 0);
    // nonsense stays out
    Game none;
    CK(!solve(none, b, 0, a));
    std::puts(bad ? "phone_arm: FAILED" : "phone_arm: ok");
    return bad != 0;
}
