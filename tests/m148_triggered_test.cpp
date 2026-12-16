// M148 (D-150): triggered effects as record blocks: the triggers (the start or end of a battle round, turn or phase, the
// Command phase's 08.04 step, a unit selected to shoot or fight, a unit that has shot, a unit destroyed, an attack
// allocated to a model, another rule used), each optional use a window of its player's (D-096/D-097: declining first),
// mandatory rules queued in app 01.03.02's order, the steps (a Leadership or Battle-shock test, app 01.06.01 / 01.07.02;
// mortal wounds through 06.02's steps, psychic ones 22.03's; a selection with a name and a lifetime; a choice; a D6 for
// CP), persisting effects with one lifetime mechanism (app 01.02.02), once-per limits (app 01.03.01); the stock records
// Dark Pacts, Despoilers, Empyric Wellspring, Chance for Glory, Focus of Hatred, Warmaster's Gift, Eye of Abaddon, Shadow
// in the Warp, Death Scream, Resilient Organism and Adaptive Biology, and test-only records (tests/data/rules/d150_*.json).

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/dice/dice.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

// M151 (D-153): the stock rules without M151's (Hyper Adaptations' choice at the start of the first battle round,
// Black Crusade's window at the start of the Movement phase, ...), so these tests play as they did before M151.
Json stock_rules(Json scenario, const ArmyList& a = csm_strike_force(), const ArmyList& b = tyranids_strike_force()) {
    return without_records(with_stock_rules(std::move(scenario), a, b), m151_rule_names());
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}

Json genestealers(float x = 40.0f) {
    return unit_json("tyranids/genestealers.json", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, x);
}

Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}

Json chaos_lord(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     x);
}

Json terminators(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_terminator_squad.json",
                     {{"Terminator Champion", 1, {"Accursed weapon", "Combi-bolter"}},
                      {"Accursed weapon and combi-bolter", 4, {"Combi-bolter", "Accursed weapon"}}},
                     x);
}

Json sorcerer(float x = 40.0f) {
    return unit_json("chaos_chaos_space_marines/sorcerer.json", {{"Sorcerer", 1, {"Bolt pistol", "Infernal Gaze", "Force weapon"}}},
                     x);
}

Json screamer_killer(float x = 30.0f) {
    return unit_json("tyranids/screamer_killer.json", {{"Screamer-killer", 1, {"Bio-plasmic scream", "Screamer-killer talons"}}},
                     x);
}

Json tyrannofex(float x = 30.0f) {
    return unit_json("tyranids/tyrannofex.json", {{"Tyrannofex", 1, {"Powerful limbs", "Stinger salvoes", "Fleshborer hive"}}},
                     x);
}

// The stock CSM list with a Sorcerer (a HERETIC ASTARTES PSYKER) in it, so its inventory lists the Sorcerer's rules.
ArmyList csm_with_sorcerer() {
    ArmyList list = csm_strike_force();
    ArmyUnit sorcerer;
    sorcerer.unit_file = "data/units/chaos_chaos_space_marines/sorcerer.json";
    list.units.push_back(sorcerer);
    return list;
}

Json with_enhancement(Json unit, const std::string& name) {
    unit["enhancement"] = Json{{"name", name}};
    return unit;
}

Json first_turn(Json scenario, Side side) {
    scenario["first_turn"] = side == Side::A ? "A" : "B";
    return scenario;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// The neutral answer, paced: a roll made (the state's dice), a window declined, a pre-battle ability skipped, a unit
// remaining stationary, a selection or choice its first listed answer, every step ended.
GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::PreBattleAbilities>(k)) return unrecorded_pre_battle_answer(gs).value();
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return neutral_action(gs);
}

