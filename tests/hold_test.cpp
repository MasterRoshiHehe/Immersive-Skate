#include "../src/hold_core.hpp"
#include <cstdio>
static int bad = 0, good = 0;
#define CK(...) ((__VA_ARGS__) ? (void)++good : (void)(++bad, std::printf("FAIL %d: %s\n", __LINE__, #__VA_ARGS__)))
using blend::Xf;
// Lucia's bind pose: collar bones (model space), shoulders, arm lengths, fingers 1-4 (joints 0-3) in the hand. left, right
static const float kClav[2][4] = {{-0.994578f, -0.0998252f, 0.0259457f, 0.0172863f}, {-0.0259403f, -0.0172875f, 0.994519f, 0.0998178f}};
static const float kShoulder[2][3] = {{0.148125f, 0.0142057f, 0.354165f}, {-0.148125f, 0.0142057f, 0.354165f}};
static const float kFingerQ[2][4][4][4] = {{{{-0.652954f, -0.083422f, 0.11889f, 0.743342f}, {-0.007702f, 0.028418f, -0.212299f, 0.976761f}, {6e-06f, -1.3e-05f, -0.226025f, 0.974121f}, {2e-06f, 1e-05f, -0.122768f, 0.992435f}}, {{-0.717153f, -0.011501f, 0.037692f, 0.6958f}, {4e-06f, -5e-06f, -0.182055f, 0.983288f}, {4e-06f, -1e-06f, -0.242355f, 0.970188f}, {-0.000455f, 0.000637f, -0.100066f, 0.99498f}}, {{-0.766306f, 0.020721f, -0.045492f, 0.640528f}, {0.010274f, 0.010823f, -0.126232f, 0.991888f}, {0.000781f, -0.000832f, -0.265087f, 0.964224f}, {0.000185f, 0.000119f, -0.156192f, 0.987727f}}, {{-0.807155f, 0.055666f, -0.106991f, 0.577888f}, {0.003252f, 0.077746f, -0.080298f, 0.993729f}, {8e-06f, 2e-06f, -0.204476f, 0.978872f}, {8e-06f, 2e-06f, -0.187676f, 0.982231f}}},
    {{{0.652954f, 0.083422f, 0.11889f, 0.743342f}, {0.007702f, -0.028418f, -0.212299f, 0.976761f}, {-6e-06f, 1.3e-05f, -0.226025f, 0.974121f}, {-2e-06f, -1e-05f, -0.122768f, 0.992435f}}, {{0.717153f, 0.011502f, 0.037692f, 0.6958f}, {-4e-06f, 4e-06f, -0.182055f, 0.983288f}, {-4e-06f, 1e-06f, -0.242355f, 0.970188f}, {0.000455f, -0.000637f, -0.100066f, 0.99498f}}, {{0.766307f, -0.020721f, -0.045492f, 0.640527f}, {-0.010274f, -0.010822f, -0.126232f, 0.991888f}, {-0.000781f, 0.000832f, -0.265087f, 0.964224f}, {-0.000185f, -0.000119f, -0.156192f, 0.987727f}}, {{0.807155f, -0.055666f, -0.10699f, 0.577888f}, {-0.003252f, -0.077746f, -0.080298f, 0.993729f}, {-8e-06f, -1e-06f, -0.204476f, 0.978872f}, {-8e-06f, -2e-06f, -0.187676f, 0.982231f}}}};
static const float kFingerT[2][4][4][3] = {{{{0.0164944f, 0.0122036f, 0.003362f}, {0.0578171f, 0.0f, 0.0f}, {0.0405522f, 0.0f, 0.0f}, {0.0222029f, 0.0f, 0.0f}}, {{0.0174006f, 0.00252079f, 0.00235029f}, {0.0567536f, 0.0f, 0.0f}, {0.0438124f, 0.0f, 0.0f}, {0.0256394f, 0.0f, 0.0f}}, {{0.0167384f, -0.00620778f, 0.00166263f}, {0.0567075f, 0.0f, 0.0f}, {0.0359948f, 0.0f, 0.0f}, {0.0243987f, 0.0f, 0.0f}}, {{0.0169607f, -0.0160912f, 0.00331961f}, {0.0552775f, 0.0f, 0.0f}, {0.0269695f, 0.0f, 0.0f}, {0.0190821f, 0.0f, 0.0f}}},
    {{{0.0164944f, 0.0122036f, -0.003362f}, {0.0578171f, 0.0f, 0.0f}, {0.0405522f, 0.0f, 0.0f}, {0.0222029f, 0.0f, 0.0f}}, {{0.0174006f, 0.00252079f, -0.00235029f}, {0.0567536f, 0.0f, 0.0f}, {0.0438124f, 0.0f, 0.0f}, {0.0256394f, 0.0f, 0.0f}}, {{0.0167384f, -0.00620778f, -0.00166263f}, {0.0567075f, 0.0f, 0.0f}, {0.0359948f, 0.0f, 0.0f}, {0.0243987f, 0.0f, 0.0f}}, {{0.0169607f, -0.0160912f, -0.00331961f}, {0.0552775f, 0.0f, 0.0f}, {0.0269695f, 0.0f, 0.0f}, {0.0190821f, 0.0f, 0.0f}}}};

