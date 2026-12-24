// M161 (D-167): grants, stratagems and objectives (D-163's G1-G6, S1-S3 and O1): core abilities granted (Lone Operative
// while a condition holds, Scouts X", Infiltrators, Deep Strike), weapon abilities granted ([PRECISION], [HAZARDOUS],
// [ANTI-X Y+], [INDIRECT FIRE], [PISTOL], [SUSTAINED HITS D3] and [IGNORES COVER] against some targets), a save against
// ranged attacks only, the Benefit of Cover removed, eligibility to shoot or charge taken away, a unit targetable only from
// within N", D and OC halved, AP improved on a Critical Wound, a weapon by name, W added, riders on another rule (every
// option, its test modified, re-rolled or passed, a mortal wound added), a rule lost, Fire Overwatch's hits on 5+ and its
// use forbidden, a core stratagem for 0CP regardless of other uses, the opponent's stratagem +1CP, a TARGET more than N"
// from enemy units, and an objective secured by a rule (14.03). Test-only records: tests/data/rules/d167_*.json.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const std::vector<std::string> kRecords{
    "d167_shadow",  "d167_infiltrate", "d167_precise", "d167_volatile", "d167_bane",    "d167_mortars",
    "d167_sidearms", "d167_frenzy",    "d167_hunters", "d167_warded",   "d167_exposed", "d167_pinned",
    "d167_veiled",  "d167_halved",     "d167_rending", "d167_named",    "d167_mighty",  "d167_bargain",
    "d167_both",    "d167_harsh",      "d167_second",  "d167_sure",     "d167_forsaken", "d167_vigilant",
    "d167_unseen",  "d167_heroic",     "d167_null",    "d167_strike",   "d167_hold",    "d167_lurkers", "d167_void",
    "d167_unending"};

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}

struct Rec {
    Side side;
    std::string name;
    std::vector<std::string> units;
};
Rec A(const std::string& name, std::vector<std::string> units = {"Legionaries"}) { return Rec{Side::A, name, std::move(units)}; }
Rec B(const std::string& name, std::vector<std::string> units = {"Termagants"}) { return Rec{Side::B, name, std::move(units)}; }

// Legionaries (side A) and Termagants (side B) with army rules on, none of the stock lists' records and the test
// records named (as M160's tests).
Json scenario_with(const std::vector<Rec>& records, Side first = Side::A, std::vector<Json> a_units = {}) {
    if (a_units.empty()) a_units.push_back(legionaries());
    Json scenario = small_battle(a_units, {termagants()});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = first == Side::A ? "A" : "B";
    add_army_rules(scenario, csm_strike_force(), tyranids_strike_force(), stock_factions(), stock_resolver());
    ArmyRulesState rules = scenario.at("army_rules").get<ArmyRulesState>();
    for (SideInventory& side : rules.sides) {
        for (InventoryRule& r : side.rules) {
            if (r.status != RuleStatus::Record && r.status != RuleStatus::HandWritten) continue;
            r.status = RuleStatus::NotApplied;
            r.reason = "D-147: no record yet";
        }
    }
    rules.records.clear();
    scenario["army_rules"] = rules;
    for (const Rec& r : records) add_test_record(scenario, r.side, r.name, r.units);
    return scenario;
}

// The Termagants' row at (20", 30") going north, the Legionaries' row `gap_in`" below it.
struct Battle {
    GameState gs;
    UnitId legion;
    UnitId gants;
};
Battle battle(const std::vector<Rec>& records, float gap_in = 12.0f, Side first = Side::A) {
    Battle out{build(scenario_with(records, first)), {}, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    Unit& l = unit_with(out.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), gap_in);
    out.legion = l.id;
    out.gants = t.id;
    return out;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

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

template <typename Stop>
void drive(GameState& gs, Stop stop, int guard = 800) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename E>
E the_one(const std::vector<GameEvent>& events) {
    const auto found = events_of<E>(events);
    EXPECT_EQ(found.size(), 1u);
    return found.empty() ? E{} : found.front();
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

bool rolling(const GameState& gs, RollKind kind) {
    const auto* r = gs.pending ? std::get_if<decision::RollDice>(&gs.pending->kind) : nullptr;
    return r != nullptr && r->roll == kind;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

std::vector<GameEvent> roll(GameState& gs, std::vector<int> faces) {
    EXPECT_TRUE(roll_pending(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice{std::move(faces)};
    auto events = apply_action_paced(gs, gs.pending->side, action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    while (window_pending(gs) && window_info(gs)->timing == WindowTiming::AfterRoll) {
        auto more = paced(gs, action::DeclineStratagems{});
        events.insert(events.end(), more.begin(), more.end());
    }
    return events;
}

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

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

// Side A's Shoot step (no CP from there), the Legionaries' boltguns fired at the Termagants: the Bargain's window.
Battle bargain_window(const std::vector<Rec>& records) {
    Battle b = battle(records);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& gs) { return deciding<decision::Shoot>(gs, Side::A); });
    b.gs.command_points = {0, 0};
    paced(b.gs, fire(b.gs, b.legion, "Boltgun", b.gants));
    return b;
}

action::UseRule use(const GameState& gs, const std::string& rule, std::optional<UnitId> unit) {
    return action::UseRule{record_index(gs, rule), 0, 0, {}, unit};
}

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json one_effect(Json effect) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source",
                 {{"kind", "datasheet_ability"}, {"datasheet", "d167-test-0099"}, {"name", "Probe"}, {"hash", "fnv1a64:d167000000000099"}}},
                {"effects", Json::array({std::move(effect)})}};
}
Json passive(Json do_, Json extra = Json::object()) {
    Json e{{"who", "unit"}, {"do", std::move(do_)}};
    for (auto it = extra.begin(); it != extra.end(); ++it) e[it.key()] = it.value();
    return one_effect(std::move(e));
}

const Model& champion(const GameState& gs, UnitId legion) { return gs.find_unit(legion)->models.front(); }

}  // namespace

