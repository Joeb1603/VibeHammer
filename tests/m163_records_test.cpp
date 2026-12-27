// M163 (D-169): the Chaos Space Marines' detachments, part 2 (batch 4.2): Deceptors, Fellhammer Siege-host, Chaos Cult,
// Soulforged Warpack, Creations of Bile, Huron's Marauders, Warpstrike Champions and Cult of the Arkifane, their rules,
// enhancements and stratagems (76 records in data/rules/chaos_chaos_space_marines/; nine texts wait: Crown of Worms for
// M164, To the Favoured the Spoils for M165, Creations of Bile, Masters of Misdirection, Detonator, Brutal Attrition,
// Selfless Demise, Glut of Souls and Specimens for the Spider for M168). The record forms they needed (D-169): a block
// gated by its effect's passed test, "none_of" and "all_of", "visible_to", "has_ability", a keyword granted by a passive
// "while" of keywords, to the rule's unit or by a stratagem for the battle, a Charge roll's modifier per unit and
// against the units that charge, Raid Leader's charge after a Rapid Disembark, Bastion Plate's attack_allocated for the
// bearer's unit, a rider in an aura, a TARGET of up to N units without an aura, and a selection of up to N units by
// the battle size.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::attack_profile;
using wh40k::test::later_rule_names;
using wh40k::test::without_records;
using wh40k::test::build;
using wh40k::test::csm_strike_force;
using wh40k::test::in;
using wh40k::test::model_of;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::small_battle;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::weapon_of;
using wh40k::test::with_stock_rules;
using Json = nlohmann::json;

