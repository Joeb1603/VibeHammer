// M222 (D-252): Code Chivalric's Oath (KO1), additional Oaths (KO2) and expended Enhancements (KO3) in play.
//
// "At the end of the Read Mission Objectives step, you must determine your army's Oath for the coming battle. An Oath
// consists of two parts - one Deed and one Quality ... you can either select one Deed or you can randomly select one
// Deed by rolling a D6 ... The first time your selected Deed is completed your Oath is fulfilled and, until the end of
// the battle, your army becomes Honoured and you gain 2CP, or 3CP if you randomly selected your Deed and/or Quality."
//
// The game starts with Stage::ReadMissionObjectives while a record in play has the trigger mission_objectives; its
// rules run through the rule queue (D-150), Side A's first (own decision: no roll-off has decided anything yet), and the
// game then goes on as it would have started (start_mission_sequence). An oath step's player selects each part
// (ChooseRuleOption, "Roll one D6" its last option) or rolls a D6 for it against the parts' "d6" (KR1); its Oath is an
// entry of its definition's effect for the battle (ActiveRuleEffect::oath, its Quality the entry's option); its Deed is
// checked at the end of each turn and battle round (check_oaths), and its completion fulfils it once.

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core::detail {

namespace {

const RecordOathStep* running_oath(const GameState& state) {
    if (!state.flow.rule_running || !state.army_rules) return nullptr;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = state.army_rules->records.at(res.rule.record).effects.at(res.rule.effect);
    return res.step < e.steps.size() ? std::get_if<RecordOathStep>(&e.steps[res.step]) : nullptr;
}

void step_on(RuleResolution& res) {
    res.step += 1;
    res.started = false;
    res.owed.clear();
    res.oath_deed.reset();
    res.oath_quality.reset();
    res.oath_random = false;
    res.oath_rolling = false;
    res.oath_repeat = false;
}

// The unit a side's Oath D6 is shown for: its first unit wherever it is (own decision, as D-174's roll of options: a
// RollDice names a unit, and none is the roll's subject; before deployment every unit is still to be set up).
std::optional<UnitId> oath_roll_unit(const GameState& state, Side side) {
    std::optional<UnitId> first;
    const auto see = [&](const Unit& u) {
        if (u.side == side && (!first || u.id.v < first->v)) first = u.id;
    };
    for (const std::vector<Unit>* list : {&state.units, &state.undeployed, &state.reserves}) {
        for (const Unit& u : *list) see(u);
    }
    for (const EmbarkedUnit& e : state.embarked) see(e.unit);
    return first;
}

// The options of a choice its player can take: a Deed or Quality not picked before (KO2), the D6 while one is left;
// any model a Deed can select.
std::vector<std::uint32_t> legal_parts(const OathChoice& c) {
    std::vector<std::uint32_t> out;
    if (c.part == OathPart::Target) {
        for (std::uint32_t o = 0; o < c.options; ++o) out.push_back(o);
        return out;
    }
    const std::uint32_t parts = c.roll ? c.options - 1 : c.options;
    for (std::uint32_t o = 0; o < parts; ++o) {
        if (std::find(c.picked.begin(), c.picked.end(), o) == c.picked.end()) out.push_back(o);
    }
    if (c.roll && !out.empty()) out.push_back(parts);
    return out;
}

// The part a D6 result selects (KR1: "1 or 2").
template <typename Part>
std::uint32_t part_rolled(const std::vector<Part>& parts, int face) {
    for (std::uint32_t k = 0; k < parts.size(); ++k) {
        if (std::find(parts[k].d6.begin(), parts[k].d6.end(), face) != parts[k].d6.end()) return k;
    }
    return 0;  // checked at load: the parts' results are 1-6, each once
}

ActiveRuleEffect* entry_at(GameState& state, const ActiveRuleEffect* x) {
    for (ActiveRuleEffect& e : state.rule_effects) {
        if (&e == x) return &e;
    }
    return nullptr;
}

void select_target(GameState& state, const ActiveRuleEffect* awaiting, const OathTarget& t, Events& events) {
    ActiveRuleEffect* x = entry_at(state, awaiting);
    if (x == nullptr) return;
    x->oath->target = t.unit;
    x->oath->target_model = t.model;
    events.push_back(event::OathTargetSelected{record_name(state, x->record), x->side, t.unit, t.model});
}

// The Oath its step determined: an entry of its definition's effect for the battle, its Quality the option.
void make_oath(GameState& state, const RuleResolution& res, const RecordOathStep& os, Events& events) {
    const Side side = res.rule.side;
    std::uint32_t record = res.rule.record;
    std::uint32_t effect = res.rule.effect;
    const RecordOathStep* def = &os;
    if (os.deeds.empty()) {
        const std::optional<OathRef> d = oath_definition(state, side);
        if (!d) return;
        record = d->record;
        effect = d->effect;
        def = d->step;
    }
    const std::vector<const ActiveRuleEffect*> oaths = side_oaths(state, side);
    OathState o;
    o.deed = *res.oath_deed;
    o.random = res.oath_random;
    o.additional = os.additional;
    o.cp = os.additional ? os.cp : (res.oath_random ? def->cp_random : def->cp);
    o.tally = oaths.empty() ? 0 : oaths.back()->oath->tally;  // this battle round's so far (Reap a Great Tally)
    ActiveRuleEffect x;
    x.record = record;
    x.effect = effect;
    x.side = side;
    x.option = res.oath_quality;
    x.until = RuleLifetime::Battle;
    x.oath = o;
    state.rule_effects.push_back(std::move(x));
    events.push_back(event::OathDetermined{record_name(state, res.rule.record), side, def->deeds.at(o.deed).name,
                                           def->qualities.at(*res.oath_quality).name, o.random, o.additional});
}

// A Deed's selected model is destroyed: its unit is nowhere, or no longer has it (app: Destroyed).
bool target_destroyed(const GameState& state, const OathState& o) {
    if (!o.target || !o.target_model) return false;
    const Unit* u = find_unit_anywhere(state, *o.target);
    return u == nullptr || find_model(*u, *o.target_model) == nullptr;
}

// "If you control more objective markers than your opponent" (14.02: as control stands at the end of the turn).
bool controls_more(const GameState& state, Side side) {
    if (!state.mission) return false;
    int mine = 0;
    int theirs = 0;
    for (const ObjectiveArea& a : state.mission->objectives) {
        if (a.controller == side) ++mine;
        if (a.controller == opponent(side)) ++theirs;
    }
    return mine > theirs;
}

void fulfil(GameState& state, std::size_t index, const RecordOathStep& def, Events& events) {
    ActiveRuleEffect& x = state.rule_effects[index];
    x.oath->fulfilled = true;
    const Side side = x.side;
    const int cp = x.oath->cp;
    const std::string rule = record_name(state, x.record);
    const std::string deed = def.deeds.at(x.oath->deed).name;
    // KO3 (Valour's Reward): "Each time you fulfil your Oath, each expended Enhancement is no longer expended."
    std::erase_if(state.rule_uses,
                  [side](const RuleUse& u) { return u.side == side && u.limit == RuleLimit::UntilRefreshed; });
    events.push_back(event::OathFulfilled{rule, side, deed, cp});
    // "an exemption to the Core Rules that limit the maximum number of CP you can gain per battle round to 1": a
    // record's CP have no such cap (D-150).
    gain_rule_cp(state, side, cp, events);
}

}  // namespace

void start_mission_sequence(GameState& state, DiceSource& dice, Events& events) {
    if (trigger_in_play(state, RecordTrigger::MissionObjectives)) {
        enter_stage(state, Stage::ReadMissionObjectives, dice, events);
        return;
    }
    after_mission_objectives(state, dice, events);
}

void after_mission_objectives(GameState& state, DiceSource& dice, Events& events) {
    if (is_mission_pack(state)) {
        // M126 (D-128): the Companion's mission sequence: the Attacker and Defender first (step 5), then deployment.
        enter_stage(state, Stage::DetermineRoles, dice, events);
    } else if (!state.undeployed.empty()) {
        // D-081 (amends D-003): units to set up by hand first; battle round 1 starts after the last one.
        enter_stage(state, Stage::Deploy, dice, events);
    } else {
        // D-003: straight into round 1; M106 (D-108): first the Resolve Pre-battle Abilities step if a unit can scout.
        // M150 (D-152): first the Redeploy stage, with a rule that triggers "after both players have deployed".
        after_deployment(state, dice, events);
    }
}

void queue_mission_objectives_rules(GameState& state) {
    Trigger t;
    t.kind = RecordTrigger::MissionObjectives;
    const std::vector<TriggeredRule> found = triggered_rules(state, t);
    for (const Side side : {Side::A, Side::B}) {
        for (const TriggeredRule& r : found) {
            if (r.side == side) state.flow.rule_queue.push_back(QueuedRule{std::nullopt, r});
        }
    }
}

bool oath_step_running(const GameState& state) { return running_oath(state) != nullptr; }

bool oath_roll_running(const GameState& state) {
    return running_oath(state) != nullptr && state.flow.rule_running->oath_rolling;
}

std::optional<PendingDecision> oath_decision(const GameState& state) {
    if (running_oath(state) == nullptr) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    if (res.oath_rolling) {
        // Its D6 (its player's, D-095).
        const std::optional<UnitId> u = oath_roll_unit(state, res.rule.side);
        if (!u) return std::nullopt;
        return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, *u}};
    }
    const std::optional<OathChoice> c = running_oath_choice(state);
    if (!c || legal_parts(*c).size() < 2) return std::nullopt;  // one left: progress takes it
    return PendingDecision{res.rule.side,
                           decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit, c->options}};
}

