#include "../src/car_shape_core.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace carshape;
static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

// Convex prism: a side outline (y, z), from x0 to x1.
static void prism(std::vector<Tri>& t, const std::vector<std::array<float, 2>>& o, float x0, float x1) {
    const size_t n = o.size();
    const auto p = [&](size_t i, float x) { return P{x, o[i % n][0], o[i % n][1]}; };
    for (size_t i = 0; i < n; ++i) t.push_back({p(i, x0), p(i + 1, x0), p(i, x1)}), t.push_back({p(i + 1, x0), p(i + 1, x1), p(i, x1)});
    for (size_t i = 1; i + 1 < n; ++i) t.push_back({p(0, x0), p(i, x0), p(i + 1, x0)}), t.push_back({p(0, x1), p(i + 1, x1), p(i, x1)});
}
static void box(std::vector<Tri>& t, P lo, P hi) { prism(t, {{lo[1], lo[2]}, {hi[1], lo[2]}, {hi[1], hi[2]}, {lo[1], hi[2]}}, lo[0], hi[0]); }
static std::vector<char> file(const std::vector<Tri>& t) {
    std::vector<char> b(36);
    const uint32_t two = 2, one = 1, n = static_cast<uint32_t>(t.size()), m = 55;
    const float tile = 4096;
    std::memcpy(b.data(), "SVWC", 4), std::memcpy(&b[4], &two, 4), std::memcpy(&b[8], &tile, 4), std::memcpy(&b[12], &one, 4), std::memcpy(&b[16], &n, 4), std::memcpy(&b[32], &n, 4);
    for (const Tri& x : t) b.insert(b.end(), reinterpret_cast<const char*>(x.data()), reinterpret_cast<const char*>(x.data()) + 36), b.insert(b.end(), reinterpret_cast<const char*>(&m), reinterpret_cast<const char*>(&m) + 4);
    return b;
}
static float top_at(const std::vector<Tri>& t, float y) {  // highest point of the shape's side edges at y
    float z = -9;
    for (const Tri& x : t)
        for (int e = 0; e < 3; ++e) {
            const P &a = x[e], &b = x[(e + 1) % 3];
            if ((a[1] - y) * (b[1] - y) <= 0 && a[1] != b[1]) z = std::max(z, a[2] + (b[2] - a[2]) * (y - a[1]) / (b[1] - a[1]));
        }
    return z;
}

