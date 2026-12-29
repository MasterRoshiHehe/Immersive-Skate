// Skating counts as cardio (ini cardio=1): enough moving time on the board finishes one cardio workout in the game's own
// training record (the one behind the phone's Fitness app; it is part of the save). Lucia only. Never changes the level
// or the points: the game does that itself. Every change of the record is logged, with what she was doing.
#pragma once
#include "ground_core.hpp"

#include <vise.hpp>
#include <string>

namespace cardio {
void init(const vise_host_api_v1* host, const std::wstring& ini);
// Tick only. `playable`: no pause, replay or loading. `speed` in m/s.
void tick(bool playable, bool on_board, float speed, float dt);
// One push on the board, on this ground: rough, loose or sandy ground trains a little of Lucia's strength (ini
// strength=1, strength_pushes, strength_day_percent; strength_core.hpp). Parts of a workout are kept in `file`. Tick only.
void init_strength(const std::wstring& ini, const std::wstring& file);
void pushed(ground::Kind kind, float speed);
// Skate's state and her height, before each tick: landings and inverts train a little too (gains_core.hpp, ini small_gains).
void moves(uint32_t state, float z);
// Who is played: 0 Jason, 1 Lucia, -1 neither. Tick only.
int playing(const vise_host_api_v1* host);
// The cardio record of whoever is played (level 0..3); false until it is found.
bool record(int& who, int& level, int& workouts);
// The strength record of the same character; false until it is found.
bool strength_record(int& level, int& workouts);
}  // namespace cardio
