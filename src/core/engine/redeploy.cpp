// M150 (D-152): app 03.02.03 Redeploying Units and the Tournament Companion's step 9 Redeploy Units: "after both players
// have deployed their armies" (Stage::Redeploy, entered only while a side has a record that triggers then), each such
// rule is resolved, the Attacker's first (else the side taking the first turn); a record's "redeploy" step removes up to
// N units of its filter from the battlefield, one at a time (decision::Redeploy), each deployed again with every normal
// rule (the DeployUnits decision, D-081's set-up checks: Infiltrators included), or set up in strategic reserves where
// the rule says so ("regardless of how many units are already in Strategic Reserves").

#include <algorithm>
#include <string>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/deployment.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core::detail {

namespace {

const RecordRedeploy* running_redeploy(const GameState& state) {
    if (!state.flow.rule_running || !state.army_rules) return nullptr;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = state.army_rules->records.at(res.rule.record).effects.at(res.rule.effect);
    if (res.step >= e.steps.size()) return nullptr;
    return std::get_if<RecordRedeploy>(&e.steps[res.step]);
}

bool carries_units(const GameState& state, UnitId id) {
    return std::any_of(state.embarked.begin(), state.embarked.end(),
                       [id](const EmbarkedUnit& e) { return e.transport == id; });
}

// Whether the record is attached to the unit (an enhancement's bearer's).
bool holds_rule(const GameState& state, std::uint32_t record, UnitId unit) {
    const auto& all = state.army_rules->attachments;
    return std::any_of(all.begin(), all.end(), [record, unit](const auto& a) { return a.record == record && a.unit == unit; });
}

// The units the rule can still redeploy: of its filter, on the battlefield, not yet redeployed by it, and (own decision)
// not carrying embarked units.
std::vector<UnitId> redeploy_candidates(const GameState& state, const RuleResolution& res, const RecordRedeploy& rd) {
    std::vector<UnitId> out;
    for (const Unit& u : state.units) {
        if (u.side != res.rule.side || is_destroyed(u)) continue;
        // M203 (D-233, CN5): "other" units; the rule is its army's (D-152), so (M208, D-238) other than a unit with it.
        if (rd.other && holds_rule(state, res.rule.record, u.id)) continue;
        if (std::find(res.redeployed.begin(), res.redeployed.end(), u.id) != res.redeployed.end()) continue;
        if (!record_unit_matches(state, rd.units, res.rule.side, u) || carries_units(state, u.id)) continue;
        out.push_back(u.id);
    }
    return out;
}

void insert_by_id(std::vector<Unit>& list, Unit unit) {
    const UnitId id = unit.id;
    const auto at = std::upper_bound(list.begin(), list.end(), id, [](UnitId value, const Unit& u) { return value < u.id; });
    list.insert(at, std::move(unit));
}

}  // namespace

void after_deployment(GameState& state, DiceSource& dice, Events& events) {
    if (trigger_in_play(state, RecordTrigger::Deployed)) {
        enter_stage(state, Stage::Redeploy, dice, events);
        return;
    }
    after_redeploy(state, dice, events);
}

void after_redeploy(GameState& state, DiceSource& dice, Events& events) {
    // M126 (D-128): in a mission-pack game step 10 Determine First Turn; else D-108's step, then battle round 1.
    if (is_mission_pack(state)) {
        enter_stage(state, Stage::DetermineFirstTurn, dice, events);
        return;
    }
    start_pre_battle_or_first_round(state, dice, events);
}

bool redeploy_running(const GameState& state) { return running_redeploy(state) != nullptr; }

std::optional<UnitId> redeploying_unit(const GameState& state) {
    if (running_redeploy(state) == nullptr) return std::nullopt;
    return state.flow.rule_running->redeploying;
}

void queue_deployed_rules(GameState& state) {
    Trigger t;
    t.kind = RecordTrigger::Deployed;
    const std::vector<TriggeredRule> found = triggered_rules(state, t);
    // The Companion's step 9: "Players alternate resolving any such rules, starting with the Attacker" (without one, the
    // side taking the first turn: own decision).
    const Side first = state.attacker.value_or(state.first_turn);
    for (const Side side : {first, opponent(first)}) {
        for (const TriggeredRule& r : found) {
            if (r.side == side) state.flow.rule_queue.push_back(QueuedRule{std::nullopt, r});
        }
    }
}

