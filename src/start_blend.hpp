// The first moments of a ride: the body goes from the pose Leonida left it in to Skate's instead of jumping there. The pure
// part (no game access), tested in tests/start_blend_test.cpp. Quaternions are xyzw, as in the pose records.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace blend {

inline void mul(const float* a, const float* b, float* o) {
    const float r[4] = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                        a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    std::memcpy(o, r, sizeof(r));
}
inline void conj(const float* a, float* o) { o[0] = -a[0], o[1] = -a[1], o[2] = -a[2], o[3] = a[3]; }
inline void rotate(const float* q, const float* v, float* o) {
    const float p[4] = {v[0], v[1], v[2], 0.0f};
    float c[4], t[4];
    conj(q, c), mul(q, p, t), mul(t, c, t);
    std::memcpy(o, t, 3 * sizeof(float));
}
inline void nlerp(const float* a, const float* b, float w, float* o) {  // the short way round
    const float s = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0.0f ? -1.0f : 1.0f;
    float r[4], n = 0.0f;
    for (int k = 0; k < 4; ++k) r[k] = a[k] * (1.0f - w) + s * b[k] * w, n += r[k] * r[k];
    n = std::sqrt(n);
    for (int k = 0; k < 4; ++k) o[k] = n > 1e-6f ? r[k] / n : b[k];
}

struct Xf {
    float q[4] = {0, 0, 0, 1}, t[3] = {0, 0, 0};
};
inline Xf under(const Xf& p, const Xf& l) {  // parent * local
    Xf o;
    mul(p.q, l.q, o.q);
    rotate(p.q, l.t, o.t);
    for (int k = 0; k < 3; ++k) o.t[k] += p.t[k];
    return o;
}
inline Xf within(const Xf& p, const Xf& x) {  // parent^-1 * x
    Xf o;
    float c[4];
    conj(p.q, c);
    mul(c, x.q, o.q);
    const float d[3] = {x.t[0] - p.t[0], x.t[1] - p.t[1], x.t[2] - p.t[2]};
    rotate(c, d, o.t);
    return o;
}

struct Start {
    static constexpr float kMaxMove = 1.5f;  // further than this is another place, not the same body moving on
    bool on = false;
    uint64_t t0 = 0;
    std::vector<Xf> from;       // a bone with a posed ancestor: its local under it; the others: world
    std::vector<int> ancestor;  // the nearest posed bone above, -1 = none
    std::vector<uint8_t> have;
    std::vector<Xf> want, now_;
    float speed[3] = {0, 0, 0};  // how she moved in Leonida, m/s: the start pose goes on that way and slows down
    float drift[3] = {0, 0, 0};  // how far that moves the body now, world

    // `game` = Leonida's pose (model space) for the bones with ok[i], `parent` = every bone's parent, `ent` = the ped in the
    // world. order = parents first.
    void begin(uint64_t now, const std::vector<int>& order, const std::vector<int>& parent, const std::vector<Xf>& game,
               const std::vector<uint8_t>& ok, const Xf& ent) {
        const size_t n = game.size();
        from.assign(n, {}), ancestor.assign(n, -1), have = ok;
        for (int i : order) {
            if (!have[i]) continue;
            int a = parent[i];
            for (int guard = 0; a >= 0 && !have[a] && guard < 64; ++guard) a = parent[a];
            ancestor[i] = a >= 0 && have[a] ? a : -1;
            from[i] = ancestor[i] >= 0 ? within(game[ancestor[i]], game[i]) : under(ent, game[i]);
        }
        t0 = now, on = true;
        for (float& d : drift) d = 0.0f;
    }
    // Moves Skate's pose (model space, in place) back toward the start pose; does nothing once `ms` have passed.
    void apply(uint64_t now, uint32_t ms, const std::vector<int>& order, std::vector<Xf>& pose, const std::vector<uint8_t>& ok,
               const Xf& ent) {
        for (float& d : drift) d = 0.0f;
        if (!on) return;
        if (now - t0 >= ms || pose.size() != from.size()) return void(on = false);
        const float x = static_cast<float>(now - t0) / static_cast<float>(ms), w = x * x * (3.0f - 2.0f * x);
        const float ahead = static_cast<float>(ms) / 1000.0f * (x - x * x * 0.5f);
        for (int k = 0; k < 3; ++k) drift[k] = speed[k] * ahead * (1.0f - w);
        want = pose, now_ = pose;
        for (int i : order) {
            if (!have[i] || !ok[i]) continue;
            const int a = ancestor[i];
            if (a >= 0 && !ok[a]) continue;
            const Xf to = a >= 0 ? within(want[a], want[i]) : want[i];
            Xf start = from[i];
            if (a < 0)
                for (int k = 0; k < 3; ++k) start.t[k] += speed[k] * ahead;
            const Xf was = a >= 0 ? start : within(ent, start);
            if (a < 0 && std::hypot(to.t[0] - was.t[0], to.t[1] - was.t[1], to.t[2] - was.t[2]) > kMaxMove) return void(on = false);
            Xf m;
            nlerp(was.q, to.q, w, m.q);
            for (int k = 0; k < 3; ++k) m.t[k] = was.t[k] + (to.t[k] - was.t[k]) * w;
            now_[i] = a >= 0 ? under(now_[a], m) : m;
        }
        pose = now_;
    }
};

// The runtime's first outputs after a start can still be the fall before it. True while the output is a wipeout and no
// other state has come since the start (at most `ms`).
// Outputs far from the start point are from before the start, until the first one near it: after that she has simply
// moved on (running with the board she is 4 m away in a second).
struct OldPlace {
    bool arrived = false;
    void start() { arrived = false; }
    bool stale(float metres, float limit, uint64_t since_active, uint64_t ms) {
        if (metres <= limit) arrived = true;
        return !arrived && since_active < ms;
    }
};

struct OldFall {
    bool fresh = true, said = false;  // said: logged this start
    void start() { fresh = said = false; }
    bool stale(const char* state, uint64_t since_active, uint64_t ms) {
        if (fresh) return false;
        if (std::strncmp(state, "Wipeout", 7) == 0 && since_active < ms) return true;
        fresh = true;
        return false;
    }
};

}  // namespace blend