bool oath_progress(GameState& state, Events& events) {
    const RecordOathStep* os = running_oath(state);
    if (os == nullptr) return false;
    RuleResolution& res = *state.flow.rule_running;
    if (res.oath_rolling) {  // no unit to roll for (none in the army): nothing is determined
        step_on(res);
        return true;
    }
    const std::optional<OathChoice> c = running_oath_choice(state);
    if (!os->target && (!res.oath_deed || !res.oath_quality)) {
        const std::vector<std::uint32_t> legal = c ? legal_parts(*c) : std::vector<std::uint32_t>{};
        if (legal.size() == 1) {
            choose_oath_option(state, res.rule.side, legal.front(), events);
            return true;
        }
        step_on(res);  // no Oath to determine (KO2: none due, or every part picked)
        return true;
    }
    if (!os->target && !res.started) {
        make_oath(state, res, *os, events);
        res.started = true;
        return true;
    }
    if (c && c->part == OathPart::Target && c->targets.size() == 1) {
        select_target(state, oath_awaiting_target(state, res.rule.side), c->targets.front(), events);
        return true;
    }
    step_on(res);  // every Deed that selects has its model (or none to select)
    return true;
}

void roll_oath(GameState& state, DiceSource& dice, Events& events) {
    RuleResolution& res = *state.flow.rule_running;
    const std::optional<OathChoice> before = [&]() {
        res.oath_rolling = false;  // read the part the D6 is for
        std::optional<OathChoice> c = running_oath_choice(state);
        res.oath_rolling = true;
        return c;
    }();
    const int face = dice.roll_d6();
    events.push_back(event::RuleDiceRolled{record_name(state, res.rule.record), res.rule.side, std::nullopt, {face}, face,
                                           0, false});
    res.oath_rolling = false;
    if (!before) return;
    const bool deed = before->part == OathPart::Deed;
    const std::uint32_t k =
        deed ? part_rolled(before->definition->deeds, face) : part_rolled(before->definition->qualities, face);
    if (std::find(before->picked.begin(), before->picked.end(), k) != before->picked.end()) {
        // KO2: "roll any result that you have already selected, select a Deed or Quality you have not already selected
        // instead".
        res.oath_repeat = true;
        return;
    }
    res.oath_repeat = false;
    if (deed) {
        res.oath_deed = k;
    } else {
        res.oath_quality = k;
    }
}