// ==== The record format (the parser) ====

TEST(D167_Reader, TheTestRecordsReadAndWriteBack) {
    for (const std::string& name : kRecords) {
        SCOPED_TRACE(name);
        const RuleRecord r = test_record(name);
        EXPECT_EQ(Json(r), read_json_file(repo_root() / "tests/data/rules" / (name + ".json")));
    }
    EXPECT_EQ(std::get<RecordIneligible>(test_record("d167_pinned").effects[0].blocks[0]), (RecordIneligible{true, true}));
    EXPECT_EQ(std::get<RecordTargetableWithin>(test_record("d167_veiled").effects[0].blocks[0]),
              (RecordTargetableWithin{12, 6}));
    const RuleRecord harsh = test_record("d167_harsh");
    EXPECT_EQ(std::get<RecordRider>(harsh.effects[0].blocks[0]).test_add, -1);
    EXPECT_EQ(std::get<RecordRider>(harsh.effects[0].blocks[1]).mortal_wounds_add, 1);
    EXPECT_EQ(std::get<RecordLoseRule>(test_record("d167_forsaken").effects[0].blocks[0]).rule, "Bargain");
    EXPECT_EQ(std::get<RecordOverwatch>(test_record("d167_vigilant").effects[0].blocks[0]).hits_on, 5);
    const RecordEffect heroic = test_record("d167_heroic").effects[0];
    EXPECT_TRUE(heroic.cost_free);
    EXPECT_TRUE(heroic.cost_regardless);
    EXPECT_EQ(heroic.cost_stratagems, (std::vector<Stratagem>{Stratagem::HeroicIntervention}));
    EXPECT_TRUE(test_record("d167_null").effects[0].cost_opponent);
    EXPECT_EQ(test_record("d167_strike").stratagem->target.away_in, 6);
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(test_record("d167_hold").effects[0].steps[0]));
    EXPECT_TRUE(std::get<RecordModify>(test_record("d167_rending").effects[0].blocks[0]).attacks.critical_wound);
    EXPECT_EQ(std::get<RecordModify>(test_record("d167_named").effects[0].blocks[0]).attacks.weapons,
              (std::vector<std::string>{"Boltgun"}));
}

TEST(D167_Reader, MalformedFormsAreRefusedWithTheirReason) {
    const Json selected_to_shoot{{"on", "selected_to_shoot"}};
    const std::vector<std::pair<Json, std::string>> cases{
        // G1: a keyword granted while a condition holds; Scouts while the battle reads otherwise; a triggered grant's while.
        {passive(Json::array({{{"grant", {{"keyword", "SMOKE"}}}}}), {{"while", {{"strength", "below_starting"}}}}),
         "a keyword granted while a condition holds waits"},
        {passive(Json::array({{{"grant", {{"core_ability", "Scouts 6\""}}}}}), {{"while", {{"strength", "below_starting"}}}}),
         "D-167"},
        // G3: a save's attacks name only the type (D-187 SV1 adds "psychic" and an attacker; "closest" stays refused).
        {passive(Json::array({{{"modify", {{"value", "InSv"}, {"set", 4}, {"attacks", {{"type", "ranged"}, {"closest", true}}}}}}})),
         "a save's \"attacks\" names only the type"},
        {passive(Json::array({{{"modify", {{"value", "T"}, {"add", 1}, {"attacks", {{"type", "ranged"}}}}}}})),
         "has no \"attacks\""},
        // G5: critical_wound with AP only; W added only.
        {passive(Json::array({{{"modify", {{"value", "S"}, {"add", 1}, {"attacks", {{"critical_wound", true}}}}}}})),
         "\"critical_wound\" goes with a modify of AP"},
        {passive(Json::array({{{"modify", {{"value", "W"}, {"subtract", 1}}}}})), "W is added to"},
        {one_effect({{"when", selected_to_shoot}, {"who", "unit"}, {"do", Json::array({{{"modify", {{"value", "W"}, {"add", 1}}}}})}}),
         "W is added to when the game is built"},
        // G4
        {passive(Json::array({{{"ineligible", Json::object()}}})), "names \"shoot\", \"charge\" or both"},
        {passive(Json::array({{{"targetable_within", {{"in", 6}, {"lone_operative_in", 12}}}}})),
         "\"lone_operative_in\" is at most \"in\""},
        // G6
        {passive(Json::array({{{"rider", {{"rule", "Bargain"}}}}})), "a rider block has exactly one rider"},
        {passive(Json::array({{{"rider", {{"rule", "Bargain"}, {"test_passed", true}, {"test_reroll", true}}}}})),
         "a rider block has exactly one rider"},
        {one_effect({{"when", selected_to_shoot}, {"who", "unit"}, {"do", Json::array({{{"lose_rule", {{"rule", "Bargain"}}}}})}}),
         "a rule lost is the army's or unit's always"},
        // S2
        {passive(Json::array({{{"overwatch", {{"hits_on", 6}}}}})), "\"hits_on\" is 2-5"},
        {passive(Json::array({{{"overwatch", {{"hits_on", 5}, {"forbidden", true}}}}})), "has \"hits_on\" or \"forbidden\""},
        // S1, S2: the cost changes.
        {one_effect({{"when", {{"on", "stratagem_targets"}}}, {"who", "unit"}, {"decision", "optional"},
                     {"do", Json::array({{{"cp", {{"stratagem_cost", 1}}}}})}}),
         "an increase is of the opponent's use"},
        {one_effect({{"when", {{"on", "stratagem_targets"}}}, {"who", "unit"}, {"decision", "optional"},
                     {"do", Json::array({{{"cp", {{"free", true}, {"regardless", true}}}}})}}),
         "\"regardless\" names its stratagems"},
        {one_effect({{"when", {{"on", "stratagem_targets"}}}, {"who", "unit"}, {"decision", "optional"},
                     {"do", Json::array({{{"cp", {{"free", true}, {"regardless", true}, {"stratagems", {"InsaneBravery"}}}}}})}}),
         "\"regardless\" for InsaneBravery waits for a rule that needs it"},  // M180 (D-197): Command Re-roll's is in
        {one_effect({{"when", {{"on", "stratagem_targets"}}}, {"who", "unit"}, {"decision", "optional"},
                     {"do", Json::array({{{"cp", {{"free", true}, {"regardless", true}, {"stratagems", {"Explosives"}}}}}})}}),
         "\"regardless\" for Explosives waits"},
        {one_effect({{"when", {{"on", "stratagem_targets"}}}, {"who", "unit"}, {"decision", "optional"},
                     {"do", Json::array({{{"cp", {{"free", true}, {"stratagems", {"tank_shock"}}}}}})}}),
         "is not a core stratagem's name"},
        {one_effect({{"when", {{"on", "stratagem_targets"}}}, {"who", "unit"}, {"decision", "optional"},
                     {"do", Json::array({{{"cp", {{"free", true}, {"stratagem_cost", -1}}}}})}}),
         "a cost change has \"stratagem_cost\": N or \"free\""},
    };
    for (const auto& [record, reason] : cases) {
        SCOPED_TRACE(record.dump());
        EXPECT_TRUE(has(record_refusal(record), reason)) << record_refusal(record);
    }
}

