#include "../src/jump_core.hpp"
#include <cstdio>
using namespace jump;
static int fails = 0;
#define CK(x) do { const bool ok_ = (x); if (!ok_) ++fails; std::printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); } while (0)

// Leonida's jump as far as the plugin sees it: a crouch, a take-off at `up`, then gravity; `at` a ledge she climbs.
struct Gta {
    Jump j;
    Settings s;
    Vec v{};
    float z = 0, x = 0;
    uint64_t now = 1000;
    bool jumping = false, climbing = false, walls = false;
    int sets = 0;
    void step() {
        now += 33;
        if (jumping && z > 0) v.z -= 9.8f * 0.033f;
        Vec o;
        if (j.tick({jumping, climbing, v, z}, s, now, o)) v = o, ++sets;
        if (walls) v.x = v.y = 0;
        z += v.z * 0.033f, x += v.x * 0.033f;
    }
    void jump(float up) {
        jumping = true;
        for (int i = 0; i < 4; ++i) step();
        v.z = up, z = 0.01f;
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

    {  // running jump: Skate's height, speed not lower than Leonida's
        Gta g; g.s.height = 1.2f; g.v = {6, 0, 0};
        for (int i = 0; i < 10; ++i) g.step();
        CK(g.sets == 0 && g.v.x == 6);
        g.v.x = 3;  // the crouch slows her
        g.jump(2.5f); g.step();
        CK(std::fabs(g.v.z - std::sqrt(19.6f * 1.2f)) < 0.01f && g.v.x > 4.5f && g.v.x < 4.9f);
        const float from = g.z;
        float top = 0;
        while (g.z > 0) g.step(), top = std::max(top, g.z);
        CK(top - from > 0.95f && top - from < 1.35f);
        CK(g.sets >= 5 && g.sets <= 7);
        g.jumping = false; g.v = {}; g.z = 0; g.step();
        CK(g.j.ended && !g.j.climbed && g.j.top - g.j.from_z > 0.9f);
        g.step(); CK(!g.j.ended && g.j.phase == Jump::Phase::ground);
    }
    {  // Leonida's jump is the higher one: it stays
        Gta g; g.s.height = 0.5f; g.v = {5, 0, 0}; g.step();
        g.jump(6); g.step();
        CK(std::fabs(g.v.z - (6 - 9.8f * 0.033f)) < 0.01f && g.v.x == 5);
    }
    {  // standing: straight up, not thrown anywhere
        Gta g; g.step(); g.jump(2.5f); g.step();
        CK(g.v.x == 0 && g.v.y == 0 && g.v.z > 4);
    }
    {  // Leonida vaults or climbs instead of jumping: nothing of ours
        Gta g; g.v = {6, 0, 0}; g.step(); g.climbing = true; g.jump(3);
        for (int i = 0; i < 20; ++i) g.step();
        CK(g.sets == 0 && !g.j.ended);
        g.climbing = false; g.v.z = 3; g.step(); g.step();
        CK(g.sets == 0);  // the end of that climb is not a new jump
    }
    {  // a ledge in the air: hands off at once, and the next jump works again
        Gta g; g.v = {6, 0, 0}; g.step(); g.jump(3); g.step(); g.step();
        const int n = g.sets;
        CK(n == 2);
        g.climbing = true; g.v = {0, 0, 0.5f}; g.step();
        CK(g.sets == n && g.j.ended && g.j.climbed);
        for (int i = 0; i < 30; ++i) g.step();
        CK(g.sets == n);
        g.climbing = g.jumping = false; g.v = {6, 0, 0}; g.z = 0; g.step(); g.jump(3); g.step();
        CK(g.sets == n + 1);
    }
    {  // a wall: not pushed into it
        Gta g; g.v = {6, 0, 0}; g.step(); g.jump(3); g.step(); g.walls = true; g.step(); g.step();
        const int n = g.sets; for (int i = 0; i < 5; ++i) g.step();
        CK(g.sets == n && n <= 2);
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
