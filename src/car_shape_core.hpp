// What is really solid of a car. Leonida's bound of most cars holds, beside the body, the wheels and the bumpers, one box
// around the whole car (a helper of the game's own; its flags are those of the body). Sent along, it makes the car a
// block again: at a hood she hit air half a metre up, and the grind lips hung at roof height from bumper to bumper.
// This finds that box in a template, takes it out and finds the lips of what is left. The body itself is in the bound as
// convex hulls. No Windows, no VISE: tests/car_shape_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <vector>

namespace carshape {

using P = std::array<float, 3>;
using Tri = std::array<P, 3>;

struct Piece {
    std::vector<uint32_t> tris;  // indices into the template
    P lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    std::set<P> points;
};

inline std::vector<Piece> pieces(const std::vector<Tri>& t) {
    std::map<P, uint32_t> id;
    std::vector<uint32_t> up;
    const auto root = [&](uint32_t a) {
        while (up[a] != a) a = up[a] = up[up[a]];
        return a;
    };
    const auto of = [&](const P& p) {
        const auto [it, fresh] = id.emplace(p, static_cast<uint32_t>(up.size()));
        if (fresh) up.push_back(it->second);
        return it->second;
    };
    for (const Tri& x : t) {
        const uint32_t a = root(of(x[0]));
        up[root(of(x[1]))] = a;
        up[root(of(x[2]))] = root(a);
    }
    std::map<uint32_t, Piece> out;
    for (uint32_t i = 0; i < t.size(); ++i) {
        Piece& q = out[root(id[t[i][0]])];
        q.tris.push_back(i);
        for (const P& p : t[i]) {
            q.points.insert(p);
            for (int k = 0; k < 3; ++k) q.lo[k] = std::min(q.lo[k], p[k]), q.hi[k] = std::max(q.hi[k], p[k]);
        }
    }
    std::vector<Piece> r;
    for (auto& kv : out) r.push_back(std::move(kv.second));
    return r;
}

inline bool upright_box(const Piece& q) {
    if (q.points.size() != 8) return false;
    for (const P& p : q.points)
        for (int k = 0; k < 3; ++k)
            if (std::min(p[k] - q.lo[k], q.hi[k] - p[k]) > 0.002f) return false;
    return true;
}

// The box around the whole car: as long as everything else, and a body inside it that is a real shape of its own. A van's
// cargo box, a trailer's walls or a car that is nothing but a box stay.
enum Box : uint8_t { kReal = 0, kAir = 1, kCabin = 2 };
constexpr float kGap = 0.12f;  // m

inline Box envelope(const std::vector<Piece>& all, size_t i) {
    const Piece& b = all[i];
    if (all.size() < 3 || !upright_box(b)) return kReal;
    P lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    bool body = false, plain = false, cabin = false;
    const auto part = [&](const Piece& q, int k) { return (std::min(q.hi[k], b.hi[k]) - std::max(q.lo[k], b.lo[k])) / std::max(b.hi[k] - b.lo[k], 1e-3f); };
    for (size_t j = 0; j < all.size(); ++j) {
        if (j == i) continue;
        const Piece& q = all[j];
        for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], q.lo[k]), hi[k] = std::max(hi[k], q.hi[k]);
        const bool all_of_it = part(q, 1) > 0.85f && part(q, 0) > 0.7f && part(q, 2) > 0.5f;
        body = body || (q.points.size() > 8 && all_of_it);
        // a body that is a plain box itself counts when a cabin of its own shape stands on it
        plain = plain || (q.points.size() == 8 && all_of_it && b.hi[2] - q.hi[2] > 0.25f);
        cabin = cabin || (q.points.size() > 8 && part(q, 1) > 0.35f && b.hi[2] - q.hi[2] < kGap);
    }
    if (!body && !(plain && cabin)) return kReal;
    for (int k = 0; k < 3; ++k) {
        const float c = (std::min(hi[k], b.hi[k]) - std::max(lo[k], b.lo[k])) / std::max(hi[k] - lo[k], 1e-3f);
        if (c < (k == 1 ? 0.88f : 0.6f)) return kReal;
    }
    return b.hi[2] - hi[2] > kGap ? kCabin : kAir;
}