// Neutral answers, paced, until `stop(gs)`; `hook(gs)` runs before each.
template <typename Stop, typename Hook>
void drive(GameState& gs, Stop stop, Hook hook, int guard = 800) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        hook(gs);
        if (stop(gs)) return;
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}
template <typename Stop>
void drive(GameState& gs, Stop stop) {
    drive(gs, stop, [](GameState&) {});
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

bool rolling(const GameState& gs, RollKind kind, std::optional<Side> side = std::nullopt) {
    const auto* r = gs.pending ? std::get_if<decision::RollDice>(&gs.pending->kind) : nullptr;
    return r != nullptr && r->roll == kind && (!side || gs.pending->side == *side);
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

// Makes the pending roll, paced, with `faces`.
std::vector<GameEvent> roll(GameState& gs, std::vector<int> faces) {
    EXPECT_TRUE(roll_pending(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice{std::move(faces)};
    auto events = apply_action_paced(gs, gs.pending->side, action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    return events;
}

int pending_dice(const GameState& gs) { return roll_dice_info(gs).value().dice; }

std::vector<int> all(int n, int face) { return std::vector<int>(static_cast<std::size_t>(n), face); }

template <typename E>
E the_one(const std::vector<GameEvent>& events) {
    const auto found = events_of<E>(events);
    EXPECT_EQ(found.size(), 1u);
    return found.empty() ? E{} : found.front();
}

std::vector<std::string> rules_used(const std::vector<GameEvent>& events) {
    std::vector<std::string> out;
    for (const event::RuleUsed& e : events_of<event::RuleUsed>(events)) out.push_back(e.rule);
    return out;
}

std::vector<std::string> option_names(const GameState& gs) {
    std::vector<std::string> out;
    if (const auto w = window_info(gs)) {
        for (const RuleOption& o : w->rule_options) out.push_back(o.name);
    }
    return out;
}

action::OrderCasualties in_unit_order(const GameState& gs) {
    const UnitId target = std::get<decision::OrderCasualties>(gs.pending->kind).target;
    return action::OrderCasualties{target, model_ids(*find_unit_anywhere(gs, target))};
}

action::Shoot fire(const GameState& gs, UnitId shooter, const std::string& weapon, UnitId target) {
    const Unit& u = *gs.find_unit(shooter);
    action::Shoot a{shooter, ShootingType::Normal, {}};
    for (const Model& m : u.models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == weapon) a.shots.push_back(ShotDeclaration{m.id, i, 0, target});
        }
    }
    return a;
}

struct Pair {
    GameState gs;
    UnitId unit;    // the shooter or fighter
    UnitId target;  // its target
};

// The two units placed: the target's row at (20", 30"), the unit's `gap_in`" below it.
Pair placed(Json scenario, Side side, const std::string& unit, const std::string& target, float gap_in) {
    Pair p{build(first_turn(std::move(scenario), side)), {}, {}};
    Unit& t = unit_with(p.gs, opponent(side), target);
    Unit& a = unit_with(p.gs, side, unit);
    row_at(t, 20, 30, +1);
    row_below(a, t.models.front(), gap_in);
    p.unit = a.id;
    p.target = t.id;
    return p;
}

// `side`'s Shoot step (no CP from there): the unit with a `shooter` model `gap_in`" below the unit with a `target` model.
Pair shoot_step(Json scenario, Side side, const std::string& shooter, const std::string& target, float gap_in = 12.0f) {
    Pair p = placed(std::move(scenario), side, shooter, target, gap_in);
    start_game_paced(p.gs);
    drive(p.gs, [side](const GameState& gs) { return deciding<decision::Shoot>(gs, side); });
    p.gs.command_points = {0, 0};
    return p;
}

// `side`'s Fight step (no CP from there): the unit with an `attacker` model 1" below the unit with a `target` model,
// charged this turn (Fights First, 12.04), selected to fight: the window just after.
Pair selected_to_fight(Json scenario, Side side, const std::string& attacker, const std::string& target) {
    Pair p = placed(std::move(scenario), side, attacker, target, 1.0f);
    start_game_paced(p.gs);
    const UnitId unit = p.unit;
    drive(
        p.gs, [side](const GameState& gs) { return deciding<decision::SelectUnitToFight>(gs, side); },
        [unit, side](GameState& gs) {
            if (gs.flow.stage == Stage::Charge && turn_side(gs) == side) gs.find_unit(unit)->turn_flags.fights_first = true;
        });
    p.gs.command_points = {0, 0};
    paced(p.gs, action::SelectToFight{p.unit, FightType::Normal});
    return p;
}

// Side A's Shoot step: the Legionaries 12" from the Termagants, their boltguns fired (no CP): the Dark Pact's window.
Pair dark_pact_window(Json scenario = stock_rules(small_battle({legionaries()}, {termagants()}))) {
    Pair p = shoot_step(std::move(scenario), Side::A, "Aspiring Champion", "Termagants");
    paced(p.gs, fire(p.gs, p.unit, "Boltgun", p.target));
    return p;
}

// The persisting entries of the record named (app 01.02.02).
std::vector<ActiveRuleEffect> entries(const GameState& gs, const std::string& rule) {
    std::vector<ActiveRuleEffect> out;
    for (const ActiveRuleEffect& x : gs.rule_effects) {
        if (record_name(gs, x.record) == rule) out.push_back(x);
    }
    return out;
}

action::UseRule use(const GameState& gs, const std::string& rule, std::optional<UnitId> unit) {
    return action::UseRule{record_index(gs, rule), 0, 0, {}, unit};
}

}  // namespace

// ==== the reader (D-147 section 2: triggers, steps, durations) ====

TEST(D150_Reader, TheStockRecordsAndTheStandInsReadAndWriteBack) {
    const RuleRecords records = load_rule_records(repo_root());
    for (const std::string name : {"Dark Pacts", "Shadow in the Warp"}) {
        EXPECT_NE(records.find(RuleKey{RuleKind::ArmyRule, "", name, ""}), nullptr) << name;
    }
    for (const std::string name : {"d150_psychic_bolt", "d150_tithe", "d150_adaptations", "d150_rally"}) {
        SCOPED_TRACE(name);
        const RuleRecord r = test_record(name);
        EXPECT_EQ(Json(r), read_json_file(repo_root() / "tests/data/rules" / (name + ".json")));
        for (const RecordEffect& e : r.effects) EXPECT_TRUE(e.trigger.has_value());
    }
    const RuleRecord bolt = test_record("d150_psychic_bolt");
    const RecordEffect& e = bolt.effects[0];
    EXPECT_EQ(e.trigger->on, (std::vector<RecordTrigger>{RecordTrigger::StartOfPhase}));
    EXPECT_EQ(e.trigger->phase, RecordPhase::Shooting);
    EXPECT_EQ(e.trigger->player, RecordPlayer::Self);
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    ASSERT_EQ(e.steps.size(), 2u);
    EXPECT_EQ(std::get<RecordSelect>(e.steps[0]).count, 1);
    const auto& mw = std::get<RecordMortalWounds>(e.steps[1]);
    EXPECT_EQ(mw.amount, parse_dice_expr("D3"));
    EXPECT_EQ(mw.units, RecordUnits::Selected);
    EXPECT_TRUE(mw.psychic);
    const RuleRecord adaptations = test_record("d150_adaptations");
    EXPECT_EQ(adaptations.effects[0].trigger->round, 1);
    EXPECT_EQ(adaptations.effects[0].lifetime, RuleLifetime::Battle);
    EXPECT_EQ(adaptations.effects[0].block_option, (std::vector<std::uint32_t>{1, 2}));
}

TEST(D150_Reader, MalformedTriggersAndStepsAreRefusedWithTheirReason) {
    const auto refusal = [](const Json& effect) -> std::string {
        Json j = read_json_file(repo_root() / "tests/data/rules/d150_psychic_bolt.json");
        j["effects"] = Json::array({effect});
        try {
            (void)parse_rule_record(j, "test record");
        } catch (const DataError& e) {
            return e.what();
        }
        return {};
    };
    const auto refused = [&refusal](const Json& effect, const std::string& needle) {
        const std::string what = refusal(effect);
        EXPECT_NE(what.find(needle), std::string::npos) << "'" << what << "' lacks '" << needle << "'";
    };
    const auto effect = [](Json when, Json block, std::string who = "unit") {
        return Json{{"when", std::move(when)}, {"who", std::move(who)}, {"do", Json::array({std::move(block)})}};
    };
    const Json cp{{"cp", 1}};
    EXPECT_EQ(refusal(effect(Json{{"on", "start_of_turn"}}, cp)), "");
    refused(effect(Json{{"on", "at_dawn"}}, cp), "is not a trigger");
    refused(effect(Json{{"on", "start_of_phase"}}, cp), "names the phase");
    refused(effect(Json{{"on", "start_of_turn"}, {"round", 1}}, cp), "\"round\" goes with start_of_battle_round");
    refused(effect(Json{{"on", "rule_used"}}, cp), "\"rule\" goes with rule_used");
    refused(effect(Json{{"on", "destroyed"}}, cp), "\"units\" names the destroyed unit");
    refused(effect(Json{{"on", "start_of_turn"}, {"player", "everyone"}}, cp), "a player is");
    refused(effect(Json{{"on", Json::array({"selected_to_shoot", "has_shot"})}}, cp), "a list of triggers");
    refused(effect(Json{{"on", "selected_to_shoot"}}, cp, "army"), "the unit's or its models'");
    // A rule triggered by another's use is resolved just after it (M164, D-170: an optional one in a window just after).
    Json optional = effect(Json{{"on", "rule_used"}, {"rule", "Dark Pacts"}}, cp);
    optional["decision"] = "optional";
    EXPECT_EQ(refusal(optional), "");
    // An attack allocated: the bearer's optional D set to 0, and nothing else.
    refused(effect(Json{{"on", "attack_allocated"}}, Json{{"modify", {{"value", "D"}, {"set", 0}, {"attacks", {{"against", true}}}}}},
                   "this_model"),
            "an attack_allocated effect is the bearer's optional");
    // The steps.
    const Json start{{"on", "start_of_turn"}};
    refused(effect(start, Json{{"test", {{"kind", "morale"}}}}), "a test is \"leadership\" or \"battle_shock\"");
    refused(effect(start, Json{{"test", {{"kind", "battle_shock"}, {"fail", Json::array({Json{{"mortal_wounds", {{"dice", 1}}}}})}}}}),
            "a failed battle-shock test makes the unit battle-shocked");
    refused(effect(start, Json{{"test", {{"kind", "leadership"}, {"fail", Json::array({cp})}}}}), "one mortal_wounds block");
    refused(effect(start, Json{{"mortal_wounds", {{"dice", 0}}}}), "at least 1");
    // M159 (D-165, K2) widened a mortal_wounds step's "units" to each unit of a filter (played by D165_RollEach); measured
    // from the trigger's unit, the filter still needs a measure.
    refused(effect(start, Json{{"mortal_wounds", {{"units", {{"side", "enemy"}}}, {"from", "trigger"}, {"dice", 1}}}}),
            "measures a filter's");
    refused(effect(start, Json{{"select", {{"units", {{"keywords", {"INFANTRY"}}}}}}}), "names the side of its units");
    refused(effect(start, Json{{"select", {{"units", {{"side", "enemy"}, {"hit", true}}}}}}), "a has_shot trigger's");
    refused(effect(start, Json{{"roll", {{"on", 7}, {"do", Json::array({cp})}}}}), "a D6's success is 2-6");
    refused(effect(start, Json{{"choose", Json::array({Json::array({cp})})}}), "two or more options");
    refused(effect(start, Json{{"cp", 0}}), "at least 1");
    // M149 (D-151): "cp" as an object is a stratagem_targets rule's cost change ({"stratagem_cost": N}).
    refused(effect(start, Json{{"cp", {{"amount", 1}}}}), "'amount' is not a key here");
    refused(effect(start, Json{{"cp", {{"stratagem_cost", -1}}}}), "changed by a stratagem_targets rule");
    // A duration is a triggered effect's; a step needs a trigger.
    refused(Json{{"who", "unit"}, {"for", "phase"}, {"do", Json::array({Json{{"modify", {{"value", "OC"}, {"add", 1}}}}})}},
            "a triggered effect's duration");
    refused(Json{{"who", "unit"}, {"do", Json::array({cp})}}, "a step of a triggered effect");
    Json bad_for = effect(start, cp);
    bad_for["for"] = "fortnight";
    refused(bad_for, "\"for\" is \"phase\"");
    // Healing and returning models (02.02.04, 01.02.03): M149 (D-151) reads "heal" with its "dice".
    refused(effect(start, Json{{"heal", {{"wounds", 1}}}}), "'wounds' is not a key here");
    refused(effect(start, Json{{"heal", Json::object()}}), "a heal has \"dice\"");
}

// ==== Dark Pacts: a window when selected to shoot or fight (D-096/D-097), declining first ====

TEST(AR_DarkPacts, OfferedWhenTheUnitIsSelectedToShootWithDecliningListedFirst) {
    Pair p = dark_pact_window();
    ASSERT_TRUE(window_pending(p.gs));
    const WindowInfo w = window_info(p.gs).value();
    EXPECT_EQ(w.timing, WindowTiming::AfterSelectedToShoot);
    EXPECT_EQ(w.side, Side::A);
    EXPECT_EQ(w.unit, p.unit);
    ASSERT_EQ(w.rule_options.size(), 1u);
    EXPECT_EQ(w.rule_options[0].name, "Dark Pacts");
    EXPECT_TRUE(w.rule_options[0].triggered);
    EXPECT_EQ(w.rule_options[0].unit, p.unit);
    EXPECT_EQ(decision_rule(p.gs, *p.gs.pending), "D-150");
    const std::vector<GameAction> legal = legal_actions(p.gs, Side::A);
    ASSERT_EQ(legal.size(), 2u);
    EXPECT_EQ(legal[0], GameAction{action::DeclineStratagems{}});
    EXPECT_EQ(legal[1], GameAction{use(p.gs, "Dark Pacts", p.unit)});
    // Declined: the unit shoots as it would have (its hit roll next), nothing persists.
    paced(p.gs, action::DeclineStratagems{});
    EXPECT_TRUE(rolling(p.gs, RollKind::Hit, Side::A));
    EXPECT_TRUE(entries(p.gs, "Dark Pacts").empty());
    EXPECT_FALSE(p.gs.flow.deferred_shooting.has_value());
}

TEST(AR_DarkPacts, APassedLeadershipTestThenTheChosenAbilityUntilTheEndOfThePhase) {
    Pair p = dark_pact_window();
    const auto used = paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    EXPECT_EQ(rules_used(used), (std::vector<std::string>{"Dark Pacts"}));
    // "it must first take a Leadership test": the unit's player's roll (D-095).
    ASSERT_TRUE(rolling(p.gs, RollKind::RuleTest, Side::A));
    const auto tested = roll(p.gs, {3, 4});
    const event::RuleTestTaken t = the_one<event::RuleTestTaken>(tested);
    EXPECT_EQ(t.rule, "Dark Pacts");
    EXPECT_EQ(t.unit, p.unit);
    EXPECT_FALSE(t.battle_shock);
    EXPECT_TRUE(t.roll.success);
    EXPECT_FALSE(t.becomes_battle_shocked);
    // "Then, select one of the following abilities": the player's choice, then the unit shoots.
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(p.gs, Side::A));
    const auto& d = std::get<decision::ChooseRuleOption>(p.gs.pending->kind);
    EXPECT_EQ(d.options, 2u);
    EXPECT_EQ(d.unit, p.unit);
    EXPECT_EQ(legal_actions(p.gs, Side::A),
              (std::vector<GameAction>{action::ChooseRuleOption{0}, action::ChooseRuleOption{1}}));
    const auto chosen = paced(p.gs, action::ChooseRuleOption{1});
    const event::RuleOptionChosen c = the_one<event::RuleOptionChosen>(chosen);
    EXPECT_EQ(c.option, 1u);
    EXPECT_EQ(c.label, "[SUSTAINED HITS 1]");
    EXPECT_TRUE(rolling(p.gs, RollKind::Hit, Side::A));
    const Unit& legion = *p.gs.find_unit(p.unit);
    const Model& champion = legion.models.front();
    const WeaponProfile& boltgun = weapon_of(champion, "Boltgun");
    EXPECT_TRUE(weapon_abilities(p.gs, legion, champion, boltgun).has<ability::SustainedHits>());
    EXPECT_FALSE(weapon_abilities(p.gs, legion, champion, boltgun).has<ability::LethalHits>());
    const std::vector<ActiveRuleEffect> pact = entries(p.gs, "Dark Pacts");
    ASSERT_EQ(pact.size(), 1u);
    EXPECT_EQ(pact[0].until, RuleLifetime::Phase);
    EXPECT_EQ(pact[0].option, 1u);
    EXPECT_EQ(pact[0].unit, p.unit);
    // App 01.02.02: the end of the phase ends it.
    drive(p.gs, [](const GameState& gs) { return phase_of(gs.flow.stage) == Phase::Charge; });
    EXPECT_TRUE(entries(p.gs, "Dark Pacts").empty());
    const Unit& after = *p.gs.find_unit(p.unit);
    EXPECT_FALSE(weapon_abilities(p.gs, after, after.models.front(), boltgun).has<ability::SustainedHits>());
}

TEST(AR_DarkPacts, AFailedTestInflictsD3MortalWoundsBeforeTheUnitShoots) {
    Pair declined = dark_pact_window();
    paced(declined.gs, action::DeclineStratagems{});
    const int all_shots = pending_dice(declined.gs);
    Pair p = dark_pact_window();
    paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    const auto tested = roll(p.gs, {1, 2});
    EXPECT_FALSE(the_one<event::RuleTestTaken>(tested).roll.success);
    // 06.02 (D-095): the D3 is the rule's player's roll, then its unit's player orders the casualties.
    ASSERT_TRUE(rolling(p.gs, RollKind::RuleMortalWounds, Side::A));
    EXPECT_EQ(roll_dice_info(p.gs)->expression, "D3");
    EXPECT_EQ(roll_dice_info(p.gs)->rule, "Dark Pacts");
    const auto rolled = roll(p.gs, {5});  // D3: 3
    EXPECT_EQ(the_one<event::RuleDiceRolled>(rolled).mortal_wounds, 3);
    ASSERT_TRUE(deciding<decision::OrderCasualties>(p.gs, Side::A));
    const auto inflicted = paced(p.gs, in_unit_order(p.gs));
    const event::MortalWoundsInflicted mw = the_one<event::MortalWoundsInflicted>(inflicted);
    EXPECT_EQ(mw.unit, p.unit);
    EXPECT_EQ(mw.result.steps.size(), 3u);
    EXPECT_EQ(mw.result.models_destroyed, 1);  // W2: one model destroyed, the next has lost a wound
    // Then the choice, then the unit shoots without the destroyed model's attacks.
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(p.gs, Side::A));
    paced(p.gs, action::ChooseRuleOption{0});
    ASSERT_TRUE(rolling(p.gs, RollKind::Hit, Side::A));
    EXPECT_EQ(pending_dice(p.gs), all_shots / 5 * 4);
}