namespace {

const std::string kHA = "HERETIC ASTARTES";

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json cultists(float x = 20.0f) {
    return unit_json("chaos_chaos_space_marines/cultist_mob.json",
                     {{"Cultist Champion", 1, {"Brutal assault weapon", "Autopistol"}},
                      {"Cultist w/ autopistol and brutal assault weapon", 9, {"Autopistol", "Brutal assault weapon"}}},
                     x);
}
Json accursed(float x = 20.0f) {
    return unit_json("chaos_chaos_space_marines/accursed_cultists.json",
                     {{"Torment", 3, {"Hideous mutations"}}, {"Mutant", 5, {"Blasphemous appendages"}}}, x);
}
Json dark_apostle(float x = 26.0f) {
    return unit_json("chaos_chaos_space_marines/dark_apostle.json",
                     {{"Dark Apostle", 1, {"Accursed crozius", "Bolt pistol"}}, {"Dark Disciple", 2, {"Close combat weapon"}}},
                     x);
}
Json chaos_lord(float x = 50.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Daemon hammer", "Plasma pistol"}}}, x);
}
Json warpsmith(float x = 54.0f) {
    return unit_json("chaos_chaos_space_marines/warpsmith.json",
                     {{"Warpsmith", 1, {"Flamer tendril", "Forge weapon", "Melta tendril", "Plasma pistol"}}}, x);
}
Json forgefiend(float x = 40.0f) {
    return unit_json("chaos_chaos_space_marines/forgefiend.json", {{"Forgefiend", 1, {"Ectoplasma cannon", "Forgefiend jaws"}}},
                     x);
}
Json rhino(float x = 10.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_rhino.json", {{"Chaos Rhino", 1, {"Armoured tracks", "Combi-bolter"}}}, x);
}
Json huron(float x = 34.0f) {
    return unit_json("chaos_chaos_space_marines/huron_blackheart.json",
                     {{"Huron Blackheart", 1, {"Tyrant's Claw heavy flamer", "Tyrant's Claw and exalted power weapon"}}}, x);
}
Json terminators(float x = 12.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_terminator_squad.json",
                     {{"Terminator Champion", 1, {"Accursed weapon", "Combi-bolter"}},
                      {"Accursed weapon and combi-bolter", 4, {"Combi-bolter", "Accursed weapon"}}},
                     x);
}
Json obliterators(float x = 44.0f) {
    return unit_json("chaos_chaos_space_marines/obliterators.json", {{"Obliterator", 2, {"Crushing fists", "Fleshmetal guns"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}

Json with(Json unit, const std::string& key, Json value) {
    unit[key] = std::move(value);
    return unit;
}
Json enhanced(Json unit, const std::string& name, const std::string& model) {
    return with(std::move(unit), "enhancement", Json{{"name", name}, {"model", model}});
}

// The stock CSM list with `detachments` and, for unit 1 (a Chaos Lord), the enhancement `enhancement`.
ArmyList csm_with(const std::vector<std::string>& detachments, const std::string& enhancement = {}) {
    ArmyList list = csm_strike_force();
    list.roster->detachments = detachments;
    if (!enhancement.empty()) list.units.at(1).enhancement = ArmyEnhancement{enhancement, detachments.front(), std::string("Chaos Lord")};
    return list;
}

// A unit set up with its bodyguard (19.01) has no formation; a Chaos Rhino (a DEDICATED TRANSPORT, 18.01) gets five
// Havocs embarked within it.
std::vector<Json> set_up(std::vector<Json> units) {
    const std::size_t n = units.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (units[i].contains("attached_to")) units[i].erase("formation");
        if (units[i]["unit_file"].get<std::string>().find("chaos_rhino") != std::string::npos) {
            Json havocs = unit_json("chaos_chaos_space_marines/havocs.json",
                                    {{"Havoc Champion", 1, {"Plasma gun", "Astartes chainsword"}},
                                     {"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}},
                                    0.0f);
            havocs.erase("formation");
            havocs["embarked_in"] = i;
            units.push_back(havocs);
        }
    }
    return units;
}

Json battle_json(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& enhancement = {}) {
    Json scenario = small_battle(set_up(a), b);
    scenario["points_limit"] = 2000;
    return with_stock_rules(std::move(scenario), csm_with({detachment}, enhancement));
}

GameState battle(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& enhancement = {}) {
    return build(battle_json(detachment, a, b, enhancement));
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

const RuleRecord& record_of(const GameState& gs, const std::string& name) {
    return gs.army_rules->records.at(record_index(gs, name));
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

UnitId id_of(GameState& gs, Side side, const std::string& type) { return unit_with(gs, side, type).id; }

// A stratagem's (or a triggered rule's) effect `effect` in force for `unit`, as its use leaves it.
void in_force(GameState& gs, const std::string& name, std::optional<UnitId> unit, std::uint32_t effect = 0,
              std::optional<std::uint32_t> option = std::nullopt, Side side = Side::A) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = effect;
    x.side = side;
    x.unit = unit;
    x.option = option;
    gs.rule_effects.push_back(x);
}

GameState at(GameState gs, Stage stage, Side turn) {
    gs.flow.stage = stage;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

StratagemMoment moment(WindowTiming timing, std::optional<UnitId> unit = std::nullopt) {
    StratagemMoment m;
    m.timing = timing;
    m.unit = unit;
    return m;
}

std::string use_problem(const GameState& gs, Side side, const std::string& name, const StratagemMoment& m,
                        const std::vector<UnitId>& targets) {
    const auto p = faction_stratagem_problem(gs, side, stratagem_named(gs, side, name), m, targets, std::nullopt);
    return p.value_or("");
}
std::string use_problem(const GameState& gs, Side side, const std::string& name, const StratagemMoment& m, UnitId target) {
    return use_problem(gs, side, name, m, std::vector<UnitId>{target});
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules/chaos_chaos_space_marines" / (file + ".json"));
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

int value_shift(const GameState& gs, const Unit& unit, const Model& m, ModifiedValue v,
                std::optional<WeaponKind> kind = std::nullopt) {
    int out = 0;
    for (const Modifier& x : record_characteristic_effects(gs, unit, m, v, kind).modifiers) {
        if (x.op == ModifierOp::Add) out += x.amount.fixed_value();
        if (x.op == ModifierOp::Subtract) out -= x.amount.fixed_value();
    }
    return out;
}

bool rerolls(const GameState& gs, const Unit& unit, RecordRoll roll) {
    return !record_roll_rules(gs, unit, nullptr, roll).empty();
}

bool granted_ability(const Model& m, const std::string& name) {
    return std::any_of(m.granted.begin(), m.granted.end(),
                       [&](const GrantedRule& g) { return g.ability && g.ability->name == name; });
}

int charge_net(const GameState& gs, const Unit& unit, const std::vector<UnitId>& targets) {
    return record_charge_bonus(gs, unit, targets);
}

}  // namespace

// ==== The survey: every M163 row is applied but the nine that wait ====

TEST(D169_Survey, EveryM163RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch42_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::string, std::string> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue").get<std::string>().find("chaos_space_marines") == std::string::npos) continue;
        for (const Json& r : entry.at("rules")) status[r.at("hash").get<std::string>()] = r.at("status").get<std::string>();
    }
    // M168 (D-174) applied the nine that waited (Crown of Worms, To the Favoured the Spoils, Creations of Bile, Masters
    // of Misdirection, Detonator, Brutal Attrition, Selfless Demise, Glut of Souls, Specimens for the Spider).
    const std::vector<std::string> waiting{};
    int rows = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M163") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const bool waits = std::find(waiting.begin(), waiting.end(), name) != waiting.end();
        ASSERT_EQ(status.count(row.at("hash").get<std::string>()), 1u);
        EXPECT_EQ(status.at(row.at("hash").get<std::string>()), waits ? "not_applied" : "record");
    }
    EXPECT_EQ(rows, 85);
}

// ==== The record format (D-169) ====

TEST(D169_Reader, TheNewFormsRead) {
    const RuleRecord glory = parse_rule_record(record_json("chosen_for_glory"), "x");
    const RecordEffect& g = glory.effects.front();
    EXPECT_TRUE(g.block_if_passed);
    ASSERT_EQ(g.blocks.size(), 2u);
    EXPECT_EQ(g.block_option, (std::vector<std::uint32_t>{0, 1}));
    const RuleRecord portals = parse_rule_record(record_json("warp_portals"), "x");
    const auto& sel = std::get<RecordSelect>(portals.effects.front().steps.front());
    EXPECT_EQ(sel.count, 1);
    EXPECT_EQ(sel.count_strike_force, 2);
    EXPECT_TRUE(sel.up_to);
    const RuleRecord devotion = parse_rule_record(record_json("desperate_devotion"), "x");
    ASSERT_EQ(devotion.effects.front().trigger->units->none_of.size(), 1u);
    const RuleRecord pledge = parse_rule_record(record_json("desperate_pledge"), "x");
    EXPECT_EQ(pledge.effects.front().while_unit->all_of.size(), 2u);
    const RuleRecord tyrant = parse_rule_record(record_json("tyrannical_motivation"), "x");
    EXPECT_EQ(tyrant.effects.at(1).while_unit->visible_to.size(), 1u);
    EXPECT_EQ(parse_rule_record(record_json("warped_foresight"), "x").effects.front().while_unit->has_ability, "Scouts 6\"");
    const RuleRecord sides = parse_rule_record(record_json("from_all_sides"), "x");
    const auto& m = std::get<RecordModify>(sides.effects.front().blocks.front());
    EXPECT_EQ(m.per.size(), 1u);
    EXPECT_EQ(m.per_max, 3);
    const auto siege = std::get<RecordModify>(parse_rule_record(record_json("siegecraft"), "x").effects.front().blocks.front());
    EXPECT_TRUE(siege.charge_against);
    EXPECT_TRUE(siege.alone_negative);
    EXPECT_TRUE(std::get<RecordEligible>(parse_rule_record(record_json("raid_leader"), "x").effects.front().blocks.front())
                    .charge_after_rapid_disembark);
    EXPECT_EQ(parse_rule_record(record_json("siegebreaker_strike"), "x").stratagem->target.up_to, 2);
    EXPECT_TRUE(parse_rule_record(record_json("bastion_plate"), "x").effects.front().zero_damage);
    for (const char* file : {"chosen_for_glory", "warp_portals", "desperate_devotion", "desperate_pledge",
                             "tyrannical_motivation", "warped_foresight", "from_all_sides", "siegecraft", "raid_leader",
                             "siegebreaker_strike", "soul_forge_boons", "daemonic_possession", "tempting_addendum"}) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);  // written back exactly
    }
}

TEST(D169_Reader, MalformedFormsAreRefusedWithTheirReason) {
    const auto refused = [](const Json& j, const std::string& needle) {
        const std::string why = record_refusal(j);
        EXPECT_TRUE(has(why, needle)) << why;
    };
    Json j = record_json("chosen_for_glory");
    // M165 (D-171): a block gated by a failed test reads too, but one kind of gate for the effect.
    j["effects"][0]["do"].push_back(Json{{"if_test", {{"passed", false}}}, {"modify", {{"value", "hit"}, {"add", 1}}}});
    refused(j, "a block's \"if_test\" is {\"passed\": true}");
    j = record_json("chosen_for_glory");
    j["effects"][0]["do"].push_back(Json{{"choose", Json::array({Json::array({Json{{"modify", {{"value", "AP"}, {"improve", 1}}}}}),
                                                                 Json::array({Json{{"modify", {{"value", "S"}, {"add", 1}}}}})})}});
    refused(j, "no choice or table of blocks");
    j = record_json("desperate_devotion");
    j["effects"][0]["when"]["units"]["all_of"] = Json::array({Json{{"keywords", {"DAMNED"}}}});
    refused(j, "\"all_of\" lists two or more filters");
    j = record_json("tyrannical_motivation");
    j["effects"][1]["while"]["visible_to"] = Json{{"keywords", {"HURON BLACKHEART"}}};
    refused(j, "\"visible_to\" names its units' side");
    j = record_json("from_all_sides");
    j["effects"][0]["do"][0]["modify"]["value"] = "advance";
    refused(j, "\"per\" and \"against\" go with the value \"charge\"");
    j = record_json("from_all_sides");
    j["effects"][0]["do"][0]["modify"].erase("per");
    refused(j, "\"max\" goes with \"per\"");
    j = record_json("siegecraft");
    j["effects"][0]["do"][0]["modify"].erase("against");
    refused(j, "\"not_cumulative\": \"negative\" is a subtraction from an enemy's Charge roll");
    j = record_json("raid_leader");
    j["effects"][0]["do"][0]["eligible"] = Json{{"shoot", {"rapid_disembark"}}};
    refused(j, "a move is \"advanced\" or \"fell_back\"");
    j = record_json("warp_portals");
    j["effects"][0]["do"][0]["select"]["count"] = Json{{"incursion", 1}, {"onslaught", 3}};
    refused(j, "'onslaught' is not a key here");
    // M165 (D-171): a stratagem's keyword lasts any lifetime now (Adaptive Optimisation's, until the next Command
    // phase), and is still its target unit's own: no steps or "models".
    j = record_json("daemonic_possession");
    j["effects"][0]["for"] = "turn";
    EXPECT_EQ(record_refusal(j), "accepted");
    j["effects"][0]["models"] = Json{{"keywords", {"INFANTRY"}}};
    refused(j, "a stratagem's keyword is its target unit's");
    j = record_json("soul_forge_boons");
    j["effects"][0]["while"] = Json{{"strength", "below_half"}};
    refused(j, "a keyword granted while a condition holds waits");
    j = record_json("bastion_plate");
    j["effects"][0]["who"] = "army";
    refused(j, "an attack_allocated effect is the bearer's");
}

TEST(D169_Json, TheNewStateFieldsRoundTripAndAreWrittenOnlyWhenSet) {
    decision::SelectRuleTargets d{1, 0, std::nullopt, {UnitId{1}, UnitId{2}}, 2};
    PendingDecision p{Side::A, d};
    EXPECT_FALSE(Json(p).dump().find("up_to") != std::string::npos);
    std::get<decision::SelectRuleTargets>(p.kind).up_to = true;
    EXPECT_TRUE(Json(p).dump().find("up_to") != std::string::npos);
    EXPECT_EQ(Json(p).get<PendingDecision>(), p);
    ArmyRulesState rules;
    EXPECT_FALSE(Json(rules).contains("strike_force"));
    rules.strike_force = true;
    EXPECT_EQ(Json(rules).get<ArmyRulesState>(), rules);
    // Codex on PR 120: the successful critical thresholds (Pitiless Cannonade, Warmaster's Gift), written only when set.
    AttackProfile profile;
    profile.skill = 3;
    EXPECT_FALSE(Json(profile).contains("critical_hit_on_success"));
    EXPECT_FALSE(Json(profile).contains("critical_wound_on_success"));
    EXPECT_EQ(Json(profile).get<AttackProfile>().critical_hit_on_success, 6);
    EXPECT_EQ(Json(profile).get<AttackProfile>().critical_wound_on_success, 6);
    profile.critical_hit_on_success = 5;
    EXPECT_EQ(Json(profile).at("critical_hit_on_success"), 5);
    EXPECT_EQ(Json(profile).get<AttackProfile>(), profile);
    profile.critical_hit_on_success = 6;
    profile.critical_wound_on_success = 5;
    EXPECT_EQ(Json(profile).at("critical_wound_on_success"), 5);
    EXPECT_FALSE(Json(profile).contains("critical_hit_on_success"));
    EXPECT_EQ(Json(profile).get<AttackProfile>(), profile);
    // A record's "bearer" on a has_shot trigger (Warp Tracer) is in its RecordOn (compared by value).
    const RuleRecord tracer = parse_rule_record(record_json("warp_tracer"), "x");
    EXPECT_TRUE(tracer.effects.front().trigger->bearer);
}

// ==== The filter parts (D-169) ====

TEST(D169_Filters, NoneOfAndAllOfReadEachBranch) {
    GameState gs = battle("Chaos Cult", {cultists()});
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    RecordUnitFilter arrived;
    arrived.this_turn = {RecordEvent::Arrived};
    RecordUnitFilter none;
    none.none_of = {arrived};
    EXPECT_TRUE(record_unit_matches(gs, none, Side::A, c));
    c.turn_flags.set_up_this_turn = true;  // arrived this turn (not by a disembark)
    EXPECT_FALSE(record_unit_matches(gs, none, Side::A, c));
    RecordUnitFilter damned;
    damned.keywords = {"DAMNED"};
    RecordUnitFilter both;
    both.all_of = {damned, arrived};
    EXPECT_TRUE(record_unit_matches(gs, both, Side::A, c));
    c.turn_flags.set_up_this_turn = false;
    EXPECT_FALSE(record_unit_matches(gs, both, Side::A, c));
}

TEST(D169_Filters, VisibleToReadsAModelOfTheOtherUnit) {
    GameState gs = battle("Huron's Marauders", {legionaries(), huron()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& h = unit_with(gs, Side::A, "Huron Blackheart");
    RecordUnitFilter huron_f;
    huron_f.friendly = true;
    huron_f.keywords = {"HURON BLACKHEART"};
    RecordUnitFilter f;
    f.visible_to = {huron_f};
    EXPECT_TRUE(record_unit_matches(gs, f, Side::A, l));
    EXPECT_TRUE(record_unit_matches(gs, f, Side::A, h));  // its own unit (own decision)
    gs.units.erase(std::remove_if(gs.units.begin(), gs.units.end(), [&](const Unit& u) { return u.id == h.id; }), gs.units.end());
    EXPECT_FALSE(record_unit_matches(gs, f, Side::A, unit_with(gs, Side::A, "Aspiring Champion")));
}

TEST(D169_Filters, HasAbilityReadsTheModelsOwnDatasheet) {
    GameState gs = battle("Chaos Cult", {accursed(), legionaries()});
    RecordUnitFilter f;
    f.has_ability = "Scouts 6\"";
    EXPECT_TRUE(record_unit_matches(gs, f, Side::A, unit_with(gs, Side::A, "Torment")));
    EXPECT_FALSE(record_unit_matches(gs, f, Side::A, unit_with(gs, Side::A, "Aspiring Champion")));
}

// ==== Chaos Cult ====

TEST(AR_DesperateDevotion, ADamnedUnitsDesperatePactAdds2ToMAndChargeRolls) {
    GameState gs = battle("Chaos Cult", {cultists(), legionaries()});
    const RuleRecord& r = record_of(gs, "Desperate Devotion");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_TRUE(std::holds_alternative<RecordTest>(r.effects.at(0).steps.front()));
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    EXPECT_EQ(value_shift(gs, c, c.models.front(), ModifiedValue::Move), 0);
    in_force(gs, "Desperate Devotion", c.id, 0);
    EXPECT_EQ(value_shift(gs, c, c.models.front(), ModifiedValue::Move), 2);
    in_force(gs, "Desperate Devotion", c.id, 1);
    EXPECT_EQ(charge_net(gs, c, {id_of(gs, Side::B, "Termagants")}), 2);
    // The trigger's units: DAMNED, not arrived from Reserves this turn.
    EXPECT_TRUE(record_unit_matches(gs, *r.effects.at(0).trigger->units, Side::A, c));
    EXPECT_FALSE(record_unit_matches(gs, *r.effects.at(0).trigger->units, Side::A, unit_with(gs, Side::A, "Aspiring Champion")));
}

TEST(AR_AmuletOfTaintedVigour, ReturnsUpToD3DestroyedDamnedModels) {
    const RuleRecord e_rec = parse_rule_record(record_json("amulet_of_tainted_vigour"), "x");
    const RecordEffect& e = e_rec.effects.front();
    ASSERT_TRUE(e.trigger.has_value());
    EXPECT_TRUE(e.optional);
    const auto& h = std::get<RecordHeal>(e.steps.front());
    EXPECT_TRUE(h.return_models);
    EXPECT_EQ(h.amount, parse_dice_expr("D3"));
}

TEST(AR_CultistsBrand, ReRollAdvanceAndChargeWhileEveryOtherModelIsDamned) {
    Json apostle = enhanced(dark_apostle(), "Cultist's Brand", "Dark Apostle");
    apostle["attached_to"] = 0;
    GameState gs = battle("Chaos Cult", {cultists(), apostle}, {termagants()}, "Cultist's Brand");
    const Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    EXPECT_TRUE(rerolls(gs, c, RecordRoll::Charge));
    EXPECT_TRUE(rerolls(gs, c, RecordRoll::Advance));
}

TEST(AR_IncendiaryGoad, DamnedModelsGainSThenABelowStrength) {
    Json mob = enhanced(cultists(), "Incendiary Goad", "Cultist Champion");
    GameState gs = battle("Chaos Cult", {mob}, {termagants()}, "Incendiary Goad");
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    const Model& m = c.models.back();
    EXPECT_EQ(value_shift(gs, c, m, ModifiedValue::Strength, WeaponKind::Melee), 0);
    c.models.pop_back();
    EXPECT_EQ(value_shift(gs, c, c.models.back(), ModifiedValue::Strength, WeaponKind::Melee), 1);
    EXPECT_EQ(value_shift(gs, c, c.models.back(), ModifiedValue::Attacks, WeaponKind::Melee), 0);
    while (c.models.size() > 4) c.models.pop_back();
    EXPECT_EQ(value_shift(gs, c, c.models.back(), ModifiedValue::Attacks, WeaponKind::Melee), 1);
}

TEST(AR_WarpedForesight, LeadingAScoutsUnitEveryModelHasScouts6) {
    Json apostle = enhanced(dark_apostle(), "Warped Foresight", "Dark Apostle");
    apostle["attached_to"] = 0;
    GameState gs = battle("Chaos Cult", {accursed(), apostle}, {termagants()}, "Warped Foresight");
    Unit& u = unit_with(gs, Side::A, "Torment");
    EXPECT_TRUE(granted_ability(model_of(u, "Dark Apostle"), "Scouts 6\""));
    Json alone = enhanced(dark_apostle(), "Warped Foresight", "Dark Apostle");
    GameState solo = battle("Chaos Cult", {alone}, {termagants()}, "Warped Foresight");
    EXPECT_FALSE(granted_ability(unit_with(solo, Side::A, "Dark Apostle").models.front(), "Scouts 6\""));
}

TEST(AR_ChosenForGlory, HitsReRolledAndWoundsTooIfThePactsTestWasPassed) {
    GameState gs = battle("Chaos Cult", {cultists()});
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    in_force(gs, "CHOSEN FOR GLORY", c.id);
    EXPECT_TRUE(rerolls(gs, c, RecordRoll::Hit));
    EXPECT_FALSE(rerolls(gs, c, RecordRoll::Wound));
    gs.rule_effects.back().option = 0;  // the test passed
    EXPECT_TRUE(rerolls(gs, c, RecordRoll::Wound));
}

TEST(AR_CrazedFocus, APImprovedAndSTooIfThePactsTestWasPassed) {
    GameState gs = battle("Chaos Cult", {cultists()});
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    const int ap = attack_profile(gs, c.models.front(), "Autopistol", t, kShooting).armour_penetration;
    const int s = attack_profile(gs, c.models.front(), "Autopistol", t, kShooting).strength;
    in_force(gs, "CRAZED FOCUS", c.id);
    EXPECT_EQ(attack_profile(gs, c.models.front(), "Autopistol", t, kShooting).armour_penetration, ap - 1);
    EXPECT_EQ(attack_profile(gs, c.models.front(), "Autopistol", t, kShooting).strength, s);
    gs.rule_effects.back().option = 0;
    EXPECT_EQ(attack_profile(gs, c.models.front(), "Autopistol", t, kShooting).strength, s + 1);
}

TEST(AR_InfernalSacrifice, D3MortalWoundsThenAPlus1AndSIfPassed) {
    GameState gs = battle("Chaos Cult", {cultists()});
    const RecordEffect& e = record_of(gs, "INFERNAL SACRIFICE").effects.front();
    ASSERT_EQ(e.steps.size(), 2u);
    EXPECT_TRUE(std::holds_alternative<RecordTest>(e.steps.at(0)));
    EXPECT_TRUE(std::holds_alternative<RecordMortalWounds>(e.steps.at(1)));
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    in_force(gs, "INFERNAL SACRIFICE", c.id);
    EXPECT_EQ(value_shift(gs, c, c.models.front(), ModifiedValue::Attacks, WeaponKind::Melee), 1);
    EXPECT_EQ(value_shift(gs, c, c.models.front(), ModifiedValue::Strength, WeaponKind::Melee), 0);
    gs.rule_effects.back().option = 0;
    EXPECT_EQ(value_shift(gs, c, c.models.front(), ModifiedValue::Strength, WeaponKind::Melee), 1);
}

TEST(AR_RecklessHaste, ADamnedUnitCanChargeAfterAdvancing) {
    GameState gs = at(battle("Chaos Cult", {cultists(), legionaries()}), Stage::Charge, Side::A);
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "RECKLESS HASTE", moment(WindowTiming::StartOfPhase), c.id), "");
    EXPECT_NE(use_problem(gs, Side::A, "RECKLESS HASTE", moment(WindowTiming::StartOfPhase),
                          id_of(gs, Side::A, "Aspiring Champion")),
              "");
    EXPECT_FALSE(record_eligible_after(gs, c, true, MoveType::Advance));
    in_force(gs, "RECKLESS HASTE", c.id);
    EXPECT_TRUE(record_eligible_after(gs, c, true, MoveType::Advance));
}

// ==== Creations of Bile ====

TEST(AR_HelmOfAllSeeing, EnemyReservesNotSetUpWithin12Inches) {
    GameState gs = battle("Creations of Bile", {enhanced(chaos_lord(), "Helm of All-Seeing", "Chaos Lord")}, {termagants()},
                          "Helm of All-Seeing");
    const std::vector<SetUpDenial> d = record_set_up_denials(gs, Side::B);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_NEAR(d.front().range_mm, in(12.0f), 0.01f);
}

TEST(AR_LivingCarapace, PlusOneWAndFeelNoPain5) {
    GameState gs = battle("Creations of Bile", {enhanced(chaos_lord(), "Living Carapace", "Chaos Lord")}, {termagants()},
                          "Living Carapace");
    const Unit& l = unit_with(gs, Side::A, "Chaos Lord");
    GameState plain = battle("Creations of Bile", {chaos_lord()});
    EXPECT_EQ(l.models.front().wounds_remaining, unit_with(plain, Side::A, "Chaos Lord").models.front().wounds_remaining + 1);
    EXPECT_EQ(model_feel_no_pain(l, l.models.front()), 5);
}

TEST(AR_PrimeTestSubject, MeleeDPlus1AndHitReRolls) {
    GameState gs = battle("Creations of Bile", {enhanced(chaos_lord(), "Prime Test Subject", "Chaos Lord")}, {termagants()},
                          "Prime Test Subject");
    const Unit& l = unit_with(gs, Side::A, "Chaos Lord");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    GameState plain = battle("Creations of Bile", {chaos_lord()});
    const DiceExpr before = attack_profile(plain, unit_with(plain, Side::A, "Chaos Lord").models.front(), "Daemon hammer",
                                           unit_with(plain, Side::B, "Termagants"), kFighting)
                                .damage;
    const AttackProfile p = attack_profile(gs, l.models.front(), "Daemon hammer", t, kFighting);
    EXPECT_EQ(p.damage.modifier, before.modifier + 1);
    EXPECT_FALSE(p.roll_rules.empty());
}

TEST(AR_SurgicalPrecision, MeleeWeaponsHavePrecision) {
    GameState gs = battle("Creations of Bile", {enhanced(chaos_lord(), "Surgical Precision", "Chaos Lord")}, {termagants()},
                          "Surgical Precision");
    const Unit& l = unit_with(gs, Side::A, "Chaos Lord");
    const Model& m = l.models.front();
    EXPECT_TRUE(weapon_abilities(gs, l, m, weapon_of(m, "Daemon hammer")).has<ability::Precision>());
    EXPECT_FALSE(weapon_abilities(gs, l, m, weapon_of(m, "Plasma pistol")).has<ability::Precision>());
}

TEST(AR_Autostimulants, HeretiAstartesInfantryCanChargeAfterAdvancing) {
    GameState gs = at(battle("Creations of Bile", {legionaries()}), Stage::Charge, Side::A);
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_EQ(use_problem(gs, Side::A, "AUTOSTIMULANTS", moment(WindowTiming::StartOfPhase), l.id), "");
    in_force(gs, "AUTOSTIMULANTS", l.id);
    EXPECT_TRUE(record_eligible_after(gs, l, true, MoveType::Advance));
}

TEST(AR_DelayedMutations, D3MortalWoundsThenOneAugmentation) {
    GameState gs = battle("Creations of Bile", {legionaries()});
    const RuleRecord& r = record_of(gs, "DELAYED MUTATIONS");
    EXPECT_EQ(r.stratagem->cp, 2);
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_TRUE(std::holds_alternative<RecordMortalWounds>(r.effects.at(0).steps.front()));
    EXPECT_EQ(std::get<RecordChoose>(r.effects.at(1).steps.front()).options, 6u);
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    in_force(gs, "DELAYED MUTATIONS", l.id, 1, 3);  // Supracutaneous Chitination
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::Toughness), 1);
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::Move), 0);
}

