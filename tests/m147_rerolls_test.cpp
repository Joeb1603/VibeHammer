// M147 (D-149): re-rolls and roll changes as record blocks: app 01.05.02 Re-rolls (each die once, a roll of dice added
// together re-rolled whole, before modifiers), mandatory re-rolls of 1s as a roll of the roller's own (D-095:
// RollDice{Reroll}), optional ones and app 01.05.08's "set to" in the window just after the roll (D-096: UseRule beside
// the stratagems, declining first), 01.03.01's once-per limits (GameState::rule_uses), with [TWIN-LINKED] (24.38) and
// Command Re-roll (15.02); the stock records Veterans of the Long War, Vanguard Predator, Mark of Legend and Perfectly
// Adapted, and test-only records (tests/data/rules/d149_*.json).

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/record_effects.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/objectives.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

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

Json havocs(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/havocs.json",
                     {{"Havoc Champion", 1, {"Plasma gun", "Astartes chainsword"}},
                      {"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}},
                     x);
}

Json with_enhancement(Json unit, const std::string& name) {
    unit["enhancement"] = Json{{"name", name}};
    return unit;
}

// The battle with one objective marker at (x_in, y_in) (14.01), so "within range of an objective marker" can hold.
Json with_objective(Json scenario, float x_in, float y_in) {
    for (const char* side : {"A", "B"}) {
        for (Json& u : scenario["sides"][side]["units"]) u["points"] = 100;  // D-084: a mission's units have points
    }
    scenario["result"] = "mission";
    scenario["mission"] = Json{{"first_scoring_round", 2},
                               {"kill_vp", {{"points", 50}, {"vp", 1}}},
                               {"objectives",
                                Json::array({Json{{"name", "Mid"},
                                                  {"x_in", x_in},
                                                  {"y_in", y_in},
                                                  {"marker", true},
                                                  {"vp", {{"A", 1}, {"B", 1}}}}})}};
    return scenario;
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
// remaining stationary, every step ended.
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

bool rolling(const GameState& gs, RollKind kind, std::optional<Side> side = std::nullopt) {
    const auto* r = gs.pending ? std::get_if<decision::RollDice>(&gs.pending->kind) : nullptr;
    return r != nullptr && r->roll == kind && (!side || gs.pending->side == *side);
}

// Applies `a` for the deciding side, paced.
std::vector<GameEvent> paced(GameState& gs, const GameAction& a, DiceSource& dice) {
    return apply_action_paced(gs, gs.pending->side, a, dice);
}

// Makes the pending roll, paced, with `faces`.
std::vector<GameEvent> roll(GameState& gs, std::vector<int> faces) {
    EXPECT_TRUE(roll_pending(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice{std::move(faces)};
    auto events = paced(gs, action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    return events;
}

int pending_dice(const GameState& gs) { return roll_dice_info(gs).value().dice; }

std::vector<int> all(int n, int face) { return std::vector<int>(static_cast<std::size_t>(n), face); }

// `n` faces of `face`, the first `ones` of them 1s.
std::vector<int> with_ones(int n, int ones, int face) {
    std::vector<int> v = all(n, face);
    for (int i = 0; i < ones && i < n; ++i) v[static_cast<std::size_t>(i)] = 1;
    return v;
}

std::vector<GameAction> rule_uses_offered(const GameState& gs) {
    std::vector<GameAction> out;
    for (const GameAction& a : legal_actions(gs, decider(gs))) {
        if (std::holds_alternative<action::UseRule>(a)) out.push_back(a);
    }
    return out;
}

template <typename E>
E the_one(const std::vector<GameEvent>& events) {
    const auto found = events_of<E>(events);
    EXPECT_EQ(found.size(), 1u);
    return found.empty() ? E{} : found.front();
}

// `side`'s Fight step: the unit with an `attacker` model selected to fight the engaged enemy unit with a `target` model
// (its models in a row 1" below the target's, the target's ranks away), declared with every model's first melee option
// (paced from there; no CP, so no Command Re-roll window, unless a test gives some). The attacker charged this turn
// (Fights First, 12.04), so it is its player's pick.
struct Fight {
    GameState gs;
    UnitId attacker;
    UnitId target;
};
Fight fight(Json scenario, Side side, const std::string& attacker, const std::string& target) {
    Fight f{build(first_turn(std::move(scenario), side)), {}, {}};
    Unit& t = unit_with(f.gs, opponent(side), target);
    Unit& a = unit_with(f.gs, side, attacker);
    row_at(t, 20, 22, +1);
    row_below(a, t.models.front(), 1.0f);
    f.attacker = a.id;
    f.target = t.id;
    start_game_paced(f.gs);
    drive(
        f.gs,
        [side](const GameState& gs) {
            return std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind) && gs.pending->side == side;
        },
        [&f, side](GameState& gs) {
            if (gs.flow.stage == Stage::Charge && turn_side(gs) == side) gs.find_unit(f.attacker)->turn_flags.fights_first = true;
        });
    apply_action_paced(f.gs, side, action::SelectToFight{f.attacker, FightType::Normal});
    drive(f.gs, [side](const GameState& gs) {
        return std::holds_alternative<decision::DeclareMeleeAttacks>(gs.pending->kind) && gs.pending->side == side;
    });
    f.gs.command_points = {0, 0};
    ScriptedDice none{std::vector<int>{}};
    apply_action_paced(f.gs, side, first_melee_options(f.gs, f.attacker), none);
    return f;
}

// The Legionaries (side A) fighting the Termagants, with the objective at the Termagants' first model or far away.
Fight veterans_fight(bool target_on_objective) {
    // Termagants' first model: about (20.5", 22.5"): the objective 2" from it, or at the far corner.
    return fight(with_objective(with_m147_rules(small_battle({legionaries()}, {termagants()})),
                                target_on_objective ? 20.5f : 55.0f, target_on_objective ? 24.5f : 40.0f),
                 Side::A, "Aspiring Champion", "Termagants");
}

// The Genestealers (side B) fighting the Legionaries.
Fight genestealers_fight(bool target_on_objective) {
    return fight(with_objective(with_m147_rules(small_battle({legionaries()}, {genestealers()})),
                                target_on_objective ? 20.6f : 55.0f, target_on_objective ? 24.6f : 40.0f),
                 Side::B, "Genestealer", "Aspiring Champion");
}

}  // namespace

// ==== the reader (D-147 section 2: reroll, roll_change's set) ====

TEST(D149_Reader, TheRerollAndSetBlocksReadAndWriteBack) {
    for (const std::string name : {"d149_steady", "d149_sure_shot", "d149_relentless"}) {
        SCOPED_TRACE(name);
        const RuleRecord r = test_record(name);
        EXPECT_EQ(Json(r), read_json_file(repo_root() / "tests/data/rules" / (name + ".json")));
    }
    const RuleRecord steady = test_record("d149_steady");
    ASSERT_EQ(steady.effects.size(), 1u);
    EXPECT_TRUE(steady.effects[0].optional);
    EXPECT_EQ(steady.effects[0].limit, RuleLimit::OncePerPhase);
    EXPECT_EQ(std::get<RecordReroll>(steady.effects[0].blocks[0]).roll, RecordRoll::BattleShock);
    EXPECT_EQ(std::get<RecordReroll>(steady.effects[0].blocks[0]).dice, RecordDice::One);
    const RuleRecord sure = test_record("d149_sure_shot");
    EXPECT_EQ(std::get<RecordSetRoll>(sure.effects[0].blocks[0]).value, 6);
    const RuleRecord relentless = test_record("d149_relentless");
    EXPECT_FALSE(relentless.effects[0].optional);
    EXPECT_EQ(relentless.effects[0].limit, RuleLimit::None);
}

TEST(D149_Reader, MalformedRerollsAndRollChangesAreRefusedWithTheirReason) {
    const auto refusal = [](const Json& effect) -> std::string {
        Json j = read_json_file(repo_root() / "tests/data/rules/d149_steady.json");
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
    const auto reroll = [](const std::string& roll, const std::string& dice) {
        return Json{{"reroll", {{"roll", roll}, {"dice", dice}}}};
    };
    const auto effect = [](Json block, bool optional = false) {
        Json e{{"who", "unit"}, {"do", Json::array({std::move(block)})}};
        if (optional) e["decision"] = "optional";
        return e;
    };
    EXPECT_EQ(refusal(effect(reroll("hit", "ones"))), "");
    // 01.05.02: a roll of dice added together is re-rolled whole: no "ones" of a charge, damage or battle-shock roll.
    for (const std::string roll : {"charge", "damage", "battle_shock"}) refused(effect(reroll(roll, "ones")), "re-rolled whole");
    refused(effect(reroll("damage", "any"), true), "\"any\" re-rolls any of a hit, wound or save");
    refused(effect(reroll("hit", "many")), "dice are \"ones\", \"any\" or \"one\"");
    refused(effect(reroll("morale", "ones")), "a roll is \"hit\"");
    // Re-rolling any of the dice, or one die, and setting a die are the roller's decisions.
    refused(effect(reroll("hit", "any")), "the roller's decision");
    refused(effect(reroll("hit", "one")), "the roller's decision");
    refused(effect(Json{{"roll_change", {{"roll", "hit"}, {"set", 6}}}}), "setting a die is the roller's decision");
    refused(effect(Json{{"roll_change", {{"roll", "charge"}, {"set", 6}}}}, true), "a die of a hit, wound, save or advance");
    refused(effect(Json{{"roll_change", {{"roll", "hit"}, {"set", 7}}}}, true), "set to 1-6");
    refused(effect(Json{{"reroll", {{"roll", "advance"}, {"dice", "one"}, {"attacks", {{"type", "melee"}}}}}}, true),
            "\"attacks\" goes with a hit, wound or damage roll");
    refused(effect(Json{{"reroll", {{"roll", "wound"}, {"dice", "ones"}, {"attacks", {{"target", {{"within_objective_range", 1}}}}}}}}),
            "\"within_objective_range\" is true or false");
    // One block per roll in an effect; a limit on an optional use only, never on an aura (M148).
    Json twice = effect(reroll("hit", "ones"));
    twice["do"].push_back(reroll("hit", "ones"));
    refused(twice, "one block per roll");
    Json limited = effect(reroll("hit", "ones"));
    limited["limit"] = "once_per_turn";
    refused(limited, "a once-per limit is on an optional use");
    Json bad_limit = effect(reroll("hit", "one"), true);
    bad_limit["limit"] = "twice_per_turn";
    refused(bad_limit, "a limit is \"once_per_phase\"");
    // A decision or a limit on any other block is M148's; re-rolls and other blocks are effects of their own.
    Json mixed = effect(reroll("hit", "ones"));
    mixed["do"].push_back(Json{{"modify", {{"value", "OC"}, {"add", 1}}}});
    refused(mixed, "an effect of their own");
    Json decided = effect(Json{{"modify", {{"value", "OC"}, {"add", 1}}}}, true);
    refused(decided, "M148");
}

// ==== the conditions: "within range of an objective marker" (14.02, D-009) ====

TEST(AR_VeteransOfTheLongWar, MeleeAttacksCarryTheMandatoryOnesOrWithinObjectiveRangeTheOptionalReroll) {
    for (const bool on_objective : {false, true}) {
        SCOPED_TRACE(on_objective);
        GameState gs = build(with_objective(with_m147_rules(small_battle({legionaries()}, {termagants()})), 20.5f, 24.5f));
        Unit& gants = unit_with(gs, Side::B, "Termagants");
        row_at(gants, on_objective ? 20.0f : 40.0f, 22.0f, +1);
        EXPECT_EQ(unit_within_range_of_objective(gs, gants), on_objective);
        const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
        const Model& champion = legion.models.front();
        const std::uint32_t veterans = record_index(gs, "Veterans of the Long War");
        const AttackProfile melee = attack_profile(gs, champion, "Close combat weapon", gants, kFighting);
        ASSERT_EQ(melee.roll_rules.size(), 1u);
        EXPECT_EQ(melee.roll_rules[0], (RuleBlockRef{veterans, on_objective ? 1u : 0u, 0}));
        const auto& block = std::get<RecordReroll>(record_block(gs, melee.roll_rules[0]));
        EXPECT_EQ(block.roll, RecordRoll::Wound);
        EXPECT_EQ(block.dice, on_objective ? RecordDice::Any : RecordDice::Ones);
        // "with a melee attack": the boltgun's attacks carry neither.
        EXPECT_TRUE(attack_profile(gs, champion, "Boltgun", gants, kShooting).roll_rules.empty());
    }
}

TEST(AR_VanguardPredator, HitRollsOf1AlwaysAndWoundRollsOf1AtATargetWithinObjectiveRange) {
    for (const bool on_objective : {false, true}) {
        SCOPED_TRACE(on_objective);
        GameState gs = build(with_objective(with_m147_rules(small_battle({legionaries()}, {genestealers()})), 20.5f, 24.5f));
        Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
        row_at(legion, on_objective ? 20.0f : 40.0f, 22.0f, +1);
        const Model& stealer = unit_with(gs, Side::B, "Genestealer").models.front();
        const AttackProfile p = attack_profile(gs, stealer, "Genestealers claws and talons", legion, kFighting);
        const std::uint32_t predator = record_index(gs, "Vanguard Predator");
        std::vector<RuleBlockRef> expected{RuleBlockRef{predator, 0, 0}};
        if (on_objective) expected.push_back(RuleBlockRef{predator, 0, 1});
        EXPECT_EQ(p.roll_rules, expected);
    }
    // Army rules off: no record, nothing carried (and the profile's JSON is as before).
    GameState off = build(small_battle({legionaries()}, {genestealers()}));
    const AttackProfile p = attack_profile(off, unit_with(off, Side::B, "Genestealer").models.front(),
                                           "Genestealers claws and talons", unit_with(off, Side::A, "Aspiring Champion"),
                                           kFighting);
    EXPECT_TRUE(p.roll_rules.empty());
    EXPECT_FALSE(Json(p).contains("roll_rules"));
}

// ==== mandatory re-rolls of 1s: a roll of the roller's own (D-095) ====

TEST(AR_VeteransOfTheLongWar, AWoundRollOf1IsRerolledAsTheAttackersOwnRoll) {
    Fight f = veterans_fight(false);
    ASSERT_TRUE(rolling(f.gs, RollKind::Hit, Side::A));
    const int attacks = pending_dice(f.gs);
    ASSERT_GT(attacks, 2);
    roll(f.gs, all(attacks, 4));  // every attack hits (WS3+)
    ASSERT_TRUE(rolling(f.gs, RollKind::Wound, Side::A));
    const auto wounds = roll(f.gs, with_ones(attacks, 2, 3));  // S5 against T3: 3+; two 1s
    EXPECT_EQ(the_one<event::WoundRollsMade>(wounds).rolls.wounds(), attacks - 2);
    // The re-roll of the two 1s is the attacker's next roll (a RollDice of its own).
    ASSERT_TRUE(rolling(f.gs, RollKind::Reroll, Side::A));
    const RollDiceInfo info = roll_dice_info(f.gs).value();
    EXPECT_EQ(info.dice, 2);
    EXPECT_EQ(info.rerolling, RollKind::Wound);
    EXPECT_EQ(info.reroll_dice, (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(info.reroll_rules, (std::vector<std::string>{"Veterans of the Long War"}));
    EXPECT_EQ(decision_rule(f.gs, *f.gs.pending), "01.05.02");
    const auto rerolled = roll(f.gs, {5, 1});
    const event::RollChangedByRule e = the_one<event::RollChangedByRule>(rerolled);
    EXPECT_EQ(e.roll, RollKind::Wound);
    EXPECT_EQ(e.unit, f.attacker);
    EXPECT_EQ(e.rules, (std::vector<std::string>{"Veterans of the Long War"}));
    EXPECT_EQ(e.dice, (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(e.before, with_ones(attacks, 2, 3));
    EXPECT_EQ(e.after[0], 5);
    EXPECT_EQ(e.after[1], 1);  // 01.05.02: a die is never re-rolled more than once: this 1 stands
    EXPECT_FALSE(e.set_to.has_value());
    EXPECT_EQ(std::get<event::WoundRollsMade>(e.result).rolls.wounds(), attacks - 1);
    // Then the save rolls (no window: no CP, no optional rule).
    EXPECT_TRUE(rolling(f.gs, RollKind::Save, Side::B));
    // The event saves and reads back.
    EXPECT_EQ(Json(GameEvent{e}).get<GameEvent>(), GameEvent{e});
}

TEST(AR_VeteransOfTheLongWar, NoRerollIsMadeWithoutA1) {
    Fight f = veterans_fight(false);
    const int attacks = pending_dice(f.gs);
    roll(f.gs, all(attacks, 4));
    const auto wounds = roll(f.gs, all(attacks, 3));
    EXPECT_TRUE(events_of<event::RollChangedByRule>(wounds).empty());
    EXPECT_TRUE(rolling(f.gs, RollKind::Save, Side::B));
}

TEST(D149_Pacing, InlinePlayGivesExactlyThePacedResult) {
    // Both from the Fight declaration (the hit roll pending): the hits, the wounds with two 1s, their re-roll, the saves.
    Fight paced_fight = veterans_fight(false);
    Fight inline_fight = veterans_fight(false);
    ASSERT_EQ(paced_fight.gs, inline_fight.gs);
    const int attacks = pending_dice(paced_fight.gs);
    std::vector<int> faces = all(attacks, 4);                 // every attack hits
    const std::vector<int> wounds = with_ones(attacks, 2, 3);  // S5 against T3: 3+; two 1s
    faces.insert(faces.end(), wounds.begin(), wounds.end());
    faces.push_back(6);  // the re-roll of the two 1s: both wound now
    faces.push_back(3);
    for (int i = 0; i < attacks; ++i) faces.push_back(6);  // every save passes
    // Inline (apply_action): one RollDice answers every roll up to the next decision that isn't a roll or a window.
    ScriptedDice inline_dice{faces};
    const auto& d = std::get<decision::RollDice>(inline_fight.gs.pending->kind);
    const std::vector<GameEvent> inline_events =
        apply_action(inline_fight.gs, Side::A, action::RollDice{d.roll, d.unit}, inline_dice);
    // Paced: each roll a step of its own (the re-roll's RollDice among them).
    ScriptedDice paced_dice{faces};
    std::vector<GameEvent> paced_events;
    std::size_t rerolls = 0;
    for (int guard = 0; guard < 20 && (roll_pending(paced_fight.gs) || window_pending(paced_fight.gs)); ++guard) {
        if (rolling(paced_fight.gs, RollKind::Reroll)) ++rerolls;
        auto e = paced(paced_fight.gs, neutral(paced_fight.gs), paced_dice);
        paced_events.insert(paced_events.end(), e.begin(), e.end());
    }
    EXPECT_EQ(rerolls, 1u);
    EXPECT_EQ(paced_fight.gs, inline_fight.gs);
    EXPECT_EQ(paced_events, inline_events);
    EXPECT_EQ(paced_dice.remaining(), 0u);
    EXPECT_EQ(inline_dice.remaining(), 0u);
    EXPECT_EQ(events_of<event::RollChangedByRule>(inline_events).size(), 1u);
}

TEST(AR_VanguardPredator, HitRollsOf1AreRerolledAndWoundRollsOf1OnlyAtATargetOnAnObjective) {
    for (const bool on_objective : {false, true}) {
        SCOPED_TRACE(on_objective);
        Fight f = genestealers_fight(on_objective);
        ASSERT_TRUE(rolling(f.gs, RollKind::Hit, Side::B));
        const int attacks = pending_dice(f.gs);
        roll(f.gs, with_ones(attacks, 1, 4));  // WS2+: one 1
        ASSERT_TRUE(rolling(f.gs, RollKind::Reroll, Side::B));
        EXPECT_EQ(roll_dice_info(f.gs)->rerolling, RollKind::Hit);
        EXPECT_EQ(roll_dice_info(f.gs)->reroll_rules, (std::vector<std::string>{"Vanguard Predator"}));
        const auto hit = roll(f.gs, {3});
        EXPECT_EQ(std::get<event::HitRollsMade>(the_one<event::RollChangedByRule>(hit).result).rolls.hits(), attacks);
        ASSERT_TRUE(rolling(f.gs, RollKind::Wound, Side::B));
        roll(f.gs, with_ones(attacks, 2, 5));  // S4 against T5: 5+; two 1s
        if (on_objective) {
            ASSERT_TRUE(rolling(f.gs, RollKind::Reroll, Side::B));
            EXPECT_EQ(roll_dice_info(f.gs)->reroll_dice, (std::vector<std::size_t>{0, 1}));
            roll(f.gs, {6, 2});
        }
        EXPECT_TRUE(rolling(f.gs, RollKind::Save, Side::A)) << describe(f.gs, *f.gs.pending);
    }
}

// ==== optional re-rolls: the window just after the roll (D-096) ====

TEST(AR_VeteransOfTheLongWar, WithinObjectiveRangeTheAttackerCanRerollAnyWoundRoll) {
    Fight f = veterans_fight(true);
    const int attacks = pending_dice(f.gs);
    roll(f.gs, all(attacks, 4));
    roll(f.gs, with_ones(attacks, 2, 3));  // two failures, no mandatory re-roll
    ASSERT_TRUE(window_pending(f.gs));
    const WindowInfo w = window_info(f.gs).value();
    EXPECT_EQ(w.side, Side::A);
    EXPECT_TRUE(w.options.empty());  // no CP: no Command Re-roll
    ASSERT_EQ(w.rule_options.size(), 1u);
    EXPECT_EQ(w.rule_options[0].name, "Veterans of the Long War");
    EXPECT_EQ(w.rule_options[0].dice, RecordDice::Any);
    EXPECT_EQ(w.rule_options[0].limit, RuleLimit::None);
    EXPECT_EQ(w.rule_options[0].failed, (std::vector<std::size_t>{0, 1}));
    // Declining comes first; then the failed dice together, then each die alone.
    const std::vector<GameAction> legal = legal_actions(f.gs, Side::A);
    EXPECT_EQ(legal.front(), GameAction{action::DeclineStratagems{}});
    const std::uint32_t veterans = record_index(f.gs, "Veterans of the Long War");
    const action::UseRule failed{veterans, 1, 0, {0, 1}};
    EXPECT_EQ(legal.at(1), GameAction{failed});
    EXPECT_EQ(rule_uses_offered(f.gs).size(), 1u + static_cast<std::size_t>(attacks));
    // Refusals: the other side, a die listed twice, a die past the roll, a mandatory effect, another record.
    EXPECT_FALSE(validate_action(f.gs, Side::B, failed).ok());
    EXPECT_NE(rejection(f.gs, Side::A, action::UseRule{veterans, 1, 0, {0, 0}}).front().find("listed twice"),
              std::string::npos);
    EXPECT_FALSE(validate_action(f.gs, Side::A, action::UseRule{veterans, 1, 0, {99}}).ok());
    EXPECT_FALSE(validate_action(f.gs, Side::A, action::UseRule{veterans, 0, 0, {0}}).ok());
    EXPECT_FALSE(validate_action(f.gs, Side::A, action::UseRule{veterans, 1, 0, {}}).ok());
    // Using it: the dice re-rolled (before modifiers), the roll rebuilt.
    ScriptedDice dice{4, 1};
    const auto used = paced(f.gs, failed, dice);
    const event::RollChangedByRule e = the_one<event::RollChangedByRule>(used);
    EXPECT_EQ(e.dice, (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(std::get<event::WoundRollsMade>(e.result).rolls.wounds(), attacks - 1);
    EXPECT_TRUE(f.gs.rule_uses.empty());  // no limit: nothing to record
    // "re-roll the Wound roll": any other die can still be re-rolled, but those two never again (01.05.02).
    ASSERT_TRUE(window_pending(f.gs));
    const RuleOption after = window_info(f.gs)->rule_options.at(0);
    EXPECT_FALSE(after.pickable.at(0));
    EXPECT_FALSE(after.pickable.at(1));
    EXPECT_TRUE(after.pickable.at(2));
    EXPECT_TRUE(after.failed.empty());  // die 1's 1 stands: it can't be re-rolled again
    EXPECT_EQ(rule_uses_offered(f.gs).size(), static_cast<std::size_t>(attacks) - 2);
    EXPECT_FALSE(validate_action(f.gs, Side::A, action::UseRule{veterans, 1, 0, {1}}).ok());
    ScriptedDice none{std::vector<int>{}};
    paced(f.gs, action::DeclineStratagems{}, none);
    EXPECT_TRUE(rolling(f.gs, RollKind::Save, Side::B));
}

TEST(R01_05_02_Rerolls, ADiceIsNeverRerolledTwiceByTheSameOrAnotherRule) {
    Fight f = veterans_fight(true);
    const int attacks = pending_dice(f.gs);
    roll(f.gs, all(attacks, 4));
    f.gs.command_points = {2, 0};  // Command Re-roll can be offered after the wound roll
    roll(f.gs, with_ones(attacks, 1, 3));
    ASSERT_TRUE(window_pending(f.gs));
    const std::uint32_t veterans = record_index(f.gs, "Veterans of the Long War");
    ScriptedDice one{1};
    paced(f.gs, action::UseRule{veterans, 1, 0, {0}}, one);  // still a 1
    // The window stays open for Command Re-roll (2 CP), but neither it nor the rule can pick die 0 again.
    ASSERT_TRUE(window_pending(f.gs));
    const WindowInfo w = window_info(f.gs).value();
    EXPECT_FALSE(w.pickable.at(0));
    EXPECT_TRUE(w.pickable.at(1));
    const auto reasons = rejection(f.gs, Side::A, action::UseStratagem{Stratagem::CommandReroll, f.attacker, 0});
    EXPECT_NE(reasons.front().find("already been re-rolled"), std::string::npos) << reasons.front();
    const auto rule_reasons = rejection(f.gs, Side::A, action::UseRule{veterans, 1, 0, {0}});
    EXPECT_NE(rule_reasons.front().find("never re-rolled more than once"), std::string::npos) << rule_reasons.front();
}

TEST(R15_02_CommandReroll, ItCannotRerollADieARecordRerolledButStillAnotherOne) {
    Fight f = veterans_fight(false);
    const int attacks = pending_dice(f.gs);
    roll(f.gs, all(attacks, 4));
    f.gs.command_points = {2, 0};
    roll(f.gs, with_ones(attacks, 2, 3));
    ASSERT_TRUE(rolling(f.gs, RollKind::Reroll, Side::A));  // the mandatory re-roll first (01.03.02)
    EXPECT_FALSE(window_pending(f.gs));
    roll(f.gs, {1, 1});
    ASSERT_TRUE(window_pending(f.gs));
    const WindowInfo w = window_info(f.gs).value();
    EXPECT_FALSE(w.pickable.at(0));
    EXPECT_FALSE(w.pickable.at(1));
    EXPECT_TRUE(w.pickable.at(2));
    EXPECT_FALSE(validate_action(f.gs, Side::A, action::UseStratagem{Stratagem::CommandReroll, f.attacker, 1}).ok());
    EXPECT_TRUE(validate_action(f.gs, Side::A, action::UseStratagem{Stratagem::CommandReroll, f.attacker, 2}).ok());
}

TEST(R24_38_TwinLinked, TheAttackerIsAskedOnlyForTheFailedDiceNoRecordRerolled) {
    // The batch's profile given [TWIN-LINKED] (a stand-in: no Legionaries weapon has it), once gathered.
    Fight f = veterans_fight(false);
    for (AttackBatch& b : f.gs.flow.attack->batches) b.profile.attack_time_abilities.push_back(ability::TwinLinked{});
    const int attacks = pending_dice(f.gs);
    roll(f.gs, all(attacks, 4));
    roll(f.gs, with_ones(attacks, 2, 3));  // S5 against T3: 3+; two 1s
    ASSERT_TRUE(rolling(f.gs, RollKind::Reroll, Side::A));  // the record's re-roll of the 1s first (01.03.02)
    roll(f.gs, {1, 4});  // die 0 still fails, die 1 now wounds
    // Die 0 failed, but it has been re-rolled (01.05.02): Twin-linked has nothing left to re-roll and isn't asked.
    EXPECT_TRUE(rolling(f.gs, RollKind::Save, Side::B)) << describe(f.gs, *f.gs.pending);

    // Against T11 (6+ to wound): a 1 (re-rolled by the record, still failing) and a 3 (not a 1) fail.
    Fight g = veterans_fight(false);
    for (AttackBatch& b : g.gs.flow.attack->batches) b.profile.attack_time_abilities.push_back(ability::TwinLinked{});
    roll(g.gs, all(attacks, 4));
    g.gs.find_unit(g.target)->models.front().characteristics.toughness = 11;
    std::vector<int> faces = all(attacks, 6);
    faces[0] = 1;
    faces[1] = 3;
    roll(g.gs, faces);
    ASSERT_TRUE(rolling(g.gs, RollKind::Reroll, Side::A));
    roll(g.gs, {2});  // die 0 re-rolled: still a failure
    ASSERT_TRUE(g.gs.pending && std::holds_alternative<decision::RerollWoundRolls>(g.gs.pending->kind))
        << describe(g.gs, *g.gs.pending);
    // Offered: every failed die but the one the record re-rolled; that one is refused.
    EXPECT_EQ(legal_actions(g.gs, Side::A).front(), GameAction{action::RerollWoundRolls{{1}}});
    const auto reasons = rejection(g.gs, Side::A, action::RerollWoundRolls{{0, 1}});
    EXPECT_NE(reasons.front().find("already been re-rolled"), std::string::npos) << reasons.front();
    ScriptedDice dice{6};
    paced(g.gs, action::RerollWoundRolls{{1}}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    EXPECT_TRUE(rolling(g.gs, RollKind::Save, Side::B)) << describe(g.gs, *g.gs.pending);
}

// ==== once per turn (01.03.01): Mark of Legend, Perfectly Adapted ====

namespace {

// Side A's Shoot step: the Chaos Lord with Mark of Legend 6" from the Termagants (no CP).
GameState mark_of_legend_shoot() {
    GameState gs = build(with_m147_rules(
        small_battle({with_enhancement(chaos_lord(), "Mark of Legend")}, {termagants()}),
        taking(csm_strike_force(), 1, "Mark of Legend", "Chaos Lord")));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 22, +1);
    row_below(unit_with(gs, Side::A, "Chaos Lord"), gants.models.front(), 6.0f);
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return std::holds_alternative<decision::Shoot>(s.pending->kind); });
    gs.command_points = {0, 0};
    return gs;
}

action::Shoot pistol_at_gants(const GameState& gs) {
    const Unit& lord = *std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.name == "Chaos Lord"; });
    const Unit& gants = *std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.name == "Termagants"; });
    const Model& m = lord.models.front();
    return action::Shoot{lord.id, ShootingType::Normal, {ShotDeclaration{m.id, weapon_index(m, "Plasma pistol"), 0, gants.id}}};
}

}  // namespace

TEST(AR_MarkOfLegend, OncePerTurnTheBearerCanRerollOneHitWoundOrSaveRoll) {
    GameState gs = mark_of_legend_shoot();
    ScriptedDice none{std::vector<int>{}};
    paced(gs, pistol_at_gants(gs), none);
    ASSERT_TRUE(rolling(gs, RollKind::Hit, Side::A));
    roll(gs, {1});
    ASSERT_TRUE(window_pending(gs));
    const WindowInfo w = window_info(gs).value();
    ASSERT_EQ(w.rule_options.size(), 1u);
    EXPECT_EQ(w.rule_options[0].name, "Mark of Legend");
    EXPECT_EQ(w.rule_options[0].dice, RecordDice::One);
    EXPECT_EQ(w.rule_options[0].limit, RuleLimit::OncePerTurn);
    EXPECT_EQ(w.rule_options[0].pickable, (std::vector<bool>{true}));
    const std::uint32_t mark = record_index(gs, "Mark of Legend");
    const action::UseRule use{mark, 0, 0, {0}};
    ASSERT_EQ(rule_uses_offered(gs), (std::vector<GameAction>{use}));
    // The wound block is not this roll's; two dice of a "one" re-roll are refused.
    EXPECT_FALSE(validate_action(gs, Side::A, action::UseRule{mark, 0, 1, {0}}).ok());
    ScriptedDice reroll{5};
    const auto used = paced(gs, use, reroll);
    EXPECT_EQ(the_one<event::RollChangedByRule>(used).rules, (std::vector<std::string>{"Mark of Legend"}));
    // 01.03.01: the use is recorded for the bearer's unit, its side, until the end of the turn.
    ASSERT_EQ(gs.rule_uses.size(), 1u);
    const UnitId lord = pistol_at_gants(gs).unit;
    EXPECT_EQ(gs.rule_uses[0], (RuleUse{mark, 0, Side::A, lord, RuleLimit::OncePerTurn}));
    // The wound roll's 1: no window now (the rule is used; no CP). With CP, the window offers Command Re-roll only and
    // refuses the rule.
    ASSERT_TRUE(rolling(gs, RollKind::Wound, Side::A));
    gs.command_points = {1, 0};
    roll(gs, {1});
    ASSERT_TRUE(window_pending(gs));
    EXPECT_TRUE(window_info(gs)->rule_options.empty());
    const auto reasons = rejection(gs, Side::A, action::UseRule{mark, 0, 1, {0}});
    EXPECT_NE(reasons.front().find("once per turn"), std::string::npos) << reasons.front();
    EXPECT_NE(reasons.front().find("01.03.01"), std::string::npos) << reasons.front();
    // The use state saves and reads back with the game, and is written only when set.
    const Json j = gs;
    ASSERT_TRUE(j.contains("rule_uses"));
    EXPECT_EQ(j.get<GameState>(), gs);
    // The end of the turn ends it.
    drive(gs, [](const GameState& s) { return turn_side(s) == Side::B; });
    EXPECT_TRUE(gs.rule_uses.empty());
    EXPECT_FALSE(Json(gs).contains("rule_uses"));
}

TEST(AR_PerfectlyAdapted, TheBearerCanRerollItsAdvanceRollOncePerTurn) {
    GameState gs = build(first_turn(
        with_m147_rules(small_battle({havocs()}, {with_enhancement(hive_tyrant(), "Perfectly Adapted")}),
                         csm_strike_force(), taking(tyranids_strike_force(), 4, "Perfectly Adapted", "Hive Tyrant")),
        Side::B));
    const UnitId tyrant = unit_with(gs, Side::B, "Hive Tyrant").id;
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return std::holds_alternative<decision::MoveUnits>(s.pending->kind); });
    gs.command_points = {0, 0};
    ScriptedDice none{std::vector<int>{}};
    paced(gs, action::StartMove{tyrant, MoveType::Advance}, none);
    ASSERT_TRUE(rolling(gs, RollKind::Advance, Side::B));
    roll(gs, {1});
    ASSERT_TRUE(window_pending(gs));
    const WindowInfo w = window_info(gs).value();
    ASSERT_EQ(w.rule_options.size(), 1u);
    EXPECT_EQ(w.rule_options[0].name, "Perfectly Adapted");
    const std::uint32_t adapted = record_index(gs, "Perfectly Adapted");
    const action::UseRule use{adapted, 0, 3, {0}};  // the advance roll's block
    ASSERT_EQ(rule_uses_offered(gs), (std::vector<GameAction>{use}));
    ScriptedDice six{6};
    const auto used = paced(gs, use, six);
    const event::RollChangedByRule e = the_one<event::RollChangedByRule>(used);
    EXPECT_EQ(std::get<event::AdvanceRolled>(e.result).roll, 6);
    EXPECT_EQ(gs.rule_uses.size(), 1u);
    EXPECT_FALSE(window_pending(gs));  // used: the roll stands
}

TEST(AR_PerfectlyAdapted, ASavingThrowIsTheBearersWhenItsModelAloneTakesTheSaves) {
    GameState gs = build(with_m147_rules(small_battle({havocs()}, {with_enhancement(hive_tyrant(), "Perfectly Adapted")}),
                                          csm_strike_force(),
                                          taking(tyranids_strike_force(), 4, "Perfectly Adapted", "Hive Tyrant")));
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_at(tyrant, 20, 30);
    row_below(unit_with(gs, Side::A, "Havoc Champion"), tyrant.models.front(), 12.0f);
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return std::holds_alternative<decision::Shoot>(s.pending->kind); });
    gs.command_points = {0, 0};
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    const Model& gunner = model_of(havoc, "Havoc w/ lascannon");
    const action::Shoot shoot{havoc.id, ShootingType::Normal,
                              {ShotDeclaration{gunner.id, weapon_index(gunner, "Havoc lascannon"), 0,
                                               unit_with(gs, Side::B, "Hive Tyrant").id}}};
    expect_valid(gs, Side::A, shoot);
    ScriptedDice none{std::vector<int>{}};
    paced(gs, shoot, none);
    ASSERT_TRUE(rolling(gs, RollKind::Hit, Side::A));
    roll(gs, {6});
    ASSERT_TRUE(rolling(gs, RollKind::Wound, Side::A));
    roll(gs, {6});
    ASSERT_TRUE(rolling(gs, RollKind::Save, Side::B)) << describe(gs, *gs.pending);
    roll(gs, {1});
    ASSERT_TRUE(window_pending(gs));
    EXPECT_EQ(window_info(gs)->side, Side::B);
    ASSERT_EQ(window_info(gs)->rule_options.size(), 1u);
    EXPECT_EQ(window_info(gs)->rule_options[0].name, "Perfectly Adapted");
    EXPECT_EQ(rule_uses_offered(gs), (std::vector<GameAction>{action::UseRule{record_index(gs, "Perfectly Adapted"), 0, 5, {0}}}));
}