TEST(D167_Json, TheNewFieldsRoundTripAndAreWrittenOnlyWhenSet) {
    Battle b = battle({A("d167_shadow")});
    const Model& m = champion(b.gs, b.legion);
    ASSERT_FALSE(m.granted.empty());
    const Json j = b.gs;
    EXPECT_EQ(j.get<GameState>(), b.gs);
    // The conditional grant keeps its effect (GrantedRule::effect); an unconditional one has none.
    bool conditional = false;
    bool plain = false;
    for (const GrantedRule& g : m.granted) (g.effect ? conditional : plain) = true;
    EXPECT_TRUE(conditional);
    EXPECT_TRUE(plain);
    AttackProfile p;
    EXPECT_FALSE(Json(p).contains("critical_wound_ap"));
    p.critical_wound_ap = -2;
    EXPECT_EQ(Json(p).get<AttackProfile>(), p);
    EXPECT_FALSE(Json(AttackProfile{}).contains("snap_hits_on"));
    p.snap_hits_on = 5;
    EXPECT_EQ(Json(p).get<AttackProfile>(), p);
    EXPECT_EQ(to_string(parse_dice_expr("(D6+1)/2")), "(D6+1)/2");
    EXPECT_EQ(parse_dice_expr("D6/2").max_value(), 3);
}

TEST(D167_ArmyRulesOff, TheQueriesReadNothing) {
    Json scenario = small_battle({legionaries()}, {termagants()});
    GameState gs = build(scenario);
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_FALSE(record_no_cover(gs, t));
    EXPECT_FALSE(record_ineligible(gs, l, false));
    EXPECT_FALSE(record_overwatch_forbidden(gs, t));
    EXPECT_FALSE(record_targetable_problem(gs, l.models.front(), t).has_value());
    EXPECT_TRUE(record_riders(gs, l, 0).empty());
    EXPECT_EQ(stratagem_increase(gs, Side::A, {t.id}), 0);
}

// ==== G1: core abilities granted ====

TEST(R24_24_LoneOperative, GrantedWhileTheUnitIsBelowItsStartingStrength) {
    Battle b = battle({A("d167_shadow")});
    const Unit& l = *b.gs.find_unit(b.legion);
    EXPECT_FALSE(lone_operative_mm(b.gs, l).has_value());
    EXPECT_FALSE(lone_operative_mm(l).has_value());  // the unit-only form reads no conditional grant
    b.gs.find_unit(b.legion)->models.pop_back();  // a model destroyed (removed): below its Starting Strength
    EXPECT_TRUE(lone_operative_mm(b.gs, *b.gs.find_unit(b.legion)).has_value());
}

TEST(R24_31_Scouts, AGrantedScoutsMoveAndInfiltratorsAndDeepStrike) {
    Battle b = battle({A("d167_shadow"), B("d167_infiltrate")});
    const std::optional<float> scout = scout_move_mm(*b.gs.find_unit(b.legion));
    ASSERT_TRUE(scout.has_value());
    EXPECT_NEAR(*scout, in(6.0f), 0.01f);
    EXPECT_TRUE(has_infiltrators(*b.gs.find_unit(b.gants)));
    EXPECT_TRUE(has_deep_strike(*b.gs.find_unit(b.gants)));
    EXPECT_FALSE(has_infiltrators(*b.gs.find_unit(b.legion)));
}

// ==== G2: weapon abilities granted ====

TEST(R24_28_Precision, GrantedToMeleeWeaponsOnly) {
    Battle b = battle({A("d167_precise")});
    const Unit& l = *b.gs.find_unit(b.legion);
    const Model& m = champion(b.gs, b.legion);
    EXPECT_TRUE(weapon_abilities(b.gs, l, m, weapon_of(m, "Close combat weapon")).has<ability::Precision>());
    EXPECT_FALSE(weapon_abilities(b.gs, l, m, weapon_of(m, "Boltgun")).has<ability::Precision>());
}