static Xf xf(const float* q, float x, float y, float z) {
    Xf o;
    std::memcpy(o.q, q, 16), o.t[0] = x, o.t[1] = y, o.t[2] = z;
    return o;
}
static float deg(float v) { return std::asin(std::clamp(v, -1.0f, 1.0f)) / hold::kRad; }
int main() {
    const float to_right[3] = {kShoulder[1][0] - kShoulder[0][0], kShoulder[1][1] - kShoulder[0][1], kShoulder[1][2] - kShoulder[0][2]};
    float R[3] = {to_right[0], to_right[1], 0}, up[3] = {0, 0, 1}, F[3];
    hold::unit(R), hold::cross(up, R, F);
    CK(F[1] < -0.99f);  // her toes point along -y in this skeleton
    for (int side = 0; side < 2; ++side) {
        const float out[3] = {side ? R[0] : -R[0], side ? R[1] : -R[1], 0};
        hold::Arm a;
        CK(hold::arm(side, kClav[side], to_right, hold::kOutDeg, 0, a));
        Xf u = blend::under(xf(kClav[side], 0, 0, 0), xf(a.upper, 0, 0, 0));
        std::memcpy(u.t, kShoulder[side], 12);
        const Xf fore = blend::under(u, xf(a.fore, 0.256f, 0, 0)), hand = blend::under(fore, xf(a.hand, 0.248f, 0, 0));
        float h[3][3], rel[3][3], at[3], w[3][3];
        hold::matrix_of(hand.q, h);
        const float hx[3] = {h[0][0], h[1][0], h[2][0]}, hy[3] = {h[0][1], h[1][1], h[2][1]}, hz[3] = {h[0][2], h[1][2], h[2][2]};
        CK(hx[2] < -0.95f);                                            // the arm hangs
        CK(hold::dot(hy, F) > 0.95f && hold::dot(hz, R) > 0.95f);       // thumb forward, palm to her side
        const float d[3] = {hand.t[0] - kShoulder[side][0], hand.t[1] - kShoulder[side][1], hand.t[2] - kShoulder[side][2]};
        CK(hold::dot(d, out) > 0.08f && hold::dot(d, out) < 0.13f && std::fabs(hold::dot(d, F)) < 0.05f);
        hold::grip(side, rel, at, 1.0f);
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) w[r][c] = h[r][0] * rel[0][c] + h[r][1] * rel[1][c] + h[r][2] * rel[2][c];
        const float x[3] = {w[0][0], w[1][0], w[2][0]}, y[3] = {w[0][1], w[1][1], w[2][1]}, z[3] = {w[0][2], w[1][2], w[2][2]};
        float c[3];
        hold::cross(x, y, c);
        CK(hold::dot(c, z) > 0.999f);                                   // not mirrored
        CK(hold::dot(z, F) > 0.95f && deg(z[2]) > 2 && deg(z[2]) < 15);  // along her side, the nose a little up
        CK(hold::dot(y, out) < -0.95f);                                  // grip tape to her, wheels away
        CK(x[2] * hold::lower_edge(side) < -0.95f);                      // that edge is the lower one
        std::printf("%s: hand %.3f out %.3f down of the shoulder, nose %.1f deg up, deck leans %.1f deg\n", side ? "right" : "left",
                    hold::dot(d, out), -d[2], deg(z[2]), deg(y[2]));
        // the deck in the hand: x above the edge, z from the palm's skin 12 mm toward her. Fingers go below it and up behind.
        const float s = side ? -1.0f : 1.0f, edge = at[0];
        for (int f = 0; f < 4; ++f) {
            Xf j[5];
            j[0] = xf(kFingerQ[side][f][0], kFingerT[side][f][0][0], kFingerT[side][f][0][1], kFingerT[side][f][0][2]);
            for (int k = 1; k < 4; ++k) {
                float q[4];
                hold::finger(f, k - 1, kFingerQ[side][f][k], q);
                j[k] = blend::under(j[k - 1], xf(q, kFingerT[side][f][k][0], kFingerT[side][f][k][1], kFingerT[side][f][k][2]));
            }
            const float none[4] = {0, 0, 0, 1};
            j[4] = blend::under(j[3], xf(none, 0.018f, 0, 0));
            const float behind = hold::kPalmSkin + hold::kDeckThick;
            CK(j[4].t[0] < edge - 0.01f && s * j[4].t[2] > behind);    // the tip lies on the grip side
            float gap = 1;  // from the finger's middle line to the deck
            for (int k = 1; k < 4; ++k)
                for (int i = 0; i <= 20; ++i) {
                    const float u = i / 20.0f, px = j[k].t[0] + (j[k + 1].t[0] - j[k].t[0]) * u, pz = s * (j[k].t[2] + (j[k + 1].t[2] - j[k].t[2]) * u);
                    gap = std::min(gap, std::hypot(std::max(0.0f, px - edge), std::max({0.0f, hold::kPalmSkin - pz, pz - behind})));
                }
            CK(gap > 0.0088f && gap < 0.0125f);  // no finger in the board, none far from it
            std::printf("  gap %.1f mm\n", gap * 1000);
            std::printf("  finger %d: middle joint %.3f/%.3f tip %.3f/%.3f (edge %.4f, behind %.3f)\n", f + 1, j[2].t[0], s * j[2].t[2], j[4].t[0], s * j[4].t[2], edge, behind);
        }
        hold::Arm b;  // thrown forward
        CK(hold::arm(side, kClav[side], to_right, hold::kOutDeg, 55, b));
        const Xf uf = blend::under(xf(kClav[side], 0, 0, 0), xf(b.upper, 0, 0, 0));
        const float ex[3] = {1, 0, 0};
        float v[3];
        blend::rotate(uf.q, ex, v);
        CK(hold::dot(v, F) > 0.7f);
    }
    hold::Arm n;
    CK(!hold::arm(-1, kClav[0], to_right, 11, 0, n));
    CK(hold::throw_swing(0) == 0 && hold::throw_swing(160) == -35 && hold::throw_swing(330) == 55 && hold::throw_swing(700) == 0 && hold::throw_swing(9999) == 0);
    CK(hold::throw_swing(hold::kThrowLetGo) > 30);
    CK(hold::toward(0, 1, 0.25f) == 0.25f && hold::toward(1, 0, 3) == 0 && hold::toward(0.5f, 0.5f, 1) == 0.5f);
    {  // mirrored: the bind pose gives the other side's bind pose, twice gives the start, a raised arm goes up on the other side too
        hold::Arm a[2];
        for (int s = 0; s < 2; ++s) CK(hold::arm(s, kClav[s], to_right, hold::kOutDeg, 40, a[s]));
        float up_b[2][4], id[4] = {0, 0, 0, 1}, bind_l[4], m[4], back[4];
        const float some[4] = {0.1f, -0.2f, 0.3f, 0.927f};
        for (int s = 0; s < 2; ++s) blend::mul(kClav[s], id, up_b[s]);  // a bone lying on its parent in the bind pose
        auto same = [](const float* p, const float* q) { return std::fabs(std::fabs(p[0] * q[0] + p[1] * q[1] + p[2] * q[2] + p[3] * q[3]) - 1) < 2e-3f; };
        hold::mirrored(id, kClav[0], up_b[0], kClav[1], up_b[1], bind_l);
        CK(same(bind_l, id));
        hold::mirrored(some, kClav[0], up_b[0], kClav[1], up_b[1], m), hold::mirrored(m, kClav[1], up_b[1], kClav[0], up_b[0], back);
        CK(same(back, some) && !same(m, some));
        hold::mirrored(a[0].upper, kClav[0], up_b[0], kClav[1], up_b[1], m);
        float l[4], r[4], x[3], y[3];
        const float ex[3] = {1, 0, 0};
        blend::mul(kClav[0], a[0].upper, l), blend::mul(kClav[1], m, r), blend::rotate(l, ex, x), blend::rotate(r, ex, y);
        CK(std::fabs(x[0] + y[0]) < 0.02f && std::fabs(x[1] - y[1]) < 0.02f && std::fabs(x[2] - y[2]) < 0.02f);
        float q[4];
        CK(hold::layered(some, 0, id, 0.5f, q) == 0.5f && same(q, id));
        CK(hold::layered(some, 1, id, 0, q) == 1 && same(q, some));
        CK(hold::layered(some, 0.85f, id, 1, q) == 1 && same(q, id));
    }
    for (int i = 0; i < 400; ++i) {  // matrix <-> quaternion
        float q[4] = {std::sin(i * 1.3f), std::cos(i * 2.1f), std::sin(i * 0.7f + 1), std::cos(i * 3.3f)}, m[3][3], p[4], l = 0, e = 0;
        for (float k : q) l += k * k;
        for (float& k : q) k /= std::sqrt(l);
        hold::matrix_of(q, m), hold::quat_of(m, p);
        for (int k = 0; k < 4; ++k) e += q[k] * p[k];
        if (std::fabs(std::fabs(e) - 1) > 1e-4f) { CK(!"quat"); break; }
    }
    std::printf("%d ok, %d bad\n", good, bad);
    return bad;
}