// ==== a roll of dice added together, re-rolled whole: a battle-shock test on 3D6 (Synapse) ====

namespace {

// Side B's Battle-shock step: two battle-shocked Termagants units (with the test-only Steady) within Synapse range of
// the Hive Tyrant, the first one's roll pending (no CP).
// `army`: Steady as a detachment rule of side B's (M177, D-193: an army's passive effect for each unit).
GameState steady_battle_shock(bool army = false) {
    Json scenario = with_m147_rules(small_battle({havocs()}, {termagants(8.0f), termagants(30.0f), hive_tyrant(50.0f)}));
    if (army) {
        Json j = test_record("d149_steady").json;
        j["source"] = Json{{"kind", "detachment_rule"}, {"id", "d193-test-steady"}, {"hash", j["source"]["hash"]}};
        const RuleRecord r = parse_rule_record(j, "d149_steady as a detachment rule");
        const InventoryRule rule{r.key, "d149_steady", r.hash, {}, RuleStatus::Record, "D-148: by its record"};
        scenario["army_rules"]["B"]["rules"].push_back(Json(rule));
        if (!scenario["army_rules"].contains("records")) scenario["army_rules"]["records"] = Json::array();
        scenario["army_rules"]["records"].push_back(r.json);
    } else {
        add_test_record(scenario, Side::B, "d149_steady", {"Termagants"});
    }
    GameState gs = build(scenario);
    Unit& tyrant = unit_with(gs, Side::B, "Hive Tyrant");
    row_at(tyrant, 30, 32);
    std::vector<Unit*> gants;
    for (Unit& u : gs.units) {
        if (u.side == Side::B && u.name == "Termagants") gants.push_back(&u);
    }
    row_below(*gants.at(0), tyrant.models.front(), 2.0f);
    row_at(*gants.at(1), 29, 37, +1);
    for (Unit* u : gants) {
        u->battle_shocked = true;
        EXPECT_EQ(battle_shock_dice(gs, *u), 3);
    }
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return rolling(s, RollKind::BattleShock, Side::B); });
    gs.command_points = {0, 0};
    return gs;
}

}  // namespace

