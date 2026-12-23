#pragma once

// M133 (D-135): the sidebar's Mission section: each side's force disposition and role, its primary and secondary
// mission cards with the VP each has scored (hover a card for what it scores and its VP per battle round), the
// secondaries' mode (secret until both players have chosen), and the caps. Look A (D-190): each active card also shows
// what it would score were the turn to end now ("+3 now", core's forecast), so the mission reads at a glance. Display
// only: drawn from mission_panel_view and card_forecasts.

#include <vector>

#include "mission_view.hpp"

namespace wh40k::client {

void draw_mission_panel(const MissionPanelView& view, const std::vector<CardForecast>& forecasts = {});

}  // namespace wh40k::client
