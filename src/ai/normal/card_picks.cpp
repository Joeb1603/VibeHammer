#include "normal/card_picks.hpp"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <string>
#include <variant>

#include "analysis/threat.hpp"
#include "core/dice/dice.hpp"
#include "core/geometry/pose.hpp"
#include "core/rules/card_rules.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission_queries.hpp"
#include "normal/mission_values.hpp"
#include "normal/objectives.hpp"
#include "simulator.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {
namespace {

// The VP the card's player would score at the better of the two horizons after `state`.
int horizon_vp(const core::GameState& state, core::Side owner) {
    const ForecastPoints p = forecast_points(state);
    return std::max(core::forecast_vp(state, owner, p.now), core::forecast_vp(state, owner, p.next));
}

float zone_gap_mm(const core::GameState& state, const core::Unit& unit, core::Side zone_side) {
    const core::RegionRef zone = core::zone_of(state, zone_side);
    float best = std::numeric_limits<float>::max();
    for (const core::Model& m : unit.models) {
        best = std::min(best, core::pose_distance(zone, core::BasePose{m.position, m.base, m.facing_deg}));
    }
    return best;
}

}  // namespace

std::optional<PolicyResult> decide_card_items(const core::GameState& state, core::Side side,
                                              const std::vector<core::GameAction>& legal, std::uint64_t seed,
                                              const core::GameState* records) {
    const auto* d = std::get_if<core::decision::SelectCardItems>(&state.pending->kind);
    if (d == nullptr || !state.mission || d->card >= state.mission->cards.size()) return std::nullopt;
    const std::optional<core::CardSelection> sel =
        core::card_selection(state, core::SelectionDue{d->card, d->rule, d->unit, d->objective});
    if (!sel) return std::nullopt;
    const core::ScoringCard& card = state.mission->cards[d->card];
    const core::Side owner = card.side;
    const double sign = owner == side ? 1.0 : -1.0;
    const std::string* rule_tag = d->rule < card.rules.size() ? &card.rules[d->rule].tag : nullptr;

    // The tie-break of one answer: lower is better.
    const auto tie = [&](const core::action::SelectCardItems& a) -> double {
        if (sel->kind != core::ItemKind::Unit) return 0.0;
        if (d->objective && *d->objective < state.mission->objectives.size()) {
            const core::ObjectiveArea& area = state.mission->objectives[*d->objective];
            if (a.items.empty()) return 0.0;
            // The units already named for another objective this turn by this rule's tag (a unit stands within range
            // of one objective at a time): after the units not yet named, still ahead of none.
            std::vector<core::MissionSubject> named;
            if (rule_tag != nullptr && !rule_tag->empty()) {
                for (const core::MissionTag* t : core::tags_named(state, *rule_tag, owner, core::SubjectKind::Objective,
                                                                  true)) {
                    if (t->about && t->subject != core::objective_subject(*d->objective)) named.push_back(*t->about);
                }
            }
            double sum = 0.0;
            for (const std::uint32_t item : a.items) {
                const core::Unit* u = state.find_unit(core::UnitId{item});
                if (u == nullptr || u->models.empty()) return 1e9;
                const float gap = area_gap_mm(*u, area);
                // M154 (D-156): M with the records' modifiers when they are in play.
                const analysis::ThreatRanges th = analysis::threat_ranges(*u, records);
                const float reach = th.move_mm > 0.0f ? th.move_mm + 3.5f * core::MM_PER_INCH : 0.0f;
                const bool taken = std::find(named.begin(), named.end(), core::unit_subject(u->id)) != named.end();
                // Beyond its reach: worse than selecting none (0).
                sum += core::within(gap, reach) ? static_cast<double>(gap) - (taken ? 5e5 : 1e6)
                                                : 1.0 + static_cast<double>(gap) * 1e-6;
            }
            return sum;
        }
        if (owner != side) return 0.0;
        double sum = 0.0;
        for (const std::uint32_t item : a.items) {
            const core::Unit* u = state.find_unit(core::UnitId{item});
            if (u == nullptr || u->models.empty() || u->side != side) return 0.0;
            sum += static_cast<double>(zone_gap_mm(state, *u, core::opponent(side)));
        }
        return sum;
    };

    std::optional<core::action::SelectCardItems> best;
    double best_value = -std::numeric_limits<double>::max();
    double best_tie = std::numeric_limits<double>::max();
    Simulator sim(state, seed);
    for (const core::GameAction& g : legal) {
        const auto* a = std::get_if<core::action::SelectCardItems>(&g);
        if (a == nullptr || core::is_template(g)) continue;
        sim.reset(state, seed);
        core::DiceState answer_dice{seed, 0};
        core::SeededDice dice(answer_dice);
        if (!sim.step_paced(side, g, dice).ok()) continue;
        const double value = sign * static_cast<double>(horizon_vp(sim.state(), owner));
        const double t = tie(*a);
        if (!best || value > best_value + 1e-9 || (!(value < best_value - 1e-9) && t < best_tie - 1e-6)) {
            best = *a;
            best_value = value;
            best_tie = t;
        }
    }
    if (!best) return std::nullopt;
    std::string items;
    for (const std::uint32_t item : best->items) {
        items += items.empty() ? "" : ", ";
        items += sel->kind == core::ItemKind::Unit ? client::unit_display_name(state, core::UnitId{item})
                                                   : std::to_string(item);
    }
    if (items.empty()) items = "nothing";
    char buf[64];
    std::snprintf(buf, sizeof buf, " (forecast %+d VP for %s; D-182)", static_cast<int>(sign * best_value),
                  owner == side ? "us" : "them");
    std::string what = card.name + ": select " + items;
    if (d->objective && *d->objective < state.mission->objectives.size()) {
        what += " for " + state.mission->objectives[*d->objective].name;
    }
    return PolicyResult{*best, what + buf, {}};
}