TEST(R01_05_02_Rerolls, ABattleShockRollOf3D6IsRerolledWhole) {
    GameState gs = steady_battle_shock();
    const UnitId first = roll_dice_info(gs)->unit;
    const auto rolled = roll(gs, {1, 1, 1});
    EXPECT_EQ(the_one<event::BattleShockRolled>(rolled).roll.leadership.total(), 3);
    // The roll waits in its window (Command Re-roll never re-rolls it: 15.02).
    ASSERT_TRUE(window_pending(gs));
    const WindowInfo w = window_info(gs).value();
    EXPECT_TRUE(w.options.empty());
    EXPECT_EQ(w.pickable, (std::vector<bool>{false, false, false}));
    ASSERT_EQ(w.rule_options.size(), 1u);
    EXPECT_TRUE(w.rule_options[0].whole_roll);
    EXPECT_EQ(w.rule_options[0].pickable, (std::vector<bool>{true, true, true}));
    EXPECT_EQ(w.rule_options[0].limit, RuleLimit::OncePerPhase);
    const std::uint32_t steady = record_index(gs, "d149_steady");
    EXPECT_EQ(rule_uses_offered(gs), (std::vector<GameAction>{action::UseRule{steady, 0, 0, {0}}}));
    const auto reasons = rejection(gs, Side::B, action::UseRule{steady, 0, 0, {1}});
    EXPECT_NE(reasons.front().find("re-rolled whole"), std::string::npos) << reasons.front();
    EXPECT_FALSE(validate_action(gs, Side::B, action::UseRule{steady, 0, 0, {0, 1}}).ok());
    // Every die is re-rolled (01.05.02), and the test judged from them: 12 passes Ld 8+.
    ScriptedDice dice{4, 4, 4};
    const auto used = paced(gs, action::UseRule{steady, 0, 0, {0}}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    const event::RollChangedByRule e = the_one<event::RollChangedByRule>(used);
    EXPECT_EQ(e.dice, (std::vector<std::size_t>{0, 1, 2}));
    const BattleShockRoll after = std::get<event::BattleShockRolled>(e.result).roll;
    EXPECT_EQ(after.leadership.third_die, 4);
    EXPECT_EQ(after.leadership.total(), 12);
    EXPECT_FALSE(after.becomes_battle_shocked);
    EXPECT_FALSE(gs.find_unit(first)->battle_shocked);  // 08.03: no longer battle-shocked
    EXPECT_EQ(events_of<event::BattleShockEnded>(used).size(), 1u);
    // 01.03.01: used once this phase by that unit; the other unit's Steady is its own.
    EXPECT_EQ(gs.rule_uses, (std::vector<RuleUse>{RuleUse{steady, 0, Side::B, first, RuleLimit::OncePerPhase}}));
    ASSERT_TRUE(rolling(gs, RollKind::BattleShock, Side::B));
    const UnitId second = roll_dice_info(gs)->unit;
    EXPECT_NE(second, first);
    roll(gs, {1, 1, 2});
    ASSERT_TRUE(window_pending(gs));
    EXPECT_EQ(window_info(gs)->rule_options.size(), 1u);
    // Declined: the roll stands; the end of the phase ends the use.
    ScriptedDice none{std::vector<int>{}};
    paced(gs, action::DeclineStratagems{}, none);
    EXPECT_TRUE(gs.find_unit(second)->battle_shocked);
    EXPECT_NE(gs.flow.stage, Stage::BattleShock);
    EXPECT_TRUE(gs.rule_uses.empty());
}

TEST(D193_ArmyRuleLimit, AnArmysPassiveEffectForEachUnitIsLimitedPerUnit) {
    // M177 (D-193, the review): Medusa's Wrath's form: a detachment rule's optional re-roll, once per phase, is each
    // unit's once (01.03.01), not once for the whole army.
    GameState gs = steady_battle_shock(true);
    const std::uint32_t steady = record_index(gs, "d149_steady");
    const UnitId first = roll_dice_info(gs)->unit;
    roll(gs, {1, 1, 1});
    ASSERT_TRUE(window_pending(gs));
    ASSERT_EQ(window_info(gs)->rule_options.size(), 1u);
    ScriptedDice dice{4, 4, 4};
    paced(gs, action::UseRule{steady, 0, 0, {0}}, dice);
    EXPECT_EQ(gs.rule_uses, (std::vector<RuleUse>{RuleUse{steady, 0, Side::B, first, RuleLimit::OncePerPhase}}));
    ASSERT_TRUE(rolling(gs, RollKind::BattleShock, Side::B));
    EXPECT_NE(roll_dice_info(gs)->unit, first);
    roll(gs, {1, 1, 2});
    ASSERT_TRUE(window_pending(gs));
    EXPECT_EQ(window_info(gs)->rule_options.size(), 1u);  // the second unit's own use
}

TEST(R01_05_02_Rerolls, DecliningTheRerollAppliesTheRollAsMade) {
    GameState gs = steady_battle_shock();
    const UnitId first = roll_dice_info(gs)->unit;
    roll(gs, {1, 1, 1});
    ASSERT_TRUE(window_pending(gs));
    ScriptedDice none{std::vector<int>{}};
    const auto declined = paced(gs, action::DeclineStratagems{}, none);
    EXPECT_TRUE(gs.find_unit(first)->battle_shocked);
    EXPECT_TRUE(gs.rule_uses.empty());
    EXPECT_TRUE(events_of<event::BattleShockEnded>(declined).empty());
}

TEST(D149_Off, WithArmyRulesOffABattleShockRollOpensNoWindowAndChangesNothing) {
    GameState gs = build(small_battle({havocs()}, {termagants(), hive_tyrant()}));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    gants.battle_shocked = true;
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return rolling(s, RollKind::BattleShock, Side::B); });
    gs.command_points = {0, 0};
    roll(gs, {1, 1});
    EXPECT_FALSE(window_pending(gs));
    EXPECT_FALSE(roll_pending(gs) && rolling(gs, RollKind::Reroll));
    EXPECT_TRUE(unit_with(gs, Side::B, "Termagants").battle_shocked);
    EXPECT_FALSE(Json(gs).contains("rule_uses"));
}