TEST(AR_DarkPacts, OfferedWhenTheUnitIsSelectedToFight) {
    Pair p = selected_to_fight(stock_rules(small_battle({legionaries()}, {termagants()})), Side::A, "Aspiring Champion",
                               "Termagants");
    ASSERT_TRUE(window_at(p.gs, WindowTiming::AfterSelectedToFight, Side::A));
    EXPECT_EQ(option_names(p.gs), (std::vector<std::string>{"Dark Pacts"}));
    paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    roll(p.gs, {6, 6});
    paced(p.gs, action::ChooseRuleOption{0});
    // The fighter declares its attacks next, its melee weapons with [LETHAL HITS].
    ASSERT_TRUE(deciding<decision::DeclareMeleeAttacks>(p.gs, Side::A));
    const Unit& legion = *p.gs.find_unit(p.unit);
    const Model& champion = legion.models.front();
    EXPECT_TRUE(weapon_abilities(p.gs, legion, champion, weapon_of(champion, "Close combat weapon")).has<ability::LethalHits>());
}

TEST(AR_DarkPacts, WithArmyRulesOffNothingIsOffered) {
    Pair p = dark_pact_window(small_battle({legionaries()}, {termagants()}));
    EXPECT_FALSE(window_pending(p.gs));
    EXPECT_TRUE(rolling(p.gs, RollKind::Hit, Side::A));
    const Json j = p.gs;
    for (const char* key : {"rule_effects", "rule_uses"}) EXPECT_FALSE(j.contains(key)) << key;
    EXPECT_FALSE(j.at("flow").contains("rule_queue"));
    EXPECT_FALSE(j.at("flow").contains("rule_running"));
    EXPECT_FALSE(j.at("flow").contains("deferred_shooting"));
}

// ==== 01.06 / app 01.06.01: a Leadership test is a leadership roll ====

TEST(R01_06_01_LeadershipTest, IsALeadershipRollOf2D6AgainstTheUnitsLd) {
    Pair p = dark_pact_window();
    paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    const RollDiceInfo info = roll_dice_info(p.gs).value();
    EXPECT_EQ(info.roll, RollKind::RuleTest);
    EXPECT_EQ(info.unit, p.unit);
    EXPECT_EQ(info.dice, 2);
    EXPECT_EQ(info.expression, "2D6");
    EXPECT_EQ(info.need, 6);  // Ld 6+
    EXPECT_EQ(info.rule, "Dark Pacts");
    EXPECT_FALSE(info.battle_shock_test);
    // 6 passes (01.06: equal to or greater than the Ld); a failed Leadership test does not battle-shock the unit.
    GameState pass = p.gs;
    EXPECT_TRUE(the_one<event::RuleTestTaken>(roll(pass, {2, 4})).roll.success);
    const event::RuleTestTaken failed = the_one<event::RuleTestTaken>(roll(p.gs, {1, 4}));
    EXPECT_FALSE(failed.roll.success);
    EXPECT_FALSE(failed.becomes_battle_shocked);
    EXPECT_FALSE(p.gs.find_unit(p.unit)->battle_shocked);
}

// ==== 06.02 Mortal Wounds: a rule's are rolled by its player and allocated by the unit's ====

TEST(R06_02_MortalWounds, ARulesMortalWoundsAreItsPlayersRollAndTheUnitsPlayersCasualties) {
    Json scenario = stock_rules(small_battle({legionaries()}, {termagants()}));
    add_test_record(scenario, Side::A, "d150_psychic_bolt", {"Legionaries"});
    Pair p = placed(std::move(scenario), Side::A, "Aspiring Champion", "Termagants", 12.0f);
    start_game_paced(p.gs);
    drive(p.gs, [](const GameState& gs) { return window_at(gs, WindowTiming::StartOfPhase, Side::A); });
    EXPECT_EQ(p.gs.flow.stage, Stage::StartOfShootingPhase);
    EXPECT_EQ(option_names(p.gs), (std::vector<std::string>{"d150_psychic_bolt"}));
    paced(p.gs, use(p.gs, "Psychic Bolt", p.unit));
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(p.gs, Side::A));
    paced(p.gs, action::SelectRuleTargets{{p.target}});
    ASSERT_TRUE(rolling(p.gs, RollKind::RuleMortalWounds, Side::A));  // the rule's player (D-095)
    roll(p.gs, {6});                                                   // D3: 3
    ASSERT_TRUE(deciding<decision::OrderCasualties>(p.gs, Side::B));  // the unit's player (06.02, D-013)
    const auto inflicted = paced(p.gs, in_unit_order(p.gs));
    const event::MortalWoundsInflicted mw = the_one<event::MortalWoundsInflicted>(inflicted);
    EXPECT_EQ(mw.unit, p.target);
    EXPECT_EQ(mw.result.models_destroyed, 3);  // W1: each mortal wound destroys one
    // Once per turn (app 01.03.01): spent, and the Shooting phase goes on.
    EXPECT_EQ(p.gs.rule_uses.size(), 1u);
    EXPECT_EQ(p.gs.rule_uses[0].limit, RuleLimit::OncePerTurn);
    EXPECT_TRUE(deciding<decision::Shoot>(p.gs, Side::A));
}

// ==== 22.03 Psychic Abilities: a psychic ability's mortal wounds are psychic attacks ====

