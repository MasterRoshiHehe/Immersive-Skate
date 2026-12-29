// Small litter under the board (litter_core.hpp has the rules): found every tick around the board, broken off its pile,
// knocked away by Leonida's physics. Tick only (natives).
#pragma once

#include <vise.hpp>

#include <skatev_runtime.h>

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <Windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace litter {

void init(const vise_host_api_v1* host, const std::wstring& ini_path);  // [skate] litter, litter_stop_chance

// Litter: never sent to Skate as a solid object (a model the user marked as solid stays solid).
bool is(uint64_t model);

void set_board(const SvVec3& position, const SvVec3& velocity, bool riding);

// The ground itself catches the wheels now and then: the chance per 10 m at litter_stop_chance=2 (more or less with that), and its name.
void set_ground(float per_10m, const char* what);

// `out`: the pieces that catch the board right now, as small solid boxes.
void tick(ULONGLONG now, std::vector<SvDynamicBody>& out);

}  // namespace litter
