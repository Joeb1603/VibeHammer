#include "move_card.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <iterator>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/path.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "dice_cards.hpp"
#include "mission_view.hpp"
#include "move_plan.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

std::string inches(float mm) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(mm / core::MM_PER_INCH));
    std::string s = buf;
    if (s.size() > 2 && s.compare(s.size() - 2, 2, ".0") == 0) s.resize(s.size() - 2);
    return s + "\"";
}

std::string heading_of(const core::MoveInProgress& mv) {
    switch (mv.type) {
        case core::MoveType::Normal: return "MOVING";
        case core::MoveType::Advance: return "ADVANCING";
        case core::MoveType::FallBack: return "FALLING BACK";
        case core::MoveType::Charge: return "CHARGE MOVE";
        case core::MoveType::PileIn: return "PILE IN";
        case core::MoveType::Consolidation: return "CONSOLIDATE";
        case core::MoveType::Scout: return "SCOUT MOVE";
        case core::MoveType::Surge: return "SURGE MOVE";
        default: return "MOVING";
    }
}

std::string names_of(const core::GameState& state, const std::vector<core::UnitId>& units) {
    std::string s;
    for (std::size_t i = 0; i < units.size(); ++i) {
        s += (i == 0 ? "" : i + 1 == units.size() ? " and " : ", ") + unit_display_name(state, units[i]);
    }
    return s;
}

// What the move's own rules ask of where it ends (09.05-09.07, 11.04, 12.03, 12.08, 21.02, 24.32), in a few words.
std::string ending_text(const core::GameState& state, const core::MoveInProgress& mv) {
    switch (mv.type) {
        case core::MoveType::Charge:
            return "In combat with " + names_of(state, mv.targets) + ", and with no unit you didn't charge";
        case core::MoveType::PileIn: return "In combat, and still with every unit it was in combat with";
        case core::MoveType::Consolidation: return "Ends where this consolidation has to";
        case core::MoveType::Scout: return "More than 8\" from every enemy unit";
        case core::MoveType::Surge: return "In combat with no unit but the one it surges at";
        default: return "Not ending in combat range of an enemy";
    }
}

bool starts_with(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

// A reason against moving a model that is about where this kind of move lets it end (closer to a charge target, a pile-in
// target, a surge target: 11.04, 12.03, 12.08, 21.02, D-166, D-175), not about what is in its way.
bool about_the_end(const std::string& reason) {
    constexpr std::array<const char*, 6> kRules{"11.04", "12.03", "12.08", "21.02", "D-166", "D-175"};
    return std::any_of(kRules.begin(), kRules.end(), [&](const char* rule) { return starts_with(reason, rule); });
}

// The VP `side`'s active cards would score were the turn to end now (core's forecast, D-136), on a copy whose
// objectives are controlled by who stands on them now: the state's own control is only checked as a phase ends
// (14.02), so without this a move onto or off an objective would change nothing.
int forecast_of(core::GameState state, core::Side side) {
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        const std::array<int, 2> levels = core::level_of_control(state, state.mission->objectives[i]);
        core::ObjectiveArea& area = state.mission->objectives[i];
        const core::ControlOutcome next = core::determine_control(area, levels, true);
        area.controller = next.controller;
        area.secured_by = next.secured_by;
    }
    // Every card together, so the caps they share (Mission::vp_caps) are applied once, not to each card alone.
    const std::vector<core::ScoringPoint> points =
        core::scorings_after_turn(state, core::turn_side(state), state.flow.battle_round);
    return core::forecast_vp(state, side, points);
}

// `state` with the models at `to` (and `facings`), as if they had just been moved there in a straight line.
core::GameState with_models_at(core::GameState state, const PositionOverrides& to, const FacingOverrides& facings) {
    core::MoveInProgress& mv = *state.flow.move;
    core::Unit* unit = state.find_unit(mv.unit);
    for (core::Model& m : unit->models) {
        const auto there = std::find_if(to.begin(), to.end(), [&](const auto& x) { return x.first == m.id; });
        if (there == to.end()) continue;
        const auto turned = std::find_if(facings.begin(), facings.end(), [&](const auto& x) { return x.first == m.id; });
        auto path = std::find_if(mv.paths.begin(), mv.paths.end(), [&](const core::ModelPath& p) { return p.model == m.id; });
        if (path == mv.paths.end()) {
            mv.paths.push_back(core::ModelPath{m.id, {m.position}});
            path = std::prev(mv.paths.end());
        }
        path->points.push_back(there->second);
        path->facings.clear();  // the card reads how far a model has gone, not how it turned
        m.position = there->second;
        if (turned != facings.end()) m.facing_deg = turned->second;
    }
    return state;
}

// The card of `state`. `limits`: the state core judges the distances in: the one before the drop, for M can depend on
// where the unit stands (an aura, 22.01). While dragging, `refused`: core's reasons against the way a dragged model would
// go there; `over`: a dragged model would go further than it can.
std::optional<MoveCard> card_of(const core::GameState& state, const core::GameState& limits,
                                const std::vector<std::string>& refused, bool over);

}  // namespace