namespace {

// Side A's Start of Shooting phase: the Legionaries' Psychic Bolt (D3 psychic mortal wounds) used at the Termagants,
// which have `fnp` (a stand-in ability), its D3 rolled 1: the casualty order next.
GameState psychic_bolt_at_gants(const char* fnp) {
    Json scenario = stock_rules(small_battle({legionaries()}, {termagants()}));
    add_test_record(scenario, Side::A, "d150_psychic_bolt", {"Legionaries"});
    Pair p = placed(std::move(scenario), Side::A, "Aspiring Champion", "Termagants", 12.0f);
    p.gs.find_unit(p.target)->abilities.push_back(make_ability_text(fnp, "Test only (M148, D-150)."));
    start_game_paced(p.gs);
    drive(p.gs, [](const GameState& gs) { return window_at(gs, WindowTiming::StartOfPhase, Side::A); });
    paced(p.gs, use(p.gs, "Psychic Bolt", p.unit));
    paced(p.gs, action::SelectRuleTargets{{p.target}});
    roll(p.gs, {1});
    paced(p.gs, in_unit_order(p.gs));
    return p.gs;
}

}  // namespace

TEST(R22_03_PsychicAbilities, APsychicAbilitysMortalWoundsAreInflictedByAPsychicAttack) {
    // Feel No Pain against psychic attacks applies (24.12, D-144 follow-up), as does one against mortal wounds.
    for (const char* fnp : {"Feel No Pain 5+ against psychic attacks", "Feel No Pain 5+ against mortal wounds"}) {
        SCOPED_TRACE(fnp);
        GameState gs = psychic_bolt_at_gants(fnp);
        ASSERT_TRUE(rolling(gs, RollKind::FeelNoPain, Side::B)) << describe(gs, *gs.pending);
        const auto rolled = roll(gs, {5});
        EXPECT_EQ(the_one<event::FeelNoPainRolled>(rolled).dice, (std::vector<int>{5}));
        EXPECT_TRUE(events_of<event::ModelDestroyed>(rolled).empty());  // ignored
    }
}

TEST(R22_03_PsychicAbilities, AnotherRulesMortalWoundsAreNotPsychic) {
    // The Dark Pact's mortal wounds are not a psychic ability's: Feel No Pain against psychic attacks does not apply.
    Pair p = dark_pact_window();
    p.gs.find_unit(p.unit)->abilities.push_back(
        make_ability_text("Feel No Pain 5+ against psychic attacks", "Test only (M148, D-150)."));
    paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    roll(p.gs, {1, 1});
    roll(p.gs, {1});  // D3: 1
    const auto inflicted = paced(p.gs, in_unit_order(p.gs));
    EXPECT_TRUE(events_of<event::FeelNoPainRolled>(inflicted).empty());
    EXPECT_EQ(the_one<event::MortalWoundsInflicted>(inflicted).result.steps.size(), 1u);
    EXPECT_TRUE(deciding<decision::ChooseRuleOption>(p.gs, Side::A));
}

// ==== Despoilers and Empyric Wellspring: rules triggered by a Dark Pact (01.03.02: resolved just after it) ====

TEST(AR_Despoilers, AfterTheUnitsDarkPactItCanRerollItsHitRollsForThePhase) {
    Pair p = shoot_step(without_records(stock_rules(small_battle({terminators()}, {termagants()})), {"Focus of Hatred"}),
                        Side::A, "Accursed weapon and combi-bolter", "Termagants");
    paced(p.gs, fire(p.gs, p.unit, "Combi-bolter", p.target));
    paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    roll(p.gs, {4, 4});
    const auto chosen = paced(p.gs, action::ChooseRuleOption{0});
    // Despoilers is resolved just after the Dark Pact (mandatory), before the unit shoots.
    EXPECT_EQ(rules_used(chosen), (std::vector<std::string>{"Despoilers"}));
    ASSERT_EQ(p.gs.rule_effects.size(), 2u);
    EXPECT_EQ(record_name(p.gs, p.gs.rule_effects[1].record), "Despoilers");
    EXPECT_EQ(p.gs.rule_effects[1].until, RuleLifetime::Phase);
    // The hit roll's window offers the re-roll (the roller's decision, D-149).
    ASSERT_TRUE(rolling(p.gs, RollKind::Hit, Side::A));
    roll(p.gs, all(pending_dice(p.gs), 2));
    ASSERT_TRUE(window_pending(p.gs));
    EXPECT_EQ(option_names(p.gs), (std::vector<std::string>{"Despoilers"}));
    EXPECT_EQ(window_info(p.gs)->rule_options[0].dice, RecordDice::Any);
}

TEST(AR_Despoilers, WithoutADarkPactTheHitRollsStand) {
    Pair p = shoot_step(without_records(stock_rules(small_battle({terminators()}, {termagants()})), {"Focus of Hatred"}),
                        Side::A, "Accursed weapon and combi-bolter", "Termagants");
    paced(p.gs, fire(p.gs, p.unit, "Combi-bolter", p.target));
    paced(p.gs, action::DeclineStratagems{});
    roll(p.gs, all(pending_dice(p.gs), 2));
    EXPECT_FALSE(window_pending(p.gs));
    EXPECT_TRUE(rolling(p.gs, RollKind::Wound, Side::A) || deciding<decision::Shoot>(p.gs, Side::A));
}

TEST(AR_EmpyricWellspring, APsykersDarkPactInTheShootingPhaseGivesItsRangedAttacksPlus1Strength) {
    Pair p = shoot_step(stock_rules(small_battle({sorcerer()}, {termagants()}), csm_with_sorcerer()), Side::A, "Sorcerer", "Termagants", 6.0f);
    const auto strength = [&p]() {
        const Unit& s = *p.gs.find_unit(p.unit);
        return attack_profile(p.gs, s.models.front(), "Bolt pistol", *p.gs.find_unit(p.target), kShooting).strength;
    };
    EXPECT_EQ(strength(), 5);
    paced(p.gs, fire(p.gs, p.unit, "Bolt pistol", p.target));
    paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    roll(p.gs, {4, 4});
    const auto chosen = paced(p.gs, action::ChooseRuleOption{0});
    EXPECT_EQ(rules_used(chosen), (std::vector<std::string>{"Empyric Wellspring"}));
    EXPECT_EQ(strength(), 6);
    // Its melee attacks are not ranged attacks.
    const Unit& s = *p.gs.find_unit(p.unit);
    EXPECT_EQ(attack_profile(p.gs, s.models.front(), "Force weapon", *p.gs.find_unit(p.target), kFighting).strength, 6);
}

TEST(AR_EmpyricWellspring, NotForAUnitThatIsNoPsyker) {
    Pair p = dark_pact_window();
    paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    roll(p.gs, {4, 4});
    const auto chosen = paced(p.gs, action::ChooseRuleOption{0});
    EXPECT_TRUE(rules_used(chosen).empty());
    EXPECT_TRUE(entries(p.gs, "Empyric Wellspring").empty());
}

// ==== Chance for Glory: at the start of the Fight phase, once per battle ====

TEST(AR_ChanceForGlory, AtTheStartOfTheFightPhaseItsMeleeWeaponsImproveBy1OncePerBattle) {
    // The Chaos Lord 1" from the Termagants (engaged, so the Fight phase has decisions after its start).
    Pair p = placed(stock_rules(small_battle({chaos_lord()}, {termagants()})), Side::A, "Chaos Lord", "Termagants", 1.0f);
    start_game_paced(p.gs);
    drive(p.gs, [](const GameState& gs) {
        return window_at(gs, WindowTiming::StartOfPhase, Side::A) && phase_of(gs.flow.stage) == Phase::Fight;
    });
    EXPECT_EQ(option_names(p.gs), (std::vector<std::string>{"Chance for Glory"}));
    EXPECT_EQ(window_info(p.gs)->rule_options[0].unit, p.unit);
    const AttackProfile before =
        attack_profile(p.gs, p.gs.find_unit(p.unit)->models.front(), "Astartes chainblade", *p.gs.find_unit(p.target), kFighting);
    {
        const Unit& lord = *p.gs.find_unit(p.unit);
        EXPECT_FALSE(record_weapon_attacks(p.gs, lord, lord.models.front(), weapon_of(lord.models.front(), "Astartes chainblade"))
                         .has_value());
    }
    const auto used = paced(p.gs, use(p.gs, "Chance for Glory", p.unit));
    EXPECT_EQ(rules_used(used), (std::vector<std::string>{"Chance for Glory"}));
    EXPECT_EQ(phase_of(p.gs.flow.stage), Phase::Fight);
    const Unit& lord = *p.gs.find_unit(p.unit);
    const Model& m = lord.models.front();
    const WeaponProfile& blade = weapon_of(m, "Astartes chainblade");
    const AttackProfile after = attack_profile(p.gs, m, "Astartes chainblade", *p.gs.find_unit(p.target), kFighting);
    EXPECT_EQ(after.strength, before.strength + 1);
    EXPECT_EQ(after.armour_penetration, before.armour_penetration - 1);
    EXPECT_EQ(after.damage, DiceExpr::fixed(before.damage.fixed_value() + 1));
    EXPECT_EQ(record_weapon_attacks(p.gs, lord, m, blade), DiceExpr::fixed(blade.attacks.fixed_value() + 1));
    // Not its ranged weapons.
    EXPECT_FALSE(record_weapon_attacks(p.gs, lord, m, weapon_of(m, "Plasma pistol")).has_value());
    ASSERT_EQ(entries(p.gs, "Chance for Glory").size(), 1u);
    ASSERT_EQ(p.gs.rule_uses.size(), 1u);
    EXPECT_EQ(p.gs.rule_uses[0].limit, RuleLimit::OncePerBattle);
    // The phase ends it (app 01.02.02); the next Fight phase (Side B's turn) offers it no more (app 01.03.01).
    drive(p.gs, [](const GameState& gs) { return turn_side(gs) == Side::B; });
    EXPECT_TRUE(entries(p.gs, "Chance for Glory").empty());
    drive(p.gs, [](const GameState& gs) { return gs.flow.battle_round == 2; },
          [](GameState& gs) {
              const std::vector<std::string> names = option_names(gs);
              EXPECT_EQ(std::count(names.begin(), names.end(), "Chance for Glory"), 0) << describe(gs, *gs.pending);
          });
}