// ==== app 01.05.08: a die set to a value ====

namespace {

// Side A's Shoot step: the Havocs (with the test-only Sure Shot) 12" from the Termagants, their lascannons fired.
GameState sure_shot_volley() {
    Json scenario = with_m147_rules(small_battle({havocs()}, {termagants()}));
    add_test_record(scenario, Side::A, "d149_sure_shot", {"Havocs"});
    GameState gs = build(scenario);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Havoc Champion"), gants.models.front(), 12.0f);
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return std::holds_alternative<decision::Shoot>(s.pending->kind); });
    gs.command_points = {0, 0};
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    action::Shoot shoot{havoc.id, ShootingType::Normal, {}};
    for (const Model& m : havoc.models) {
        if (m.type_name != "Havoc w/ lascannon") continue;
        shoot.shots.push_back(ShotDeclaration{m.id, weapon_index(m, "Havoc lascannon"), 0, gants.id});
    }
    ScriptedDice none{std::vector<int>{}};
    paced(gs, shoot, none);
    return gs;
}

}  // namespace

TEST(R01_05_08_SetTo, ADieSetTo6IsACriticalHitAndIsNotRerolledAfterwards) {
    GameState gs = sure_shot_volley();
    ASSERT_TRUE(rolling(gs, RollKind::Hit, Side::A));
    ASSERT_EQ(pending_dice(gs), 4);
    gs.command_points = {1, 0};
    roll(gs, {2, 2, 3, 4});
    ASSERT_TRUE(window_pending(gs));
    const WindowInfo w = window_info(gs).value();
    ASSERT_EQ(w.rule_options.size(), 1u);
    EXPECT_EQ(w.rule_options[0].set_to, 6);
    EXPECT_FALSE(w.rule_options[0].whole_roll);
    const std::uint32_t sure = record_index(gs, "d149_sure_shot");
    EXPECT_EQ(rule_uses_offered(gs).size(), 4u);  // each die
    EXPECT_FALSE(validate_action(gs, Side::A, action::UseRule{sure, 0, 0, {0, 1}}).ok());  // one die
    ScriptedDice none{std::vector<int>{}};
    const auto used = paced(gs, action::UseRule{sure, 0, 0, {0}}, none);
    const event::RollChangedByRule e = the_one<event::RollChangedByRule>(used);
    EXPECT_EQ(e.set_to, 6);
    EXPECT_EQ(e.before, (std::vector<int>{2, 2, 3, 4}));
    EXPECT_EQ(e.after, (std::vector<int>{6, 2, 3, 4}));
    // 01.05.08: the rules for a 6 take effect: an unmodified 6 is a critical hit (05.01).
    const HitRolls hits = std::get<event::HitRollsMade>(e.result).rolls;
    EXPECT_EQ(hits.critical_hits(), 1);
    EXPECT_EQ(hits.rolls[0].outcome, HitOutcome::CriticalHit);
    // The window stays open for Command Re-roll (1 CP), which can't pick the set die (own decision).
    ASSERT_TRUE(window_pending(gs));
    EXPECT_FALSE(window_info(gs)->pickable.at(0));
    const auto reasons = rejection(gs, Side::A, action::UseStratagem{Stratagem::CommandReroll, e.unit, 0});
    EXPECT_NE(reasons.front().find("set to a value"), std::string::npos) << reasons.front();
    EXPECT_TRUE(validate_action(gs, Side::A, action::UseStratagem{Stratagem::CommandReroll, e.unit, 1}).ok());
    EXPECT_FALSE(validate_action(gs, Side::A, action::UseRule{sure, 0, 0, {1}}).ok());  // once per turn: used
}