// Takes such boxes out of the triangles: one flag each. Some cars have no other shape for the cabin (nothing reaches the
// roof): there the box is cut to one, with the hood free. The front of the box is y+.
inline std::vector<uint8_t> fit(std::vector<Tri>& t, bool* changed = nullptr) {
    std::vector<uint8_t> r(t.size(), 0);
    const auto all = pieces(t);
    for (size_t i = 0; i < all.size(); ++i) {
        const Box e = envelope(all, i);
        if (e == kReal) continue;
        if (changed) *changed = true;
        const Piece& b = all[i];
        float low = b.lo[2];
        for (size_t j = 0; j < all.size(); ++j)
            if (j != i) low = std::max(low, all[j].hi[2]);
        const float mid = (b.lo[1] + b.hi[1]) / 2, len = b.hi[1] - b.lo[1];
        for (const uint32_t x : b.tris) {
            if (e == kAir) {
                r[x] = 1;
                continue;
            }
            for (P& p : t[x]) {
                if (p[1] < mid) continue;
                const bool top = p[2] > (b.lo[2] + b.hi[2]) / 2;
                p[1] = mid + (top ? 0.05f : 0.2f) * len;
                if (!top) p[2] = low - 0.05f;
            }
        }
    }
    return r;
}

// A template file (SVWC v2, layout at entity_bounds.cpp parse_svwc) without those boxes. False = nothing to take out, or
// not a file this knows: use it as it is.
inline bool without_envelope(const std::vector<char>& in, std::vector<char>& out) {
    const auto u32 = [&](size_t o) { uint32_t v; std::memcpy(&v, in.data() + o, 4); return v; };
    if (in.size() < 20 || std::memcmp(in.data(), "SVWC", 4) != 0 || u32(4) != 2) return false;
    const uint32_t tiles = u32(12), records = u32(16);
    const size_t base = 20 + static_cast<size_t>(tiles) * 16;
    if (!tiles || tiles > 4096 || records > 200000 || base + static_cast<size_t>(records) * 40 != in.size()) return false;
    std::vector<Tri> t(records);
    for (uint32_t i = 0; i < records; ++i) {
        std::memcpy(t[i].data(), in.data() + base + static_cast<size_t>(i) * 40, 36);
        for (P& p : t[i])
            for (float& x : p) {
                if (!std::isfinite(x)) return false;
                x += 0.0f;  // -0 and 0 are one point
            }
    }
    bool changed = false;
    const auto gone = fit(t, &changed);
    const uint32_t n = static_cast<uint32_t>(std::count(gone.begin(), gone.end(), uint8_t{1}));
    if (!changed || n == records) return false;
    out.assign(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(base));
    uint32_t at = 0;
    for (uint32_t k = 0; k < tiles; ++k) {
        const size_t h = 20 + static_cast<size_t>(k) * 16;
        const uint32_t first = u32(h + 8), count = u32(h + 12), from = at;
        if (first > records || count > records - first) return false;
        for (uint32_t i = first; i < first + count; ++i) {
            if (gone[i]) continue;
            const char* r = in.data() + base + static_cast<size_t>(i) * 40;
            out.insert(out.end(), r, r + 40), ++at;
            std::memcpy(out.data() + out.size() - 40, t[i].data(), 36);
        }
        const uint32_t c = at - from;
        std::memcpy(out.data() + h + 8, &from, 4);
        std::memcpy(out.data() + h + 12, &c, 4);
    }
    std::memcpy(out.data() + 16, &at, 4);
    return at > 0;
}

struct Lip {
    P a, b;
};