// ==== Focus of Hatred and its enhancements: a selection that persists (D-150's selections with lifetimes) ====

namespace {

GameState focus_battle(Json scenario) {
    GameState gs = build(std::move(scenario));
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::SelectRuleTargets>(g, Side::A); });
    return gs;
}

}  // namespace

TEST(AR_FocusOfHatred, AtTheStartOfTheCommandPhaseItsPlayerSelectsAnEnemyUnit) {
    GameState gs = focus_battle(stock_rules(small_battle({legionaries()}, {termagants(), genestealers()})));
    EXPECT_EQ(gs.flow.stage, Stage::StartOfCommandPhase);
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const UnitId stealers = unit_with(gs, Side::B, "Genestealer").id;
    const auto& d = std::get<decision::SelectRuleTargets>(gs.pending->kind);
    EXPECT_EQ(record_name(gs, d.record), "Focus of Hatred");
    EXPECT_EQ(d.candidates, (std::vector<UnitId>{gants, stealers}));
    EXPECT_EQ(d.count, 1);
    EXPECT_FALSE(d.unit.has_value());  // the army's rule
    EXPECT_EQ(legal_actions(gs, Side::A),
              (std::vector<GameAction>{action::SelectRuleTargets{{gants}}, action::SelectRuleTargets{{stealers}}}));
    // A friendly unit, two units or none are refused.
    auto reasons = rejection(gs, Side::A, action::SelectRuleTargets{{legion}});
    EXPECT_NE(reasons.front().find("can't be selected by Focus of Hatred"), std::string::npos) << reasons.front();
    reasons = rejection(gs, Side::A, action::SelectRuleTargets{{gants, stealers}});
    EXPECT_NE(reasons.front().find("selects 1 unit(s), not 2"), std::string::npos) << reasons.front();
    EXPECT_FALSE(validate_action(gs, Side::A, action::SelectRuleTargets{{}}).ok());
    const auto selected = paced(gs, action::SelectRuleTargets{{stealers}});
    const event::RuleUnitsSelected e = the_one<event::RuleUnitsSelected>(selected);
    EXPECT_EQ(e.rule, "Focus of Hatred");
    EXPECT_EQ(e.as, "focus");
    EXPECT_EQ(e.units, (std::vector<UnitId>{stealers}));
    ASSERT_EQ(gs.rule_effects.size(), 1u);
    EXPECT_EQ(gs.rule_effects[0].name, "focus");
    EXPECT_EQ(gs.rule_effects[0].selected, (std::vector<UnitId>{stealers}));
    EXPECT_EQ(gs.rule_effects[0].until, RuleLifetime::UntilYourNextCommandPhase);
    EXPECT_FALSE(gs.rule_effects[0].unit.has_value());
    // A HERETIC ASTARTES model's attacks at the focus carry the optional hit re-roll; at another unit they don't.
    const Model& champion = unit_with(gs, Side::A, "Aspiring Champion").models.front();
    const std::uint32_t focus = record_index(gs, "Focus of Hatred");
    EXPECT_EQ(attack_profile(gs, champion, "Boltgun", unit_with(gs, Side::B, "Genestealer"), kShooting).roll_rules,
              (std::vector<RuleBlockRef>{RuleBlockRef{focus, 1, 0}}));
    EXPECT_TRUE(attack_profile(gs, champion, "Boltgun", unit_with(gs, Side::B, "Termagants"), kShooting).roll_rules.empty());
}

TEST(AR_FocusOfHatred, TheFocusLastsUntilTheStartOfItsPlayersNextCommandPhase) {
    GameState gs = focus_battle(stock_rules(small_battle({legionaries()}, {termagants(), genestealers()})));
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const UnitId stealers = unit_with(gs, Side::B, "Genestealer").id;
    paced(gs, action::SelectRuleTargets{{stealers}});
    // Through Side B's turn (its Command phase too).
    drive(gs, [](const GameState& g) { return turn_side(g) == Side::B && phase_of(g.flow.stage) == Phase::Movement; });
    ASSERT_EQ(gs.rule_effects.size(), 1u);
    // At the start of Side A's next Command phase it ends, and a new focus is selected.
    drive(gs, [](const GameState& g) { return deciding<decision::SelectRuleTargets>(g, Side::A); });
    EXPECT_EQ(gs.flow.battle_round, 2);
    ASSERT_EQ(gs.rule_effects.size(), 1u);  // the new use's entry, its selection to come
    EXPECT_TRUE(gs.rule_effects[0].selected.empty());
    paced(gs, action::SelectRuleTargets{{gants}});
    ASSERT_EQ(gs.rule_effects.size(), 1u);
    EXPECT_EQ(gs.rule_effects[0].selected, (std::vector<UnitId>{gants}));
}

TEST(AR_FocusOfHatred, TheHitRerollIsTheAttackersWindowAfterTheHitRoll) {
    Pair p = shoot_step(stock_rules(small_battle({legionaries()}, {termagants()})), Side::A, "Aspiring Champion",
                        "Termagants");
    ASSERT_EQ(p.gs.rule_effects.size(), 1u);  // the Termagants: the focus (the first listed answer)
    paced(p.gs, fire(p.gs, p.unit, "Boltgun", p.target));
    paced(p.gs, action::DeclineStratagems{});  // no Dark Pact
    const int n = pending_dice(p.gs);
    roll(p.gs, all(n, 2));
    ASSERT_TRUE(window_at(p.gs, WindowTiming::AfterRoll, Side::A));
    EXPECT_EQ(option_names(p.gs), (std::vector<std::string>{"Focus of Hatred"}));
    ScriptedDice dice{all(n, 5)};
    std::vector<std::size_t> every(static_cast<std::size_t>(n));
    for (std::size_t i = 0; i < every.size(); ++i) every[i] = i;
    const auto rerolled = apply_action_paced(p.gs, Side::A, action::UseRule{record_index(p.gs, "Focus of Hatred"), 1, 0, every},
                                             dice);
    EXPECT_EQ(the_one<event::RollChangedByRule>(rerolled).rules, (std::vector<std::string>{"Focus of Hatred"}));
}

TEST(AR_WarmastersGift, TheBearersWoundRollsOf5PlusAreCriticalAtTheFocus) {
    GameState gs = focus_battle(stock_rules(
        small_battle({with_enhancement(chaos_lord(), "Warmaster's Gift")}, {termagants(), genestealers()}),
        taking(csm_strike_force(), 1, "Warmaster's Gift", "Chaos Lord")));
    const Model& lord = unit_with(gs, Side::A, "Chaos Lord").models.front();
    const auto critical_at = [&gs, &lord](const std::string& target) {
        // M163 (D-169, Codex on PR 120): "an unmodified successful wound roll of 5+": a successful one only.
        return attack_profile(gs, lord, "Plasma pistol", unit_with(gs, Side::B, target), kShooting).critical_wound_on_success;
    };
    EXPECT_EQ(critical_at("Genestealer"), 6);  // no focus yet
    paced(gs, action::SelectRuleTargets{{unit_with(gs, Side::B, "Genestealer").id}});
    EXPECT_EQ(critical_at("Genestealer"), 5);
    EXPECT_EQ(critical_at("Termagants"), 6);
    EXPECT_EQ(wound_roll_result(5, 0, 5, 6, 5).outcome, WoundOutcome::CriticalWound);
    EXPECT_EQ(wound_roll_result(5, -1, 5, 6, 5).outcome, WoundOutcome::Fail);  // fails after its modifier
    EXPECT_EQ(wound_roll_result(5, 0, 6, 6, 5).outcome, WoundOutcome::Fail);   // needs a 6
}

namespace {

// Side A's Start of Shooting phase with the focus `focus` ("Termagants" or "Genestealer") selected: the Chaos Lord
// with the Eye of Abaddon and the Legionaries with the test-only Psychic Bolt, which is used at the Termagants (one
// model left) and destroys them.
GameState termagants_destroyed(const std::string& focus) {
    Json scenario = stock_rules(
        small_battle({legionaries(), with_enhancement(chaos_lord(50.0f), "Eye of Abaddon")}, {termagants(), genestealers()}),
        taking(csm_strike_force(), 1, "Eye of Abaddon", "Chaos Lord"));
    add_test_record(scenario, Side::A, "d150_psychic_bolt", {"Legionaries"});
    GameState gs = focus_battle(std::move(scenario));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    gants.models.resize(1);
    paced(gs, action::SelectRuleTargets{{unit_with(gs, Side::B, focus).id}});
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::StartOfPhase, Side::A); });
    gs.command_points = {0, 0};
    paced(gs, use(gs, "Psychic Bolt", unit_with(gs, Side::A, "Aspiring Champion").id));
    paced(gs, action::SelectRuleTargets{{unit_with(gs, Side::B, "Termagants").id}});
    roll(gs, {1});
    const auto destroyed = paced(gs, in_unit_order(gs));
    EXPECT_EQ(events_of<event::UnitDestroyed>(destroyed).size(), 1u);
    return gs;
}

}  // namespace

