#include "mission_view.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "card_text.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/rules/secondaries.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/objectives.hpp"
#include "unit_style.hpp"

namespace wh40k::client {
namespace {

using core::Side;

std::string side_label(Side s) { return s == Side::A ? "Side A" : "Side B"; }

std::string lifetime_text(const core::MissionTag& t) {
    switch (t.lifetime) {
        case core::TagLifetime::Battle: return "";
        case core::TagLifetime::EndOfTurn: return ", until the end of the turn";
        case core::TagLifetime::StartOfOwnersNextTurn: return ", until the start of " + side_label(t.owner) + "'s next turn";
    }
    return "";
}

// A tag's data name as words: "tempting_target" reads "tempting target".
std::string tag_label(std::string name) {
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

bool contains(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

CardVpView card_view(const core::GameState& state, std::size_t i, const core::SecondaryHand* hand) {
    const core::ScoringCard& c = state.mission->cards[i];
    CardVpView v;
    v.card = i;
    v.name = c.name;
    v.primary = c.kind == core::CardKind::Primary;
    v.active = c.active;
    v.fixed = !v.primary && hand != nullptr && hand->mode == core::SecondaryMode::Fixed;
    v.vp_by_round.assign(static_cast<std::size_t>(std::max(0, state.battle_rounds)), 0);
    for (std::size_t r = 0; r < c.vp_by_round.size(); ++r) {
        if (r < v.vp_by_round.size()) v.vp_by_round[r] = c.vp_by_round[r];
        v.total += c.vp_by_round[r];
    }
    if (c.active) {
        v.status = "active";
    } else if (hand != nullptr && contains(hand->achieved, c.name)) {
        v.status = "achieved";
    } else if (hand != nullptr && contains(hand->discarded, c.name)) {
        v.status = "discarded";
    } else {
        v.status = "set aside";  // WHEN DRAWN: shuffled back into the deck
    }
    v.lines = card_lines(c, state.battle_rounds);
    return v;
}

std::string cap_text(const char* what, const core::VpCap& cap) {
    std::string s = std::string(what) + ": up to ";
    if (cap.battle) s += std::to_string(*cap.battle) + " VP";
    if (cap.battle && cap.round) s += ", ";
    if (cap.round) s += std::to_string(*cap.round) + " VP a battle round";
    return s;
}

core::Position unit_middle(const core::Unit& u) {
    float x = 0.0f;
    float y = 0.0f;
    for (const core::Model& m : u.models) {
        x += m.position.x;
        y += m.position.y;
    }
    const float n = static_cast<float>(u.models.size());
    return core::Position{x / n, y / n, 0.0f};
}

// Where a subject's marks are drawn, or nullopt (a unit not on the battlefield, an index out of range).
std::optional<core::Position> subject_point(const core::GameState& state, const core::MissionSubject& s) {
    switch (s.kind) {
        case core::SubjectKind::Objective:
            if (s.index < state.mission->objectives.size()) return state.mission->objectives[s.index].centre;
            break;
        case core::SubjectKind::TerrainArea:
            if (s.index < state.terrain.size()) return core::shape_inner_point(state.terrain[s.index].shape);
            break;
        case core::SubjectKind::Unit:
            if (const core::Unit* u = state.find_unit(core::UnitId{s.index}); u != nullptr && !u->models.empty()) {
                return unit_middle(*u);
            }
            break;
    }
    return std::nullopt;
}

const core::MissionState* mission_state(const core::GameState& state) {
    return state.mission && state.mission->state ? &*state.mission->state : nullptr;
}

}  // namespace

std::optional<MissionPanelView> mission_panel_view(const core::GameState& state) {
    if (!state.mission || (state.mission->cards.empty() && !core::is_mission_pack(state))) return std::nullopt;
    const core::Mission& m = *state.mission;
    MissionPanelView v;
    v.mission = m.name.empty() ? std::string("Mission") : m.name;
    if (m.pack) v.layout = m.pack->layout;
    v.battle_rounds = state.battle_rounds;
    const core::VpTally tally = state.result && state.result->vp ? *state.result->vp : core::vp_tally(state);
    // Step 5: the roles are decided once the roll-off's stage is over (a scenario with a map has them from the start).
    const bool roles_known = state.attacker.has_value() &&
                             !(m.pack && (state.flow.stage == core::Stage::NotStarted ||
                                          state.flow.stage == core::Stage::DetermineRoles));
    const bool with_secondaries = core::has_secondaries(state);
    // Step 6: secret until both have chosen.
    const bool both_chosen = with_secondaries &&
                             core::secondary_hand(state, Side::A)->mode != core::SecondaryMode::Undecided &&
                             core::secondary_hand(state, Side::B)->mode != core::SecondaryMode::Undecided;
    for (const Side side : {Side::A, Side::B}) {
        const std::size_t si = core::side_index(side);
        SideMissionView& s = v.sides[si];
        s.side = side;
        s.title = side_label(side) + " (" + state.side(side).name + ")";
        if (m.pack) s.disposition = std::string(core::force_disposition_title(m.pack->dispositions[si]));
        if (roles_known) s.role = *state.attacker == side ? "Attacker" : "Defender";
        s.cp = state.command_points[si];
        const core::SecondaryHand* hand = with_secondaries ? core::secondary_hand(state, side) : nullptr;
        if (hand != nullptr) {
            if (hand->mode == core::SecondaryMode::Undecided) {
                s.secondary_mode = "Choosing...";
            } else if (!both_chosen) {
                s.secondary_mode = "Chosen (secret until both players have chosen)";
                s.secondary_hidden = true;
            } else {
                s.secondary_mode = hand->mode == core::SecondaryMode::Fixed ? "Fixed" : "Tactical";
                s.deck_left = hand->deck.size();
                s.swap_used = hand->swap_used;
            }
        }
        for (std::size_t i = 0; i < m.cards.size(); ++i) {
            const core::ScoringCard& c = m.cards[i];
            if (c.side != side) continue;
            CardVpView cv = card_view(state, i, hand);
            if (cv.primary) {
                s.primary_vp += cv.total;
                s.primaries.push_back(std::move(cv));
            } else {
                s.secondary_vp += cv.total;
                if (!s.secondary_hidden) s.secondaries.push_back(std::move(cv));
            }
        }
        std::stable_partition(s.secondaries.begin(), s.secondaries.end(), [](const CardVpView& c) { return c.active; });
        s.total_vp = tally.total[si];
        s.other_vp = s.total_vp - s.primary_vp - s.secondary_vp;
    }
    if (m.vp_caps.primary.battle || m.vp_caps.primary.round) v.caps.push_back(cap_text("Primary missions", m.vp_caps.primary));
    if (m.vp_caps.secondary.battle || m.vp_caps.secondary.round) {
        v.caps.push_back(cap_text("Secondary missions", m.vp_caps.secondary));
    }
    if (m.vp_caps.fixed_card) v.caps.push_back("Each Fixed secondary card: up to " + std::to_string(*m.vp_caps.fixed_card) + " VP");
    return v;
}

std::vector<CardForecast> card_forecasts(const core::GameState& state) {
    std::vector<CardForecast> out;
    if (!state.mission || state.mission->cards.empty() || state.result) return out;
    const int round = state.flow.battle_round;
    if (round < 1 || round > state.battle_rounds) return out;
    const std::vector<core::ScoringPoint> points = core::scorings_after_turn(state, core::turn_side(state), round);
    if (points.empty()) return out;
    // One scratch copy: each card is forecast alone, with every other card set aside (forecast_vp sums active cards).
    core::GameState scratch = state;
    std::vector<core::ScoringCard>& cards = scratch.mission->cards;
    for (core::ScoringCard& c : cards) c.active = false;
    // forecast_vp also counts D-084's house card (objectives with VP of their own), which is no card's: what each side
    // scores with no card active is taken off, so a card's forecast is its own.
    const std::array<int, 2> house{core::forecast_vp(scratch, core::Side::A, points),
                                   core::forecast_vp(scratch, core::Side::B, points)};
    for (std::size_t i = 0; i < cards.size(); ++i) {
        if (!state.mission->cards[i].active) continue;
        cards[i].active = true;
        const core::Side side = cards[i].side;
        out.push_back(CardForecast{i, core::forecast_vp(scratch, side, points) - house[core::side_index(side)]});
        cards[i].active = false;
    }
    return out;
}

std::vector<MissionMark> mission_marks(const core::GameState& state) {
    std::vector<MissionMark> out;
    const core::MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    for (const core::SubjectKind kind : {core::SubjectKind::Objective, core::SubjectKind::TerrainArea, core::SubjectKind::Unit}) {
        // Markers: one mark per subject and owner, counted (the subjects in the order their first marker was placed).
        for (const core::OperationMarker& om : ms->markers) {
            if (om.place.kind != kind) continue;
            const auto same = [&om](const MissionMark& mk) {
                return mk.marker && mk.subject == om.place && mk.owner == om.owner;
            };
            if (const auto it = std::find_if(out.begin(), out.end(), same); it != out.end()) {
                ++it->count;
                it->text = std::to_string(it->count) + " markers";
                continue;
            }
            const std::optional<core::Position> at = subject_point(state, om.place);
            if (!at) continue;
            out.push_back(MissionMark{om.place, *at, om.owner, true, 1, "marker"});
        }
        for (const core::MissionTag& t : ms->tags) {
            if (t.subject.kind != kind) continue;
            const std::optional<core::Position> at = subject_point(state, t.subject);
            if (!at) continue;
            out.push_back(MissionMark{t.subject, *at, t.owner, false, 1, tag_label(t.name)});
        }
    }
    return out;
}

std::vector<std::string> unit_tag_lines(const core::GameState& state, core::UnitId unit) {
    std::vector<std::string> out;
    const core::MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    for (const core::MissionTag& t : ms->tags) {
        if (t.subject != core::unit_subject(unit)) continue;
        std::string s = tag_label(t.name) + " (" + side_label(t.owner) + "'s card" + lifetime_text(t);
        if (t.about) s += "; about " + core::subject_label(state, *t.about);
        out.push_back(s + ")");
    }
    return out;
}

std::vector<std::string> subject_mark_lines(const core::GameState& state, const core::MissionSubject& subject) {
    std::vector<std::string> out;
    const core::MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    for (const Side side : {Side::A, Side::B}) {
        const auto n = std::count_if(ms->markers.begin(), ms->markers.end(), [&](const core::OperationMarker& om) {
            return om.place == subject && om.owner == side;
        });
        if (n == 1) out.push_back(side_label(side) + "'s operation marker");
        if (n > 1) out.push_back(std::to_string(n) + " of " + side_label(side) + "'s operation markers");
    }
    for (const core::MissionTag& t : ms->tags) {
        if (t.subject != subject) continue;
        std::string s = tag_label(t.name) + " by " + side_label(t.owner) + lifetime_text(t);
        if (t.about) {
            const std::string about = t.about->kind == core::SubjectKind::Unit
                                          ? unit_display_name(state, core::UnitId{t.about->index})
                                          : core::subject_label(state, *t.about);
            s += " (" + about + ")";
        }
        out.push_back(std::move(s));
    }
    return out;
}

std::vector<std::string> mission_tooltip(const core::GameState& state, const core::Position& p) {
    std::vector<std::string> out;
    if (mission_state(state) == nullptr) return out;
    const core::oval_detail::Vec v = core::oval_detail::to_vec(p);
    const auto add = [&](const core::MissionSubject& s) {
        for (const std::string& line : subject_mark_lines(state, s)) out.push_back(core::subject_label(state, s) + ": " + line);
    };
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        const core::ObjectiveArea& a = state.mission->objectives[i];
        const bool in = a.shape ? core::point_shape_signed_distance(v, *a.shape) <= 0.0
                                : (p.x - a.centre.x) * (p.x - a.centre.x) + (p.y - a.centre.y) * (p.y - a.centre.y) <=
                                      a.diameter_mm * a.diameter_mm * 0.25f;
        if (in) add(core::objective_subject(i));
    }
    for (std::size_t i = 0; i < state.terrain.size(); ++i) {
        if (core::point_shape_signed_distance(v, state.terrain[i].shape) <= 0.0) add(core::area_subject(i));
    }
    return out;
}

CentreMarks centre_marks(const core::GameState& state) {
    CentreMarks out;
    out.centre = core::battlefield_centre(state);
    if (!state.mission) return out;
    const auto add = [&out](float inches) {
        if (inches <= 0.0f) return;
        const float mm = inches * core::MM_PER_INCH;
        if (std::find(out.radii_mm.begin(), out.radii_mm.end(), mm) == out.radii_mm.end()) out.radii_mm.push_back(mm);
    };
    const auto count = [&add](const core::ScoringCount& c) {
        add(c.within_centre_in);
        add(c.not_within_centre_in);
    };
    for (const core::ScoringCard& card : state.mission->cards) {
        if (!card.active) continue;
        for (const core::ScoringBlock& block : card.blocks) {
            for (const core::ScoringRow& row : block.rows) {
                count(row.test.count);
                if (row.test.more_than) count(*row.test.more_than);
                for (const core::ScoringTest& t : row.also) {
                    count(t.count);
                    if (t.more_than) count(*t.more_than);
                }
            }
        }
    }
    std::sort(out.radii_mm.begin(), out.radii_mm.end());
    return out;
}

}  // namespace wh40k::client
