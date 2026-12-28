// vise-skate: GTA control suppression while skating (2026-12-08). See code/brain/world/skate/PORT.md section 10.
//
// GTA VI 1.0.2.1 has no DISABLE_ALL_CONTROL_ACTIONS (not in profiles/natives.1.0.2.1.json; the game's scripts use
// control-request presets, _ADD_CONTROL_REQUEST_THIS_FRAME, whose preset names are unknown). So the set is built from
// the game's own action id table (controls_table.hpp, generated from the exe at RVA 0x6191240) and every action in
// it is disabled each tick with PAD::DISABLE_CONTROL_ACTION(0, hash, 1), except the kept ones (pause / frontend /
// game menu / cursor; vehicle actions, which can't fire on foot). The runtime reads the pad itself (XInput / SDL3),
// so this does not affect skating.
//
// ini [skate]: suppress_controls=1, controls_mode=all|list, controls_keep=<names or prefixes ending in '_'>,
// controls=<extra INPUT_* names or 0x hashes, always added>.
#pragma once

#include <vise.hpp>

#include <skatev_runtime.h>

#include <cstddef>
#include <string>

namespace controls {

// Plugin entry (no natives): reads the ini, builds and logs the suppressed set once.
void init(const vise_host_api_v1* host, const std::wstring& ini_path);

// Tick only: disables the whole set for this frame (pad 0). Logs the cost of the first call and every 30 s.
void suppress();
void suppress_phone();
void cancel_phone();
// 2026-12-09 cardstyle2: the wheel actions only (names with WHEEL / QUICK_SELECT / RADIAL_MENU, next / prev weapon),
// every tick while the board is out, so LB never opens the game's wheels then (also during a bail handoff).
void suppress_wheel();
void feed(uint32_t action, float value);  // what the game reads for this action next frame
void disable(const uint32_t* actions, size_t n);  // these actions, this tick

std::size_t count();

// 0.5.0 (2026-12-08): while the skate list menu (skate_ui.cpp) is open, suppress() leaves every INPUT_GAME_MENU_* and
// INPUT_FRONTEND_* action enabled even if the ini put one in the set, so the game's list menu can be driven. Tick only.
void set_menu_passthrough(bool on);
// While on, suppress() leaves the game's HUD / minimap button alone (riding, LB up, no skate menu / editor / replay).
void set_hud_passthrough(bool on);
// Riding without LB: the D-pad does what it does on foot (phone, player menu, talk, context). ini dpad_game.
void set_dpad_passthrough(bool on, bool y_down);
bool dpad_game();
// Her phone is out while she rides: its buttons and the camera stick are Leonida's.
void set_phone_passthrough(bool on);
// One of Leonida's hold menus is up over the ride (hold_menu.hpp): every action is Leonida's but what moves her body or draws a
// weapon; with lb (the wheel, not up yet) D-pad up and down stay the marker's; with list (D-pad down) the camera's
// buttons are Leonida's too. ini hold_menus.
void set_hold_passthrough(bool on, bool lb, bool list);
bool hold_menus();
// While on, suppress() leaves the game's map button and the map's own menu alone (riding; not for a Create press, which is
// Skate's replay but the same View button to the game).
void set_map_passthrough(bool on);
// While on, Leonida's wheel can open on LB and be steered; its face-button shortcuts stay blocked. Returns whether it is on
// (ini lb_wheel).
bool set_wheel_passthrough(bool on);
// Logs every game action that reads as pressed now. Call it before suppress(), which hides them.
void log_pressed(const char* what);
// Logs the game's seven slow-motion channels (the wheel and the hold menus write the third) and its lock.
void log_time_scale();
// Skate's pad buttons without the d-pad (XInput bits 0..3), so no emotes. The runtime's gesture slots stay filled: an
// empty slot puts it in ERROR on a d-pad press. Call it only while LB is up: LB + d-pad is the marker.
inline uint16_t without_gestures(uint16_t buttons, bool keep) {
    return keep ? buttons : static_cast<uint16_t>(buttons & ~0x000F);
}
// 2026-12-10 (user): gun aim; INPUT_LOOK_* (right stick turns GTA's camera) and INPUT_AIM / _AIM_IN_AIR (forced:
// GTA's reticle) left enabled. Tick only.
void set_look_passthrough(bool on);

}  // namespace controls