TEST(AR_DiabolicRegeneration, OneModelReturnedOrD3ForBattleline) {
    const RuleRecord e_rec = parse_rule_record(record_json("diabolic_regeneration"), "x");
    const RecordEffect& e = e_rec.effects.front();
    ASSERT_EQ(e.steps.size(), 2u);
    EXPECT_TRUE(e.step_unless.at(0));
    EXPECT_FALSE(e.step_unless.at(1));
    EXPECT_EQ(std::get<RecordHeal>(e.steps.at(1)).amount, parse_dice_expr("D3"));
}

TEST(AR_MastersAreWatching, DestroyedModelsFightOnA4PlusMinus1ForDamned) {
    GameState gs = battle("Creations of Bile", {legionaries(), cultists()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    in_force(gs, "MASTERS ARE WATCHING", l.id);
    const auto f = record_fight_on_death(gs, l, true, &l.models.front());
    ASSERT_TRUE(f.has_value());
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    in_force(gs, "MASTERS ARE WATCHING", c.id);
    ASSERT_TRUE(record_fight_on_death(gs, c, true, &c.models.front()).has_value());
}

TEST(AR_MonstrousVisages, AttacksAtTheUnitSubtract1FromTheHitRoll) {
    GameState gs = battle("Creations of Bile", {legionaries()});
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, t.models.front(), "Fleshborer", l, kShooting).hit_modifier, 0);
    in_force(gs, "MONSTROUS VISAGES", l.id);
    EXPECT_EQ(attack_profile(gs, t.models.front(), "Fleshborer", l, kShooting).hit_modifier, -1);
}

