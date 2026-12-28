#include "../src/jump_core.hpp"
#include <cstdio>
using namespace jump;
static int fails = 0;
#define CK(x) do { const bool ok_ = (x); if (!ok_) ++fails; std::printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); } while (0)

// Leonida's jump as far as the plugin sees it: a crouch, a take-off at `up`, a pull of 31 m/s2, its task over after 500 ms.
struct Gta {
    Jump j;
    Settings s;
    Vec v{};
    float z = 0, x = 0, pull = 31.0f, floor = 0, roof = 99, rough = 0;
    uint64_t now = 1000, off = 0;
    bool jumping = false, climbing = false, walls = false;
    int sets = 0, ms = 33;
    void step() {
        now += ms;
        const float dt = ms * 0.001f;
        if (off && now - off > 500) jumping = false;
        Vec o;
        if (j.tick({jumping, climbing, v, z, dt}, s, now, o)) v = o, ++sets;
        if (walls) v.x = v.y = 0;
        const float v0 = v.z;
        if (z > floor || v.z > 0) v.z -= pull * dt;
        z += 0.5f * (v0 + v.z) * dt, x += v.x * dt;
        if (z > roof) z = roof, v.z = -1.0f;
        if (z <= floor && v.z <= 0) z = floor, v.z = 0;
    }
    void jump(float up) {
        jumping = true;
        for (int i = 0; i < 4; ++i) step();
        v.z = up, z += 0.01f, off = now;
    }
    // height against Skate's parabola on the way
    float fly(float& top, int& t_ms) {
        float worst = 0;
        const uint64_t t0 = now;
        const float from = z;
        top = 0;
        step();
        for (int i = 0; i < 60 && j.flying(); ++i) {
            step();
            top = std::max(top, z - from);
            const float t = (now + ms - j.left) * 0.001f, want = j.up * t - 4.9f * t * t;
            if (j.flying() && z > floor + 0.05f) worst = std::max(worst, std::fabs(z - from - want));
        }
        t_ms = int(now - t0);
        return worst;
    }
};