std::optional<PendingDecision> redeploy_decision(const GameState& state) {
    const RecordRedeploy* rd = running_redeploy(state);
    if (rd == nullptr) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    if (res.redeploying) {
        // Deployed again with every normal rule (D-081's DeployUnits decision, for that unit alone).
        if (find_undeployed(state, *res.redeploying) == nullptr) return std::nullopt;
        return PendingDecision{res.rule.side, decision::DeployUnits{}};
    }
    if (res.started) return std::nullopt;  // no more units
    if (rd->up_to_dice && !res.distance) {
        // M174 (D-187, CN3): "up to D3": its dice first (the rule's player's, D-095), shown for the rule's unit (an army
        // rule's: the first of its side's units, own decision).
        std::optional<UnitId> roller = res.rule.unit;
        for (const Unit& u : state.units) {
            if (!roller && u.side == res.rule.side) roller = u.id;
        }
        if (!roller) return std::nullopt;
        return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, *roller}};
    }
    const int left = (rd->up_to_dice ? *res.distance : rd->up_to) - static_cast<int>(res.redeployed.size());
    std::vector<UnitId> candidates = redeploy_candidates(state, res, *rd);
    if (left <= 0 || candidates.empty()) return std::nullopt;
    return PendingDecision{res.rule.side, decision::Redeploy{res.rule.record, std::move(candidates), left, rd->reserves}};
}

bool redeploy_progress(GameState& state) {
    if (running_redeploy(state) == nullptr) return false;
    RuleResolution& res = *state.flow.rule_running;
    if (res.redeploying) {
        // Set up again (or returned where it was): one more unit redeployed.
        res.redeployed.push_back(*res.redeploying);
        res.redeploying.reset();
        return true;
    }
    if (running_redeploy(state)->up_to_dice) res.distance.reset();  // M174 (D-187, CN3): its dice, read
    res.step += 1;  // stopped, or no unit left to redeploy
    res.started = false;
    return true;
}

std::vector<GameAction> legal_for(const GameState&, const decision::Redeploy& d) {
    std::vector<GameAction> out{action::Redeploy{std::nullopt, false}};  // "up to": no more units, listed first
    for (const UnitId u : d.candidates) out.push_back(action::Redeploy{u, false});
    if (d.reserves) {
        for (const UnitId u : d.candidates) out.push_back(action::Redeploy{u, true});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::Redeploy& a) {
    const auto& d = std::get<decision::Redeploy>(state.pending->kind);
    const std::string name = record_name(state, d.record);
    if (!a.unit) {
        if (a.reserves) return ValidationResult::failure("03.02.03 (D-152): select a unit to set up in strategic reserves");
        return ValidationResult::success();
    }
    if (std::find(d.candidates.begin(), d.candidates.end(), *a.unit) == d.candidates.end()) {
        return ValidationResult::failure("03.02.03 (D-152): " + unit_label(*a.unit) + " is not a unit " + name +
                                         " can redeploy (its units on the battlefield, each once)");
    }
    if (a.reserves && !d.reserves) {
        return ValidationResult::failure("03.02.03 (D-152): " + name + " does not set units up in strategic reserves");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::Redeploy& a, DiceSource&, Events& events) {
    RuleResolution& res = *state.flow.rule_running;
    if (!a.unit) {
        res.started = true;  // no more units
        return;
    }
    const auto it = std::find_if(state.units.begin(), state.units.end(), [&a](const Unit& u) { return u.id == *a.unit; });
    Unit unit = std::move(*it);
    state.units.erase(it);
    events.push_back(event::UnitRedeployed{unit.id, side, a.reserves, false});
    if (a.reserves) {
        // 20.01: set up in strategic reserves (the Companion's step 9: its points don't count towards their limit).
        unit.phase_flags = UnitPhaseFlags{};
        res.redeployed.push_back(unit.id);
        insert_by_id(state.reserves, std::move(unit));
        return;
    }
    // App 03.02.03: removed from the battlefield, then deployed again (its models keep their places until then).
    res.redeploying = unit.id;
    insert_by_id(state.undeployed, std::move(unit));
}

void return_redeployed_unit(GameState& state, Side side, UnitId unit, Events& events) {
    // Own decision (D-152): a redeployed unit with no legal place found goes back where it was (it was set up legally).
    (void)move_onto_battlefield(state, state.undeployed, unit);
    events.push_back(event::UnitRedeployed{unit, side, false, true});
}

}  // namespace wh40k::core::detail
