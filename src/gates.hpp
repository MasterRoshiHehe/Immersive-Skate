// The game's own "can she do this now" checks, for a player it holds on the board. Riding she is frozen, without gravity
// or collision, and the game may take that for a fall: its scripts then refuse the phone, and maybe the wheel. While she
// rides, the player (nobody else) is not falling, not in the air, not jumping, and may have her phone out. Every "no" the
// game would have given is counted and logged, so a run shows which check it was.
// Hooks through VISE (register_hook, "hooks" capability); without it, or with ini board_checks=0, nothing changes.
#pragma once

#include <vise.hpp>

#include <string>

namespace gates {

void init(const vise_host_api_v1* host, const std::wstring& ini_path);
// Every tick. `riding` = on the board, no bail; `ped` = the player.
void tick(bool riding, const vise::NativeHandle& ped);

}  // namespace gates
