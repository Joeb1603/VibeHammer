#pragma once

// M133 (D-135): the sidebar's Mission section: each side's force disposition and role, its primary and secondary
// mission cards with the VP each has scored per battle round (hover a card for what it scores), the secondaries'
// mode (secret until both players have chosen), and the caps. Display only: drawn from mission_panel_view.

#include "mission_view.hpp"

namespace wh40k::client {

void draw_mission_panel(const MissionPanelView& view);

}  // namespace wh40k::client