TEST(AR_EyeOfAbaddon, TheFocusDestroyedTheBearerRollsAD6And1CPOn4Plus) {
    for (const int face : {4, 3}) {
        SCOPED_TRACE(face);
        GameState gs = termagants_destroyed("Termagants");
        ASSERT_TRUE(rolling(gs, RollKind::RuleRoll, Side::A)) << describe(gs, *gs.pending);
        const RollDiceInfo info = roll_dice_info(gs).value();
        EXPECT_EQ(info.rule, "Eye of Abaddon");
        EXPECT_EQ(info.need, 4);
        const auto rolled = roll(gs, {face});
        const event::RuleDiceRolled e = the_one<event::RuleDiceRolled>(rolled);
        EXPECT_EQ(e.dice, (std::vector<int>{face}));
        EXPECT_EQ(e.success, face >= 4);
        EXPECT_EQ(gs.command_points[0], face >= 4 ? 1 : 0);
        EXPECT_EQ(events_of<event::CommandPointGained>(rolled).size(), face >= 4 ? 1u : 0u);
        if (face >= 4) {
            // M149 (D-151): at the same moment the CP gained pays for Endless Ire (2CP, 1CP with the Chaos Lord's Lord
            // of Chaos), offered just after the focus was destroyed; declined.
            ASSERT_TRUE(window_pending(gs)) << describe(gs, *gs.pending);
            EXPECT_EQ(window_info(gs)->timing, WindowTiming::AfterDestroyed);
            paced(gs, action::DeclineStratagems{});
        }
        EXPECT_TRUE(deciding<decision::Shoot>(gs, Side::A)) << describe(gs, *gs.pending);
    }
}

TEST(AR_EyeOfAbaddon, AnotherUnitDestroyedRollsNothing) {
    GameState gs = termagants_destroyed("Genestealer");
    EXPECT_FALSE(rolling(gs, RollKind::RuleRoll));
    EXPECT_TRUE(deciding<decision::Shoot>(gs, Side::A));
}

// ==== Shadow in the Warp: either player's Command phase (08.04, after 08.03), once per battle ====

namespace {

// Side A's Command phase, battle round 1: the Legionaries 3" below the Hive Tyrant (SYNAPSE), the Chaos Lord far away:
// the Tyranids' window at 08.04.
GameState shadow_window() {
    GameState gs = build(stock_rules(small_battle({legionaries(), chaos_lord(50.0f)}, {hive_tyrant(), termagants(5.0f)})));
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_at(tyrant, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Aspiring Champion"), tyrant.models.front(), 3.0f);
    row_at(unit_with(gs, Side::B, "Termagants"), 2, 42, -1);
    row_at(unit_with(gs, Side::A, "Chaos Lord"), 55, 2, +1);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::B); });
    return gs;
}

}  // namespace

TEST(AR_ShadowInTheWarp, InTheOpponentsCommandPhaseEachEnemyUnitTakesABattleShockTest) {
    GameState gs = shadow_window();
    EXPECT_EQ(gs.flow.stage, Stage::CommandAbilities);
    EXPECT_EQ(turn_side(gs), Side::A);
    EXPECT_EQ(option_names(gs), (std::vector<std::string>{"Shadow in the Warp"}));
    EXPECT_FALSE(window_info(gs)->rule_options[0].unit.has_value());  // the army's rule
    EXPECT_EQ(window_info(gs)->rule_options[0].limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(legal_actions(gs, Side::B).front(), GameAction{action::DeclineStratagems{}});
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    const UnitId lord = unit_with(gs, Side::A, "Chaos Lord").id;
    paced(gs, use(gs, "Shadow in the Warp", std::nullopt));
    // App 01.07.02: a Battle-shock test is a battle-shock roll, the unit's player's (D-095), each enemy unit in turn.
    ASSERT_TRUE(rolling(gs, RollKind::RuleTest, Side::A));
    RollDiceInfo info = roll_dice_info(gs).value();
    EXPECT_EQ(info.unit, legion);
    EXPECT_TRUE(info.battle_shock_test);
    EXPECT_EQ(info.dice, 2);
    // Within 6" of a friendly SYNAPSE unit: -1 (D-147's pipeline): 6 - 1 fails Ld 6+.
    const event::RuleTestTaken near = the_one<event::RuleTestTaken>(roll(gs, {3, 3}));
    EXPECT_TRUE(near.battle_shock);
    EXPECT_EQ(near.roll.modifier, -1);
    EXPECT_EQ(near.roll.total(), 5);
    EXPECT_FALSE(near.roll.success);
    EXPECT_TRUE(near.becomes_battle_shocked);
    EXPECT_TRUE(gs.find_unit(legion)->battle_shocked);
    ASSERT_TRUE(rolling(gs, RollKind::RuleTest, Side::A));
    info = roll_dice_info(gs).value();
    EXPECT_EQ(info.unit, lord);
    const event::RuleTestTaken far = the_one<event::RuleTestTaken>(roll(gs, {3, 3}));
    EXPECT_EQ(far.roll.modifier, 0);
    EXPECT_TRUE(far.roll.success);
    EXPECT_FALSE(gs.find_unit(lord)->battle_shocked);
    EXPECT_EQ(gs.rule_uses.size(), 1u);
    EXPECT_FALSE(window_at(gs, WindowTiming::CommandAbilities, Side::B));
}

TEST(AR_ShadowInTheWarp, OncePerBattle) {
    GameState gs = shadow_window();
    paced(gs, use(gs, "Shadow in the Warp", std::nullopt));
    roll(gs, {6, 6});
    roll(gs, {6, 6});
    // Side B's own Command phase: no window for it any more (app 01.03.01).
    drive(gs, [](const GameState& g) { return turn_side(g) == Side::B && phase_of(g.flow.stage) == Phase::Movement; },
          [](GameState& g) {
              const std::vector<std::string> names = option_names(g);
              EXPECT_EQ(std::count(names.begin(), names.end(), "Shadow in the Warp"), 0) << describe(g, *g.pending);
          });
}

// ==== Death Scream: each time this model has shot ====

namespace {

// Side B's Shoot step: the Screamer-killer 10" from the Legionaries, its Bio-plasmic scream (made A 4, no [BLAST] for
// the test) fired, its hit roll `hits` (the rest 1s), its wound rolls 1s: the attacks resolved.
GameState screamed(int hits) {
    Pair p = shoot_step(stock_rules(small_battle({legionaries()}, {screamer_killer()})), Side::B, "Screamer-killer",
                        "Aspiring Champion", 10.0f);
    WeaponProfile& scream = p.gs.find_unit(p.unit)->models.front().weapons.front().profiles.front();
    scream.attacks = DiceExpr::fixed(4);
    scream.abilities.clear();
    paced(p.gs, fire(p.gs, p.unit, "Bio-plasmic scream", p.target));
    std::vector<int> faces = all(4, 1);
    for (int i = 0; i < hits; ++i) faces[static_cast<std::size_t>(i)] = 5;
    roll(p.gs, faces);
    if (hits > 0) roll(p.gs, all(hits, 1));
    return p.gs;
}

}  // namespace

TEST(AR_DeathScream, AUnitHitByItsAttacksTakesABattleShockTestMinus1) {
    GameState gs = screamed(2);
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    // Its player selects one enemy unit hit (a mandatory selection: the bot's first listed answer, D-136).
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::B)) << describe(gs, *gs.pending);
    const auto& d = std::get<decision::SelectRuleTargets>(gs.pending->kind);
    EXPECT_EQ(record_name(gs, d.record), "Death Scream");
    EXPECT_EQ(d.candidates, (std::vector<UnitId>{legion}));
    paced(gs, action::SelectRuleTargets{{legion}});
    ASSERT_TRUE(rolling(gs, RollKind::RuleTest, Side::A));
    const event::RuleTestTaken t = the_one<event::RuleTestTaken>(roll(gs, {3, 3}));
    EXPECT_EQ(t.roll.modifier, -1);
    EXPECT_TRUE(t.becomes_battle_shocked);
    EXPECT_TRUE(deciding<decision::Shoot>(gs, Side::B));
}

TEST(AR_DeathScream, NoUnitHitNoTest) {
    GameState gs = screamed(0);
    EXPECT_TRUE(deciding<decision::Shoot>(gs, Side::B)) << describe(gs, *gs.pending);
    EXPECT_TRUE(gs.rule_effects.empty());
}

// ==== Resilient Organism: when an attack is allocated to this model, its D set to 0 (app 02.02.01) ====

namespace {

// Side A's Shoot step: the Legionaries 12" from the Tyrannofex (no Dark Pact, no focus), their boltguns' hit rolls 4s,
// two of the wound rolls 6s, both saves failed, the casualty order given (as with Feel No Pain, D-106, each attack then
// waits): the first allocation's window next.
GameState tyrannofex_wounded() {
    Pair p = shoot_step(without_records(stock_rules(small_battle({legionaries()}, {tyrannofex()})),
                                        {"Dark Pacts", "Focus of Hatred"}),
                        Side::A, "Aspiring Champion", "Tyrannofex");
    paced(p.gs, fire(p.gs, p.unit, "Boltgun", p.target));
    const int n = pending_dice(p.gs);
    roll(p.gs, all(n, 4));
    std::vector<int> wounds = all(n, 1);
    wounds[0] = 6;
    wounds[1] = 6;
    roll(p.gs, wounds);
    roll(p.gs, {1, 1});
    EXPECT_TRUE(deciding<decision::OrderCasualties>(p.gs, Side::B)) << describe(p.gs, *p.gs.pending);
    paced(p.gs, in_unit_order(p.gs));
    return p.gs;
}

}  // namespace

