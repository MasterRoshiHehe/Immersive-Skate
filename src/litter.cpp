#include "litter.hpp"

#include <cstdarg>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <utility>

#include "entity_bounds.hpp"
#include "litter_core.hpp"
#include "reactions.hpp"
#include "world_cache.hpp"
#include "world_cache_core.hpp"

namespace litter {
namespace {

namespace nh {
constexpr uint64_t GET_OFFSET_IN_WORLD = 0x4F1ED7B7E7660CD7ull;   // h, v3 -> v3
constexpr uint64_t IS_ENTITY_ATTACHED = 0x40A63F48119529C5ull;    // h -> b
constexpr uint64_t SET_ENTITY_DYNAMIC = 0x09931CBB0403BB8Cull;    // h, b
constexpr uint64_t ACTIVATE_PHYSICS = 0x0F1DF8CF8EFCEE52ull;      // h
constexpr uint64_t APPLY_FORCE_TO_ENTITY = 0xCCC0F63B0EA170A2ull;
// The handlers (image + 0x3C364B0 / 0x3C2BB90) turn the bone into the fragment's part. false = the part comes off as an
// object of its own, with physics; true = it is only taken away.
constexpr uint64_t BREAK_FRAGMENT_AT_BONE = 0x6794003CE830F2E7ull;    // h, i32 bone, b
constexpr uint64_t IS_FRAGMENT_BONE_BROKEN = 0xD336C4798690C1D2ull;   // h, i32 bone -> b
}  // namespace nh

constexpr uint32_t kTag = (2u << 28) | 0x0FFFFF00u;  // kind object, ids the tracked ones do not reach
constexpr ULONGLONG kStopMs = 700, kStopRestMs = 6000, kKnownMs = 2500;
constexpr float kBreakLead = 0.15f, kKickLead = 0.04f;  // s

struct Known {  // a piece dealt with a moment ago, by what and where it is (handles last a tick or two)
    uint64_t model = 0;
    uint8_t bone = 0;
    V3 at{};
    ULONGLONG broke = 0, kicked = 0, seen = 0;
    bool read = false, stops = false;
};

struct Stop {
    SvDynamicBody body{};
    ULONGLONG until = 0;
};

struct Over {  // a road stud she rides over, until it is well behind her
    V3 at{};
    ULONGLONG seen = 0;
};

struct State {
    const vise_host_api_v1* host = nullptr;
    bool on = true;
    float chance = 0.02f;
    float ground = 0;          // set_ground
    const char* ground_name = "";
    ULONGLONG ground_at = 0;
    SvVec3 pos{}, vel{};
    bool riding = false;
    uint32_t seed = 0;
    std::vector<Known> known;
    std::vector<Stop> stops;
    std::vector<Over> over;
    std::vector<wcache_core::Stud> studs;
    ULONGLONG stop_rest = 0, next_scan = 0, next_sum = 0;
    bool force = false;  // the velocity did not take: pushed as the knocked-over props are
    int still = 0;
    uint32_t said = 0, broke = 0, kicked = 0, stopped = 0, moved = 0, unmoved = 0, ridden = 0;
};
State& S() {
    static State s;
    return s;
}

void logf(const char* fmt, ...) {
    State& s = S();
    if (!s.host) return;
    char buf[500];
    std::va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    vise::Host(s.host).log(VISE_LOG_INFO, std::string("[skate] litter: ") + buf);
}

bool nat(uint64_t hash, vise::NativeCall& c) { return vise::Host(S().host).invoke_native(hash, c) == VISE_OK; }

bool bone_bool(const vise::NativeHandle& h, int bone) {
    vise::NativeCall c;
    c.push_handle(h);
    c.push_i32(bone);
    return nat(nh::IS_FRAGMENT_BONE_BROKEN, c) && c.return_bool(0);
}

bool attached(const vise::NativeHandle& h) {
    vise::NativeCall c;
    c.push_handle(h);
    return nat(nh::IS_ENTITY_ATTACHED, c) && c.return_bool(0);
}

bool offset(const vise::NativeHandle& h, const vise::Vec3& o, V3& out) {
    vise::NativeCall c;
    c.push_handle(h);
    c.push_vec3(o);
    if (!nat(nh::GET_OFFSET_IN_WORLD, c)) return false;
    const vise::Vec3 v = c.return_vec3(0);
    out = {v.x, v.y, v.z};
    return std::isfinite(v.x + v.y + v.z);
}

// How far one can have come since its knock: another of the same kind farther off is not it.
float way(ULONGLONG ms) { return 0.3f + 0.008f * static_cast<float>(ms); }

Known& remember(uint64_t model, uint8_t bone, const V3& at, ULONGLONG now) {
    State& s = S();
    Known* k = nullptr;
    for (Known& e : s.known) {
        if (e.model != model || e.bone != bone) continue;
        const ULONGLONG age = now - e.kicked;  // one that was kicked is on its way
        if (e.kicked && age > 800) continue;
        const float r = e.kicked ? way(age) : 0.3f;
        if (std::hypot(e.at.x - at.x, e.at.y - at.y) < r) k = &e;
    }
    if (!k) {
        s.known.push_back({model, bone, at});
        k = &s.known.back();
        k->stops = now >= s.stop_rest && roll(s.seed) < s.chance;
    }
    k->seen = now;
    return *k;
}

// What catches the wheels as a small solid box, no thinner than they notice.
void catch_board(const char* what, float reach, const V3& at, ULONGLONG now, float ground = NAN) {
    State& s = S();
    Stop st;
    SvDynamicBody& b = st.body;
    b.size = sizeof(SvDynamicBody);
    b.position = {at.x, at.y, at.z};
    b.right = {1, 0, 0}, b.forward = {0, 1, 0}, b.up = {0, 0, 1};
    b.fallback.tag = kTag;
    b.fallback.center = {at.x, at.y, (std::isfinite(ground) ? ground : s.pos.z) + 0.02f};
    b.fallback.rotation = {0, 0, 0, 1};
    const float r = std::clamp(reach, 0.06f, 0.12f);
    b.fallback.half_extents = {r, r, 0.08f};
    b.flags = 1;
    st.until = now + kStopMs;
    s.stops.push_back(st);
    s.stop_rest = now + kStopRestMs;
    ++s.stopped;
    logf("%s catches the wheels (litter_stop_chance %.0f %%)", what, s.chance * 100);
}

void knock(const vise::NativeHandle& h, const Model& m, const V3& at, const vise::Vec3& origin, const Seen& sn) {
    State& s = S();
    const Kick k = kick({s.vel.x, s.vel.y, s.vel.z}, sn, s.seed);
    vise::NativeCall d;
    d.push_handle(h);
    d.push_bool(true);
    nat(nh::SET_ENTITY_DYNAMIC, d);
    vise::NativeCall a;
    a.push_handle(h);
    nat(nh::ACTIVATE_PHYSICS, a);
    if (s.force) {
        vise::NativeCall f;  // as in obj_contact (world_dynamic.cpp): a change of speed, whatever the piece weighs
        f.push_handle(h);
        f.push_i32(1);
        f.push_vec3({k.v.x, k.v.y, k.v.z});
        f.push_vec3({at.x - origin.x, at.y - origin.y, at.z - origin.z});
        f.push_i32(0);
        f.push_bool(false);
        f.push_bool(false);
        f.push_bool(true);
        f.push_bool(true);
        f.push_bool(true);
        nat(nh::APPLY_FORCE_TO_ENTITY, f);
    } else {
        react::set_velocity(h, {k.v.x, k.v.y, k.v.z});
        react::set_spin(h, {k.spin.x, k.spin.y, k.spin.z});
    }
    ++s.kicked;
    if (s.said++ < 12)
        logf("%s knocked away: %.1f m/s along, %.1f up, by %s", m.name, std::hypot(k.v.x, k.v.y), k.v.z,
             s.force ? "force" : "speed");
}

// Did the last knock move it? If the first few did not, the other way is used from then on.
void read_back(const vise::NativeHandle& h, const Model& m, Known& k, const V3& at, ULONGLONG now) {
    State& s = S();
    if (k.read || !k.kicked || now - k.kicked < 60) return;
    k.read = true;
    const float sp = react::speed(h), gone = std::hypot(at.x - k.at.x, at.y - k.at.y);
    const bool moves = sp > 0.2f || gone > 0.05f;
    ++(moves ? s.moved : s.unmoved);
    if (s.said++ < 12)
        logf("%s %llu ms after the knock: %.2f m away, %.1f m/s", m.name, static_cast<unsigned long long>(now - k.kicked),
             gone, sp);
    s.still = moves ? 0 : s.still + 1;
    if (s.still >= 3 && !s.force) s.force = true, s.still = 0, logf("the speed does not take: pushing with force instead");
}

void object(const ebounds::Obj& o, const Model& m, float speed, ULONGLONG now) {
    State& s = S();
    V3 x, y, z, at0;
    if (!offset(o.h, {0, 0, 0}, at0)) return;
    // far piles are left at once: no piece lies more than 4 m from its origin
    if (std::hypot(at0.x - s.pos.x, at0.y - s.pos.y) > 5.0f + speed * kBreakLead) return;
    if (!offset(o.h, {1, 0, 0}, x) || !offset(o.h, {0, 1, 0}, y) || !offset(o.h, {0, 0, 1}, z)) return;
    int whole = -1;  // pieces still on it, counted when a piece is in the way
    for (int i = 0; i < m.n; ++i) {
        const Piece& p = kPieces[m.first + i];
        if (p.reach() > kBigPiece) continue;
        const float a = p.mid(0), b = p.mid(1), c = p.mid(2);
        const V3 at{at0.x + (x.x - at0.x) * a + (y.x - at0.x) * b + (z.x - at0.x) * c,
                    at0.y + (x.y - at0.y) * a + (y.y - at0.y) * b + (z.y - at0.y) * c,
                    at0.z + (x.z - at0.z) * a + (y.z - at0.z) * b + (z.z - at0.z) * c};
        const Seen sn = seen({s.pos.x, s.pos.y, s.pos.z}, {s.vel.x, s.vel.y, s.vel.z}, at);
        for (Known& k : s.known)  // kicked ones are read where they are now
            if (k.kicked && !k.read && k.model == m.key && k.bone == p.bone && now - k.kicked < 500 &&
                (m.n == 1 || !bone_bool(o.h, p.bone)) && std::hypot(k.at.x - at.x, k.at.y - at.y) < way(now - k.kicked))
                read_back(o.h, m, k, at, now);
        if (!meets(sn, speed, p.reach(), kBreakLead)) continue;
        if (m.pile && bone_bool(o.h, p.bone)) continue;  // it is an object of its own by now
        Known& k = remember(m.key, p.bone, at, now);
        if (k.kicked) continue;
        if (k.stops) {
            k.stops = false, k.kicked = now, k.read = true;
            catch_board(m.name, p.reach(), at, now);
            continue;
        }
        if (m.pile && whole < 0) {
            whole = 0;
            for (int j = 0; j < m.n && whole < 2; ++j) whole += !bone_bool(o.h, kPieces[m.first + j].bone);
        }
        if (m.pile && whole > 1) {
            if (i == 0 || k.broke) continue;  // the first is what the others hang on
            vise::NativeCall br;
            br.push_handle(o.h);
            br.push_i32(p.bone);
            br.push_bool(false);
            nat(nh::BREAK_FRAGMENT_AT_BONE, br);
            k.broke = now;
            ++s.broke;
            const bool off = bone_bool(o.h, p.bone);
            if (s.said++ < 12) logf("%s: piece %d taken off its pile: %s", m.name, p.bone, off ? "off" : "NOT off");
            continue;
        }
        if (!meets(sn, speed, p.reach(), kKickLead)) continue;
        k.kicked = now, k.at = at;
        knock(o.h, m, at, o.pos, sn);
    }
}

// Road studs: low enough to roll over (world_cache_core.hpp), but one in fifty catches the wheels as litter does. One roll per stud.
void studs(float speed, ULONGLONG now) {
    State& s = S();
    std::erase_if(s.over, [&](const Over& o) { return now - o.seen > 1000; });
    wcache::studs_near(s.pos.x, s.pos.y, s.pos.z, kHalfLength + speed * kBreakLead, s.studs);
    for (const wcache_core::Stud& st : s.studs) {
        const V3 at{st.at.x, st.at.y, st.at.z};
        if (!meets(seen({s.pos.x, s.pos.y, s.pos.z}, {s.vel.x, s.vel.y, s.vel.z}, at), speed, st.r, kBreakLead)) continue;
        const auto o = std::find_if(s.over.begin(), s.over.end(),
                                    [&](const Over& e) { return std::hypot(e.at.x - at.x, e.at.y - at.y) < 0.05f; });
        if (o != s.over.end()) {
            o->seen = now;
            continue;
        }
        s.over.push_back({at, now});
        ++s.ridden;
        if (now >= s.stop_rest && roll(s.seed) < s.chance) catch_board("a road stud", st.r, at, now);
    }
}

void ground_bites(float speed, ULONGLONG now) {
    State& s = S();
    const ULONGLONG since = now - std::exchange(s.ground_at, now);
    if (!(s.ground > 0) || since > 200 || now < s.stop_rest) return;
    if (roll(s.seed) >= s.ground * s.chance / 0.02f * speed * static_cast<float>(since) * 0.0001f) return;
    const float ahead = (kHalfLength + speed * kBreakLead) / speed;
    catch_board(s.ground_name, 0.1f, {s.pos.x + s.vel.x * ahead, s.pos.y + s.vel.y * ahead, s.pos.z + s.vel.z * ahead}, now, s.pos.z + s.vel.z * ahead);
}

}  // namespace

void init(const vise_host_api_v1* host, const std::wstring& ini) {
    State& s = S();
    s.host = host;
    s.on = GetPrivateProfileIntW(L"skate", L"litter", 1, ini.c_str()) != 0;
    const int pc = static_cast<int>(GetPrivateProfileIntW(L"skate", L"litter_stop_chance", 2, ini.c_str()));
    s.chance = static_cast<float>(std::clamp(pc, 0, 100)) / 100.0f;
    s.seed = static_cast<uint32_t>(GetTickCount64()) | 1u;
    logf("config: %s, %zu models with %zu loose pieces, one in the way stops the board %.0f %% of the time",
         s.on ? "on" : "off (litter=0)", std::size(kModels), std::size(kPieces), s.chance * 100);
}

bool is(uint64_t model) { return S().on && find(model) && !ebounds::marked(model); }

void set_ground(float per_10m, const char* what) { S().ground = per_10m, S().ground_name = what; }

void set_board(const SvVec3& position, const SvVec3& velocity, bool riding) {
    State& s = S();
    s.pos = position, s.vel = velocity, s.riding = riding;
}

void tick(ULONGLONG now, std::vector<SvDynamicBody>& out) {
    State& s = S();
    if (!s.host) return;
    std::erase_if(s.stops, [&](const Stop& t) { return now >= t.until; });
    std::erase_if(s.known, [&](const Known& k) { return now - k.seen > kKnownMs && now - k.kicked > kKnownMs; });
    if (now >= s.next_sum) {
        s.next_sum = now + 10000;
        if (s.broke + s.kicked + s.stopped + s.ridden)
            logf("10 s: %u taken off a pile, %u knocked away (%u seen moving, %u not), %u road studs ridden over, %u caught the wheels",
                 s.broke, s.kicked, s.moved, s.unmoved, s.ridden, s.stopped);
        s.broke = s.kicked = s.stopped = s.moved = s.unmoved = s.ridden = 0;
    }
    const float speed = std::hypot(s.vel.x, s.vel.y);
    const bool rolls = s.riding && std::isfinite(speed + s.pos.x + s.pos.y + s.pos.z) && speed >= kMinSpeed;
    if (rolls) studs(speed, now), ground_bites(speed, now);
    if (s.on && rolls && now >= s.next_scan) {
        std::vector<ebounds::Obj> objs;
        // a pile's origin is up to 2 m from its pieces
        bool any = false;
        if (ebounds::scan_objects({s.pos.x, s.pos.y, s.pos.z}, 3.0f + speed * 0.3f, 96, objs))
            for (const ebounds::Obj& o : objs) {
                const Model* m = find(o.model);
                if (!m || o.marked || attached(o.h)) continue;
                any = true;
                object(o, *m, speed, now);
            }
        s.next_scan = any ? 0 : now + 100;  // every tick while there is some about
    }
    for (const Stop& t : s.stops) out.push_back(t.body);
}

}  // namespace litter