TEST(R24_03_Anti, AGrantedAntiInfantryMakesA4PlusACriticalWound) {
    Battle b = battle({A("d167_bane")});
    const Model& m = champion(b.gs, b.legion);
    AttackContext ctx;
    const AttackProfile p = attack_profile(b.gs, m, "Boltgun", *b.gs.find_unit(b.gants), ctx);
    EXPECT_EQ(p.critical_wound_on, 4);  // Termagants are INFANTRY
}

TEST(R24_19_IndirectFire, AGrantedIndirectFireWeaponCanShootIndirectly) {
    Battle b = battle({A("d167_mortars")});
    const Unit& l = *b.gs.find_unit(b.legion);
    EXPECT_TRUE(has_indirect_fire_weapon(b.gs, l));
    EXPECT_FALSE(has_indirect_fire_weapon(l));
    EXPECT_TRUE(may_shoot_indirect(b.gs, l));
}

TEST(R24_27_Pistol, AGrantedPistolIsACloseQuartersWeapon) {
    Battle b = battle({A("d167_sidearms")});
    const Unit& l = *b.gs.find_unit(b.legion);
    const Model& m = champion(b.gs, b.legion);
    EXPECT_TRUE(weapon_abilities(b.gs, l, m, weapon_of(m, "Boltgun")).has<ability::CloseQuarters>());
    EXPECT_FALSE(weapon_abilities(l, m, weapon_of(m, "Boltgun")).has<ability::CloseQuarters>());
}

TEST(R24_15_Hazardous, AGrantedHazardousWeaponIsCountedAtSelectWeapons) {
    Battle with = battle({A("d167_volatile")});
    Battle without = battle({});
    const Unit& l = *with.gs.find_unit(with.legion);
    const Model& m = champion(with.gs, with.legion);
    EXPECT_TRUE(weapon_abilities(with.gs, l, m, weapon_of(m, "Boltgun")).has<ability::Hazardous>());
    EXPECT_FALSE(weapon_abilities(without.gs, *without.gs.find_unit(without.legion), champion(without.gs, without.legion),
                                  weapon_of(m, "Boltgun"))
                     .has<ability::Hazardous>());
}

TEST(R24_36_SustainedHits, ARandomXGrantedAgainstInfantryTargets) {
    Battle b = battle({A("d167_frenzy")});
    const Model& m = champion(b.gs, b.legion);
    AttackContext ctx;
    const AttackProfile p = attack_profile(b.gs, m, "Boltgun", *b.gs.find_unit(b.gants), ctx);
    const auto it = std::find_if(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                                 [](const WeaponAbility& a) { return std::holds_alternative<ability::SustainedHits>(a); });
    ASSERT_NE(it, p.attack_time_abilities.end());
    EXPECT_EQ(std::get<ability::SustainedHits>(*it).random, parse_dice_expr("D3"));
}

// ==== G3: saves by attack type ====

TEST(R05_03_Groups, AnInvulnerableSaveAgainstRangedAttacksOnly) {
    Battle b = battle({B("d167_warded")});
    const Unit& t = *b.gs.find_unit(b.gants);
    const std::vector<AllocationGroup> ranged = create_allocation_groups(b.gs, t, WeaponKind::Ranged);
    const std::vector<AllocationGroup> melee = create_allocation_groups(b.gs, t, WeaponKind::Melee);
    ASSERT_FALSE(ranged.empty());
    ASSERT_FALSE(melee.empty());
    EXPECT_EQ(ranged.front().invuln_save, std::optional<int>(4));
    EXPECT_EQ(melee.front().invuln_save, std::nullopt);
    EXPECT_EQ(create_allocation_groups(b.gs, t), melee);  // no attack: none of the ranged attacks' modifiers
}

// ==== G4: cover and eligibility ====

TEST(R13_08_BenefitOfCover, ANoCoverRuleTakesAwayARecordsCover) {
    Battle b = battle({B("d148_shrouded"), B("d167_exposed")});
    EXPECT_TRUE(record_no_cover(b.gs, *b.gs.find_unit(b.gants)));
    EXPECT_FALSE(record_cover(b.gs, *b.gs.find_unit(b.gants)));
    Battle shrouded = battle({B("d148_shrouded")});
    EXPECT_TRUE(record_cover(shrouded.gs, *shrouded.gs.find_unit(shrouded.gants)));
}

TEST(R24_18_IgnoresCover, GrantedAgainstSomeTargetsAndRemovesTheirCover) {
    Battle b = battle({A("d167_hunters"), B("d148_shrouded")});
    const Unit& l = *b.gs.find_unit(b.legion);
    const Model& m = champion(b.gs, b.legion);
    EXPECT_TRUE(record_denies_cover(b.gs, l, m, weapon_of(m, "Boltgun"), *b.gs.find_unit(b.gants)));
    const std::vector<ShotDeclaration> shots{ShotDeclaration{m.id, weapon_index(m, "Boltgun"), 0, b.gants}};
    const std::vector<WeaponSelection> sel = make_weapon_selections(b.gs, l, ShootingType::Normal, shots);
    ASSERT_EQ(sel.size(), 1u);
    EXPECT_FALSE(sel[0].benefit_of_cover);
    Battle plain = battle({B("d148_shrouded")});
    const Unit& pl = *plain.gs.find_unit(plain.legion);
    const Model& pm = champion(plain.gs, plain.legion);
    const std::vector<ShotDeclaration> pshots{ShotDeclaration{pm.id, weapon_index(pm, "Boltgun"), 0, plain.gants}};
    EXPECT_TRUE(make_weapon_selections(plain.gs, pl, ShootingType::Normal, pshots).at(0).benefit_of_cover);
}