int main(int n, char** v) {
    if (n > 1) {  // real templates: what is left of each
        for (int i = 1; i < n; ++i) {
            std::ifstream f(v[i], std::ios::binary);
            const std::vector<char> in((std::istreambuf_iterator<char>(f)), {});
            std::vector<char> out;
            const bool cut = without_envelope(in, out);
            const std::vector<char>& u = cut ? out : in;
            std::vector<Tri> t((u.size() - 36) / 40);
            for (size_t k = 0; k < t.size(); ++k) std::memcpy(t[k].data(), &u[36 + k * 40], 36);
            std::printf("%s cut %d, %zu triangles, %zu pieces\n", v[i], cut, t.size(), pieces(t).size());
            for (const Lip& l : lips(t)) std::printf("   lip %.2f %.2f %.2f  %.2f %.2f %.2f\n", l.a[0], l.a[1], l.a[2], l.b[0], l.b[1], l.b[2]);
        }
        return 0;
    }
    std::vector<Tri> car;
    prism(car, {{-2.4f, -.2f}, {2.4f, -.2f}, {2.4f, .4f}, {1.0f, .5f}, {.3f, 1.0f}, {-1.2f, 1.0f}, {-2.4f, .6f}}, -.95f, .95f);  // body
    box(car, {-.9f, 1.2f, -.5f}, {-.7f, 1.9f, .2f}), box(car, {.7f, 1.2f, -.5f}, {.9f, 1.9f, .2f});                               // wheels
    const size_t body = car.size();
    CK(std::fabs(top_at(car, 2.0f) - .43f) < .02f);
    std::vector<char> out;
    CK(!without_envelope(file(car), out));  // nothing to take out
    box(car, {-1.0f, -2.35f, -.4f}, {1.0f, 2.3f, 1.0f});
    CK(top_at(car, 2.0f) > .99f);
    CK(without_envelope(file(car), out) && out.size() == 36 + body * 40);
    uint32_t q[2];
    std::memcpy(q, &out[28], 8);
    CK(q[0] == 0 && q[1] == body && !std::memcmp(&out[16], &q[1], 4));
    std::vector<char> again;
    CK(!without_envelope(out, again));
    out[4] = 3;
    CK(!without_envelope(out, again) && !without_envelope({}, again));

    const auto l = lips({car.begin(), car.begin() + static_cast<std::ptrdiff_t>(body)});
    bool roof = false, hood = false, air = false;
    for (const Lip& e : l) {
        const float y = (e.a[1] + e.b[1]) / 2, z = (e.a[2] + e.b[2]) / 2;
        roof |= std::fabs(z - 1.0f) < .01f && std::fabs(std::fabs(e.a[0]) - .95f) < .01f && std::fabs(e.a[1] - e.b[1]) > 1.4f;
        hood |= y > 1.5f && z < .5f && std::fabs(e.a[0] - e.b[0]) < .01f;
        air |= y > 1.2f && z > .6f;
    }
    CK(roof && hood && !air);

    std::vector<Tri> low;  // no shape for the cabin: the box becomes one, the hood is free
    prism(low, {{-2.4f, -.4f}, {2.4f, -.4f}, {2.4f, .3f}, {0, .4f}, {-2.4f, .3f}}, -.95f, .95f);
    box(low, {-.9f, 1.2f, -.7f}, {-.7f, 1.9f, .1f}), box(low, {.7f, 1.2f, -.7f}, {.9f, 1.9f, .1f}), box(low, {-1, -2.3f, -.4f}, {1, 2.3f, .9f});
    const auto was = file(low);
    CK(without_envelope(was, out) && out.size() == was.size());
    std::vector<Tri> cut(low.size());
    for (size_t k = 0; k < cut.size(); ++k) std::memcpy(cut[k].data(), &out[36 + k * 40], 36);
    CK(top_at(cut, 1.5f) < .35f && top_at(cut, 0) > .89f && top_at(cut, -2.0f) > .89f);
    CK(!without_envelope(out, again));

    std::vector<Tri> van;  // a cab and a cargo box: the box is the van
    prism(van, {{1.0f, -.4f}, {3.0f, -.4f}, {3.0f, .5f}, {2.0f, 1.2f}, {1.0f, 1.2f}}, -1, 1);
    box(van, {-1, -3, -.4f}, {1, 1, 2}), box(van, {-.9f, 1.2f, -.8f}, {-.7f, 1.9f, .1f}), box(van, {.7f, 1.2f, -.8f}, {.9f, 1.9f, .1f});
    CK(!without_envelope(file(van), out));
    std::vector<Tri> crate;
    box(crate, {-1, -2, 0}, {1, 2, 1}), box(crate, {-.9f, -1.9f, -.4f}, {-.7f, -1.4f, 0}), box(crate, {.7f, 1.4f, -.4f}, {.9f, 1.9f, 0});
    CK(!without_envelope(file(crate), out));

    float o[3] = {0, 0, 0}, r[3] = {1, 0, 0}, f[3] = {0, 1, 0}, u[3] = {0, 0, 1};
    const float vel[3] = {0, 12, 0};
    ahead(.1f, 0, vel, o, r, f, u);
    CK(std::fabs(o[1] - 1.2f) < 1e-4f && o[0] == 0 && f[1] == 1);
    o[0] = o[1] = 0;
    ahead(.1f, 1, vel, o, r, f, u);  // to the left: heading and path both
    CK(std::fabs(f[0] + std::sin(.1f)) < 1e-4f && std::fabs(o[0] + 1.2f * std::sin(.05f)) < 1e-4f && std::fabs(r[1] - std::sin(.1f)) < 1e-4f);
    std::printf(bad ? "%d failed\n" : "car shape: ok\n", bad);
    return bad != 0;
}