// Edges to grind: level, between a face to stand on and one that falls away, high enough on the car, with nothing of the
// car over or beside them. Pieces of one line are joined; from `least` m on.
inline std::vector<Lip> lips(const std::vector<Tri>& t, float least = 0.6f) {
    const auto sub = [](const P& a, const P& b) { return P{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
    const auto dot = [](const P& a, const P& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const auto cross = [](const P& a, const P& b) { return P{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
    struct Plane {
        P n;
        float d;
    };
    const auto all = pieces(t);
    std::vector<std::vector<Plane>> hull(all.size());
    std::vector<Lip> out;
    float lo = 1e9f, hi = -1e9f;
    for (size_t i = 0; i < all.size(); ++i) {
        P c{};
        for (const P& p : all[i].points)
            for (int k = 0; k < 3; ++k) c[k] += p[k] / static_cast<float>(all[i].points.size());
        for (const uint32_t x : all[i].tris) {
            P n = cross(sub(t[x][1], t[x][0]), sub(t[x][2], t[x][0]));
            const float l = std::sqrt(dot(n, n));
            if (l < 1e-9f) {
                hull[i].push_back({{0, 0, 0}, 1e9f});
                continue;
            }
            for (float& v : n) v /= l;
            float d = dot(n, t[x][0]);
            if (dot(n, c) > d) n = {-n[0], -n[1], -n[2]}, d = -d;
            hull[i].push_back({n, d});
        }
        lo = std::min(lo, all[i].lo[2]), hi = std::max(hi, all[i].hi[2]);
    }
    const auto inside = [&](const P& p, size_t but) {
        for (size_t i = 0; i < all.size(); ++i) {
            if (i == but) continue;
            bool in = true;
            for (const Plane& q : hull[i]) in = in && dot(q.n, p) < q.d - 0.005f;
            if (in) return true;
        }
        return false;
    };
    for (size_t i = 0; i < all.size(); ++i) {
        std::map<std::pair<P, P>, std::vector<size_t>> edge;
        for (size_t f = 0; f < all[i].tris.size(); ++f)
            for (int e = 0; e < 3; ++e) {
                P a = t[all[i].tris[f]][e], b = t[all[i].tris[f]][(e + 1) % 3];
                if (b < a) std::swap(a, b);
                edge[{a, b}].push_back(f);
            }
        std::vector<Lip> own;
        for (const auto& [ab, f] : edge) {
            if (f.size() != 2) continue;
            const P &n1 = hull[i][f[0]].n, &n2 = hull[i][f[1]].n;
            const P &top = n1[2] > n2[2] ? n1 : n2, &side = n1[2] > n2[2] ? n2 : n1;
            const P d = sub(ab.second, ab.first);
            const float l = std::sqrt(dot(d, d));
            if (l < 0.05f || std::fabs(d[2]) > 0.2f * l || top[2] < 0.6f || side[2] >= 0.6f || dot(n1, n2) > 0.906f) continue;
            const P m{(ab.first[0] + ab.second[0]) / 2, (ab.first[1] + ab.second[1]) / 2, (ab.first[2] + ab.second[2]) / 2};
            if (m[2] < lo + 0.4f * (hi - lo)) continue;
            const float s = std::max(std::hypot(side[0], side[1]), 1e-3f);
            if (inside({m[0], m[1], m[2] + 0.04f}, i) || inside({m[0] + side[0] / s * 0.05f, m[1] + side[1] / s * 0.05f, m[2] + 0.01f}, i)) continue;
            own.push_back({ab.first, ab.second});
        }
        for (bool more = true; more;) {
            more = false;
            for (size_t x = 0; x < own.size() && !more; ++x)
                for (size_t y = x + 1; y < own.size() && !more; ++y)
                    for (int s = 0; s < 4 && !more; ++s) {
                        const P &a0 = s & 1 ? own[x].b : own[x].a, &a1 = s & 1 ? own[x].a : own[x].b;
                        const P &b0 = s & 2 ? own[y].b : own[y].a, &b1 = s & 2 ? own[y].a : own[y].b;
                        if (a1 != b0) continue;
                        const P u = sub(a1, a0), v = sub(b1, b0);
                        if (dot(u, v) < 0.985f * std::sqrt(dot(u, u) * dot(v, v))) continue;
                        own[x] = Lip{a0, b1};
                        own.erase(own.begin() + static_cast<std::ptrdiff_t>(y));
                        more = true;
                    }
        }
        for (const Lip& q : own) {
            const P d = sub(q.b, q.a);
            if (dot(d, d) >= least * least) out.push_back(q);
        }
    }
    // hulls that lie on each other give the same edge twice: the longest stays
    std::sort(out.begin(), out.end(), [&](const Lip& x, const Lip& y) { return dot(sub(x.b, x.a), sub(x.b, x.a)) > dot(sub(y.b, y.a), sub(y.b, y.a)); });
    std::vector<Lip> r;
    for (const Lip& q : out) {
        bool twice = false;
        for (const Lip& k : r) {
            const P d = sub(k.b, k.a);
            bool on = true;
            for (const P* e : {&q.a, &q.b}) {
                const float w = std::clamp(dot(sub(*e, k.a), d) / dot(d, d), 0.0f, 1.0f);
                const P g = sub(*e, {k.a[0] + d[0] * w, k.a[1] + d[1] * w, k.a[2] + d[2] * w});
                on = on && dot(g, g) < 0.08f * 0.08f;
            }
            twice = twice || on;
        }
        if (!twice && r.size() < 16) r.push_back(q);
    }
    return r;
}

// Where a car that moves and turns will be: its place, and its axes turned about up. `turn` in rad/s.
inline void ahead(float t, float turn, const float v[3], float o[3], float r[3], float f[3], float u[3]) {
    const float h = turn * t, mid = h * 0.5f;
    const float c = std::cos(mid), s = std::sin(mid);  // the middle of the arc
    o[0] += (v[0] * c - v[1] * s) * t, o[1] += (v[0] * s + v[1] * c) * t, o[2] += v[2] * t;
    const float C = std::cos(h), S = std::sin(h);
    for (float* a : {r, f, u}) {
        const float x = a[0], y = a[1];
        a[0] = x * C - y * S, a[1] = x * S + y * C;
    }
}

}  // namespace carshape