TEST(AR_ResilientOrganism, AnAllocatedAttacksDamageIsSetTo0OncePerBattle) {
    GameState gs = tyrannofex_wounded();
    const Unit& fex = unit_with(gs, Side::B, "Tyrannofex");
    const UnitId id = fex.id;
    const int wounds = fex.models.front().wounds_remaining;
    ASSERT_TRUE(window_at(gs, WindowTiming::AttackAllocated, Side::B)) << describe(gs, *gs.pending);
    EXPECT_EQ(option_names(gs), (std::vector<std::string>{"Resilient Organism"}));
    EXPECT_EQ(window_info(gs)->unit, id);
    EXPECT_EQ(legal_actions(gs, Side::B).front(), GameAction{action::DeclineStratagems{}});
    const auto used = paced(gs, use(gs, "Resilient Organism", id));
    EXPECT_EQ(rules_used(used), (std::vector<std::string>{"Resilient Organism"}));
    // The first attack inflicts no damage; the second (no window: used) its 1.
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); },
          [](GameState& g) { EXPECT_FALSE(window_pending(g)) << describe(g, *g.pending); });
    EXPECT_EQ(gs.find_unit(id)->models.front().wounds_remaining, wounds - 1);
    ASSERT_EQ(gs.rule_uses.size(), 1u);
    EXPECT_EQ(gs.rule_uses[0].limit, RuleLimit::OncePerBattle);
}

TEST(AR_ResilientOrganism, DecliningTakesTheDamage) {
    GameState gs = tyrannofex_wounded();
    const UnitId id = unit_with(gs, Side::B, "Tyrannofex").id;
    const int wounds = gs.find_unit(id)->models.front().wounds_remaining;
    paced(gs, action::DeclineStratagems{});
    // Declined for the first attack: offered again for the second.
    ASSERT_TRUE(window_at(gs, WindowTiming::AttackAllocated, Side::B)) << describe(gs, *gs.pending);
    paced(gs, action::DeclineStratagems{});
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    EXPECT_EQ(gs.find_unit(id)->models.front().wounds_remaining, wounds - 2);
    EXPECT_TRUE(gs.rule_uses.empty());
}

// ==== Adaptive Biology: Feel No Pain 5+, and 4+ for the battle once wounded at the start of a turn ====

TEST(AR_AdaptiveBiology, FeelNoPain5PlusAndFromTheStartOfATurnWoundedFeelNoPain4Plus) {
    for (const bool wounded : {false, true}) {
        SCOPED_TRACE(wounded);
        GameState gs = build(stock_rules(small_battle({legionaries()}, {with_enhancement(hive_tyrant(), "Adaptive Biology")}),
                                              csm_strike_force(),
                                              taking(tyranids_strike_force(), 4, "Adaptive Biology", "Hive Tyrant")));
        Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
        EXPECT_EQ(model_feel_no_pain(tyrant, tyrant.models.front()), 5);
        if (wounded) tyrant.models.front().wounds_remaining -= 1;
        const UnitId id = tyrant.id;
        start_game_paced(gs);
        // The start of Side A's turn (battle round 1) is the first start of a turn.
        drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement; });
        const Unit& t = *gs.find_unit(id);
        EXPECT_EQ(model_feel_no_pain(t, t.models.front()), wounded ? 4 : 5);
        const std::vector<ActiveRuleEffect> biology = entries(gs, "Adaptive Biology");
        EXPECT_EQ(biology.size(), wounded ? 1u : 0u);
        if (wounded) EXPECT_EQ(biology[0].until, RuleLifetime::Battle);
    }
}

TEST(AR_AdaptiveBiology, TheFeelNoPain4PlusIsGainedOnceAtTheFirstStartOfATurnWounded) {
    GameState gs = build(stock_rules(small_battle({legionaries()}, {with_enhancement(hive_tyrant(), "Adaptive Biology")}),
                                          csm_strike_force(), taking(tyranids_strike_force(), 4, "Adaptive Biology", "Hive Tyrant")));
    unit_with(gs, Side::B, "Hive Tyrant").models.front().wounds_remaining -= 1;
    ScriptedDice none{std::vector<int>{}};
    const auto started = start_game_paced(gs, none);
    std::vector<std::string> used = rules_used(started);
    for (int i = 0; i < 800 && gs.pending && gs.flow.battle_round < 2; ++i) {
        const auto events = apply_action_paced(gs, decider(gs), neutral(gs));
        for (const std::string& r : rules_used(events)) used.push_back(r);
    }
    EXPECT_EQ(std::count(used.begin(), used.end(), "Adaptive Biology"), 1);
}

// ==== app 01.02.02 Persisting Rules Effects: one lifetime mechanism ====

TEST(R01_02_02_PersistingEffects, AnEffectForTheTurnOrTheBattleRoundEndsWithIt) {
    Json scenario = stock_rules(small_battle({legionaries()}, {termagants()}));
    add_test_record(scenario, Side::A, "d150_rally", {"Legionaries"});
    GameState gs = build(std::move(scenario));
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    const auto oc = [&gs, legion]() {
        const Unit& u = *gs.find_unit(legion);
        return objective_control_characteristic(gs, u, u.models.front()).value();
    };
    const auto move = [&gs, legion]() {
        const Unit& u = *gs.find_unit(legion);
        return record_characteristic_effects(gs, u, u.models.front(), ModifiedValue::Move).modifiers.size();
    };
    const int base_oc = oc();
    start_game_paced(gs);
    // Battle round 1, Side A's turn: both hold (the battle round's from its start, the turn's from the turn's).
    drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement; });
    EXPECT_EQ(oc(), base_oc + 1);
    EXPECT_EQ(move(), 1u);
    // Side B's turn: the turn's ended; the battle round's holds.
    drive(gs, [](const GameState& g) { return turn_side(g) == Side::B && phase_of(g.flow.stage) == Phase::Movement; });
    EXPECT_EQ(oc(), base_oc);
    EXPECT_EQ(move(), 1u);
    const std::vector<ActiveRuleEffect> rally = entries(gs, "d150_rally");
    ASSERT_EQ(rally.size(), 1u);
    EXPECT_EQ(rally[0].until, RuleLifetime::BattleRound);
    // Battle round 2: ended, then made again at its start (the trigger has no round), with the turn's.
    drive(gs, [](const GameState& g) { return g.flow.battle_round == 2 && phase_of(g.flow.stage) == Phase::Movement; });
    EXPECT_EQ(entries(gs, "d150_rally").size(), 2u);
    EXPECT_EQ(oc(), base_oc + 1);
}

TEST(R01_02_02_PersistingEffects, AChoiceAtTheStartOfBattleRound1HoldsForTheBattle) {
    Json scenario = stock_rules(small_battle({legionaries()}, {termagants()}));
    add_test_record(scenario, Side::A, "d150_adaptations", {});
    GameState gs = build(std::move(scenario));
    ScriptedDice none{std::vector<int>{}};
    const auto started = start_game_paced(gs, none);
    EXPECT_EQ(rules_used(started), (std::vector<std::string>{"d150_adaptations"}));
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A));
    EXPECT_EQ(gs.flow.stage, Stage::StartOfBattleRound);
    paced(gs, action::ChooseRuleOption{0});
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    const Model& m = legion.models.front();
    EXPECT_TRUE(weapon_abilities(gs, legion, m, weapon_of(m, "Boltgun")).has<ability::LethalHits>());
    // Every unit of the army (none of the opponent's), for the battle; battle round 2 makes no new choice.
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_FALSE(weapon_abilities(gs, gants, gants.models.front(), weapon_of(gants.models.front(), "Fleshborer"))
                     .has<ability::LethalHits>());
    drive(gs, [](const GameState& g) { return g.flow.battle_round == 2 && phase_of(g.flow.stage) == Phase::Movement; });
    EXPECT_EQ(gs.rule_effects.size(), 2u);  // the choice, and the focus of hatred
    const Unit& later = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_TRUE(weapon_abilities(gs, later, later.models.front(), weapon_of(later.models.front(), "Boltgun")).has<ability::LethalHits>());
}

// ==== app 01.03.01 Player's Rules: once-per limits ====

TEST(R01_03_01_PlayersRules, AUsePastItsLimitIsRefused) {
    GameState gs = shadow_window();
    const action::UseRule shadow = use(gs, "Shadow in the Warp", std::nullopt);
    GameState spent = gs;
    spent.rule_uses.push_back(RuleUse{shadow.record, 0, Side::B, std::nullopt, RuleLimit::OncePerBattle});
    const auto reasons = rejection(spent, Side::B, shadow);
    EXPECT_NE(reasons.front().find("can be used once per battle (app 01.03.01), and Side B has used it"), std::string::npos)
        << reasons.front();
    // Side A can't use Side B's rule; it names no dice.
    EXPECT_FALSE(validate_action(gs, Side::A, shadow).ok());
    action::UseRule dice = shadow;
    dice.dice = {0};
    EXPECT_NE(rejection(gs, Side::B, dice).front().find("names no dice"), std::string::npos);
}

// ==== app 01.03.02 Rules Sequencing ====

TEST(R01_03_02_RulesSequencing, RulesTriggeredTogetherResolveTheActivePlayersFirst) {
    Json scenario = stock_rules(small_battle({legionaries()}, {termagants()}));
    add_test_record(scenario, Side::A, "d150_tithe", {});
    add_test_record(scenario, Side::B, "d150_tithe", {});
    GameState gs = build(first_turn(std::move(scenario), Side::B));
    ScriptedDice none{std::vector<int>{}};
    std::vector<GameEvent> events = start_game_paced(gs, none);
    for (int i = 0; i < 400 && gs.pending && phase_of(gs.flow.stage) == Phase::Command; ++i) {
        const auto more = apply_action_paced(gs, decider(gs), neutral(gs));
        events.insert(events.end(), more.begin(), more.end());
    }
    // At the end of Side B's Command phase: Side B's rule (the active player's), then Side A's.
    std::vector<Side> gained;
    for (const event::CommandPointGained& e : events_of<event::CommandPointGained>(events)) gained.push_back(e.side);
    ASSERT_GE(gained.size(), 2u);
    EXPECT_EQ(std::vector<Side>(gained.end() - 2, gained.end()), (std::vector<Side>{Side::B, Side::A}));
}