TEST(R10_02_SelectEligibleUnit, ARuleMakesAUnitIneligibleToShootAndToCharge) {
    Battle b = battle({A("d167_pinned")});
    const Unit& l = *b.gs.find_unit(b.legion);
    const std::optional<std::string> shoot = unit_shoot_problem(b.gs, l);
    ASSERT_TRUE(shoot.has_value());
    EXPECT_TRUE(has(*shoot, "10.02 (D-167)"));
    const std::optional<std::string> charge = declare_charge_problem(b.gs, l);
    ASSERT_TRUE(charge.has_value());
    EXPECT_TRUE(has(*charge, "11.02 (D-167)"));
}

TEST(R04_02_SelectTargets, AUnitTargetableOnlyByAModelWithin12Inches) {
    Battle far = battle({B("d167_veiled")}, 14.0f);
    const std::optional<std::string> p =
        record_targetable_problem(far.gs, champion(far.gs, far.legion), *far.gs.find_unit(far.gants));
    ASSERT_TRUE(p.has_value());
    EXPECT_TRUE(has(*p, "within 12\""));
    Battle near = battle({B("d167_veiled")}, 10.0f);
    EXPECT_FALSE(record_targetable_problem(near.gs, champion(near.gs, near.legion), *near.gs.find_unit(near.gants)));
    // Not among the shot options from beyond it.
    const std::vector<ShotDeclaration> options = shot_options(far.gs, *far.gs.find_unit(far.legion), ShootingType::Normal);
    for (const ShotDeclaration& o : options) EXPECT_NE(o.target, far.gants);
}

// ==== G5: values ====

TEST(R02_02_ModifyingCharacteristics, DamageAndOCHalvedRoundingUp) {
    Battle b = battle({B("d167_halved")});
    const Unit& t = *b.gs.find_unit(b.gants);
    EXPECT_EQ(objective_control_characteristic(b.gs, t, t.models.front()), std::optional<int>(1));  // 2 halved
    const Model& m = champion(b.gs, b.legion);
    AttackContext ctx;
    EXPECT_EQ(attack_profile(b.gs, m, "Boltgun", t, ctx).damage, DiceExpr::fixed(1));  // 1 halved, rounded up
}

TEST(R05_03_Saves, AnAttackThatScoresACriticalWoundHasItsAPImproved) {
    Battle b = battle({A("d167_rending")});
    const Model& m = champion(b.gs, b.legion);
    AttackContext ctx;
    const AttackProfile p = attack_profile(b.gs, m, "Boltgun", *b.gs.find_unit(b.gants), ctx);
    ASSERT_TRUE(p.critical_wound_ap.has_value());
    EXPECT_NE(*p.critical_wound_ap, p.armour_penetration);
    Battle plain = battle({});
    const AttackProfile q =
        attack_profile(plain.gs, champion(plain.gs, plain.legion), "Boltgun", *plain.gs.find_unit(plain.gants), ctx);
    EXPECT_EQ(p.armour_penetration, q.armour_penetration);
    EXPECT_FALSE(q.critical_wound_ap.has_value());
}

TEST(R05_03_Saves, TheCriticalWoundsArePoolOfTheirOwnWithTheImprovedAP) {
    Battle b = bargain_window({A("d167_rending")});
    // No Bargain record: the unit shoots at once. Hits on 3+, wounds on 4+ (S4 against T3): one critical wound (6).
    ASSERT_TRUE(rolling(b.gs, RollKind::Hit));
    std::vector<int> hits(10, 4);
    roll(b.gs, hits);
    ASSERT_TRUE(rolling(b.gs, RollKind::Wound));
    std::vector<int> wounds{6, 5, 5, 1, 1, 1, 1, 1, 1, 1};
    roll(b.gs, wounds);
    const AttackFlow& f = *b.gs.flow.attack;
    ASSERT_TRUE(f.current.has_value());
    // The pool started is the critical wound's (1 save roll), with the improved AP; the other two wait.
    EXPECT_EQ(f.current->wounds, 1);
    const AttackProfile& sharp = f.batches[f.current->batch].profile;
    EXPECT_FALSE(sharp.critical_wound_ap.has_value());
    ASSERT_EQ(f.pools.size(), 1u);
    EXPECT_EQ(f.pools[0].saves, 2);
    EXPECT_NE(f.batches[f.pools[0].batch].profile.armour_penetration, sharp.armour_penetration);
}

TEST(R02_01_Characteristics, AWeaponByNameAndWAddedWhenTheGameIsBuilt) {
    Battle b = battle({A("d167_named"), A("d167_mighty")});
    const Model& m = champion(b.gs, b.legion);
    Battle plain = battle({});
    const Model& pm = champion(plain.gs, plain.legion);
    AttackContext ctx;
    const Unit& t = *b.gs.find_unit(b.gants);
    EXPECT_EQ(attack_profile(b.gs, m, "Boltgun", t, ctx).strength,
              attack_profile(plain.gs, pm, "Boltgun", *plain.gs.find_unit(plain.gants), ctx).strength + 1);
    EXPECT_EQ(attack_profile(b.gs, m, "Bolt pistol", t, ctx).strength,
              attack_profile(plain.gs, pm, "Bolt pistol", *plain.gs.find_unit(plain.gants), ctx).strength);
    EXPECT_EQ(m.characteristics.wounds, pm.characteristics.wounds + 1);
    EXPECT_EQ(m.wounds_remaining, pm.wounds_remaining + 1);
}

// ==== G6: rules about rules ====