std::optional<PolicyResult> decide_secondary_discard(const core::GameState& state, core::Side side,
                                                    const std::vector<core::GameAction>& legal) {
    if (!state.pending || !state.mission || !state.mission->secondaries) return std::nullopt;
    const auto* d = std::get_if<core::decision::ResolveSecondary>(&state.pending->kind);
    if (d == nullptr || d->step != core::SecondaryStep::Discard) return std::nullopt;
    if (state.mission->secondaries->hands[core::side_index(side)].discard_cp_gained) return std::nullopt;
    // Each horizon on its own: a card that scores only after the next turn still adds VP there even when another card
    // scores more after this one (the better of the two would hide it).
    // The side's own next turn too: a card scored at the end of its player's turn (the turn's Achieve step is already
    // past) is due again only there.
    const ForecastPoints points = forecast_points(state);
    const std::vector<core::ScoringPoint> own_next = core::scorings_after_turn(state, side, state.flow.battle_round + 1);
    const int now_all = core::forecast_vp(state, side, points.now);
    const int next_all = core::forecast_vp(state, side, points.next);
    const int own_all = core::forecast_vp(state, side, own_next);
    for (std::size_t i = 0; i < state.mission->cards.size(); ++i) {
        const core::ScoringCard& card = state.mission->cards[i];
        if (!card.active || card.side != side || card.kind != core::CardKind::Secondary) continue;
        const core::action::ResolveSecondary answer{core::SecondaryStep::Discard, card.name};
        if (std::find(legal.begin(), legal.end(), core::GameAction{answer}) == legal.end()) continue;
        core::GameState without = state;
        without.mission->cards[i].active = false;
        if (core::forecast_vp(without, side, points.now) < now_all ||
            core::forecast_vp(without, side, points.next) < next_all ||
            core::forecast_vp(without, side, own_next) < own_all) {
            continue;  // it scores: kept
        }
        return PolicyResult{answer,
                            "Discard " + card.name +
                                " for 1CP: it scores nothing now, next turn or at our next turn's end, the oldest such (D-293)",
                            {}};
    }
    return std::nullopt;
}

}  // namespace wh40k::ai::normal
