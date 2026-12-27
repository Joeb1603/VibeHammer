#pragma once

// M133 (D-135): the sidebar's Mission section: each side's force disposition and role, its primary and secondary
// mission cards with the VP each has scored (hover a card for what it scores and its VP per battle round), the
// secondaries' mode (secret until both players have chosen), and the caps. Look A (D-190): each active card also shows
// what it would score were the turn to end now ("+3 now", core's forecast), so the mission reads at a glance. Display
// only: drawn from mission_panel_view and card_forecasts.

#include <optional>
#include <vector>

#include "mission_view.hpp"

namespace wh40k::client {

// Look A part 8 (D-190): `yours`, the side a human plays against the bot: its cards come first as "YOUR MISSION", each
// way to score on its own line (scored, on track, at risk or later, what it counts), and the bot's cards shrink to a
// "They want" box, left out without `they_want` (draw_they_want_line says it then). Returns the box's height, 0 when it
// wasn't drawn. Without it (hotseat, bot against bot) both sides are drawn the same way.
float draw_mission_panel(const MissionPanelView& view, const std::vector<CardForecast>& forecasts = {},
                         std::optional<core::Side> yours = std::nullopt, bool they_want = true);

// D-190 part 26: "They want  12 so far" and what they would score now, on one line; the whole on hover. For the foot of a
// column too short for the panel, whose box is then out of sight below.
void draw_they_want_line(const MissionPanelView& view, const std::vector<CardForecast>& forecasts, core::Side yours);

}  // namespace wh40k::client
