#include "../src/effort_core.hpp"
#include "../src/sweat_core.hpp"

#include <cstdio>
#include <cstring>
#include <memory>

static int bad = 0;
#define CK(x) do { if (!(x)) std::printf("FAIL %d: %s\n", __LINE__, #x), ++bad; } while (0)

struct Run { float have = 1, sweat = 0; int pushes = 0, blocked = 0; };

// `on` s pressed, `off` s let go, for `secs`; the game gives `regen` back per second
static Run ride(float on, float off, float secs, float have, float regen = 0) {
    effort::Pusher p;
    effort::Sweat s;
    Run r;
    r.have = have;
    const float dt = 1 / 30.0f;
    for (float t = 0; t < secs; t += dt) {
        const auto o = p.tick(std::fmod(t, on + off) < on, true, r.have, dt);
        r.have = std::min(1.0f, r.have - effort::take(r.have, o.cost) + regen * dt);
        s.tick(o, p.haste(), false, dt);
        r.pushes += o.pushed, r.blocked += o.block;
    }
    r.sweat = s.level;
    return r;
}

int main() {
    const Run calm = ride(0.2f, 1.8f, 60, 1), spam = ride(0.1f, 0.15f, 15, 1), held = ride(99, 0, 30, 1), tired = ride(0.1f, 0.15f, 10, 0.1f), fresh = ride(0.1f, 0.15f, 10, 1);
    std::printf("calm 60 s: %.2f left, %d pushes | hammered 15 s: %.2f, %d | held 30 s: %.2f, %d | tired: %d pushes against %d\n",
                calm.have, calm.pushes, spam.have, spam.pushes, held.have, held.pushes, tired.pushes, fresh.pushes);
    CK(calm.pushes == 30 && calm.have > 0.75f && calm.blocked == 0);
    CK(spam.have < 0.3f && spam.have >= effort::kFloor - 1e-4f);
    CK(held.pushes > 25 && held.have < 0.6f && held.have > spam.have - 0.2f);
    CK(tired.pushes >= 5 && tired.pushes <= 7 && fresh.pushes > 30 && fresh.blocked < 200);
    CK(tired.blocked > 100);
    CK(ride(0.2f, 1.8f, 60, 1, 0.02f).have > 0.95f);  // with the game's recovery calm pushing costs nothing
    CK(std::fabs(ride(0.1f, 0.15f, 60, 1).have - effort::kFloor) < 1e-3f);
    effort::Pusher p;
    CK(!p.tick(true, false, 1, 0.03f).pushed);  // in the air the button is a trick
    CK(!p.tick(true, false, 0.1f, 0.03f).block);
    CK(effort::take(0.05f, 0.1f) == 0 && effort::take(0.12f, 0.1f) < 0.021f && effort::take(1, 0.02f) == 0.02f);
    const float s1 = ride(0.2f, 1.8f, 120, 1).sweat, s2 = ride(0.1f, 0.15f, 60, 1).sweat, s3 = ride(0.2f, 1.8f, 900, 1, 0.02f).sweat;
    std::printf("sweat: calm 2 min %.2f, hammered 1 min %.2f, calm 15 min %.2f\n", s1, s2, s3);
    CK(s1 > 0.3f && s1 < 0.65f && s2 > s1 && s3 <= 0.85f && s3 > 0.8f);

    {  // the walk to her component, over a memory laid out as the game's
        constexpr uintptr_t kPed = 0x1000, kTable = 0x2000, kPool = 0x3000, kComp = 0x8000, kSize = 0x500;
        auto mem = std::make_unique<char[]>(0x20000);
        auto put = [&](uintptr_t at, auto v) { std::memcpy(&mem[at], &v, sizeof(v)); };
        auto globals = [&](uintptr_t at) -> uintptr_t { return at >= sweat::kIdRow ? at - sweat::kIdRow + 0x100 : at; };
        auto rd = [&](uintptr_t at, auto& v) { at = globals(at); return at + sizeof(v) <= 0x20000 && (std::memcpy(&v, &mem[at], sizeof(v)), true); };
        auto g = [&](uintptr_t at, auto v) { put(globals(at), v); };
        g(sweat::kIdRow, 64u), g(sweat::kSlots, uint64_t(kTable)), g(sweat::kPools, uint64_t(kPool));
        put(kPed + 0x9C, 0x400000u | 0x60000u | 5u);
        std::memset(&mem[kTable], 0xFF, 0x800);
        put(kTable + 2 * (5 * 64 + 0x22), uint16_t(3));
        put(kPool + 0x220, uint64_t(kComp)), put(kPool + 0x228, uint64_t(kSize));
        const uintptr_t mine = kComp + 3 * kSize;
        put(mine + 8, uint64_t(kPed | 5)), put(mine + sweat::kExertion, 0.25f), put(mine + sweat::kSweat, 0.5f);
        uintptr_t c = 0;
        float ex = 0, lv = 0;
        CK(!sweat::find(0, kPed, rd, c, ex, lv) && c == mine && ex == 0.25f && lv == 0.5f);
        put(mine + sweat::kExertion, 7.0f);
        CK(sweat::find(0, kPed, rd, c, ex, lv));
        put(mine + sweat::kExertion, 0.25f), put(mine + 8, uint64_t(0x7000));
        CK(sweat::find(0, kPed, rd, c, ex, lv));  // somebody else's
        put(kPed + 0x9C, 0x20005u);
        CK(sweat::find(0, kPed, rd, c, ex, lv));
    }
    return bad;
}