// ==== save and replay (format 8 kept) ====

TEST(D149_Save, TheNewFieldsAreWrittenOnlyWhenSetAndReadBack) {
    // A window with a mandatory re-roll due, mid-attack: every new field saves and reads back.
    Fight f = veterans_fight(false);
    const int attacks = pending_dice(f.gs);
    roll(f.gs, all(attacks, 4));
    roll(f.gs, with_ones(attacks, 1, 3));
    ASSERT_TRUE(rolling(f.gs, RollKind::Reroll));
    const Json j = f.gs;
    EXPECT_EQ(j.at("flow").at("window").at("reroll_due"), Json::array({0}));
    EXPECT_FALSE(j.at("flow").at("window").contains("set_dice"));
    EXPECT_TRUE(j.at("flow").at("attack").at("batches").at(0).at("profile").contains("roll_rules"));
    EXPECT_EQ(j.get<GameState>(), f.gs);
    // The actions and the decision's roll kind.
    for (const GameAction& a : {GameAction{action::UseRule{1, 2, 3, {0, 4}}}, GameAction{action::RollDice{RollKind::Reroll, f.attacker}}}) {
        EXPECT_EQ(Json(a).get<GameAction>(), a);
    }
    EXPECT_EQ(roll_kind_from_name("Reroll"), RollKind::Reroll);
    // RuleUse: the unit omitted when absent.
    const RuleUse army{1, 0, Side::B, std::nullopt, RuleLimit::OncePerBattle};
    EXPECT_FALSE(Json(army).contains("unit"));
    EXPECT_EQ(Json(army).get<RuleUse>(), army);
    // Twin-linked's pending re-rolls keep the dice a record re-rolled.
    PendingWoundRerolls p{0, {}, {1, 3}};
    EXPECT_EQ(Json(p).at("rerolled"), Json::array({1, 3}));
    EXPECT_EQ(Json(p).get<PendingWoundRerolls>(), p);
    EXPECT_FALSE(Json(PendingWoundRerolls{}).contains("rerolled"));
}