std::optional<MoveCard> move_card(const core::GameState& state, const PositionOverrides& to, const FacingOverrides& facings) {
    if (to.empty()) return card_of(state, state, {}, false);
    if (!state.pending || !state.flow.move || state.find_unit(state.flow.move->unit) == nullptr) return std::nullopt;
    const bool over = std::any_of(to.begin(), to.end(), [&](const auto& x) {
        const std::optional<Ruler> r = ruler(state, x.first, x.second);
        return r && r->over;
    });
    // One model dragged: core may refuse the way there (through a model or a wall, 03.01), not only the place.
    std::vector<std::string> refused;
    if (to.size() == 1) {
        const auto& [model, place] = to.front();
        const core::Model* m = core::find_model(state, model);
        const float facing = !facings.empty() ? facings.front().second : m != nullptr ? m->facing_deg : 0.0f;
        // The side the decision waits for, not 01.03's active one: a scout move of the second player's (24.32).
        core::ValidationResult ok =
            core::validate_action(state, state.pending->side, turned_drop(state, model, place, facing).action);
        if (!ok.ok() && !over) refused = std::move(ok.reasons);
    }
    return card_of(with_models_at(state, to, facings), state, refused, over);
}

namespace {

std::optional<MoveCard> card_of(const core::GameState& state, const core::GameState& limits,
                                const std::vector<std::string>& refused, bool over) {
    if (!state.flow.move || !state.pending || !std::holds_alternative<core::decision::MoveModels>(state.pending->kind)) {
        return std::nullopt;
    }
    const core::MoveInProgress& mv = *state.flow.move;
    const core::Unit* unit = state.find_unit(mv.unit);
    if (unit == nullptr) return std::nullopt;

    MoveCard card;
    card.heading = heading_of(mv);
    card.unit = mv.unit;
    card.targets = mv.targets;
    card.started = !mv.paths.empty();
    card.problems = core::move_end_problems(state);

    // The furthest a model may go and the furthest one has gone. Models of different M are judged each by its own.
    std::optional<float> low;
    std::optional<float> high;
    float furthest = 0.0f;
    for (const core::Model& m : unit->models) {
        if (const std::optional<float> max = core::max_move_distance_mm(limits, m.id)) {
            low = low ? std::min(*low, *max) : *max;
            high = high ? std::max(*high, *max) : *max;
        }
    }
    for (const core::ModelPath& p : mv.paths) furthest = std::max(furthest, core::path_length(p.points));
    std::string limit;
    if (low && high) limit = core::more_than(*high, *low) ? inches(*low) + " to " + inches(*high) : inches(*high);
    card.line = std::to_string(unit->models.size()) + " of " + std::to_string(unit->starting_strength) + " models";
    if (mv.type == core::MoveType::Advance && unit->phase_flags.advance_roll) {
        card.line += " \u00b7 rolled " + std::to_string(*unit->phase_flags.advance_roll);
    } else if (mv.type == core::MoveType::Charge && unit->phase_flags.charge_roll) {
        card.line += " \u00b7 rolled " + std::to_string(*unit->phase_flags.charge_roll);
    }
    if (!limit.empty()) card.line += " \u00b7 up to " + limit;
    card.prompt = "Drag " + unit_display_name(state, mv.unit) + (limit.empty() ? "." : ": up to " + limit + ".");

    // Core's reasons sorted under the check each is about: the unit's coherency (03.03), a base on another base or in a
    // wall (03.01), and the rest: what this kind of move asks of its end.
    std::string coherency;
    std::string clear;
    std::string ending;
    for (const std::string& p : refused) {  // the way there, but for what each moved model's end has to be ("closer to ...")
        std::string& slot = about_the_end(p) ? ending : clear;
        if (slot.empty()) slot = sentence(plain_text(p));
    }
    for (const std::string& p : card.problems) {
        std::string& slot = starts_with(p, "03.03") ? coherency : starts_with(p, "03.01") ? clear : ending;
        if (slot.empty()) slot = sentence(plain_text(p));
    }
    const auto check = [&card](std::string text, std::string problem) {
        const CheckState s = !card.started ? CheckState::Open : problem.empty() ? CheckState::Good : CheckState::Bad;
        card.checks.push_back({s, std::move(text), s == CheckState::Bad ? std::move(problem) : std::string()});
    };
    if (!limit.empty()) {
        check("Every model within " + limit + (card.started ? " (furthest " + inches(furthest) + ")" : std::string()),
              over ? "Too far: it can't go there." : "");
    }
    check("The unit stays together (2\")", coherency);
    check("No model on another, or in a wall", clear);
    check(ending_text(state, mv), ending);

    // What the move is worth: this side's cards were the turn to end now, against the same with the unit back where it
    // started. Only in the unit's own turn: a reaction's move isn't planned for the end of this turn.
    if (card.started && card.problems.empty() && refused.empty() && !over && core::turn_side(state) == unit->side && state.mission &&
        !state.mission->cards.empty()) {
        core::GameState before = state;
        core::Unit* back = before.find_unit(mv.unit);
        for (core::Model& m : back->models) {
            for (const core::ModelStart& s : mv.starts) {
                if (s.model != m.id) continue;
                m.position = s.position;
                m.facing_deg = s.facing_deg;
            }
        }
        const int was = forecast_of(before, unit->side);
        const int now = forecast_of(state, unit->side);
        if (was != now) {
            card.checks.push_back({now > was ? CheckState::Points : CheckState::Bad,
                                   now > was ? "This move scores for you" : "This move costs you points",
                                   "End of your turn: " + std::to_string(was) + " \u2192 " + std::to_string(now) + " VP"});
        }
    }
    return card;
}

}  // namespace

}  // namespace wh40k::client
