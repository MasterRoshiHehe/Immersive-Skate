// Lucia and Jason each keep their own skater: stance, posture, riding style, trucks, wheels and board. Saved in
// plugins\skate\skater_setup.ini. Book is the pure part, tested in tests/skating_fits_test.cpp.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <string>

namespace skater {

constexpr const char* kNames[2] = {"Jason", "Lucia"};  // the order of training_levels.hpp

struct Setup {
    int goofy = 0, posture = 0, style = 0, trucks = 7, wheels = 7;  // trucks / wheels in tenths, 7 = Skate 3's own
    std::string board;
    bool operator==(const Setup&) const = default;
};
inline Setup clamped(Setup s) {
    s.goofy = s.goofy != 0;
    s.posture = std::clamp(s.posture, 0, 3);
    s.style = std::clamp(s.style, 0, 3);
    s.trucks = std::clamp(s.trucks, 0, 10);
    s.wheels = std::clamp(s.wheels, 0, 10);
    return s;
}

struct Book {
    Setup of[2];
    bool have[2] = {};
    int cur = -1;
    enum class Do { nothing, apply, save };

    // `live` = what the mod uses now. apply: `live` was changed to this character's own setup; save: of[cur] changed.
    Do tick(int who, Setup& live) {
        if (who < 0 || who > 1) return Do::nothing;
        if (who != cur) {
            cur = who;
            if (have[who]) return live = of[who], Do::apply;
            of[who] = live, have[who] = true;  // first time as this character: starts from the settings in use
            return Do::save;
        }
        if (live == of[who]) return Do::nothing;
        of[who] = live;
        return Do::save;
    }
};

inline bool load(const std::wstring& file, int who, Setup& s) {
    const wchar_t* sec = who ? L"Lucia" : L"Jason";
    auto num = [&](const wchar_t* k, int def) { return static_cast<int>(GetPrivateProfileIntW(sec, k, def, file.c_str())); };
    if (num(L"Saved", 0) != 1) return false;
    Setup r;
    r.goofy = num(L"Goofy", 0), r.posture = num(L"Posture", 0), r.style = num(L"Style", 0);
    r.trucks = num(L"Trucks", 7), r.wheels = num(L"Wheels", 7);
    wchar_t b[64] = {};
    GetPrivateProfileStringW(sec, L"Board", L"", b, 64, file.c_str());
    for (const wchar_t* p = b; *p; ++p) r.board.push_back(*p < 128 ? static_cast<char>(*p) : '?');
    s = clamped(r);
    return true;
}
inline bool save(const std::wstring& file, int who, const Setup& s) {
    const std::wstring board(s.board.begin(), s.board.end());
    // the whole section at once: one file write
    std::wstring all = L"Saved=1";
    auto add = [&](const wchar_t* k, const std::wstring& v) { all += L'\0', all += k, all += L'=', all += v; };
    add(L"Goofy", std::to_wstring(s.goofy)), add(L"Posture", std::to_wstring(s.posture)), add(L"Style", std::to_wstring(s.style));
    add(L"Trucks", std::to_wstring(s.trucks)), add(L"Wheels", std::to_wstring(s.wheels)), add(L"Board", board);
    all.append(2, L'\0');
    return WritePrivateProfileSectionW(who ? L"Lucia" : L"Jason", all.c_str(), file.c_str()) != 0;
}

}  // namespace skater