TEST(R01_03_02_RulesSequencing, ARuleTriggeredByAUseIsResolvedJustAfterIt) {
    Pair p = shoot_step(without_records(stock_rules(small_battle({terminators()}, {termagants()})), {"Focus of Hatred"}),
                        Side::A, "Accursed weapon and combi-bolter", "Termagants");
    paced(p.gs, fire(p.gs, p.unit, "Combi-bolter", p.target));
    std::vector<GameEvent> events = paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    for (const GameEvent& e : roll(p.gs, {4, 4})) events.push_back(e);
    for (const GameEvent& e : paced(p.gs, action::ChooseRuleOption{0})) events.push_back(e);
    // Dark Pacts' events (its use, its test, its choice), then Despoilers', then the shooting.
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (std::holds_alternative<event::RuleUsed>(events[i]) || std::holds_alternative<event::RuleTestTaken>(events[i]) ||
            std::holds_alternative<event::RuleOptionChosen>(events[i])) {
            order.push_back(events[i].index());
        }
    }
    ASSERT_EQ(order.size(), 4u);
    EXPECT_EQ(std::get<event::RuleUsed>(events.front()).rule, "Dark Pacts");
    EXPECT_EQ(rules_used(events), (std::vector<std::string>{"Dark Pacts", "Despoilers"}));
    EXPECT_TRUE(rolling(p.gs, RollKind::Hit, Side::A));
}

// ==== D-150: the window, the choice, pacing, saves ====

TEST(D150_Window, ATriggeredRuleOutsideItsMomentIsRefused) {
    Pair p = dark_pact_window();
    // Not this unit's, not this moment's.
    const auto reasons = rejection(p.gs, Side::A, use(p.gs, "Chance for Glory", p.unit));
    EXPECT_NE(reasons.front().find("not triggered now"), std::string::npos) << reasons.front();
    EXPECT_NE(reasons.front().find("01.03.02"), std::string::npos) << reasons.front();
    EXPECT_FALSE(validate_action(p.gs, Side::A, use(p.gs, "Dark Pacts", p.target)).ok());
    EXPECT_FALSE(validate_action(p.gs, Side::B, use(p.gs, "Dark Pacts", p.unit)).ok());
    // A choice or a selection answers only its own decision.
    EXPECT_FALSE(validate_action(p.gs, Side::A, action::ChooseRuleOption{0}).ok());
    EXPECT_FALSE(validate_action(p.gs, Side::A, action::SelectRuleTargets{{p.target}}).ok());
    // After the hit roll the Dark Pact is no longer offered.
    paced(p.gs, action::DeclineStratagems{});
    roll(p.gs, all(pending_dice(p.gs), 2));
    ASSERT_TRUE(window_at(p.gs, WindowTiming::AfterRoll, Side::A));  // the focus of hatred's re-roll
    EXPECT_FALSE(validate_action(p.gs, Side::A, use(p.gs, "Dark Pacts", p.unit)).ok());
}

TEST(D150_Choice, AnOptionOutOfRangeIsRefused) {
    Pair p = dark_pact_window();
    paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    roll(p.gs, {6, 6});
    const auto reasons = rejection(p.gs, Side::A, action::ChooseRuleOption{2});
    EXPECT_NE(reasons.front().find("Dark Pacts has 2 options (0-1), not 2"), std::string::npos) << reasons.front();
    EXPECT_FALSE(validate_action(p.gs, Side::B, action::ChooseRuleOption{0}).ok());
}

TEST(D150_Pacing, InlinePlayDeclinesTheWindowsAndAnswersTheRollsAsPacedPlayDoes) {
    // Inline (apply_action) declines every window: the Dark Pact is not made, and the hit roll is made inline.
    Pair inline_p = shoot_step(stock_rules(small_battle({legionaries()}, {termagants()})), Side::A, "Aspiring Champion",
                               "Termagants");
    Pair paced_p = inline_p;
    const int n = [&] {
        Pair probe = inline_p;
        paced(probe.gs, fire(probe.gs, probe.unit, "Boltgun", probe.target));
        paced(probe.gs, action::DeclineStratagems{});
        return pending_dice(probe.gs);
    }();
    std::vector<int> faces = all(n, 1);  // every hit roll fails: no wound roll
    ScriptedDice inline_dice{faces};
    apply_action(inline_p.gs, Side::A, fire(inline_p.gs, inline_p.unit, "Boltgun", inline_p.target), inline_dice);
    EXPECT_EQ(inline_dice.remaining(), 0u);
    paced(paced_p.gs, fire(paced_p.gs, paced_p.unit, "Boltgun", paced_p.target));
    paced(paced_p.gs, action::DeclineStratagems{});
    roll(paced_p.gs, faces);
    while (window_pending(paced_p.gs)) paced(paced_p.gs, action::DeclineStratagems{});
    EXPECT_EQ(inline_p.gs, paced_p.gs);
    // A use answered inline: its test rolled inline, stopping at the choice (a player's decision).
    Pair a = dark_pact_window();
    Pair b = a;
    ScriptedDice test_dice{4, 4};
    apply_action(a.gs, Side::A, use(a.gs, "Dark Pacts", a.unit), test_dice);
    EXPECT_EQ(test_dice.remaining(), 0u);
    paced(b.gs, use(b.gs, "Dark Pacts", b.unit));
    roll(b.gs, {4, 4});
    EXPECT_EQ(a.gs, b.gs);
    EXPECT_TRUE(deciding<decision::ChooseRuleOption>(a.gs, Side::A));
}

TEST(D150_Save, TheNewStateIsWrittenOnlyWhenSetAndReadsBackMidDuration) {
    // A focus selected (a persisting selection), a Dark Pact being resolved with the shooting set aside, a use spent.
    Pair p = dark_pact_window();
    paced(p.gs, use(p.gs, "Dark Pacts", p.unit));
    ASSERT_TRUE(p.gs.flow.rule_running.has_value());
    ASSERT_TRUE(p.gs.flow.deferred_shooting.has_value());
    p.gs.rule_uses.push_back(RuleUse{record_index(p.gs, "Dark Pacts"), 0, Side::A, p.unit, RuleLimit::OncePerTurn});
    Json j = p.gs;
    for (const char* key : {"rule_effects", "rule_uses"}) EXPECT_TRUE(j.contains(key)) << key;
    EXPECT_TRUE(j.at("flow").contains("rule_running"));
    EXPECT_TRUE(j.at("flow").contains("deferred_shooting"));
    EXPECT_TRUE(j.at("flow").contains("rule_queue"));  // the window set aside, and Side B's offer
    GameState back = j.get<GameState>();
    EXPECT_EQ(back, p.gs);
    // Played on from the copy read back: the same result.
    roll(back, {1, 1});
    roll(p.gs, {1, 1});
    EXPECT_EQ(back, p.gs);
    // A window with triggered rules, the decisions, actions and events round-trip.
    Pair w = dark_pact_window();
    const Json wj = w.gs;
    EXPECT_TRUE(wj.at("flow").at("window").contains("triggered"));
    EXPECT_EQ(wj.get<GameState>(), w.gs);
    const std::vector<DecisionKind> decisions{
        decision::ChooseRuleOption{3, 0, UnitId{7}, 2},
        decision::SelectRuleTargets{4, 0, std::nullopt, {UnitId{2}, UnitId{3}}, 1},
        decision::RollDice{RollKind::RuleTest, UnitId{2}},
        decision::RollDice{RollKind::RuleMortalWounds, UnitId{2}},
        decision::RollDice{RollKind::RuleRoll, UnitId{2}},
        decision::UseStratagems{WindowTiming::AttackAllocated, UnitId{5}},
    };
    for (const DecisionKind& d : decisions) {
        const PendingDecision pd{Side::A, d};
        EXPECT_EQ(Json(pd).get<PendingDecision>(), pd);
    }
    const std::vector<GameAction> actions{action::ChooseRuleOption{1}, action::SelectRuleTargets{{UnitId{3}}},
                                          action::UseRule{2, 0, 0, {}, UnitId{4}}};
    for (const GameAction& a : actions) EXPECT_EQ(Json(a).get<GameAction>(), a);
    EXPECT_FALSE(Json(GameAction{action::UseRule{2, 0, 0, {1}}}).dump().find("\"unit\"") != std::string::npos);
    LeadershipRoll lr;
    lr.roll.dice = {3, 3};
    lr.target = 6;
    lr.modifier = -1;
    const std::vector<GameEvent> events{
        event::RuleUsed{"Dark Pacts", Side::A, UnitId{1}},
        event::RuleOptionChosen{"Dark Pacts", Side::A, UnitId{1}, 1, "[SUSTAINED HITS 1]"},
        event::RuleUnitsSelected{"Focus of Hatred", Side::A, "focus", {UnitId{9}}},
        event::RuleTestTaken{"Shadow in the Warp", UnitId{1}, true, lr, true},
        event::RuleDiceRolled{"Eye of Abaddon", Side::A, UnitId{2}, {4}, 0, 4, true},
    };
    for (const GameEvent& e : events) EXPECT_EQ(Json(e).get<GameEvent>(), e);
}
