// The map waypoint's route on Leonida's minimap while skating (ini minimap_route=1). Skating counts as on foot for the game,
// and it marks the waypoint's own route (GPS slot 0) "not on foot". The same route is started in a slot of ours without
// that mark, and stopped with the skating or the waypoint.
#pragma once

#include <vise.hpp>

#include <string>

namespace waypoint {

void init(const vise_host_api_v1* host, const std::wstring& ini);
// Tick only. `playable`: no pause, menu, replay or photo mode. `skating`: Skate has the player.
void tick(bool playable, bool skating);

}  // namespace waypoint