int main() {
    // the names the converted data uses when it has no strings: values from a second port of the runtime's attrib_hash.rs
    CK(attrib_hash("physics_biped") == 0x2f3c65a5a6ac6d3ull);
    CK(attrib_hash("JumpHeight") == 0x45c5a49d09a5a3e3ull);
    CK(attrib_hash("JumpSpeedScalar") == 0x5dc5a36c8caaa929ull);
    CK(attrib_hash("a_name_longer_than_24_bytes_x") == 0xe4a0f995edcfdb3aull);
    const char* named = R"({"version":1,"collections":[{"class":"other","key":"default","parent":"","fields":{"JumpHeight":{"type":"EA::Reflection::Float","data":"41200000"}}},
        {"class":"physics_biped","key":"default","parent":"","fields":{"A":{"type":"x","data":"JumpHeight"},"JumpHeight":{"type":"EA::Reflection::Float","data":"3F99999A"},
        "JumpSpeedScalar":{"type":"EA::Reflection::Float","data":"3F 66 66 66"}},"source":"s"}]})";
    Settings s = read(named);
    CK(s.from_skate && std::fabs(s.height - 1.2f) < 1e-4f && std::fabs(s.speed_scalar - 0.9f) < 1e-4f);
    char hashed[600];
    std::snprintf(hashed, sizeof(hashed), "{\"class\":\"Hash_%016llX\",\"fields\":{\"Hash_%016llX\":{\"data\":\"3F800000\",\"type\":\"f\"},\"Hash_%016llx\":{\"type\":\"f\",\"data\":\"3F000000\"}}}",
                  (unsigned long long)attrib_hash("physics_biped"), (unsigned long long)attrib_hash("JumpHeight"), (unsigned long long)attrib_hash("JumpSpeedScalar"));
    s = read(hashed);
    CK(s.from_skate && s.height == 1.0f && s.speed_scalar == 0.5f);
    CK(!read("").from_skate && read("").height == 0.9f && !read("{\"class\":\"physics_biped\",\"fields\":{\"JumpHeight\":{\"data\":\"7FC00000\"}}}").from_skate);
    CK(!read("{\"class\":\"physics_biped\"").from_skate);

    float top;
    int t;
    for (int ms : {16, 33, 50})
        for (float pull : {9.8f, 20.0f, 31.0f}) {  // running jump: one even curve whatever the frame rate and Leonida's pull
            Gta g; g.ms = ms, g.pull = pull, g.s.height = 0.9f; g.v = {6, 0, 0};
            for (int i = 0; i < 10; ++i) g.step();
            CK(g.sets == 0 && g.v.x == 6);
            g.v.x = 5; g.jump(1.2f);
            const float off = g.fly(top, t);
            std::printf("   %d ms, pull %.1f: %.2f m high, %d ms in the air, %.3f m off the curve, x %.2f m/s\n", ms, pull, top, t, off, g.v.x);
            CK(top > 0.8f && top < 1.0f && off < 0.1f && t > 780 && t < 1000 && g.v.x == 5);
            CK(g.j.ended && g.j.over == Jump::Over::landed);
            g.v = {}; g.off = 0; g.step(); CK(!g.j.ended && g.j.phase == Jump::Phase::ground);
            const int n = g.sets; g.v = {6, 0, 0}; g.step(); g.jump(1.2f); g.step(); CK(g.sets == n + 1);
        }
    {  // the crouch slows her: Skate's share of the running speed counts
        Gta g; g.s.height = 1.2f; g.v = {6, 0, 0}; g.step(); g.v.x = 3; g.jump(1.2f); g.step();
        CK(g.v.x > 4.5f && g.v.x < 4.9f && std::fabs(g.j.up - std::sqrt(19.6f * 1.2f)) < 0.01f);
    }
    {  // Leonida's jump is the higher one: it stays
        Gta g; g.s.height = 0.5f; g.v = {5, 0, 0}; g.step(); g.jump(6); g.step();
        CK(g.j.up == 6 && g.v.x == 5);
    }
    {  // standing: straight up, not thrown anywhere
        Gta g; g.step(); g.jump(2.5f); g.fly(top, t);
        CK(g.v.x == 0 && g.v.y == 0 && top > 0.8f && g.j.over == Jump::Over::landed);
    }
    {  // onto something higher, and off a roof
        Gta g; g.v = {5, 0, 0}; g.step(); g.jump(1.2f); for (int i = 0; i < 14; ++i) g.step(); g.floor = 0.5f; g.fly(top, t);
        CK(g.j.over == Jump::Over::landed && g.z == 0.5f && t < 450);
        Gta r; r.v = {5, 0, 0}; r.z = r.floor = 10; r.step(); r.jump(1.2f); for (int i = 0; i < 5; ++i) r.step(); r.floor = 0; r.fly(top, t);
        CK(r.j.over == Jump::Over::below && r.z > 9);
    }
    {  // a low ceiling
        Gta g; g.v = {5, 0, 0}; g.step(); g.jump(1.2f); g.roof = 0.3f; g.fly(top, t);
        CK(g.j.over == Jump::Over::ceiling && t < 250);
    }
    {  // Leonida vaults or climbs instead of jumping: nothing of ours
        Gta g; g.v = {6, 0, 0}; g.step(); g.climbing = true; g.jump(3); g.off = 0;
        for (int i = 0; i < 20; ++i) g.step();
        CK(g.sets == 0 && !g.j.ended);
        g.climbing = false; g.v.z = 3; g.step(); g.step();
        CK(g.sets == 0);  // the end of that climb is not a new jump
    }
    for (int task = 0; task < 2; ++task) {  // a ledge in the air, also after Leonida's jump task ended: hands off at once, the next jump works
        Gta g; g.v = {6, 0, 0}; g.step(); g.jump(3); for (int i = 0; i < 17; ++i) g.step();
        const int n = g.sets;
        CK(n == 17 && g.jumping == false);
        g.jumping = task, g.off = 0;
        g.climbing = true; g.v = {0, 0, 0.5f}; g.step();
        CK(g.sets == n && g.j.ended && g.j.over == Jump::Over::climb);
        for (int i = 0; i < 30; ++i) g.step();
        CK(g.sets == n);
        g.climbing = g.jumping = false; g.v = {6, 0, 0}; g.z = 0; g.step(); g.jump(3); g.step();
        CK(g.sets == n + 1);
    }
    {  // a wall: not pushed into it
        Gta g; g.v = {6, 0, 0}; g.step(); g.jump(3); g.step(); g.walls = true; g.step(); g.step();
        const int n = g.sets; for (int i = 0; i < 5; ++i) g.step();
        CK(g.sets == n && n <= 2 && g.j.over == Jump::Over::wall);
    }
    {  // a jump that never leaves the ground
        Gta g; g.step(); g.jumping = true;
        for (int i = 0; i < 40; ++i) g.step();
        g.v.z = 3; g.step();
        CK(g.sets == 0);
        Gta b; b.v = {NAN, 0, 0}; b.jumping = true; b.step(); CK(b.sets == 0);
    }
    std::printf("%d bad\n", fails);
    return fails != 0;
}
