// The game's own "can she do this now" checks, for a player it holds on the board. Riding she is frozen, without gravity
// or collision, and the game may take that for a fall: its scripts then refuse the phone, and maybe the wheel. While she
// rides, the player (nobody else) is not falling, not in the air, not jumping, and may have her phone out. Every "no" the
// game would have given is counted and logged, so a run shows which check it was.
// The L1 wheel asks one more: is Leonida's own camera on screen (IS_GAMEPLAY_CAM_RENDERING, entry test of the wheel's state in
// the game's scripts). Riding it is Skate's, so that is answered with yes as well, and with it "is she active".
// What the game itself says to every question the wheel and the phone ask is logged when it changes, on foot too.
// Hooks through VISE (register_hook, "hooks" capability); without it, or with ini board_checks=0, nothing changes.
#pragma once

#include <vise.hpp>

#include <string>

namespace gates {

void init(const vise_host_api_v1* host, const std::wstring& ini_path);
// Every tick. `riding` = on the board, no bail; `board` = the board is out (logging only); `ped` = the player.
void tick(bool riding, bool board, const vise::NativeHandle& ped);
// Her skateboard as a weapon stays in her inventory, and in the wheel, when she puts it away. The game keeps a bat only in
// her hands ("can't be put away": it throws it on the ground); the weapon script's copy of the bat is the one that can.
// true = the game has taken that over (ini board_in_wheel).
bool board_stays();
// One of the game's own full menus is up (shop, pause, help and two more its own code asks about): its name, else nullptr.
const char* menu_up();
// Logs which of the game's screens came up or went away, some times a session (`on`: the board is out).
void watch_screens(bool on);
// Script thread: logs every condition as it is now, with what just happened (a button), some times a session.
void note(const char* what);
// Script thread: questions asked while one of these exists get the game's own answer.
struct Raw {
    Raw();
    ~Raw();
};

}  // namespace gates
