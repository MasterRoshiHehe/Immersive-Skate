#include "../src/rail_lines.hpp"
#include "../src/car_shape_core.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

static int bad = 0;
#define CK(x) do { if (!(x)) ++bad, std::printf("FAIL %d: %s\n", __LINE__, #x); } while (0)

// A folder with new templates: every .rails line is read whole, every .svwc is left as it is by the car fit.
static int folder(const char* dir) {
    int files = 0, lines = 0, shapes = 0, changed = 0;
    size_t longest = 0;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        std::ifstream f(e.path(), std::ios::binary);
        if (e.path().extension() == ".svwc") {
            const std::vector<char> in{std::istreambuf_iterator<char>(f), {}};
            std::vector<char> out;
            ++shapes;
            if (carshape::without_envelope(in, out)) ++changed, std::printf("CHANGED %s\n", e.path().string().c_str());
        } else if (e.path().extension() == ".rails") {
            ++files;
            std::string s;
            while (std::getline(f, s)) {
                if (s.empty() || s[0] == '#') continue;
                const auto l = rail_lines::parse(s.c_str());
                if (l.empty()) ++bad, std::printf("BAD LINE in %s\n", e.path().string().c_str());
                ++lines, longest = std::max(longest, l.size());
            }
        }
    }
    std::printf("%d shapes (%d changed by the fit), %d rail files, %d lines, longest %zu points\n", shapes, changed, files, lines, longest);
    return bad + changed;
}

int main(int n, char** v) {
    if (n > 1) return folder(v[1]) != 0;
    using rail_lines::parse;
    auto l = parse("1 2 3 4 5 6");  // the old kind
    CK(l.size() == 2 && l[0][0] == 1 && l[1][2] == 6);
    l = parse("-0.5 1.25 0.7 -0.4 1.5 0.8 -0.3 2 0.9\r");
    CK(l.size() == 3 && l[1][1] == 1.5f && l[2][0] == -0.3f);
    CK(parse("# x y z").empty() && parse("").empty() && parse(nullptr).empty());
    CK(parse("1 2 3").empty());
    CK(parse("1 2 3 4 5").empty());
    CK(parse("1 2 3 4 5 6 7").empty());  // half a point: not a line we can trust
    CK(parse("1 2 3 4 five 6").empty());
    CK(parse("1 2 3 4 5 nan").empty() && parse("1 2 3 4 5 1e9").empty());
    std::string s;
    for (int i = 0; i < 64; ++i) s += "1 " + std::to_string(i) + " 0 ";
    CK(parse(s.c_str()).size() == 64);
    CK(parse((s + "1 65 0").c_str()).empty());
    std::printf(bad ? "%d failed\n" : "rail_lines ok\n", bad);
    return bad != 0;
}