TEST(D167_Riders, BothOptionsAreSelectedWithoutAChoice) {
    Battle b = bargain_window({A("d167_bargain"), A("d167_both")});
    paced(b.gs, use(b.gs, "Bargain", b.legion));
    roll(b.gs, {4, 4});  // passed
    EXPECT_FALSE(deciding<decision::ChooseRuleOption>(b.gs, Side::A));
    const Unit& l = *b.gs.find_unit(b.legion);
    const Model& m = l.models.front();
    EXPECT_TRUE(weapon_abilities(b.gs, l, m, weapon_of(m, "Boltgun")).has<ability::LethalHits>());
    EXPECT_TRUE(weapon_abilities(b.gs, l, m, weapon_of(m, "Boltgun")).has<ability::SustainedHits>());
}

TEST(D167_Riders, TheTestIsModifiedAndItsMortalWoundsGetOneMore) {
    Battle b = bargain_window({A("d167_bargain"), A("d167_harsh")});
    paced(b.gs, use(b.gs, "Bargain", b.legion));
    const auto tested = roll(b.gs, {3, 3});  // 6 - 1 = 5: below Ld 6+ (fails; it would pass at 6 without the rider)
    const event::RuleTestTaken t = the_one<event::RuleTestTaken>(tested);
    EXPECT_FALSE(t.roll.success);
    EXPECT_EQ(t.roll.modifier, -1);
    // The Bargain's 1 mortal wound (fixed: no roll), and the rider's 1.
    ASSERT_TRUE(deciding<decision::OrderCasualties>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    const UnitId target = std::get<decision::OrderCasualties>(b.gs.pending->kind).target;
    const auto inflicted = paced(b.gs, action::OrderCasualties{target, model_ids(*find_unit_anywhere(b.gs, target))});
    EXPECT_EQ(the_one<event::MortalWoundsInflicted>(inflicted).result.steps.size(), 2u);  // 1, and the rider's 1
}

TEST(D167_Riders, AFailedTestIsReRolled) {
    Battle b = bargain_window({A("d167_bargain"), A("d167_second")});
    paced(b.gs, use(b.gs, "Bargain", b.legion));
    const auto tested = roll(b.gs, {1, 1, 5, 5});  // failed, re-rolled: 10
    EXPECT_TRUE(the_one<event::RuleTestTaken>(tested).roll.success);
}

TEST(D167_Riders, TheTestIsPassedAutomatically) {
    Battle b = bargain_window({A("d167_bargain"), A("d167_sure")});
    paced(b.gs, use(b.gs, "Bargain", b.legion));
    const auto tested = roll(b.gs, {1, 1});
    EXPECT_TRUE(the_one<event::RuleTestTaken>(tested).roll.success);
    EXPECT_TRUE(deciding<decision::ChooseRuleOption>(b.gs, Side::A));
}

// Only the units that lose the rule lose its attachments: another unit of the side keeps its own. (An army-level
// attachment is a detachment rule's, an enhancement's or a stratagem's, which have no name a rule could lose; D-167.)
TEST(D167_LoseRule, OnlyTheUnitsThatLoseItLoseIt) {
    GameState gs = build(scenario_with({A("d167_bargain", {"Legionaries", "Termagants"}), A("d167_forsaken")},
                                             Side::A, {legionaries(30.0f), termagants(40.0f)}));
    const std::uint32_t bargain = record_index(gs, "Bargain");
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    int kept = 0;
    for (const RecordAttachment& a : gs.army_rules->attachments) {
        if (a.record != bargain) continue;
        ++kept;
        EXPECT_NE(a.unit, std::optional<UnitId>(legion));
    }
    EXPECT_EQ(kept, 1);  // the Termagants'
}

TEST(D167_LoseRule, AUnitLosesTheNamedRule) {
    Battle lost = battle({A("d167_bargain"), A("d167_forsaken")});
    const std::uint32_t bargain = record_index(lost.gs, "Bargain");
    for (const RecordAttachment& a : lost.gs.army_rules->attachments) EXPECT_NE(a.record, bargain);
    Battle kept = battle({A("d167_bargain")});
    const std::uint32_t k = record_index(kept.gs, "Bargain");
    EXPECT_TRUE(std::any_of(kept.gs.army_rules->attachments.begin(), kept.gs.army_rules->attachments.end(),
                            [k](const RecordAttachment& a) { return a.record == k; }));
}

// ==== S2: Fire Overwatch ====

TEST(R15_09_SnapShooting, HitsOnUnmodified5PlusForTheRulesUnit) {
    Battle b = battle({A("d167_vigilant")});
    const Model& m = champion(b.gs, b.legion);
    AttackContext ctx;
    ctx.snap_shooting = true;
    const AttackProfile p = attack_profile(b.gs, m, "Boltgun", *b.gs.find_unit(b.gants), ctx);
    EXPECT_EQ(p.snap_hits_on, std::optional<int>(5));
    ScriptedDice dice{std::vector<int>{4, 5, 6}};
    const HitRolls r = make_hit_rolls(dice, p, 3);
    EXPECT_EQ(r.rolls[0].outcome, HitOutcome::Fail);
    EXPECT_EQ(r.rolls[1].outcome, HitOutcome::Hit);
    EXPECT_EQ(r.rolls[2].outcome, HitOutcome::Hit);  // not critical (15.09)
    AttackContext normal;
    EXPECT_EQ(attack_profile(b.gs, m, "Boltgun", *b.gs.find_unit(b.gants), normal).snap_hits_on, std::nullopt);
    // A 2+ is kept apart from an ordinary snap shot (only a 6).
    AttackProfile two = p;
    two.snap_hits_on = 2;
    ScriptedDice d2{std::vector<int>{1, 2}};
    const HitRolls r2 = make_hit_rolls(d2, two, 2);
    EXPECT_EQ(r2.rolls[0].outcome, HitOutcome::Fail);
    EXPECT_EQ(r2.rolls[1].outcome, HitOutcome::Hit);
    AttackProfile plain = p;
    plain.snap_hits_on.reset();
    ScriptedDice d3{std::vector<int>{2, 5, 6}};
    const HitRolls r3 = make_hit_rolls(d3, plain, 3);
    EXPECT_EQ(r3.rolls[0].outcome, HitOutcome::Fail);
    EXPECT_EQ(r3.rolls[1].outcome, HitOutcome::Fail);
    EXPECT_EQ(r3.rolls[2].outcome, HitOutcome::Hit);
}

TEST(R15_08_FireOverwatch, EnemyUnitsCannotSnapShootAtTheRulesUnit) {
    Battle b = battle({B("d167_unseen")});
    EXPECT_TRUE(record_overwatch_forbidden(b.gs, *b.gs.find_unit(b.gants)));
    for (const ShotDeclaration& o : shot_options(b.gs, *b.gs.find_unit(b.legion), ShootingType::Snap)) EXPECT_NE(o.target, b.gants);
}

// ==== S1, S2: stratagem costs ====

TEST(R15_01_01_CostChanges, HeroicInterventionFor0CPForThisUnitOnly) {
    Battle b = battle({A("d167_heroic")});
    const std::vector<RuleBlockRef> d =
        stratagem_discounts(b.gs, Side::A, 1, {b.legion}, Stratagem::HeroicIntervention);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(discounted_cost(b.gs, 1, d[0]), 0);
    EXPECT_TRUE(discount_regardless(b.gs, d[0]));
    EXPECT_TRUE(stratagem_discounts(b.gs, Side::A, 1, {b.legion}, Stratagem::FireOverwatch).empty());
    EXPECT_TRUE(stratagem_discounts(b.gs, Side::A, 1, {b.legion}).empty());
    // "even if you have already targeted a different unit with that Stratagem this phase": offered at 0CP too.
    EXPECT_EQ(stratagem_discounts(b.gs, Side::A, 0, {b.legion}, Stratagem::HeroicIntervention).size(), 1u);
}

TEST(R15_01_01_CostChanges, TheOpponentsStratagemOnAUnitWithin12InchesCosts1CPMore) {
    Battle near = battle({A("d167_null", {"Legionaries"})}, 10.0f);
    EXPECT_EQ(stratagem_increase(near.gs, Side::B, {near.gants}), 1);
    EXPECT_EQ(stratagem_increase(near.gs, Side::A, {near.legion}), 0);  // its own side's uses are not changed
    Battle far = battle({A("d167_null", {"Legionaries"})}, 14.0f);
    EXPECT_EQ(stratagem_increase(far.gs, Side::B, {far.gants}), 0);
    // Once per turn: a use spent ends it.
    const std::vector<RuleBlockRef> refs = stratagem_increases(near.gs, Side::B, {near.gants});
    ASSERT_EQ(refs.size(), 1u);
    near.gs.rule_uses.push_back(RuleUse{refs[0].record, refs[0].effect, Side::A, std::nullopt, RuleLimit::OncePerTurn});
    EXPECT_EQ(stratagem_increase(near.gs, Side::B, {near.gants}), 0);
}

// App 02_datasheets: "cannot have its CP increased by more than 1 ... after all modifiers have been applied": two of
// the opponent's increases on one use add 1CP in all, in validation and in payment.
TEST(R15_01_01_CostChanges, TwoIncreasesAddOneCPAtMost) {
    EXPECT_EQ(capped_stratagem_cost(1, 3), 2);
    EXPECT_EQ(capped_stratagem_cost(1, 0), 0);
    Battle b = battle({A("d167_lurkers", {}), B("d167_null"), B("d167_void")}, 10.0f);
    start_game_paced(b.gs);
    b.gs.command_points = {6, 0};  // the window opens for a side that can pay
    drive(b.gs, [](const GameState& gs) {
        return gs.flow.battle_round == 1 && phase_of(gs.flow.stage) == Phase::Shooting && turn_side(gs) == Side::A &&
               gs.pending && gs.pending->side == Side::A;
    });
    EXPECT_EQ(stratagem_increase(b.gs, Side::A, {b.legion}), 2);
    b.gs.command_points = {2, 0};
    const action::UseStratagem use{record_stratagem(record_index(b.gs, "d167_lurkers")), b.legion, std::nullopt};
    ASSERT_EQ(refusal(b.gs, Side::A, use), "");
    const auto events = paced(b.gs, use);
    EXPECT_EQ(the_one<event::StratagemUsed>(events).cost, 2);
    EXPECT_EQ(b.gs.command_points[0], 0);
}

// D-167 section 7: an increase without a limit holds each time; only a limited one spends a use.
TEST(R15_01_01_CostChanges, AnIncreaseWithoutALimitHoldsEachTime) {
    Battle b = battle({A("d167_lurkers", {}), B("d167_unending")}, 10.0f);
    start_game_paced(b.gs);
    b.gs.command_points = {6, 0};
    drive(b.gs, [](const GameState& gs) {
        return gs.flow.battle_round == 1 && phase_of(gs.flow.stage) == Phase::Shooting && turn_side(gs) == Side::A &&
               gs.pending && gs.pending->side == Side::A;
    });
    EXPECT_EQ(stratagem_increase(b.gs, Side::A, {b.legion}), 1);
    const std::size_t uses = b.gs.rule_uses.size();
    const action::UseStratagem use{record_stratagem(record_index(b.gs, "d167_lurkers")), b.legion, std::nullopt};
    ASSERT_EQ(refusal(b.gs, Side::A, use), "");
    EXPECT_EQ(the_one<event::StratagemUsed>(paced(b.gs, use)).cost, 2);
    EXPECT_EQ(b.gs.rule_uses.size(), uses);  // no use spent
    EXPECT_EQ(stratagem_increase(b.gs, Side::A, {b.legion}), 1);
}

// ==== S3: a TARGET more than N" from enemy units ====

namespace {
// Side A's window at the start of its Shooting phase, where the Strike stratagem is offered (CP to pay for it).
bool strike_offered(float gap_in) {
    Battle b = battle({A("d167_strike", {})}, gap_in);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& gs) {
        return gs.flow.battle_round == 1 && phase_of(gs.flow.stage) == Phase::Shooting && turn_side(gs) == Side::A &&
               gs.pending && gs.pending->side == Side::A;
    });
    b.gs.command_points = {3, 3};
    std::optional<Stratagem> strike;
    for (std::uint32_t i = 0; i < b.gs.army_rules->records.size(); ++i) {
        if (b.gs.army_rules->records[i].stratagem) strike = record_stratagem(i);
    }
    EXPECT_TRUE(strike.has_value());
    for (const GameAction& a : legal_actions(b.gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == *strike && u->unit == b.legion) return true;
    }
    return false;
}
}  // namespace