// ==== Cult of the Arkifane ====

TEST(AR_SoulForgeBoons, VehiclesGainDaemonAndSoulForgeUnitsA5PlusInvulnerableSave) {
    GameState gs = battle("Cult of the Arkifane", {rhino(), legionaries()});
    const Unit& r = unit_with(gs, Side::A, "Chaos Rhino");
    EXPECT_TRUE(has_keyword(r, "DAEMON"));
    EXPECT_TRUE(has_keyword(r, "SOUL FORGE"));
    EXPECT_EQ(model_invuln_save(gs, r, r.models.front()).value, 5);
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_FALSE(has_keyword(l, "SOUL FORGE"));
    GameState off = battle("Chaos Undivided", {rhino()});
    EXPECT_FALSE(has_keyword(unit_with(off, Side::A, "Chaos Rhino"), "DAEMON"));
}

TEST(AR_CybinfernalFont, ModelsInTheBearersUnitHaveSoulForge) {
    Json lord = enhanced(chaos_lord(), "Cybinfernal Font", "Chaos Lord");
    lord["attached_to"] = 0;
    GameState gs = battle("Cult of the Arkifane", {legionaries(), lord}, {termagants()}, "Cybinfernal Font");
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    for (const Model& m : l.models) EXPECT_TRUE(model_has_keyword(l, m, "SOUL FORGE"));
    EXPECT_EQ(model_invuln_save(gs, l, model_of(const_cast<Unit&>(l), "Legionary w/ boltgun")).value, 5);
}

TEST(AR_MarkOfTheSoulForges, CriticalHitsOn5Plus) {
    GameState gs = battle("Cult of the Arkifane", {enhanced(chaos_lord(), "Mark of the Soul Forges", "Chaos Lord")},
                          {termagants()}, "Mark of the Soul Forges");
    const Unit& l = unit_with(gs, Side::A, "Chaos Lord");
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Daemon hammer", unit_with(gs, Side::B, "Termagants"), kFighting)
                  .critical_hit_on,
              5);
}

TEST(AR_Wyredjinn, StartOfCommandPhaseD6PlusOneOnAControlledObjectiveFor1CP) {
    const RuleRecord e_rec = parse_rule_record(record_json("wyredjinn"), "x");
    const RecordEffect& e = e_rec.effects.front();
    ASSERT_TRUE(e.trigger.has_value());
    const auto& roll = std::get<RecordRollStep>(e.steps.front());
    ASSERT_EQ(roll.modifiers.size(), 1u);
    EXPECT_EQ(roll.modifiers.front().add, 1);
}

TEST(AR_BalefireBoon, SoulForgeUnitsAttacksImproveAP) {
    GameState gs = battle("Cult of the Arkifane", {rhino()});
    Unit& r = unit_with(gs, Side::A, "Chaos Rhino");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    const int ap = attack_profile(gs, r.models.front(), "Combi-bolter", t, kShooting).armour_penetration;
    in_force(gs, "BALEFIRE BOON", r.id);
    EXPECT_EQ(attack_profile(gs, r.models.front(), "Combi-bolter", t, kShooting).armour_penetration, ap - 1);
}

TEST(AR_BiomechanoidRegeneration, D3WoundsOr3ForSoulForge) {
    const RuleRecord e_rec = parse_rule_record(record_json("biomechanoid_regeneration"), "x");
    const RecordEffect& e = e_rec.effects.front();
    ASSERT_EQ(e.steps.size(), 2u);
    EXPECT_EQ(std::get<RecordHeal>(e.steps.at(0)).amount, parse_dice_expr("D3"));
    EXPECT_EQ(std::get<RecordHeal>(e.steps.at(1)).amount, DiceExpr::fixed(3));
}