void describe_oath_roll(RollDiceInfo& info) {
    info.dice = 1;
    info.expression = "D6";
}

std::vector<GameAction> oath_legal_options(const GameState& state) {
    std::vector<GameAction> out;
    const std::optional<OathChoice> c = running_oath_choice(state);
    if (!c) return out;
    for (const std::uint32_t o : legal_parts(*c)) out.push_back(action::ChooseRuleOption{o});
    return out;
}

ValidationResult validate_oath_option(const GameState& state, std::uint32_t option) {
    const std::optional<OathChoice> c = running_oath_choice(state);
    const std::string name = record_name(state, state.flow.rule_running->rule.record);
    if (!c || option >= c->options) {
        return ValidationResult::failure("D-252: " + name + " has " + std::to_string(c ? c->options : 0) +
                                         " options here, not option " + std::to_string(option));
    }
    const std::vector<std::uint32_t> legal = legal_parts(*c);
    if (std::find(legal.begin(), legal.end(), option) == legal.end()) {
        return ValidationResult::failure("D-252: " + name + " cannot select " +
                                         (c->part == OathPart::Deed ? "a Deed" : "a Quality") +
                                         " already selected for an earlier Oath (Heroes of Legend)");
    }
    return ValidationResult::success();
}

void choose_oath_option(GameState& state, Side side, std::uint32_t option, Events& events) {
    RuleResolution& res = *state.flow.rule_running;
    const std::optional<OathChoice> c = running_oath_choice(state);
    if (!c) return;
    events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, option,
                                             rule_option_label(state, res.rule.record, res.rule.effect, option)});
    if (c->part == OathPart::Target) {
        if (option < c->targets.size()) {
            select_target(state, oath_awaiting_target(state, res.rule.side), c->targets[option], events);
        }
        return;
    }
    const std::uint32_t parts = c->roll ? c->options - 1 : c->options;
    if (option == parts) {  // "randomly select one ... by rolling a D6"
        res.oath_rolling = true;
        res.oath_random = true;
        return;
    }
    res.oath_repeat = false;
    if (c->part == OathPart::Deed) {
        res.oath_deed = option;
    } else {
        res.oath_quality = option;
    }
}

