// Drawbridges: Skate's map has a hole where a bridge leaf has no collision file. There Leonida's own ground (the fine
// mesh, probed anyway) fills in, only where Skate's map has no floor near it. The pure part, tested in
// tests/floor_gaps_test.cpp.
#pragma once
#include <skatev_runtime.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gaps {

constexpr float kNear = 1.0f;     // a floor of the map within this of Leonida's ground is the same floor
constexpr float kNearIn = 0.12f;  // in a building: the map's own ground often lies just under the shop's floor
constexpr float kWalkNz = 0.6f;   // only ground she can stand on: no risers or cliff sides

inline float up(const SvHostTri& t) {  // |normal z|, 0 for a sliver
    const float ux = t.b.x - t.a.x, uy = t.b.y - t.a.y, uz = t.b.z - t.a.z, vx = t.c.x - t.a.x, vy = t.c.y - t.a.y, vz = t.c.z - t.a.z;
    const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx, n = std::sqrt(nx * nx + ny * ny + nz * nz);
    return n > 1e-8f ? std::fabs(nz) / n : 0.0f;
}
// t's height at (x, y); false when (x, y) is not over it
inline bool height(const SvHostTri& t, float x, float y, float& z) {
    const float ux = t.b.x - t.a.x, uy = t.b.y - t.a.y, vx = t.c.x - t.a.x, vy = t.c.y - t.a.y, d = ux * vy - uy * vx;
    if (std::fabs(d) < 1e-8f) return false;
    const float px = x - t.a.x, py = y - t.a.y, l1 = (px * vy - py * vx) / d, l2 = (ux * py - uy * px) / d;
    if (l1 < -1e-3f || l2 < -1e-3f || l1 + l2 > 1.001f) return false;
    z = t.a.z + l1 * (t.b.z - t.a.z) + l2 * (t.c.z - t.a.z);
    return true;
}

// Appends the triangles of `ground` that `world` has no floor for (a triangle stays when any corner or its middle has
// none, so the seams close). `inside(x, y, z)`: that spot is in a building. `near_out`: the reach outside one (< 0:
// nothing is filled there). Returns how many.
template <class In>
uint32_t fill(std::vector<SvHostTri>& world, const std::vector<SvHostTri>& ground, float near_out, In&& inside) {
    if (ground.empty()) return 0;
    float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    for (const SvHostTri& t : ground)
        for (const SvVec3* p : {&t.a, &t.b, &t.c}) x0 = std::min(x0, p->x), y0 = std::min(y0, p->y), x1 = std::max(x1, p->x), y1 = std::max(y1, p->y);
    const int w = static_cast<int>(x1 - x0) + 1, h = static_cast<int>(y1 - y0) + 1;
    if (!(x1 - x0 < 200.0f && y1 - y0 < 200.0f)) return 0;
    std::vector<std::vector<uint32_t>> cell(static_cast<size_t>(w) * static_cast<size_t>(h));  // the world's floors, by 1 m square
    for (uint32_t i = 0; i < world.size(); ++i) {
        const SvHostTri& t = world[i];
        const float ax = std::min({t.a.x, t.b.x, t.c.x}), bx = std::max({t.a.x, t.b.x, t.c.x}), ay = std::min({t.a.y, t.b.y, t.c.y}), by = std::max({t.a.y, t.b.y, t.c.y});
        if (bx < x0 || ax > x1 || by < y0 || ay > y1 || up(t) < 0.2f) continue;
        const int i0 = std::max(0, static_cast<int>(ax - x0)), i1 = std::min(w - 1, static_cast<int>(bx - x0));
        const int j0 = std::max(0, static_cast<int>(ay - y0)), j1 = std::min(h - 1, static_cast<int>(by - y0));
        for (int j = j0; j <= j1; ++j)
            for (int k = i0; k <= i1; ++k) cell[size_t(j) * w + k].push_back(i);
    }
    const auto held = [&](float x, float y, float z, float reach) {
        const int i = std::clamp(static_cast<int>(x - x0), 0, w - 1), j = std::clamp(static_cast<int>(y - y0), 0, h - 1);
        float at;
        for (uint32_t k : cell[size_t(j) * w + i])
            if (height(world[k], x, y, at) && std::fabs(at - z) <= reach) return true;
        return false;
    };
    std::vector<SvHostTri> add;
    for (const SvHostTri& t : ground) {
        if (up(t) < kWalkNz) continue;
        const float mx = (t.a.x + t.b.x + t.c.x) / 3, my = (t.a.y + t.b.y + t.c.y) / 3, mz = (t.a.z + t.b.z + t.c.z) / 3;
        const auto there = [&](float reach) {
            return held(mx, my, mz, reach) && held(t.a.x, t.a.y, t.a.z, reach) && held(t.b.x, t.b.y, t.b.z, reach) && held(t.c.x, t.c.y, t.c.z, reach);
        };
        if (there(kNearIn)) continue;
        if ((near_out >= 0 && !there(near_out)) || inside(mx, my, mz)) add.push_back(t);
    }
    world.insert(world.end(), add.begin(), add.end());
    return static_cast<uint32_t>(add.size());
}
inline uint32_t fill(std::vector<SvHostTri>& world, const std::vector<SvHostTri>& ground) {
    return fill(world, ground, kNear, [](float, float, float) { return false; });
}

// The walls of `from` (and their kinds) that stand in a building: tested a little in front of each, at height z for an
// upright one and just above a flat one. Returns how many.
template <class In>
uint32_t walls_inside(std::vector<SvHostTri>& world, std::vector<uint8_t>& kinds, const std::vector<SvHostTri>& from, const std::vector<uint8_t>& from_kinds, float z, In&& inside) {
    uint32_t n = 0;
    for (size_t i = 0; i < from.size(); ++i) {
        const SvHostTri& t = from[i];
        const float mx = (t.a.x + t.b.x + t.c.x) / 3, my = (t.a.y + t.b.y + t.c.y) / 3, mz = (t.a.z + t.b.z + t.c.z) / 3;
        const float ux = t.b.x - t.a.x, uy = t.b.y - t.a.y, uz = t.b.z - t.a.z, vx = t.c.x - t.a.x, vy = t.c.y - t.a.y, vz = t.c.z - t.a.z;
        const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, len = std::sqrt(nx * nx + ny * ny);
        const bool flat = up(t) > kWalkNz;
        if (!flat && len < 1e-8f) continue;
        if (flat ? !inside(mx, my, mz + 0.1f) : !inside(mx + nx / len * 0.3f, my + ny / len * 0.3f, z)) continue;
        world.push_back(t);
        kinds.push_back(i < from_kinds.size() ? from_kinds[i] : 0);
        ++n;
    }
    return n;
}

}  // namespace gaps