// M161's G4 blocks from a stratagem (Unseen Lurkers' form): used on the Legionaries at the start of Side A's Shooting
// phase, they hold for the phase.
TEST(R04_02_SelectTargets, AStratagemsTargetableWithinNoCoverAndIneligibleHoldForThePhase) {
    Battle b = battle({A("d167_lurkers", {})}, 20.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& gs) {
        return gs.flow.battle_round == 1 && phase_of(gs.flow.stage) == Phase::Shooting && turn_side(gs) == Side::A &&
               gs.pending && gs.pending->side == Side::A;
    });
    b.gs.command_points = {3, 3};
    const Unit& l = *b.gs.find_unit(b.legion);
    const Model& gant = b.gs.find_unit(b.gants)->models.front();
    EXPECT_FALSE(record_ineligible(b.gs, l, false));
    EXPECT_FALSE(record_no_cover(b.gs, l));
    EXPECT_FALSE(record_targetable_problem(b.gs, gant, l).has_value());
    const action::UseStratagem use{record_stratagem(record_index(b.gs, "d167_lurkers")), b.legion, std::nullopt};
    ASSERT_EQ(refusal(b.gs, Side::A, use), "");
    paced(b.gs, use);
    const Unit& after = *b.gs.find_unit(b.legion);
    EXPECT_TRUE(record_ineligible(b.gs, after, false));
    EXPECT_FALSE(record_ineligible(b.gs, after, true));
    EXPECT_TRUE(record_no_cover(b.gs, after));
    EXPECT_TRUE(record_targetable_problem(b.gs, b.gs.find_unit(b.gants)->models.front(), after).has_value());
}