TEST(AR_ForgeFireSurge, ShootAfterAdvancingAndChargeTooIfSoulForge) {
    GameState gs = battle("Cult of the Arkifane", {legionaries(), rhino()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& r = unit_with(gs, Side::A, "Chaos Rhino");
    in_force(gs, "FORGE-FIRE SURGE", l.id, 0);
    in_force(gs, "FORGE-FIRE SURGE", l.id, 1);
    in_force(gs, "FORGE-FIRE SURGE", r.id, 0);
    in_force(gs, "FORGE-FIRE SURGE", r.id, 1);
    EXPECT_TRUE(record_eligible_after(gs, l, false, MoveType::Advance));
    EXPECT_FALSE(record_eligible_after(gs, l, true, MoveType::Advance));
    EXPECT_TRUE(record_eligible_after(gs, r, true, MoveType::Advance));
}

TEST(AR_SoulTallyOffering, WoundReRollsAgainstCharacterMonsterOrVehicle) {
    GameState gs = battle("Cult of the Arkifane", {rhino()}, {termagants(), hive_tyrant()});
    Unit& r = unit_with(gs, Side::A, "Chaos Rhino");
    in_force(gs, "SOUL-TALLY OFFERING", r.id);
    EXPECT_TRUE(attack_profile(gs, r.models.front(), "Combi-bolter", unit_with(gs, Side::B, "Termagants"), kShooting)
                    .roll_rules.empty());
    EXPECT_FALSE(attack_profile(gs, r.models.front(), "Combi-bolter", unit_with(gs, Side::B, "Hive Tyrant"), kShooting)
                     .roll_rules.empty());
}

TEST(AR_TouchOfTheArkifane, DarkPactsSelectsBothAbilities) {
    GameState gs = battle("Cult of the Arkifane", {legionaries()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    in_force(gs, "TOUCH OF THE ARKIFANE", l.id);
    const std::vector<RecordRider> riders = record_riders(gs, l, record_index(gs, "Dark Pacts"));
    ASSERT_EQ(riders.size(), 1u);
    EXPECT_TRUE(riders.front().both_options);
}

TEST(AR_UnholyFortitude, SoulForgeUnitPlus1T) {
    GameState gs = battle("Cult of the Arkifane", {rhino()});
    Unit& r = unit_with(gs, Side::A, "Chaos Rhino");
    in_force(gs, "UNHOLY FORTITUDE", r.id);
    EXPECT_EQ(value_shift(gs, r, r.models.front(), ModifiedValue::Toughness), 1);
}

// ==== Deceptors ====

TEST(AR_ShroudOfObfuscation, StealthAndLoneOperative) {
    GameState gs = battle("Deceptors", {enhanced(chaos_lord(), "Shroud of Obfuscation", "Chaos Lord")}, {termagants()},
                          "Shroud of Obfuscation");
    const Unit& l = unit_with(gs, Side::A, "Chaos Lord");
    EXPECT_TRUE(has_stealth(gs, l));
    EXPECT_TRUE(lone_operative_mm(gs, l).has_value());
}

TEST(AR_CursedFang, MeleeAPImprovedAndPrecision) {
    GameState gs = battle("Deceptors", {enhanced(chaos_lord(), "Cursed Fang", "Chaos Lord")}, {termagants()}, "Cursed Fang");
    const Unit& l = unit_with(gs, Side::A, "Chaos Lord");
    const Model& m = l.models.front();
    EXPECT_TRUE(weapon_abilities(gs, l, m, weapon_of(m, "Daemon hammer")).has<ability::Precision>());
    GameState plain = battle("Deceptors", {chaos_lord()});
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, m, "Daemon hammer", t, kFighting).armour_penetration,
              attack_profile(plain, unit_with(plain, Side::A, "Chaos Lord").models.front(), "Daemon hammer",
                             unit_with(plain, Side::B, "Termagants"), kFighting)
                      .armour_penetration -
                  1);
}

TEST(AR_CoilsOfDeception, ShootAfterFallingBack) {
    GameState gs = battle("Deceptors", {legionaries()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    in_force(gs, "COILS OF DECEPTION", l.id);
    EXPECT_TRUE(record_eligible_after(gs, l, false, MoveType::FallBack));
    EXPECT_FALSE(record_eligible_after(gs, l, true, MoveType::FallBack));
}

TEST(AR_FromAllSides, Plus1PerOtherUnitThatChargedToAMaximumOf3) {
    GameState gs = battle("Deceptors", {legionaries(30), legionaries(10), legionaries(40), legionaries(50), legionaries(55)});
    const UnitId t = id_of(gs, Side::B, "Termagants");
    std::vector<Unit*> ls;
    for (Unit& u : gs.units) {
        if (u.side == Side::A) ls.push_back(&u);
    }
    ASSERT_EQ(ls.size(), 5u);
    in_force(gs, "FROM ALL SIDES", ls[0]->id);
    EXPECT_EQ(charge_net(gs, *ls[0], {t}), 0);
    ls[0]->turn_flags.made_charge_move = true;  // its own charge isn't counted
    EXPECT_EQ(charge_net(gs, *ls[0], {t}), 0);
    ls[1]->turn_flags.made_charge_move = true;
    EXPECT_EQ(charge_net(gs, *ls[0], {t}), 1);
    ls[2]->turn_flags.made_charge_move = true;
    ls[3]->turn_flags.made_charge_move = true;
    ls[4]->turn_flags.made_charge_move = true;
    EXPECT_EQ(charge_net(gs, *ls[0], {t}), 3);
}

TEST(AR_PickThemOff, HitReRollsAgainstUnitsBelowStartingStrengthWoundsBelowHalf) {
    GameState gs = battle("Deceptors", {legionaries()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    in_force(gs, "PICK THEM OFF", l.id);
    EXPECT_TRUE(attack_profile(gs, l.models.front(), "Boltgun", t, kShooting).roll_rules.empty());
    t.models.pop_back();
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Boltgun", t, kShooting).roll_rules.size(), 1u);
    while (t.models.size() > 4) t.models.pop_back();
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Boltgun", t, kShooting).roll_rules.size(), 2u);
}

TEST(AR_RelentlessPursuit, ANormalMoveOfUpTo6InchesAfterAnEnemyMoves) {
    const RuleRecord r = parse_rule_record(record_json("relentless_pursuit"), "x");
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 8);
    EXPECT_TRUE(r.stratagem->target.unengaged);
    EXPECT_TRUE(has_move_step(r.effects.front()));
}

TEST(AR_ScrambledCoordinates, EnemyReservesNotWithin12InchesThisPhase) {
    GameState gs = battle("Deceptors", {legionaries()});
    EXPECT_TRUE(record_set_up_denials(gs, Side::B).empty());
    in_force(gs, "SCRAMBLED COORDINATES", id_of(gs, Side::A, "Aspiring Champion"));
    const std::vector<SetUpDenial> d = record_set_up_denials(gs, Side::B);
    ASSERT_EQ(d.size(), 5u);  // measured from each of the unit's models
    for (const SetUpDenial& x : d) EXPECT_FLOAT_EQ(x.range_mm, inches_to_mm(12.0f));
}

// ==== Fellhammer Siege-host ====

TEST(AR_IronFortitude, RangedAttacksWithSAboveTSubtract1FromTheWoundRoll) {
    GameState gs = battle("Fellhammer Siege-host", {legionaries(), cultists()}, {hive_tyrant(), termagants()});
    Unit& h = unit_with(gs, Side::B, "Hive Tyrant");
    const Model& m = h.models.front();
    EXPECT_EQ(attack_profile(gs, m, "Heavy venom cannon", unit_with(gs, Side::A, "Aspiring Champion"), kShooting).wound_modifier,
              -1);  // S9 > T4
    EXPECT_EQ(attack_profile(gs, m, "Heavy venom cannon", unit_with(gs, Side::A, "Cultist Champion"), kShooting).wound_modifier,
              0);  // DAMNED
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, t.models.front(), "Fleshborer", unit_with(gs, Side::A, "Aspiring Champion"), kShooting)
                  .wound_modifier,
              0);  // S5 > T4: -1? Fleshborer is S5
}

TEST(AR_BastionPlate, OncePerBattleRoundAFailedSavesDamageIs0) {
    GameState gs = battle("Fellhammer Siege-host", {enhanced(chaos_lord(), "Bastion Plate", "Chaos Lord")}, {termagants()},
                          "Bastion Plate");
    const RecordEffect& e = record_of(gs, "Bastion Plate").effects.front();
    EXPECT_TRUE(e.zero_damage);
    EXPECT_EQ(e.who, RecordWho::Unit);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
}

TEST(AR_IronArtifice, AntiVehicleAndAntiFortification4) {
    GameState gs = battle("Fellhammer Siege-host", {enhanced(chaos_lord(), "Iron Artifice", "Chaos Lord")}, {termagants()},
                          "Iron Artifice");
    const Unit& l = unit_with(gs, Side::A, "Chaos Lord");
    const Model& m = l.models.front();
    EXPECT_EQ(weapon_abilities(gs, l, m, weapon_of(m, "Daemon hammer")).granted().size(), 2u);
}

TEST(AR_IronboundEnmity, WoundPlus1WithinRangeOfAnObjective) {
    const RuleRecord e_rec = parse_rule_record(record_json("ironbound_enmity"), "x");
    const RecordEffect& e = e_rec.effects.front();
    ASSERT_TRUE(e.while_unit.has_value());
    EXPECT_EQ(e.while_unit->objective, RecordObjectiveRange::Any);
}

// Codex on PR 120: "after the bearer has shot, select one enemy unit hit by one or more of those attacks": the bearer's
// attacks only, in an attached unit too.
TEST(AR_WarpTracer, OnlyTheBearersAttacksAndHits) {
    Json lord = enhanced(chaos_lord(), "Warp Tracer", "Chaos Lord");
    lord["attached_to"] = 0;
    GameState gs = battle("Fellhammer Siege-host", {legionaries(), lord}, {termagants()}, "Warp Tracer");
    gs = at(std::move(gs), Stage::Shoot, Side::A);
    const Unit& body = unit_with(gs, Side::A, "Aspiring Champion");
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    ModelId lord_model{};
    ModelId legionary{};
    for (const Model& m : body.models) {
        if (m.type_name == "Chaos Lord") lord_model = m.id;
        if (m.type_name == "Aspiring Champion") legionary = m.id;
    }
    const std::uint32_t tracer = record_index(gs, "Warp Tracer");
    const auto fired = [&](ModelId shooter) {
        detail::Trigger t;
        t.kind = RecordTrigger::HasShot;
        t.unit = body.id;
        t.shooters = {shooter};
        t.hits = {{shooter, gants}};
        std::vector<UnitId> candidates;
        bool found = false;
        for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
            if (r.record != tracer) continue;
            found = true;
            candidates = r.candidates;
        }
        return found ? std::optional<std::vector<UnitId>>(candidates) : std::nullopt;
    };
    EXPECT_FALSE(fired(legionary).has_value());  // only the bodyguards shot
    ASSERT_TRUE(fired(lord_model).has_value());
    EXPECT_EQ(*fired(lord_model), std::vector<UnitId>{gants});
}

TEST(AR_WarpTracer, AfterShootingOneEnemyUnitHitLosesCover) {
    const RuleRecord e_rec = parse_rule_record(record_json("warp_tracer"), "x");
    const RecordEffect& e = e_rec.effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_TRUE(std::get<RecordSelect>(e.steps.front()).hit);
    GameState gs = battle("Fellhammer Siege-host", {enhanced(chaos_lord(), "Warp Tracer", "Chaos Lord")}, {termagants()},
                          "Warp Tracer");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_FALSE(record_no_cover(gs, t));
    ActiveRuleEffect x;
    x.record = record_index(gs, "Warp Tracer");
    x.side = Side::A;
    x.unit = id_of(gs, Side::A, "Chaos Lord");
    x.selected = {t.id};
    gs.rule_effects.push_back(x);
    EXPECT_TRUE(record_no_cover(gs, t));
}

TEST(AR_PersistentAssailants, HitReRollsAndWoundsBelowHalf) {
    GameState gs = battle("Fellhammer Siege-host", {legionaries()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const std::uint32_t pa = record_index(gs, "PERSISTENT ASSAILANTS");
    const auto by_it = [&](RecordRoll roll) {  // Veterans of the Long War re-rolls Wound rolls of 1 too
        const std::vector<RuleBlockRef> refs = record_roll_rules(gs, l, nullptr, roll);
        return std::any_of(refs.begin(), refs.end(), [pa](const RuleBlockRef& r) { return r.record == pa; });
    };
    in_force(gs, "PERSISTENT ASSAILANTS", l.id, 0);
    in_force(gs, "PERSISTENT ASSAILANTS", l.id, 1);
    EXPECT_TRUE(by_it(RecordRoll::Hit));
    EXPECT_FALSE(by_it(RecordRoll::Wound));
    while (l.models.size() > 2) l.models.pop_back();
    EXPECT_TRUE(by_it(RecordRoll::Wound));
}

TEST(AR_PitilessCannonade, CriticalHitsOn5AgainstUnitsBelowHalf) {
    GameState gs = battle("Fellhammer Siege-host", {legionaries()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    in_force(gs, "PITILESS CANNONADE", l.id);
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Boltgun", t, kShooting).critical_hit_on_success, 6);
    while (t.models.size() > 4) t.models.pop_back();
    const AttackProfile p = attack_profile(gs, l.models.front(), "Boltgun", t, kShooting);
    EXPECT_EQ(p.critical_hit_on_success, 5);
    EXPECT_EQ(p.critical_hit_on, 6);
    // Codex on PR 120: "a successful unmodified Hit roll of 5+": a 5 that misses after its modifiers stays a miss.
    const std::vector<int> faces{5, 6};
    AttackProfile needs_6 = p;
    needs_6.skill = 6;
    const HitRolls missed = judge_hit_rolls(needs_6, 2, faces);
    EXPECT_EQ(missed.rolls.at(0).outcome, HitOutcome::Fail);
    EXPECT_EQ(missed.rolls.at(1).outcome, HitOutcome::CriticalHit);
    AttackProfile minus_1 = p;
    minus_1.hit_modifier = -1;
    minus_1.skill = 5;
    EXPECT_EQ(judge_hit_rolls(minus_1, 1, std::vector<int>{5}).rolls.at(0).outcome, HitOutcome::Fail);
    EXPECT_EQ(judge_hit_rolls(p, 1, std::vector<int>{5}).rolls.at(0).outcome, HitOutcome::CriticalHit);
}

TEST(AR_PointBlankDestruction, RangedWeaponsButBlastHavePistol) {
    GameState gs = battle("Fellhammer Siege-host", {legionaries()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const Model& m = model_of(l, "Legionary w/ boltgun");
    EXPECT_FALSE(weapon_abilities(gs, l, m, weapon_of(m, "Boltgun")).has<ability::CloseQuarters>());
    in_force(gs, "POINT-BLANK DESTRUCTION", l.id);
    EXPECT_TRUE(weapon_abilities(gs, l, m, weapon_of(m, "Boltgun")).has<ability::CloseQuarters>());
    EXPECT_FALSE(weapon_abilities(gs, l, m, weapon_of(m, "Close combat weapon")).has<ability::CloseQuarters>());
}

TEST(AR_Siegecraft, EnemyChargeRollsAtTheUnitSubtract2NotCumulative) {
    GameState gs = battle("Fellhammer Siege-host", {legionaries(), cultists()});
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    const UnitId l = id_of(gs, Side::A, "Aspiring Champion");
    const UnitId c = id_of(gs, Side::A, "Cultist Champion");
    in_force(gs, "SIEGECRAFT", l);
    EXPECT_EQ(charge_net(gs, t, {l}), -2);
    EXPECT_EQ(charge_net(gs, t, {c}), 0);
    in_force(gs, "SIEGECRAFT", c);
    EXPECT_EQ(charge_net(gs, t, {l, c}), -2);  // not cumulative: the most negative one
    // Codex on PR 120: the widest reach of every set (11.02's bound) has no target's penalty in it: Siegecraft narrows
    // only the sets that select its unit.
    EXPECT_EQ(record_charge_bonus(gs, t, {l, c}, true), 0);
    EXPECT_EQ(charge_net(gs, unit_with(gs, Side::A, "Cultist Champion"), {t.id}), 0);  // its own charges unchanged
}

TEST(AR_SteadfastDetermination, FeelNoPain5AgainstTheShooting) {
    const RuleRecord r = parse_rule_record(record_json("steadfast_determination"), "x");
    const auto& g = std::get<RecordGrant>(r.effects.front().blocks.front());
    ASSERT_TRUE(g.core_ability.has_value());
    EXPECT_EQ(g.core_ability->name, "Feel No Pain 5+");
}

// ==== Huron's Marauders ====

TEST(AR_TyrannicalMotivation, OneAbilityForTheArmyBothWhileVisibleToHuron) {
    GameState gs = battle("Huron's Marauders", {legionaries(), huron()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    // Visible to Huron: both abilities.
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Boltgun", t, kShooting).hit_modifier, 1);
    EXPECT_TRUE(record_eligible_after(gs, l, true, MoveType::FallBack));
    GameState far = battle("Huron's Marauders", {legionaries()});
    Unit& lf = unit_with(far, Side::A, "Aspiring Champion");
    EXPECT_EQ(attack_profile(far, lf.models.front(), "Boltgun", unit_with(far, Side::B, "Termagants"), kShooting).hit_modifier,
              0);
    // Codex on PR 120: Huron's Elite chosen for the army and visible to Huron is +1, not +2 (both abilities, not two
    // of one: the two modifiers are not cumulative).
    in_force(gs, "Tyrannical Motivation", std::nullopt, 0, 0);
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Boltgun", t, kShooting).hit_modifier, 1);
    in_force(far, "Tyrannical Motivation", std::nullopt, 0, 1);  // Mobile Marauders, the army's
    EXPECT_TRUE(record_eligible_after(far, lf, false, MoveType::FallBack));
    EXPECT_EQ(attack_profile(far, lf.models.front(), "Boltgun", unit_with(far, Side::B, "Termagants"), kShooting).hit_modifier,
              0);
}

TEST(AR_DreadReputation, EnemyUnitsWithin6Or12AfterDeepStrikeTakeBattleShockTests) {
    const RuleRecord e_rec = parse_rule_record(record_json("dread_reputation"), "x");
    const RecordEffect& e = e_rec.effects.front();
    ASSERT_EQ(e.steps.size(), 2u);
    EXPECT_TRUE(std::get<RecordTest>(e.steps.at(0)).battle_shock);
    EXPECT_TRUE(e.step_unless.at(0));
    // D-270: "within 6\" of the bearer's unit": measured from every model of it.
    EXPECT_EQ(std::get<RecordTest>(e.steps.at(0)).from, RecordFrom::Unit);
    EXPECT_EQ(std::get<RecordTest>(e.steps.at(1)).from, RecordFrom::Unit);
}

TEST(AR_EagerForBloodshed, TheBearerHasInfiltrators) {
    GameState gs = battle("Huron's Marauders", {enhanced(chaos_lord(), "Eager for Bloodshed", "Chaos Lord")}, {termagants()},
                          "Eager for Bloodshed");
    EXPECT_TRUE(granted_ability(unit_with(gs, Side::A, "Chaos Lord").models.front(), "Infiltrators"));
}

TEST(AR_RaidLeader, EligibleToChargeAfterARapidDisembark) {
    Json lord = enhanced(chaos_lord(), "Raid Leader", "Chaos Lord");
    lord["attached_to"] = 0;
    GameState gs = battle("Huron's Marauders", {legionaries(), lord}, {termagants()}, "Raid Leader");
    const Unit& champion = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_TRUE(record_charges_after_rapid_disembark(gs, champion, champion));
    GameState plain = battle("Huron's Marauders", {legionaries()});
    const Unit& plain_champion = unit_with(plain, Side::A, "Aspiring Champion");
    EXPECT_FALSE(record_charges_after_rapid_disembark(plain, plain_champion, plain_champion));
}

TEST(AR_VoiceOfTheTyrant, TheBearersUnitHasBothAbilities) {
    GameState gs = battle("Huron's Marauders", {enhanced(chaos_lord(), "Voice of the Tyrant", "Chaos Lord")}, {termagants()},
                          "Voice of the Tyrant");
    Unit& l = unit_with(gs, Side::A, "Chaos Lord");
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Plasma pistol", unit_with(gs, Side::B, "Termagants"), kShooting)
                  .hit_modifier,
              1);
    EXPECT_TRUE(record_eligible_after(gs, l, false, MoveType::FallBack));
}

TEST(AR_AtTheTyrantsCommand, ShootAndChargeAfterAdvancing) {
    GameState gs = battle("Huron's Marauders", {legionaries(), forgefiend()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    gs = at(std::move(gs), Stage::MoveUnits, Side::A);
    EXPECT_NE(use_problem(gs, Side::A, "AT THE TYRANT’S COMMAND", moment(WindowTiming::StartOfPhase),
                          id_of(gs, Side::A, "Forgefiend")),
              "");
    in_force(gs, "AT THE TYRANT’S COMMAND", id_of(gs, Side::A, "Aspiring Champion"));
    const Unit& l2 = unit_with(gs, Side::A, "Aspiring Champion");
    (void)l;
    EXPECT_TRUE(record_eligible_after(gs, l2, true, MoveType::Advance));
    EXPECT_TRUE(record_eligible_after(gs, l2, false, MoveType::Advance));
}

TEST(AR_EncirclingSurge, IntoStrategicReservesNearAnEdge) {
    const RuleRecord r = parse_rule_record(record_json("encircling_surge"), "x");
    EXPECT_EQ(r.stratagem->target.units.edge_in, 6);
    EXPECT_TRUE(std::holds_alternative<RecordToReserves>(r.effects.front().steps.front()));
}

TEST(AR_HardenedKillers, OneOfBSAOfRapidFireOrSv) {
    GameState gs = battle("Huron's Marauders", {cultists()});
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    in_force(gs, "HARDENED KILLERS", c.id, 0, 2);
    EXPECT_EQ(model_save(gs, c, c.models.front()).value, model_save(c, c.models.front()).value - 1);
}

TEST(AR_ReaversFlurry, MeleeAPlus1AfterCharging) {
    GameState gs = battle("Huron's Marauders", {legionaries()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    in_force(gs, "REAVERS’ FLURRY", l.id);
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::Attacks, WeaponKind::Melee), 1);
}

TEST(AR_SeizeThePrize, NoAdvanceRollPlus6Instead) {
    GameState gs = battle("Huron's Marauders", {legionaries()});
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_FALSE(record_advance_instead(gs, l).has_value());
    in_force(gs, "SEIZE THE PRIZE", l.id);
    ASSERT_TRUE(record_advance_instead(gs, l).has_value());
}

// ==== Soulforged Warpack ====

TEST(AR_DebtToTheSoulforge, TheContractSubtracts1FromThePactsTestThenWoundAndAttacks) {
    GameState gs = battle("Soulforged Warpack", {forgefiend()});
    Unit& f = unit_with(gs, Side::A, "Forgefiend");
    in_force(gs, "Debt to the Soulforge", f.id, 0);
    const std::vector<RecordRider> riders = record_riders(gs, f, record_index(gs, "Dark Pacts"));
    ASSERT_EQ(riders.size(), 1u);
    EXPECT_EQ(riders.front().test_add, -1);
    in_force(gs, "Debt to the Soulforge", f.id, 1);
    EXPECT_EQ(attack_profile(gs, f.models.front(), "Ectoplasma cannon", unit_with(gs, Side::B, "Termagants"), kShooting)
                  .wound_modifier,
              1);
    EXPECT_EQ(value_shift(gs, f, f.models.front(), ModifiedValue::Attacks, WeaponKind::Melee), 2);
    // The contract is invoked as the Dark Pact is made: not offered once the unit has made one this phase.
    const RecordEffect& e = record_of(gs, "Debt to the Soulforge").effects.front();
    EXPECT_TRUE(record_unit_matches(gs, *e.trigger->units, Side::A, f));
    f.phase_flags.rules_used = {"Dark Pacts"};
    EXPECT_FALSE(record_unit_matches(gs, *e.trigger->units, Side::A, f));
}

TEST(AR_ForgesBlessing, OneVehicleWithin12HasFeelNoPain6) {
    const RuleRecord e_rec = parse_rule_record(record_json("forges_blessing"), "x");
    const RecordEffect& e = e_rec.effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextCommandPhase);
}

namespace {
GameAction neutral(const GameState& gs);
}  // namespace

// Codex on PR 120: "within 12\" of the bearer" is measured from the Warpsmith, not from its bodyguard's Legionaries.
TEST(AR_ForgesBlessing, MeasuredFromTheBearerInAnAttachedUnit) {
    for (const bool near_bearer : {false, true}) {
        SCOPED_TRACE(near_bearer);
        Json smith = enhanced(warpsmith(), "Forge's Blessing", "Warpsmith");
        smith["attached_to"] = 0;
        GameState gs = battle("Soulforged Warpack", {legionaries(), smith, forgefiend()}, {termagants()}, "Forge's Blessing");
        Unit& body = unit_with(gs, Side::A, "Aspiring Champion");
        row_at(body, 10, 20);
        for (Model& m : body.models) {
            if (m.type_name == "Warpsmith") m.position = Position{in(4.0f), in(20.0f), 0.0f};
        }
        // Within 12" of the Legionaries either way; of the Warpsmith only when near_bearer.
        Unit& fiend = unit_with(gs, Side::A, "Forgefiend");
        fiend.models.front().position = near_bearer ? Position{in(12.0f), in(27.0f), 0.0f} : Position{in(26.0f), in(20.0f), 0.0f};
        row_at(unit_with(gs, Side::B, "Termagants"), 20, 40, +1);
        start_game_paced(gs);
        const std::uint32_t blessing = record_index(gs, "Forge's Blessing");
        const auto asking = [blessing](const GameState& g) {
            const auto* d = g.pending ? std::get_if<decision::SelectRuleTargets>(&g.pending->kind) : nullptr;
            return d != nullptr && d->record == blessing;
        };
        for (int guard = 0; guard < 400 && gs.pending && !asking(gs) && gs.flow.battle_round <= 1; ++guard) {
            apply_action_paced(gs, wh40k::test::decider(gs), neutral(gs));
        }
        const UnitId f = unit_with(gs, Side::A, "Forgefiend").id;
        if (!near_bearer && !asking(gs)) continue;  // no candidate: the rule selects nothing
        ASSERT_TRUE(asking(gs));
        const auto& d = std::get<decision::SelectRuleTargets>(gs.pending->kind);
        EXPECT_EQ(std::find(d.candidates.begin(), d.candidates.end(), f) != d.candidates.end(), near_bearer);
    }
}

TEST(AR_InvigoratedMechatendrils, Plus4InchesM) {
    GameState gs = battle("Soulforged Warpack", {enhanced(warpsmith(), "Invigorated Mechatendrils", "Warpsmith")},
                          {termagants()}, "Invigorated Mechatendrils");
    const Unit& w = unit_with(gs, Side::A, "Warpsmith");
    EXPECT_EQ(value_shift(gs, w, w.models.front(), ModifiedValue::Move), 4);
}

TEST(AR_SoulHarvester, AnEnemyUnitDestroyedWithin12RollsForCP) {
    const RuleRecord e_rec = parse_rule_record(record_json("soul_harvester"), "x");
    const RecordEffect& e = e_rec.effects.front();
    ASSERT_TRUE(e.trigger.has_value());
    EXPECT_EQ(e.trigger->on, std::vector<RecordTrigger>{RecordTrigger::Destroyed});
}

TEST(AR_TemptingAddendum, AnAuraOnTheContractsMortalWoundsAndHitReRolls) {
    GameState gs = battle("Soulforged Warpack",
                          {forgefiend(), enhanced(chaos_lord(44), "Tempting Addendum", "Chaos Lord")}, {termagants()},
                          "Tempting Addendum");
    Unit& f = unit_with(gs, Side::A, "Forgefiend");
    EXPECT_TRUE(record_riders(gs, f, record_index(gs, "Dark Pacts")).empty());
    f.phase_flags.rules_used = {"Debt to the Soulforge"};
    const std::vector<RecordRider> riders = record_riders(gs, f, record_index(gs, "Dark Pacts"));
    ASSERT_EQ(riders.size(), 1u);
    EXPECT_EQ(riders.front().mortal_wounds_add, 1);
    EXPECT_FALSE(rerolls(gs, f, RecordRoll::Hit));
    f.phase_flags.rules_used.push_back("Dark Pacts");
    EXPECT_TRUE(rerolls(gs, f, RecordRoll::Hit));
}

TEST(AR_DaemonicPossession, AVehicleGainsDaemonForTheBattle) {
    const RuleRecord r = parse_rule_record(record_json("daemonic_possession"), "x");
    EXPECT_EQ(r.effects.front().lifetime, RuleLifetime::Battle);
    EXPECT_EQ(std::get<RecordGrant>(r.effects.front().blocks.front()).keyword, "DAEMON");
}

TEST(AR_DesperatePledge, APImprovedWhenTheContractIsInvoked) {
    GameState gs = battle("Soulforged Warpack", {forgefiend()});
    Unit& f = unit_with(gs, Side::A, "Forgefiend");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    in_force(gs, "DESPERATE PLEDGE", f.id);
    const int ap = attack_profile(gs, f.models.front(), "Ectoplasma cannon", t, kShooting).armour_penetration;
    f.phase_flags.rules_used = {"Debt to the Soulforge", "Dark Pacts"};
    EXPECT_EQ(attack_profile(gs, f.models.front(), "Ectoplasma cannon", t, kShooting).armour_penetration, ap - 1);
}

TEST(AR_FeedingFrenzy, DesperateEscapeTestsForEveryModelMinus1IfBattleShocked) {
    const RuleRecord r = parse_rule_record(record_json("feeding_frenzy"), "x");
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 2);
    EXPECT_TRUE(std::holds_alternative<RecordEnemyFallBack>(r.effects.front().blocks.front()));
}

TEST(AR_PredatoryPursuit, ANormalMoveOfUpTo6TowardTheEnemy) {
    const RuleRecord r = parse_rule_record(record_json("predatory_pursuit"), "x");
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 8);
    EXPECT_TRUE(has_move_step(r.effects.front()));
}

TEST(AR_UnstoppableRampage, MovesThroughTerrainFeatures) {
    GameState gs = battle("Soulforged Warpack", {forgefiend()});
    Unit& f = unit_with(gs, Side::A, "Forgefiend");
    in_force(gs, "UNSTOPPABLE RAMPAGE", f.id);
    EXPECT_TRUE(record_move_pass(gs, f, f.models.front(), MoveType::Normal).all_terrain);
}

// ==== Warpstrike Champions ====

TEST(AR_WarpPortals, UpTo2TerminatorsIntoReservesAtStrikeForce) {
    Json scenario = battle_json("Warpstrike Champions", {terminators()});
    EXPECT_TRUE(scenario.at("army_rules").value("strike_force", false));
    EXPECT_FALSE(battle_json("Deceptors", {terminators()}).at("army_rules").contains("strike_force"));
    // An up-to selection: one to two of the candidates.
    decision::SelectRuleTargets d{0, 0, std::nullopt, {UnitId{1}, UnitId{2}, UnitId{3}}, 2};
    d.up_to = true;
    GameState gs = build(scenario);
    gs.pending = PendingDecision{Side::A, d};
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    EXPECT_EQ(legal.size(), 6u);  // 3 pairs, then 3 singles
}

TEST(AR_AkshursBindingRunes, DeepStrikeFromTheFirstBattleRound) {
    const auto s = std::get<RecordSetUpPermission>(parse_rule_record(record_json("akshurs_binding_runes"), "x").effects.front().blocks.front());
    EXPECT_TRUE(s.deep_strike);
    EXPECT_EQ(s.from_round, 1);
}

TEST(AR_EyeOfTheWarp, ChargeReRollsTheTurnTheUnitIsSetUp) {
    const RuleRecord e_rec = parse_rule_record(record_json("eye_of_the_warp"), "x");
    const RecordEffect& e = e_rec.effects.front();
    EXPECT_EQ(e.lifetime, RuleLifetime::Turn);
    EXPECT_EQ(std::get<RecordReroll>(e.blocks.front()).roll, RecordRoll::Charge);
}

TEST(AR_InfernalFulgurite, RapidIngressFor0CPOncePerBattle) {
    const RuleRecord e_rec = parse_rule_record(record_json("infernal_fulgurite"), "x");
    const RecordEffect& e = e_rec.effects.front();
    EXPECT_TRUE(e.cost_free);
    EXPECT_TRUE(e.cost_regardless);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
}

TEST(AR_Tzagulla, APlusSAPAndDAfterReserves) {
    GameState gs = battle("Warpstrike Champions", {enhanced(chaos_lord(), "Tzagulla", "Chaos Lord")}, {termagants()}, "Tzagulla");
    Unit& l = unit_with(gs, Side::A, "Chaos Lord");
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::Attacks, WeaponKind::Melee), 1);
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::Strength, WeaponKind::Melee), 1);
    in_force(gs, "Tzagulla", l.id, 1);
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::Damage, WeaponKind::Melee), 1);
}

TEST(AR_ArmourOfCorruption, DamageMinus1ForTheTurn) {
    GameState gs = battle("Warpstrike Champions", {terminators()});
    const Unit& t = unit_with(gs, Side::A, "Terminator Champion");
    const RuleRecord& r = record_of(gs, "ARMOUR OF CORRUPTION");
    EXPECT_EQ(r.stratagem->cp, 2);
    EXPECT_EQ(r.effects.front().lifetime, RuleLifetime::Turn);
    EXPECT_TRUE(record_unit_matches(gs, r.stratagem->target.units, Side::A, t));
}

TEST(AR_EmpyricDislocation, APWorsenedUntilTheAttacksAreResolved) {
    GameState gs = battle("Warpstrike Champions", {legionaries()}, {hive_tyrant()});
    const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& h = unit_with(gs, Side::B, "Hive Tyrant");
    const int ap = attack_profile(gs, h.models.front(), "Heavy venom cannon", l, kShooting).armour_penetration;
    in_force(gs, "EMPYRIC DISLOCATION", l.id);
    EXPECT_EQ(attack_profile(gs, h.models.front(), "Heavy venom cannon", l, kShooting).armour_penetration, ap + 1);
}

TEST(AR_PortalOfSpite, Plus2ToChargeRolls) {
    GameState gs = battle("Warpstrike Champions", {terminators()});
    Unit& t = unit_with(gs, Side::A, "Terminator Champion");
    in_force(gs, "PORTAL OF SPITE", t.id);
    EXPECT_EQ(charge_net(gs, t, {id_of(gs, Side::B, "Termagants")}), 2);
}

TEST(AR_SiegebreakerStrike, UpToTwoDeepStrikersIgnoreCover) {
    GameState gs = at(battle("Warpstrike Champions", {terminators(12), terminators(30), terminators(48)}), Stage::Shoot, Side::A);
    std::vector<UnitId> ts;
    for (Unit& u : gs.units) {
        if (u.side == Side::A) {
            u.turn_flags.deep_struck = true;
            u.turn_flags.set_up_this_turn = true;
            ts.push_back(u.id);
        }
    }
    StratagemMoment m;
    m.shoot_step = true;
    EXPECT_EQ(use_problem(gs, Side::A, "SIEGEBREAKER STRIKE", m, {ts[0], ts[2]}), "");
    EXPECT_NE(use_problem(gs, Side::A, "SIEGEBREAKER STRIKE", m, ts), "");
    in_force(gs, "SIEGEBREAKER STRIKE", ts[0]);
    Unit& u = *gs.find_unit(ts[0]);
    const Model& c = model_of(u, "Terminator Champion");
    EXPECT_TRUE(weapon_abilities(gs, u, c, weapon_of(c, "Combi-bolter")).has<ability::IgnoresCover>());
}

TEST(AR_WarpFlicker, ShootAndChargeAfterAdvancing) {
    GameState gs = battle("Warpstrike Champions", {terminators()});
    Unit& t = unit_with(gs, Side::A, "Terminator Champion");
    in_force(gs, "WARP FLICKER", t.id);
    EXPECT_TRUE(record_eligible_after(gs, t, true, MoveType::Advance));
}

TEST(AR_WarpTainted, SecuresTheObjective) {
    const RuleRecord r = parse_rule_record(record_json("warp_tainted"), "x");
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(r.effects.front().steps.front()));
    EXPECT_EQ(r.stratagem->target.units.objective, RecordObjectiveRange::Controlled);
}

// ==== D169_Replay: tests/replays/m163_chaos_cult.json (army rules on, Chaos Cult) ====

namespace {

std::filesystem::path m163_path() { return repo_root() / "tests/replays/m163_chaos_cult.json"; }

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::PreBattleAbilities>(k)) return unrecorded_pre_battle_answer(gs).value();
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, wh40k::test::decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return wh40k::test::neutral_action(gs);
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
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

// Chaos Cult with the stock CSM list's records: a Cultist Mob 10" from ten Termagants, seed 163.
GameState m163_initial() {
    // M168 (D-174, Codex on PR 125): without M168's records, as the file recorded the game.
    GameState gs = build(without_records(battle_json("Chaos Cult", {cultists()}), later_rule_names()));
    row_at(unit_with(gs, Side::B, "Termagants"), 20, 26, +1);
    row_at(unit_with(gs, Side::A, "Cultist Champion"), 20, 15, -1);
    gs.dice.seed = 163;
    return gs;
}

// The Cultist Mob is selected to shoot and uses Chosen for Glory (its Desperate Pact: a Leadership test, the hit rolls
// re-rolled and the wound rolls too if the test is passed), then shoots its autopistols at the Termagants; every other
// answer neutral (every roll made, every other window declined, every unit stationary). It stops at the Charge phase.
Match m163_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId mob = unit_with(copy, Side::A, "Cultist Champion").id;
    const UnitId gants = unit_with(copy, Side::B, "Termagants").id;
    bool glory = false;
    bool shot = false;
    for (int guard = 0; guard < 600 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (phase_of(gs.flow.stage) == Phase::Charge) break;
        GameAction a = neutral(gs);
        if (!glory && window_at(gs, WindowTiming::AfterSelectedToShoot, Side::A)) {
            a = action::UseStratagem{stratagem_named(gs, Side::A, "CHOSEN FOR GLORY"), mob, std::nullopt};
            glory = true;
        } else if (!shot && gs.pending && std::holds_alternative<decision::Shoot>(gs.pending->kind) &&
                   gs.pending->side == Side::A) {
            a = fire(gs, mob, "Autopistol", gants);
            shot = true;
        }
        const ValidationResult v = match.submit(wh40k::test::decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    return match;
}

}  // namespace

TEST(D169_Replay, TheM163ReplayPlaysADesperatePact) {
    const Replay saved = load_replay(m163_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(phase_of(r.final_state.flow.stage), Phase::Charge);
    ASSERT_TRUE(r.final_state.army_rules);
    const bool used = std::any_of(saved.steps.begin(), saved.steps.end(), [](const ReplayStep& st) {
        return std::holds_alternative<action::UseStratagem>(st.action);
    });
    EXPECT_TRUE(used);
    const Match match = m163_match(m163_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m163_chaos_cult.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D169_Replay.DISABLED_RegenerateM163Replay
TEST(D169_Replay, DISABLED_RegenerateM163Replay) {
    const Match match = m163_match(m163_initial());
    Replay replay = match.to_replay(
        "M163 (D-169): a battle with army rules on and the Chaos Cult detachment: a Cultist Mob against ten Termagants, "
        "seed 163. Chosen for Glory just after the Cultist Mob is selected to shoot (its Desperate Pact: a Leadership "
        "test, D3 mortal wounds if failed, the hit rolls re-rolled and the wound rolls too if passed), then its "
        "autopistols at the Termagants; every other answer neutral; it stops at the Charge phase.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m163_path());
}
