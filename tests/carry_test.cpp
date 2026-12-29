// Walking with the board (carry_core.hpp).
#include "../src/carry_core.hpp"

#include <cstdio>
#include <vector>

using namespace carry;
static int fails = 0;
#define CK(...) do { if (!(__VA_ARGS__)) std::printf("FAIL line %d: %s\n", __LINE__, #__VA_ARGS__), ++fails; } while (0)

int main() {
    // presses: list of (keys, ms), returns what came out in order
    auto play = [](Where w, std::vector<std::pair<Keys, int>> in) {
        Buttons b;
        std::vector<Do> out;
        uint64_t t = 1000;
        for (auto& [k, ms] : in)
            for (int i = 0; i < ms; i += 16, t += 16)
                if (const Do d = b.tick(k, w, t); d != Do::nothing) out.push_back(d);
        return out;
    };
    using V = std::vector<Do>;
    Keys none, y, lt, rt, half, busy;
    y.y = true, lt.lt = 255, rt.rt = 255, half.rt = 150, busy.y = busy.busy = true;
    CK(play(Where::hand, {{none, 50}, {y, 200}, {none, 500}}) == V{Do::ride});   // tap
    CK(play(Where::hand, {{none, 50}, {y, 2000}, {none, 500}}) == V{Do::other});  // hold, once
    CK(play(Where::loose, {{none, 50}, {y, 2000}}) == V{Do::other});
    CK(play(Where::hand, {{y, 1000}, {none, 50}}).empty());                               // down since before
    CK(play(Where::hand, {{none, 50}, {busy, 200}, {y, 500}, {none, 50}}).empty());       // began in a menu
    CK(play(Where::hand, {{none, 50}, {y, 100}, {busy, 100}, {y, 900}}).empty());
    CK(play(Where::hand, {{none, 50}, {lt, 300}, {none, 50}, {rt, 300}}) == (V{Do::drop, Do::toss}));
    CK(play(Where::loose, {{none, 50}, {lt, 300}, {none, 50}, {rt, 300}}) == (V{Do::fetch, Do::fetch}));
    CK(play(Where::hand, {{none, 50}, {rt, 300}, {half, 300}, {rt, 300}}) == V{Do::toss});  // a wobble is one press
    CK(play(Where::hand, {{none, 50}, {half, 300}}).empty());
    for (Where w : {Where::off, Where::ride}) CK(play(w, {{none, 50}, {y, 300}, {none, 50}, {lt, 300}, {rt, 300}}).empty());
    Keys far = y;
    far.board_near = false;
    CK(play(Where::left, {{none, 50}, {far, 300}, {none, 50}}).empty() && play(Where::left, {{none, 50}, {y, 300}, {none, 50}}) == V{Do::pick});
    CK(play(Where::loose, {{none, 50}, {y, 200}, {none, 500}}) == V{Do::pick});

    {  // mount: one press once she stands, done when she rides
        Mount m;
        m.begin(100);
        int presses = 0;
        bool down = false;
        Mount::Do last = Mount::Do::nothing;
        for (uint64_t t = 100; t < 6000 && m.on; t += 16) {
            last = m.tick({t > 500, t > 200 && t <= 500, false}, t);
            const bool d = last == Mount::Do::press;
            presses += d && !down, down = d;
        }
        CK(presses == 1 && m.presses == 1 && last == Mount::Do::done);
        m.begin(100), presses = 0, down = false;  // the first two come too early, the third puts the board down
        uint64_t rides = 0;
        for (uint64_t t = 100; t < 6000 && m.on; t += 16) {
            last = m.tick({t > 1400, t > 130 && t <= 1400, false, t > 900}, rides = t);
            const bool d = last == Mount::Do::press;
            presses += d && !down, down = d;
        }
        CK(presses == 3 && last == Mount::Do::done && rides < 1420);
        m.begin(100), presses = 0, down = false;  // Skate never takes it: tries again, then gives up
        uint64_t end = 0;
        for (uint64_t t = 100; t < 9000 && m.on; t += 16) {
            last = m.tick({false, true, false}, end = t);
            const bool d = last == Mount::Do::press;
            presses += d && !down, down = d;
        }
        CK(presses >= 10 && presses <= 12 && last == Mount::Do::failed && end >= 4100 && end < 4200);
        CK(m.tick({}, 9999) == Mount::Do::nothing);
        // stepping on: she stands, the stick goes forward, then Y; the times are those Skate's own runtime took
        m.begin(100, Gait::step), presses = 0, down = false;
        uint64_t stick = 0, stick_end = 0, y = 0;
        for (uint64_t t = 100; t < 6000 && m.on; t += 33) {
            const bool stands = t > 300 && t < 1750;
            last = m.tick({t >= 1750, stands, false, t > 1100}, rides = t);
            if (m.push) stick = stick ? stick : t, stick_end = t;
            const bool d = last == Mount::Do::press;
            if (d && !y) y = t;
            CK(!d || presses > 0 || m.push || t < 400);  // the stick is still forward at the first press
            presses += d && !down, down = d;
        }
        CK(last == Mount::Do::done && stick >= 370 && stick <= 480 && y - stick >= 260 && y - stick <= 420 && stick_end >= y && presses >= 1 && rides >= 1750);
        // every gait: Y falls where Skate's own runtime took it for that mount (ticks of 1/60 s after the stick)
        const std::pair<Gait, std::pair<int, int>> when[] = {{Gait::stand, {0, 0}}, {Gait::step, {6, 46}}, {Gait::walk, {62, 999}}, {Gait::jog, {19, 30}}, {Gait::run, {29, 40}}, {Gait::sprint, {38, 52}}};
        for (const auto& [g, w] : when)
            for (uint64_t dt : {17, 50, 140}) {
                m.begin(100, g);
                uint64_t from = 0, at = 0;
                for (uint64_t t = 100; t < 3000 && !at; t += dt) {
                    const auto d = m.tick({false, t > 160, false}, t);
                    if (m.push && !from) from = t;
                    if (d == Mount::Do::press) at = t;
                }
                const int ticks = from ? static_cast<int>(at - from) * 60 / 1000 : 0;
                CK(at && ticks >= w.first && ticks <= w.second && (g == Gait::stand) == !from);
            }
        CK(gait(0, 0, false) == Gait::stand && gait(0, 0, true) == Gait::step && gait(1.5f, 200, true) == Gait::step && gait(1.5f, 900, true) == Gait::walk);
        CK(gait(3.6f, 100, true) == Gait::jog && gait(4.9f, 900, true) == Gait::run && gait(5.5f, 900, true) == Gait::sprint);
        CK(std::fabs(head_start(Gait::jog, 3.6f)) < 0.5f && head_start(Gait::walk, 1.5f) < -1.0f && head_start(Gait::sprint, 5.5f) > -3.5f && std::fabs(head_start(Gait::stand, 0)) < 0.35f);
    }
    {  // dismount
        auto run = [](std::vector<std::pair<Skate, int>> in, bool allowed = true) {
            Dismount d;
            uint64_t t = 1000;
            for (auto& [s, ms] : in)
                for (int i = 0; i < ms; i += 16, t += 16)
                    if (const auto r = d.tick(s, allowed, t); r != Dismount::Do::nothing) return r;
            return Dismount::Do::nothing;
        };
        const Skate ride{true, false, false}, stand{false, true, false}, apart{false, false, true}, neither{};
        CK(run({{stand, 5000}}) == Dismount::Do::nothing);  // still has to get on
        CK(run({{ride, 500}, {stand, 200}}) == Dismount::Do::hand);
        CK(run({{ride, 500}, {stand, 60}, {ride, 500}}) == Dismount::Do::nothing);
        CK(run({{ride, 500}, {neither, 800}, {apart, 600}}) == Dismount::Do::loose);
        CK(run({{ride, 500}, {apart, 200}, {stand, 200}}) == Dismount::Do::hand);
        CK(run({{ride, 500}, {stand, 900}}, false) == Dismount::Do::nothing);
    }
    {  // pulse: up first, a full press, up again; three tries
        Pulse p;
        p.begin(1000);
        int edges = 0;
        bool failed = false, down = false;
        uint64_t t = 1000;
        for (; t < 9000 && !failed; t += 16) {
            const uint8_t v = p.tick(t, failed);
            CK(v == 0 || v == 255);
            CK(t > 1000 || v == 0);
            edges += v && !down, down = v != 0;
        }
        CK(edges == 3 && failed && t < 4000);
    }
    {  // ease: starts in the hand, ends on Skate's path
        const float hand[3] = {2, 0, 1}, path[3] = {0, 0, 0};
        float o[3];
        Ease e;
        e.offset(5, o);
        CK(o[0] == 0 && o[2] == 0);
        e.begin(hand, path, 1000);
        e.offset(1000, o);
        CK(o[0] == 2 && o[2] == 1);
        e.offset(1175, o);
        CK(std::fabs(o[0] - 1) < 0.01f);
        e.offset(1400, o);
        CK(o[0] == 0);
        const float gone[3] = {900, 0, 0};
        e.begin(gone, path, 1000), e.offset(1000, o);
        CK(e.at == 0 || o[0] == 900);
        CK(e.at == 0);
    }
    {  // sound: camera at the origin looking north (heading 0): right = +x
        const Heard near_ = heard(0, 1, 0, 0), right = heard(10, 0, 0, 0), left = heard(-10, 0, 0, 0), ahead = heard(0, 10, 0, 0);
        CK(std::fabs(near_.left - near_.right) < 0.01f && near_.left > 0.95f);
        CK(right.right > right.left * 5 && left.left > left.right * 5 && std::fabs(right.right - left.left) < 1e-3f);
        CK(std::fabs(ahead.left - ahead.right) < 1e-3f && ahead.left < 0.35f && ahead.left > 0.25f);
        const Heard turned = heard(10, 0, 0, -1.5707963f);  // looking east: straight ahead
        CK(std::fabs(turned.left - turned.right) < 1e-3f);
        float was = 9;
        for (float d = 1; d < 80; d += 1) {
            const Heard h = heard(0, d, 0, 0);
            CK(h.left <= was + 1e-6f); was = h.left;
        }
        CK(was == 0 && heard(NAN, 0, 0, 0).left == 0 && heard(1, 1, 1, NAN).right == 0);
    }
    {  // LT is Leonida's: no drop, no fetch; while it is held Triangle and RT are too, and one still down afterwards is no press
        Buttons b;
        Target t;
        uint64_t now = 1000;
        auto step = [&](bool y, uint8_t lt, uint8_t rt, Where w, bool full = false) {
            Keys k;
            now += 16;
            k.y = y, k.lt = lt, k.rt = rt, k.lt_ours = false, k.triggers = !full, k.busy = t.tick(lt, now);
            return b.tick(k, w, now);
        };
        step(false, 0, 0, Where::hand);
        for (int i = 0; i < 30; ++i) CK(step(i > 5 && i < 9, 255, i > 12 ? 255 : 0, Where::hand) == Do::nothing && t.on);
        for (int i = 0; i < 40; ++i) CK(step(false, 0, 255, Where::hand) == Do::nothing);
        CK(!t.on);
        step(false, 0, 0, Where::hand);
        CK(step(false, 0, 255, Where::hand) == Do::toss);
        step(false, 0, 0, Where::loose);
        CK(step(false, 0, 255, Where::loose) == Do::fetch);
        step(true, 0, 0, Where::hand);
        CK(step(false, 0, 0, Where::hand) == Do::ride);
        CK(step(false, 25, 0, Where::hand) == Do::nothing && !t.on);
        step(false, 40, 0, Where::hand), step(false, 25, 0, Where::hand);
        CK(t.held); step(false, 10, 0, Where::hand);
        CK(!t.held && t.on);
        for (int i = 0; i < 30; ++i) step(false, 0, 0, Where::left);
        for (int i = 0; i < 9; ++i) CK(step(false, 0, 255, Where::hand, true) == Do::nothing);
        CK(step(false, 0, 255, Where::hand) == Do::nothing);  // still down when the can is gone: no throw
    }
    {  // the other way: LT + Square throws unless she targets someone, RT is Leonida's in her hand and gets the board back from the ground
        Buttons b;
        Keys k;
        k.lt_ours = false, k.x_throws = true;
        uint64_t now = 1000;
        b.tick(k, Where::hand, now);
        k.x = true;
        CK(b.tick(k, Where::hand, now += 16) == Do::nothing);  // no LT: her jump
        k.x = false, b.tick(k, Where::hand, now += 16);
        k.lt = 255, k.busy = true, k.x = true;
        CK(b.tick(k, Where::hand, now += 16) == Do::nothing);  // someone targeted
        k.free_target = true;
        CK(b.tick(k, Where::hand, now += 16) == Do::nothing);  // the same press
        k.x = false, b.tick(k, Where::hand, now += 16), k.x = true;
        CK(b.tick(k, Where::hand, now += 16) == Do::toss);
        k = {}, k.lt_ours = false, k.x_throws = true, b.tick(k, Where::hand, now += 16), k.rt = 255;
        CK(b.tick(k, Where::hand, now += 16) == Do::nothing);
        k.rt = 0, b.tick(k, Where::loose, now += 16), k.rt = 255;
        CK(b.tick(k, Where::loose, now += 16) == Do::fetch);
    }
    CK(fade_out(0, 250) == 1.0f && fade_out(250, 250) == 0.0f && fade_out(0, 0) == 0.0f && std::fabs(fade_out(125, 250) - 0.5f) < 1e-4f);
    for (bool goofy : {false, true}) for (float nose : {0.0f, 1.5708f, -2.5f}) {  // as measured: skater at 0, board 0.70 m to the left, nose 176 deg
        const Beside b = beside(nose, goofy);
        const float a = goofy ? 0.70f : -0.70f, t = (goofy ? -176.0f : 176.0f) / 57.29578f;
        CK(std::fabs(b.x + std::cos(b.heading) * a) < 1e-3f && std::fabs(b.y + std::sin(b.heading) * a) < 1e-3f);
        CK(std::fabs(std::remainder(b.heading + t - nose, 6.2831853f)) < 1e-3f);
    }
    double q[4];
    CK(spot_of("{\"x\":-935.5,\"y\": 1.25,\"z\" :2.0,\"heading\":90,\"vx\":0.5,\"vy\":0}", q) && q[0] == -935.5 && q[1] == 1.25 && q[2] == 2 && q[3] == 90);
    CK(spot_of("{\"vz\":9,\"vx\":8,\"heading\":1e1,\"z\":3,\"y\":2,\"x\":1}", q) && q[0] == 1 && q[2] == 3 && q[3] == 10);
    CK(says_held("{\"held\":true}") && says_held("{ \"held\" : true }") && !says_held("{\"held\":false}") && !says_held("") && !says_held("{\"held\"") && !says_held("{\"held\":"));
    CK(!spot_of("", q) && !spot_of("{\"x\":1,\"y\":2,\"z\":3}", q) && !spot_of("{\"x\":\"a\",\"y\":2,\"z\":3,\"heading\":1}", q) && !spot_of("{\"x\":1,\"y\":2,\"z\":3,\"heading\":", q));
    std::printf("failures %d\n", fails);
    return fails;
}
