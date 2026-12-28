// Skating counts as cardio (ini cardio=1): enough moving time on the board finishes one cardio workout in the game's own
// training record (the one behind the phone's Fitness app; it is part of the save). Lucia only. Never changes the level
// or the points: the game does that itself. Every change of the record is logged, with what she was doing.
#pragma once
#include <vise.hpp>
#include <string>

namespace cardio {
void init(const vise_host_api_v1* host, const std::wstring& ini);
// Tick only. `playable`: no pause, replay or loading. `speed` in m/s.
void tick(bool playable, bool on_board, float speed, float dt);
}  // namespace cardio
