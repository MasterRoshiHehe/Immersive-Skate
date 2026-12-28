// The rules of version 1 (stowing, falls, cardio speed, skater setup), without the game.
#include "../src/fall_core.hpp"
#include "../src/push_core.hpp"
#include "../src/skater_setup.hpp"
#include "../src/stow_core.hpp"

#include <cstdio>
#include <functional>

static int fails;
#define CK(x) do { const bool o = (x); std::printf("%s %s\n", o ? "ok  " : "FAIL", #x); fails += !o; } while (0)

using stow::Why;
struct Asked { int weapon = 0, mission = 0; uint64_t first = 0; };
static Asked run(uint64_t ms, const std::function<void(uint64_t, stow::In&)>& f) {
    stow::Watch w;
    Asked a;
    for (uint64_t t = 0; t < ms; t += 33) {
        stow::In in{true, true, stow::kUnarmed, 0};
        f(t, in);
        const Why y = w.tick(in, 5000 + t);
        if (y != Why::none && !a.first) a.first = t;
        a.weapon += y == Why::weapon, a.mission += y == Why::mission;
    }
    return a;
}

int main() {
    {  // where she was: the way back out of a wall
        fall::Trail t;
        fall::Vel q{};
        for (int i = 0; i < 40; ++i) t.add({i * .3f, 0, 1}, 1000 + i * 33ull);
        const uint64_t now = 1000 + 39 * 33ull;
        CK(t.back(0, now, 500, q) && q.x > 11.6f && t.back(15, now, 500, q) && !t.back(16, now, 500, q));
        CK(!t.back(64, now, 99999, q));
        t.add({500, 0, 1}, now + 33);  // a teleport: nothing from before it
        CK(t.back(0, now + 33, 500, q) && q.x == 500 && !t.back(1, now + 33, 500, q));
        t.add({500, 0, 1}, now + 900);  // so is a long pause
        CK(!t.back(1, now + 900, 2000, q));
        t.add({NAN, 0, 0}, now + 933);
        CK(t.back(0, now + 933, 500, q) && q.x == 500);
    }
    constexpr uint32_t pistol = 0x1111, rifle = 0x2222;
    Asked a = run(10000, [](uint64_t, stow::In&) {});
    CK(!a.weapon && !a.mission);
    a = run(5000, [&](uint64_t t, stow::In& in) { if (t > 3000) in.weapon = pistol, in.board_out = t < 3800; });
    CK(a.weapon == 1 && a.first > 3150 && a.first < 3400);
    a = run(10000, [&](uint64_t, stow::In& in) { in.weapon = pistol; });
    CK(!a.weapon);  // already in hand when she got on
    a = run(5000, [&](uint64_t t, stow::In& in) { in.weapon = t > 3000 ? rifle : pistol; in.board_out = t < 4000; });
    CK(a.weapon == 1);  // another weapon
    a = run(9000, [&](uint64_t t, stow::In& in) { in.weapon = t < 3000 ? pistol : t < 5000 ? 0 : pistol; in.board_out = t < 6000; });
    CK(a.weapon == 1 && a.first > 5000);  // put away, drawn again
    a = run(9000, [&](uint64_t t, stow::In& in) { in.weapon = t % 330 < 100 ? pistol : 0; });
    CK(!a.weapon);  // flicker
    a = run(9000, [&](uint64_t t, stow::In& in) { in.weapon_ok = t < 3000 || t > 5000; in.weapon = t > 3500 ? pistol : 0; });
    CK(!a.weapon);  // changed while it doesn't count (gun mode, a fall)
    a = run(5000, [&](uint64_t t, stow::In& in) { in.mission = t > 3000; in.board_out = t < 4000; });
    CK(a.mission == 1 && a.first > 3400 && a.first < 3700);
    a = run(9000, [&](uint64_t, stow::In& in) { in.mission = 1; });
    CK(!a.mission);  // was already running
    a = run(9000, [&](uint64_t t, stow::In& in) { in.mission = t > 1000; in.board_out = t > 4000; });
    CK(!a.mission);  // taking the board out during a mission is fine
    a = run(9000, [&](uint64_t t, stow::In& in) { in.mission = t > 3000 && t < 3300; });
    CK(!a.mission);
    a = run(9000, [&](uint64_t, stow::In& in) { in.mission = -1; });
    CK(!a.mission);
    a = run(7000, [&](uint64_t t, stow::In& in) { in.mission = t > 3000; });
    CK(a.mission == 2);  // still out: asked once more

    const fall::Cost c;
    CK(fall::health_after(c, 100, 100, 100, 2.0f) == 98);
    CK(fall::health_after(c, 100, 100, 100, 60.0f) == 92);
    CK(fall::health_after(c, 170, 170, 170, 8.5f) > 160 && fall::health_after(c, 170, 170, 170, 8.5f) < 167);
    CK(fall::health_after(c, 100, 80, 100, 20.0f) == -1);  // the game already took more
    CK(fall::health_after(c, 52, 52, 100, 20.0f) == 50);
    CK(fall::health_after(c, 50, 50, 100, 20.0f) == -1 && fall::health_after(c, 20, 20, 100, 20.0f) == -1);
    CK(fall::health_after(c, 100, 0, 100, 5.0f) == -1 && fall::health_after(c, 0, 0, 0, 5.0f) == -1);
    CK(fall::health_after(c, 100, 100, 100, NAN) == -1);
    int hp = 100;
    for (int i = 0; i < 200; ++i) if (const int n = fall::health_after(c, hp, hp, 100, 20.0f); n > 0) hp = n;
    CK(hp == 50);  // 200 bad falls never kill her

    fall::Cap k;
    k.start(170, 170);
    CK(k.step(c, 170, 170, 12, false, 0) == -1 && k.step(c, 128, 170, 12, false, 10) == 162);  // 42 lost: 8 stay lost
    CK(k.step(c, 128, 170, 12, false, 20) == -1 && k.step(c, 162, 170, 12, false, 40) == -1);  // shows up late
    CK(k.step(c, 140, 170, 12, false, 900) == 162 && k.given == 56);                         // a second knock is free
    CK(k.step(c, 162, 170, 12, false, 910) == -1 && k.step(c, 121, 170, 12, true, 920) == -1);  // shot: stays
    CK(k.step(c, 100, 170, 12, false, 1500) == 121 && k.others == 41);                       // the ground again
    k.start(100, 100);
    CK(k.step(c, 70, 100, 20, false, 0) == 92 && k.step(c, 70, 100, 20, true, 10) == -1);  // shot just after
    k.start(100, 100);
    CK(k.step(c, 60, 100, 20, false, 5) == 92 && k.step(c, 92, 100, 20, false, 10) == -1);
    CK(k.step(c, 65, 100, 20, false, 100) == -1 && k.step(c, 65, 100, 20, false, 310) == -1);  // held at 65 %: no fight
    CK(k.step(c, 65, 100, 20, false, 2000) == -1 && k.others == 27);
    k.start(30, 100);
    CK(k.step(c, 10, 100, 20, false, 5) == 30);  // under half: the ground is free
    k.start(100, 100);
    for (int i = 1; i <= 20; ++i) CK(k.step(c, 100 - i, 100, 20, false, i * 100) == -1);  // bleeding goes on
    k.start(100, 100);
    CK(k.step(c, 97, 100, 20, false, 5) == -1);                                              // less than planned
    CK(k.step(c, 120, 140, 20, false, 9) == -1 && k.step(c, 60, 140, 20, false, 1000) == 112);  // a bigger bar
    k.start(100, 100);
    CK(k.step(c, 0, 100, 20, false, 5) == -1 && k.step(c, 50, 100, 20, false, 9) == -1);  // dead stays dead
    fall::Recent rec;  // the run of 2026-12-25: 9 m/s into a car, 3.6 m/s when the fall began
    for (int i = 0; i < 100; ++i) rec.add(i < 90 ? 9.0f : 3.6f, 1000 + i * 33);
    CK(rec.top(1000 + 99 * 33) == 9.0f && rec.top(1000 + 89 * 33 + 701) == 3.6f && rec.top(90000) == 0.0f);
    k.start(0, 0);
    CK(k.step(c, 0, 0, 20, false, 5) == -1);

    CK(push::fitness(0, 0) == 0.0f && push::fitness(3, 0) == 1.0f && push::fitness(3, 3) == 1.0f);
    CK(push::fitness(2, 0) > 0.66f && push::fitness(2, 0) < 0.67f && push::fitness(-5, 0) == 0.0f);
    auto ride = [](float gain, bool pushing, bool ground, float start, float vz = 0.0f) {
        push::Nudger n;
        float v = start, best = start;
        for (uint64_t t = 1000; t < 21000; t += 33) {
            v += n.tick(pushing && t % 900 < 300, ground, v * 0.6f, v * 0.8f, vz, gain, t);
            v -= 0.25f * 0.033f;  // rolling resistance, made up
            best = std::max(best, v);
        }
        return best;
    };
    CK(ride(0.08f, true, true, 8.4f) > 9.1f && ride(0.08f, true, true, 8.4f) <= 8.55f * 1.08f + 0.001f);
    CK(ride(0.0f, true, true, 8.4f) == 8.4f && ride(0.08f, false, true, 8.4f) == 8.4f);
    CK(ride(0.08f, true, false, 8.4f) == 8.4f && ride(0.08f, true, true, 4.0f) == 4.0f);
    CK(ride(0.08f, true, true, 12.0f) == 12.0f);        // downhill speed is left alone
    CK(ride(0.08f, true, true, 8.4f, 2.0f) == 8.4f);    // not on a slope
    CK(ride(0.08f, true, true, NAN) != 1.0f);

    using skater::Book;
    using skater::Setup;
    wchar_t dir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, dir);
    const std::wstring file = std::wstring(dir) + L"skater_setup_test.ini";
    DeleteFileW(file.c_str());
    Book b;
    Setup live{0, 0, 1, 7, 7, "skateboard"};
    CK(b.tick(-1, live) == Book::Do::nothing && b.cur == -1);
    CK(b.tick(1, live) == Book::Do::save && b.of[1] == live);
    live.goofy = 1, live.board = "surf";
    CK(b.tick(1, live) == Book::Do::save && b.tick(1, live) == Book::Do::nothing);
    CK(b.tick(0, live) == Book::Do::save && b.of[0].goofy == 1);  // Jason starts from hers
    live.goofy = 0, live.trucks = 2;
    CK(b.tick(0, live) == Book::Do::save);
    CK(b.tick(-1, live) == Book::Do::nothing && live.trucks == 2);
    CK(b.tick(1, live) == Book::Do::apply && live.goofy == 1 && live.trucks == 7 && live.board == "surf");
    CK(b.tick(0, live) == Book::Do::apply && live.goofy == 0 && live.trucks == 2);
    Setup r;
    CK(!skater::load(file, 0, r) && !skater::load(file, 1, r));
    CK(skater::save(file, 0, b.of[0]) && skater::save(file, 1, b.of[1]));
    CK(skater::load(file, 0, r) && r == b.of[0]);
    CK(skater::load(file, 1, r) && r == b.of[1]);
    WritePrivateProfileStringW(L"Lucia", L"Trucks", L"99", file.c_str());
    CK(skater::load(file, 1, r) && r.trucks == 10);
    DeleteFileW(file.c_str());

    {  // the speed from before the impact
        fall::Before h;
        fall::Vel v, w;
        CK(!h.get(1000, 0, v));
        const auto ride = [&](uint64_t t0, int n, float x, float y, float deg_s) {
            for (int i = 0; i < n; ++i) {
                const float a = deg_s * 0.0174533f * i * 0.033f / 2;
                h.add({x, y, 0}, t0 + i * 33, {0, 0, std::sin(a), std::cos(a)});
            }
        };
        ride(1000, 30, 7, 0, 0), h.add({3, 0, 0}, 1990), h.add({0.3f, 0, -0.3f}, 2023);
        CK(h.get(2023, 0, v, &w) && v.x == 7 && std::fabs(w.z) < 0.01f);
        CK(!h.get(2023, 2100, v));  // another ride's
        CK(!h.get(4000, 0, v));     // long ago
        ride(5000, 30, 0, 6, 180), h.add({0, 1, 0}, 5990);
        CK(h.get(5990, 0, v, &w) && v.y == 6 && std::fabs(w.z - 3.14f) < 0.1f && std::fabs(w.x) < 0.01f);
        for (int i = 0; i < 40; ++i) h.add({8 - i * 0.12f, 0, 0}, 9000 + i * 33);  // braking at 3.6 m/s2
        CK(h.get(9000 + 39 * 33, 0, v) && v.x < 5.6f && v.x > 3);

        using fall::Ahead;
        fall::Throw t = fall::thrown({0.3f, 0, -0.3f}, {7, 0, 0}, {}, Ahead::clear, {});
        CK(t.carried && t.vel.x == 7 && t.vel.z == -0.3f && t.spin.y > 2.9f && t.spin.y < 3.1f && t.spin.x == 0);  // +y: over the front, going +x
        t = fall::thrown({0, 1, 0}, {0, 8, 0}, {}, Ahead::low, {});
        CK(t.vel.y > 6.7f && t.vel.y < 6.9f && t.vel.z > 2.3f && t.vel.z <= 2.5f && t.spin.x < -2);
        t = fall::thrown({0, 0, 0}, {8, 0, 0}, {}, Ahead::wall, {-1, 0, 0});
        CK(t.vel.x > 2.3f && t.vel.x < 2.5f && t.vel.z == 0 && t.spin.y == 0);
        t = fall::thrown({1, 4, 0}, {5, 5, 0}, {}, Ahead::wall, {-1, 0, 0});  // a glancing hit: along the wall in full
        CK(t.vel.y == 5 && t.vel.x > 1.4f && t.vel.x < 1.6f);
        t = fall::thrown({0, 0, 0}, {8, 0, 0}, {}, Ahead::wall, {});
        CK(t.vel.x > 2.3f && t.vel.x < 2.5f);
        t = fall::thrown({6, 0, -5}, {6.5f, 0, 0}, {}, Ahead::clear, {});
        CK(!t.carried && t.vel.x == 6 && t.vel.z == -5 && t.spin.y == 0);  // no impact: as it was
        t = fall::thrown({9, 0, 1}, {3, 0, 0}, {}, Ahead::clear, {});
        CK(!t.carried && t.vel.x == 9);  // a car hit her: faster than before
        t = fall::thrown({5, 0, 0}, {5, 0, 0}, {0, 0, 9}, Ahead::clear, {});
        CK(!t.carried && t.spin.z > 4.4f && t.spin.z < 4.6f);  // bailed out of a spin
        t = fall::thrown({0, 0, 0}, {9, 0, 0}, {0, 0, 4}, Ahead::clear, {});
        CK(std::sqrt(t.spin.x * t.spin.x + t.spin.y * t.spin.y + t.spin.z * t.spin.z) < 4.6f && t.spin.z > 2);
    }
    {  // falls Skate does not call
        using U = fall::Uncalled;
        using Why = U::Why;
        struct Ride {
            U u{4.5f};
            U::In in;
            Why got = Why::none;
            uint64_t t = 5000;
            Ride() { in.rolls = in.on_board = true; }
            Ride& go(int ticks, fall::Vel v, int ms = 33) {
                for (int i = 0; i < ticks; ++i) {
                    t += ms, in.t = t, in.v = v;
                    in.at.x += v.x * ms * 0.001f, in.at.y += v.y * ms * 0.001f;
                    if (const Why w = u.tick(in); w != Why::none) got = w;
                }
                return *this;
            }
            Ride& foot(bool loose) { return in.rolls = in.on_board = false, in.on_foot = true, in.loose = loose, *this; }
            Ride& grind() { return in.rolls = false, *this; }
        };
        // 2026-12-25: a kickflip onto a ledge at 8.7 m/s, half a second of 5-0, and she stood on Leonida's feet
        CK(Ride().go(60, {2, -8.4f, 0}).grind().go(10, {1, -5, 0}).foot(false).go(1, {1, -4, 0}).foot(true).go(3, {0, -2, 0}).got == Why::ran_out);
        CK(Ride().go(60, {8, 0, 0}).grind().go(20, {1, 0, 0}).foot(true).go(5, {1, 0, 0}).got == Why::none);  // a grind that ran out of speed
        CK(Ride().go(60, {3, 0, 0}).foot(true).go(5, {2, 0, 0}).got == Why::ran_out && Ride().go(60, {1.5f, 0, 0}).foot(true).go(5, {1, 0, 0}).got == Why::none);
        CK(fall::run_out_ms(3) == 1370 && fall::run_out_ms(5.7f) == 2620 && fall::run_out_ms(8.7f) == 1550);
        { Ride r; r.go(60, {8, 0, 0}); r.in.asked = true; r.go(2, {8, 0, 0}); r.in.asked = false; r.go(8, {8, 0, 0}); CK(r.foot(true).go(9, {6, 0, 0}).got == Why::none); }  // Triangle
        CK(Ride().go(60, {8, 0, 0}).foot(false).go(30, {4, 0, 0}).foot(true).go(5, {1, 0, 0}).got == Why::none);  // put down later
        CK(Ride().foot(true).go(50, {6, 0, 0}).got == Why::none);  // never rode

        for (int ms : {7, 16, 33, 50}) {
            CK(Ride().go(60, {7, 0, 0}, ms).go(12, {0.3f, 0, 0}, ms).got == Why::stopped);   // a wall
            CK(Ride().go(60, {7, 0, 0}, ms).go(1, {5, 0, 0}, ms).go(12, {2, 0, 0.5f}, ms).got == Why::stopped);  // a curb
            CK(Ride().go(60, {7, 0, 0}, ms).go(12, {-3, 1, 0}, ms).got == Why::stopped);  // thrown back
            CK(Ride().go(60, {4, 0, 0}, ms).go(12, {0, 0, 0}, ms).got == Why::none);      // slow
            CK(Ride().go(60, {7, 0, 0}, ms).go(12, {4.5f, 0, 0}, ms).got == Why::none);   // a bump
            CK(Ride().go(60, {6, 0, -8}, ms).go(12, {5.5f, 0, 0}, ms).got == Why::none);  // landing from high up
            { Ride r; for (float v = 12; v > 0; v -= 12 * ms * 0.001f) r.go(1, {v, 0, 0}, ms); CK(r.got == Why::none); }  // braking at 12 m/s2
            { Ride r; r.go(20, {8, 0, 0}, ms); for (float a = 0; a < 1.57f; a += 8 / 2.0f * ms * 0.001f) r.go(1, {8 * std::cos(a), 0, 8 * std::sin(a)}, ms); CK(r.go(5, {0, 0, 7.5f}, ms).got == Why::none); }  // up a quarter pipe, 2 m
            { Ride r; r.go(20, {8, 0, 0}, ms); for (float a = 0; a < 3.1f; a += 5.0f * ms * 0.001f) r.go(1, {8 * std::cos(a), 8 * std::sin(a), 0}, ms); CK(r.got == Why::none); }  // a hard turn
        }
        CK(Ride().go(60, {7, 0, 0}).go(1, {0, 0, 0}).go(9, {7, 0, 0}).got == Why::none);  // one bad frame
        CK(Ride().go(60, {7, 0, 0}).go(4, {0, 0, 0}, 400).got == Why::none);              // a hitch
        CK(Ride().go(60, {7, 0, 0}).grind().go(9, {0.5f, 0, 0}).got == Why::none);        // stalls on a ledge
        { Ride r; r.go(60, {7, 0, 0}); r.in.at.x += 50; CK(r.go(9, {0, 0, 0}).got == Why::none); }  // back to the marker
        { Ride r; r.go(60, {7, 0, 0}).go(9, {0, 0, 0}); CK(std::fabs(r.u.before - 7) < 0.01f); }
    }

    std::printf("failures %d\n", fails);
    return fails;
}