TEST(D167_Reader, AStratagemGrantsNoCoreAbilityWhileAConditionHolds) {
    Json s = read_json_file(repo_root() / "tests/data/rules/d167_lurkers.json");
    s["effects"][0]["while"] = Json{{"strength", "below_half"}};
    s["effects"][0]["do"] = Json::array({Json{{"grant", {{"core_ability", "Stealth"}}}}});
    EXPECT_TRUE(has(record_refusal(s), "granted whole")) << record_refusal(s);
}

TEST(R15_01_Stratagems, ATargetMoreThan6InchesFromEveryEnemyUnit) {
    EXPECT_TRUE(strike_offered(8.0f));
    EXPECT_FALSE(strike_offered(4.0f));
}

// ==== O1: an objective secured by a rule (14.03) ====

TEST(R14_03_SecuredObjectives, ARulesUnitSecuresTheObjectiveItControlsAtTheEndOfTheCommandPhase) {
    Battle b = battle({A("d167_hold")});
    Mission mission;
    ObjectiveArea area;
    area.name = "Probe";
    area.centre = champion(b.gs, b.legion).position;
    area.diameter_mm = in(6.0f);
    mission.objectives.push_back(area);
    b.gs.mission = mission;
    std::vector<GameEvent> events = start_game_paced(b.gs);
    for (int i = 0; i < 400 && b.gs.pending && !(b.gs.flow.battle_round == 1 && phase_of(b.gs.flow.stage) == Phase::Movement);
         ++i) {
        auto e = apply_action_paced(b.gs, decider(b.gs), neutral(b.gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    ASSERT_EQ(phase_of(b.gs.flow.stage), Phase::Movement);
    const ObjectiveArea& now = b.gs.mission->objectives.at(0);
    EXPECT_EQ(now.controller, std::optional<Side>(Side::A));
    EXPECT_EQ(now.secured_by, std::optional<Side>(Side::A));
    const auto secured = events_of<event::ObjectiveSecured>(events);
    ASSERT_EQ(secured.size(), 1u);
    EXPECT_EQ(secured[0].rule_name, record_name(b.gs, record_index(b.gs, "Hold")));
    EXPECT_EQ(secured[0].unit, b.legion);
}

TEST(R14_03_SecuredObjectives, NotSecuredWithoutControl) {
    Battle b = battle({A("d167_hold")});
    Mission mission;
    ObjectiveArea area;
    area.name = "Far";
    area.centre = at(5.0f, 5.0f);
    area.diameter_mm = in(6.0f);
    mission.objectives.push_back(area);
    b.gs.mission = mission;
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& gs) { return gs.flow.battle_round == 1 && phase_of(gs.flow.stage) == Phase::Movement; });
    EXPECT_EQ(b.gs.mission->objectives.at(0).secured_by, std::nullopt);
}