TEST(D149_Save, ASessionReplayedFromItsStepsReachesTheSameState) {
    // The steps of a game with a mandatory re-roll and an optional one, replayed from the initial state.
    Fight f = veterans_fight(true);
    const GameState start = f.gs;
    std::vector<std::pair<Side, GameAction>> steps;
    const auto step = [&](const GameAction& a, std::vector<int> faces) {
        ScriptedDice dice{std::move(faces)};
        steps.emplace_back(decider(f.gs), a);
        apply_action_paced(f.gs, decider(f.gs), a, dice);
    };
    const int attacks = pending_dice(f.gs);
    const auto roll_action = [&f]() {
        const auto& d = std::get<decision::RollDice>(f.gs.pending->kind);
        return GameAction{action::RollDice{d.roll, d.unit}};
    };
    step(roll_action(), all(attacks, 4));
    step(roll_action(), with_ones(attacks, 1, 3));
    ASSERT_TRUE(window_pending(f.gs));
    step(action::UseRule{record_index(f.gs, "Veterans of the Long War"), 1, 0, {0}}, {5});
    // Replay: the same steps with the same dice reach the same state; the steps save and read back.
    GameState again = start;
    std::vector<std::vector<int>> faces{all(attacks, 4), with_ones(attacks, 1, 3), {5}};
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const Json saved = steps[i].second;
        ScriptedDice dice{faces[i]};
        ASSERT_TRUE(validate_action(again, steps[i].first, saved.get<GameAction>()).ok());
        apply_action_paced(again, steps[i].first, saved.get<GameAction>(), dice);
    }
    EXPECT_EQ(again, f.gs);
}