void check_oaths(GameState& state, bool end_of_battle_round, Events& events) {
    if (state.rule_effects.empty() || !state.army_rules) return;
    const Side turn = turn_side(state);
    for (std::size_t i = 0; i < state.rule_effects.size(); ++i) {
        const ActiveRuleEffect& x = state.rule_effects[i];
        if (!x.oath || x.oath->fulfilled) continue;
        const RecordOathStep* def = oath_step_of(state, x);
        if (def == nullptr || x.oath->deed >= def->deeds.size()) continue;
        bool completed = false;
        switch (def->deeds[x.oath->deed].completed) {
            case RecordDeedCompleted::SelectedDestroyed:  // "completed at the end of a turn if that CHARACTER is destroyed"
                completed = !end_of_battle_round && target_destroyed(state, *x.oath);
                break;
            case RecordDeedCompleted::MoreObjectives:  // "at the end of your opponent's turn if you control more ..."
                completed = !end_of_battle_round && turn == opponent(x.side) && controls_more(state, x.side);
                break;
            case RecordDeedCompleted::GreatTally:  // "at the end of the battle round if ... greater than the round number"
                completed = end_of_battle_round && x.oath->tally > state.flow.battle_round;
                break;
        }
        if (completed) fulfil(state, i, *def, events);
    }
}

void count_oath_tally(GameState& state, Side destroyed) {
    for (ActiveRuleEffect& x : state.rule_effects) {
        if (x.oath && x.side != destroyed) ++x.oath->tally;
    }
}

void reset_oath_tallies(GameState& state) {
    for (ActiveRuleEffect& x : state.rule_effects) {
        if (x.oath) x.oath->tally = 0;
    }
}

}  // namespace wh40k::core::detail
