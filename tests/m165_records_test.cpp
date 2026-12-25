// M165 (D-171): the Tyranids' detachments (batch 4.2): Ambush Predators, Assimilation Swarm, Crusher Stampede,
// Subterranean Assault, Synaptic Nexus, Talons of the Norn Queen, Unending Swarm, Vanguard Onslaught and Warrior
// Bioform Onslaught, their rules, enhancements and stratagems (65 records in data/rules/tyranids/; seventeen texts wait for
// M168: Biophagic Flow, Regenerating Monstrosity, Null Nodules, Psychostatic Disruption, Hunting Grounds, Broodguard
// Impulse, Reclaim Biomass, Corrosive Viscera, Catalytic Biofortification, Imperative Dominance, Irresistible Will,
// Swarming Assault, Synaptic Goading, Ablative Carapace, and the three of the Muster Armies step, Keywords, Vanguard Prime and
// Leader-beasts). The record forms they needed (D-171): a Command phase rule made for each unit of a filter, a TARGET in
// Strategic Reserves, up to N units of a kind or one other, a selection of the units the attacks target, a stratagem's
// "hit" selection on its has_shot WHEN, a block gated by a failed test, a stratagem's choice beside other steps for one
// unit, another rule's aura range and a keyword for any lifetime from a stratagem, and the hand-written
// "core_definition" and "rule_listed".

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/terrain.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/decision.hpp"
#include "core/state/deployment.hpp"
#include "core/state/game_state.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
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
using wh40k::test::model_of;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::weapon_of;
using wh40k::test::with_stock_rules;
using Json = nlohmann::json;

namespace {

Json tyr(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json("tyranids/" + file + ".json", models, x);
}
Json lib(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json("library_tyranids/" + file + ".json", models, x);
}

Json termagants(float x = 20.0f) { return tyr("termagants", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x); }
Json carnifex(float x = 40.0f) {
    return tyr("carnifexes", {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
               x);
}
Json hive_tyrant(float x = 45.0f) {
    return tyr("hive_tyrant", {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}
Json haruspex(float x = 30.0f) {
    return tyr("haruspex", {{"Haruspex", 1, {"Grasping tongue", "Shovelling claws", "Ravenous maw"}}}, x);
}
Json norn_assimilator(float x = 50.0f) {
    return tyr("norn_assimilator", {{"Norn Assimilator", 1, {"Monstrous scything talons", "Toxinjecter harpoon"}}}, x);
}
Json norn_emissary(float x = 50.0f) {
    return tyr("norn_emissary",
               {{"Norn Emissary", 1, {"Monstrous rending claws", "Monstrous scything talons", "Psychic tendril"}}}, x);
}
Json warriors(float x = 30.0f) {
    return tyr("tyranid_warriors_with_ranged_bio_weapons",
               {{"Tyranid Prime", 1, {"Tyranid Warrior claws and talons", "Devourer"}},
                {"Tyranid Warrior", 2, {"Tyranid Warrior claws and talons", "Devourer"}}},
               x);
}
Json genestealers(float x = 10.0f) {
    return tyr("genestealers", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, x);
}
Json lictor(float x = 12.0f) { return lib("lictor", {{"Lictor", 1, {"Lictor claws and talons"}}}, x); }
Json leapers(float x = 14.0f) { return lib("von_ryans_leapers", {{"Von Ryan's Leaper", 3, {"Leaper's talons"}}}, x); }
Json trygon(float x = 36.0f) { return lib("trygon", {{"Trygon", 1, {"Trygon scything talons", "Bio-electric pulse"}}}, x); }
Json raveners(float x = 24.0f) { return lib("raveners", {{"Ravener", 5, {"Ravener claws and talons"}}}, x); }
Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json chaos_lord(float x = 50.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Daemon hammer", "Plasma pistol"}}}, x);
}

Json with(Json unit, const std::string& key, Json value) {
    unit[key] = std::move(value);
    return unit;
}
Json enhanced(Json unit, const std::string& name, const std::string& model) {
    return with(std::move(unit), "enhancement", Json{{"name", name}, {"model", model}});
}
Json in_reserves(Json unit, int points) {
    unit.erase("formation");
    unit["reserves"] = true;
    unit["points"] = points;
    return unit;
}

// The stock Tyranid list with `detachment` and, for unit 4 (a Hive Tyrant), the enhancement `enhancement`, so the
// inventory lists it (the record attaches to the scenario's model that has it).
ArmyList tyranids_with(const std::string& detachment, const std::string& enhancement = {}) {
    ArmyList list = tyranids_strike_force();
    list.roster->detachments = {detachment};
    if (!enhancement.empty()) list.units.at(4).enhancement = ArmyEnhancement{enhancement, detachment, std::string("Hive Tyrant")};
    return list;
}

// Side A the Tyranids (the detachment's), side B the stock Chaos Space Marines.
Json battle_json(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {legionaries()},
                 const std::string& enhancement = {}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    return with_stock_rules(std::move(scenario), tyranids_with(detachment, enhancement), csm_strike_force());
}

GameState battle(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {legionaries()},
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

GameState at(GameState gs, Stage stage, Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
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
    return faction_stratagem_problem(gs, side, stratagem_named(gs, side, name), m, targets, std::nullopt).value_or("");
}
std::string use_problem(const GameState& gs, Side side, const std::string& name, const StratagemMoment& m, UnitId target) {
    return use_problem(gs, side, name, m, std::vector<UnitId>{target});
}

// The stratagem used now on `targets` (its effects without steps hold from now, its grants written).
void use(GameState& gs, const std::string& name, const std::vector<UnitId>& targets, Side side = Side::A) {
    detail::Events events;
    (void)detail::start_faction_stratagem(gs, side, stratagem_named(gs, side, name), targets, std::nullopt, events);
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

Json record_json(const std::string& file) { return read_json_file(repo_root() / "data/rules/tyranids" / (file + ".json")); }
RuleRecord parsed(const std::string& file) { return parse_rule_record(record_json(file), file); }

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

// The modifier of `v` the record `name` gives (the stock lists' other records, Synapse's +1 S among them, left out).
int record_shift(const GameState& gs, const Unit& unit, const Model& m, ModifiedValue v, const std::string& name,
                 std::optional<WeaponKind> kind = std::nullopt) {
    const std::uint32_t idx = record_index(gs, name);
    int out = 0;
    for (const Modifier& x : record_characteristic_effects(gs, unit, m, v, kind).modifiers) {
        if (x.source.record != idx) continue;
        if (x.op == ModifierOp::Add) out += x.amount.fixed_value();
        if (x.op == ModifierOp::Subtract) out -= x.amount.fixed_value();
    }
    return out;
}

bool rerolls(const GameState& gs, const Unit& unit, RecordRoll roll) {
    return !record_roll_rules(gs, unit, nullptr, roll).empty();
}

template <class T>
const T& step(const RecordEffect& e, std::size_t i) {
    return std::get<T>(e.steps.at(i));
}
template <class T>
const T& block(const RecordEffect& e, std::size_t i = 0) {
    return std::get<T>(e.blocks.at(i));
}

const std::vector<std::string>& m165_files() {
    static const std::vector<std::string> files{
        "adaptive_optimisation", "adrenalised_onslaught", "alien_physiology", "assassin_beasts",
        "bounding_advance", "chameleonic", "counterpredation", "cryptophotaic_camouflage",
        "deep_strike_ambush_predators", "destabilising_predation", "elevated_might", "encircling_horrors",
        "enfilading_emergence", "enraged_behemoths", "enraged_reserves", "feed_the_swarm", "higher_imperatives",
        "hypersensory_adaptations", "hypersensory_scillia", "instinctive_defense", "insurmountable_odds",
        "invisible_hunter", "lesser_prey", "massive_impact", "mindhunger", "monstrous_nemesis",
        "naturalised_camoflage", "neuronode", "ocular_adaptation", "ominous_presence", "override_instincts",
        "parasitic_biomorphology", "parasitic_payload", "piercing_talons", "power_of_the_hive_mind",
        "questing_tendrils", "rampaging_monstrosities", "rapacious_hunger", "reinforced_hive_node",
        "relentless_hunger", "retreat_below", "savage_roar", "scanner_gheist", "secure_biomass", "seeded_broods",
        "stalker", "surprise_assault", "swarm_guided_salvoes", "swarming_masses", "synaptic_channelling",
        "synaptic_control", "synaptic_imperatives", "synaptic_micronodes", "synaptic_strategy", "synaptoprescience",
        "tanglestrike_rounds", "teeming_masses", "the_dirgeheart_of_kharis", "the_smothering_shadow",
        "tremor_senses", "trygon_prime", "tyrannoformed", "unseen_lurkers", "untrammelled_ferocity",
        "vanguard_intellect"};
    return files;
}

}  // namespace

// ==== The survey: every M165 row is applied but the seventeen that wait ====

TEST(D171_Survey, EveryM165RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch42_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::string> status;  // (hash, kind)
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue").get<std::string>().find("/tyranids.json") == std::string::npos) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}] =
                r.at("status").get<std::string>();
        }
    }
    // M168 (D-174) applied thirteen of the seventeen that waited; M168b (D-175) the last four.
    const std::set<std::string> waiting{};
    int rows = 0;
    int applied = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M165") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const std::pair<std::string, std::string> key{row.at("hash").get<std::string>(), row.at("kind").get<std::string>()};
        ASSERT_EQ(status.count(key), 1u);
        const bool waits = waiting.count(name) != 0;
        const std::string s = status.at(key);
        EXPECT_EQ(s, waits ? "not_applied" : (s == "hand_written" ? "hand_written" : "record"));
        if (!waits) ++applied;
    }
    EXPECT_EQ(rows, 82);
    EXPECT_EQ(applied, 82);
}

TEST(D171_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m165_files().size(), 65u);
    for (const std::string& file : m165_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    }
}

// ==== The record format (D-171) ====

TEST(D171_Reader, TheNewFormsRead) {
    const RuleRecord feed = parsed("feed_the_swarm");
    ASSERT_TRUE(feed.effects.front().trigger->units.has_value());
    EXPECT_EQ(feed.effects.front().trigger->units->keywords, std::vector<std::string>{"HARVESTER"});
    EXPECT_EQ(feed.effects.front().step_option, (std::vector<std::uint32_t>{0, 0, 1, 2, 2}));
    const RuleRecord broods = parsed("seeded_broods");
    EXPECT_TRUE(broods.stratagem->target.in_reserves);
    EXPECT_EQ(broods.stratagem->target.up_to, 2);
    ASSERT_EQ(broods.stratagem->target.up_to_units.size(), 1u);
    EXPECT_EQ(block<RecordSetUpPermission>(broods.effects.front()).round_plus, 1);
    EXPECT_EQ(parsed("hypersensory_scillia").stratagem->target.up_to_units.front().keywords,
              std::vector<std::string>{"VANGUARD INVADER"});
    EXPECT_TRUE(step<RecordSelect>(parsed("surprise_assault").effects.front(), 0).targets);
    EXPECT_TRUE(step<RecordSelect>(parsed("tanglestrike_rounds").effects.front(), 0).hit);
    EXPECT_TRUE(parsed("savage_roar").effects.front().block_if_failed);
    EXPECT_TRUE(parsed("surprise_assault").effects.front().block_if_failed);
    const RuleRecord hunger = parsed("rapacious_hunger");
    EXPECT_EQ(hunger.effects.front().steps.size(), 5u);
    EXPECT_EQ(block<RecordHandWritten>(parsed("deep_strike_ambush_predators").effects.front()).name, kCoreDefinition);
    EXPECT_EQ(block<RecordHandWritten>(parsed("higher_imperatives").effects.front()).name, kRuleListed);
    EXPECT_EQ(block<RecordModify>(parsed("synaptic_channelling").effects.front()).value, ModifiedValue::AuraRange);
    EXPECT_EQ(block<RecordGrant>(parsed("adaptive_optimisation").effects.front()).keyword, "SYNAPSE");
    EXPECT_EQ(parsed("adaptive_optimisation").effects.front().lifetime, RuleLifetime::UntilYourNextCommandPhase);
    EXPECT_TRUE(std::holds_alternative<RecordIgnoreModifiers>(parsed("swarm_guided_salvoes").effects.front().blocks.at(1)));
}

TEST(D171_Reader, MalformedFormsAreRefusedWithTheirReason) {
    const auto refused = [](const Json& j, const std::string& needle) {
        const std::string why = record_refusal(j);
        EXPECT_TRUE(has(why, needle)) << j.dump() << "\n" << why;
    };
    Json j = record_json("feed_the_swarm");
    j["effects"][0]["when"]["units"]["side"] = "enemy";
    refused(j, "D-171: a command_phase rule's \"units\"");
    j = record_json("feed_the_swarm");
    j["effects"][0]["when"]["on"] = "start_of_turn";
    refused(j, "\"units\" names");
    j = record_json("seeded_broods");
    j["target"]["unengaged"] = true;
    refused(j, "D-171: a TARGET in Strategic Reserves is of keywords alone");
    j = record_json("seeded_broods");
    j["effects"][0]["do"].push_back(Json{{"modify", {{"value", "M"}, {"add", 1}}}});
    refused(j, "D-171: a stratagem on a unit in Strategic Reserves gives its set-up's permissions alone");
    j = record_json("seeded_broods");
    j["target"].erase("in_reserves");
    refused(j, "D-171: a stratagem's set-up permission is for a TARGET in Strategic Reserves");
    j = record_json("hypersensory_scillia");
    j["target"]["count"]["in_aura"] = "Synapse";
    refused(j, "count");
    j = record_json("tanglestrike_rounds");
    j["when"]["on"] = "selected_to_shoot";
    refused(j, "M165: a stratagem's has_shot WHEN's");
    j = record_json("rapacious_hunger");
    j["target"].erase("the_trigger_unit");  // M168b (D-175): a TARGET of one unit may choose beside other steps ...
    j["target"]["count"] = Json{{"up_to", 2}};  // ... but not one of up to two units, who would share the choice
    refused(j, "a stratagem's choice is its effect's only step");
    j = record_json("savage_roar");
    j["effects"][0]["do"].push_back(Json{{"if_test", {{"passed", true}}}, {"modify", {{"value", "S"}, {"add", 1}}}});
    refused(j, "one of them for the effect");
    j = record_json("synaptic_channelling");
    j["effects"][0]["do"][0]["modify"].erase("rule");
    refused(j, "range_in");
    j = record_json("higher_imperatives");
    j["effects"][0]["do"][0]["hand_written"] = "protean_purpose";
    refused(j, "hand_written");
    j = record_json("surprise_assault");
    j["effects"][0]["do"][0]["select"]["units"]["side"] = "friendly";
    refused(j, "D-171: the units the subject's attacks target are enemy units");
}

// ==== The engine forms (D-171) ====

TEST(D171_EachUnit, FeedTheSwarmIsMadeForEachHarvesterUnit) {
    GameState gs = at(battle("Assimilation Swarm", {termagants(), haruspex(30.0f), haruspex(44.0f), carnifex(56.0f)}),
                      Stage::CommandAbilities, Side::A);
    detail::Trigger t;
    t.kind = RecordTrigger::CommandPhase;
    std::vector<UnitId> units;
    const std::uint32_t feed = record_index(gs, "Feed the Swarm");
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == feed) units.push_back(*r.unit);
    }
    ASSERT_EQ(units.size(), 2u);
    for (const UnitId u : units) EXPECT_TRUE(model_has_keyword(*gs.find_unit(u), gs.find_unit(u)->models.front(), "Harvester"));
    // Not in the opponent's Command phase ("your Command phase").
    GameState theirs = at(gs, Stage::CommandAbilities, Side::B);
    int found = 0;
    for (const TriggeredRule& r : detail::triggered_rules(theirs, t)) found += r.record == feed ? 1 : 0;
    EXPECT_EQ(found, 0);
}

TEST(D171_InReserves, SeededBroodsTargetsUnitsInReservesAndTheirArrivalIsARoundEarlier) {
    GameState gs = at(battle("Vanguard Onslaught", {termagants(), in_reserves(genestealers(), 75),
                                                    in_reserves(lictor(), 60), in_reserves(carnifex(), 125)}),
                      Stage::MoveUnits, Side::A);
    std::vector<UnitId> reserve;
    for (const Unit& u : gs.reserves) {
        if (u.side == Side::A) reserve.push_back(u.id);
    }
    ASSERT_EQ(reserve.size(), 3u);
    const UnitId stealers = reserve.at(0);
    const UnitId lictor_id = reserve.at(1);
    const UnitId carnifex_id = reserve.at(2);
    const StratagemMoment m = moment(WindowTiming::StartOfMoveUnits);
    EXPECT_EQ(use_problem(gs, Side::A, "SEEDED BROODS", m, carnifex_id), "");
    EXPECT_EQ(use_problem(gs, Side::A, "SEEDED BROODS", m, {stealers, lictor_id}), "");
    EXPECT_TRUE(has(use_problem(gs, Side::A, "SEEDED BROODS", m, {stealers, carnifex_id}), "D-171"));
    EXPECT_TRUE(has(use_problem(gs, Side::A, "SEEDED BROODS", m, id_of(gs, Side::A, "Termagants")), "in Strategic Reserves"));
    // Battle round 1: no arrival (20.04: from the second); one higher, the second.
    EXPECT_FALSE(arrival_rules(gs, *find_in_reserves(gs, carnifex_id)).open);
    use(gs, "SEEDED BROODS", {carnifex_id});
    EXPECT_TRUE(arrival_rules(gs, *find_in_reserves(gs, carnifex_id)).open);
    EXPECT_FALSE(arrival_rules(gs, *find_in_reserves(gs, stealers)).open);
    // The window offers the sets: each unit alone, and the two VANGUARD INVADER units together.
    const std::vector<std::vector<UnitId>> sets =
        faction_target_sets(gs, Side::A, stratagem_named(gs, Side::A, "SEEDED BROODS"), m);
    EXPECT_NE(std::find(sets.begin(), sets.end(), std::vector<UnitId>{stealers, lictor_id}), sets.end());
    EXPECT_EQ(std::find(sets.begin(), sets.end(), std::vector<UnitId>{stealers, carnifex_id}), sets.end());
}

TEST(D171_UpToOfAKind, RetreatBelowTakesOneTyranidsUnitOrTwoBurrowers) {
    GameState gs = at(battle("Subterranean Assault", {termagants(10.0f), trygon(30.0f), raveners(46.0f)}),
                      Stage::EndOfFightPhase, Side::B);
    const UnitId gants = id_of(gs, Side::A, "Termagants");
    const UnitId t = id_of(gs, Side::A, "Trygon");
    const UnitId r = id_of(gs, Side::A, "Ravener");
    const StratagemMoment m = moment(WindowTiming::EndOfPhase);
    EXPECT_EQ(use_problem(gs, Side::A, "RETREAT BELOW", m, gants), "");
    EXPECT_EQ(use_problem(gs, Side::A, "RETREAT BELOW", m, {t, r}), "");
    EXPECT_NE(use_problem(gs, Side::A, "RETREAT BELOW", m, {gants, t}), "");
}

TEST(D171_Targets, SurpriseAssaultSelectsAUnitItsAttacksTarget) {
    const RuleRecord record = parsed("surprise_assault");
    const RecordSelect& sel = step<RecordSelect>(record.effects.front(), 0);
    EXPECT_TRUE(sel.targets);
    EXPECT_EQ(sel.as, "surprised");
}

// ==== Ambush Predators ====

TEST(AR_DeepStrikeAmbushPredators, TheCoreDefinitionIsTheEnginesOwn) {
    GameState gs = battle("Ambush Predators", {lictor()});
    const RuleRecord& r = record_of(gs, "Deep Strike");
    EXPECT_EQ(block<RecordHandWritten>(r.effects.front()).name, kCoreDefinition);
    EXPECT_TRUE(inert_hand_written(kCoreDefinition));
}

TEST(AR_Mindhunger, LictorsHaveDeepStrikeAndReRollHitOnesAgainstCharacters) {
    GameState gs = battle("Ambush Predators", {lictor(12.0f), leapers(20.0f), termagants(30.0f)}, {legionaries(), chaos_lord()});
    const Unit& l = unit_with(gs, Side::A, "Lictor");
    EXPECT_TRUE(has_deep_strike(l));
    EXPECT_FALSE(has_deep_strike(unit_with(gs, Side::A, "Von Ryan's Leaper")));
    EXPECT_FALSE(has_deep_strike(unit_with(gs, Side::A, "Termagants")));
    const Model& m = l.models.front();
    EXPECT_TRUE(attack_profile(gs, m, "Lictor claws and talons", unit_with(gs, Side::B, "Aspiring Champion"), kFighting)
                    .roll_rules.empty());
    EXPECT_FALSE(attack_profile(gs, m, "Lictor claws and talons", unit_with(gs, Side::B, "Chaos Lord"), kFighting)
                     .roll_rules.empty());
}

TEST(AR_CryptophotaicCamouflage, Minus3InchesDetectionRange) {
    GameState gs = battle("Ambush Predators", {enhanced(leapers(), "Cryptophotaic Camouflage", "Von Ryan's Leaper")},
                          {legionaries()}, "Cryptophotaic Camouflage");
    const Unit& v = unit_with(gs, Side::A, "Von Ryan's Leaper");
    EXPECT_EQ(value_shift(gs, v, v.models.front(), ModifiedValue::DetectionRange), -3);
}

TEST(AR_EncirclingHorrors, ANormalMoveOfD3Plus3AfterAnEnemyEndsAMoveWithin8) {
    const RuleRecord record = parsed("encircling_horrors");
    const RecordEffect& e = record.effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::EndsMove);
    EXPECT_EQ(e.trigger->units->within_in, 8);
    EXPECT_EQ(step<RecordMoveStep>(e, 0).up_to, parse_dice_expr("D3+3"));
}

TEST(AR_Counterpredation, PlusOneSAndAPAgainstHiddenUnits) {
    GameState gs = battle("Ambush Predators", {lictor()});
    Unit& l = unit_with(gs, Side::A, "Lictor");
    in_force(gs, "COUNTERPREDATION", l.id);
    const RecordEffect& e = record_of(gs, "COUNTERPREDATION").effects.front();
    EXPECT_TRUE(block<RecordModify>(e, 0).attacks.hidden);
    EXPECT_TRUE(block<RecordModify>(e, 1).attacks.hidden);
    // The legionaries in the open are not hidden: no change.
    const Unit& t = unit_with(gs, Side::B, "Aspiring Champion");
    GameState plain = battle("Ambush Predators", {lictor()});
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Lictor claws and talons", t, kFighting).strength,
              attack_profile(plain, unit_with(plain, Side::A, "Lictor").models.front(), "Lictor claws and talons",
                             unit_with(plain, Side::B, "Aspiring Champion"), kFighting)
                  .strength);
}

TEST(AR_HypersensoryAdaptations, AVisibleEnemyWithin12Has6InchesMoreDetectionRange) {
    const RuleRecord record = parsed("hypersensory_adaptations");
    const RecordEffect& e = record.effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_EQ(step<RecordSelect>(e, 0).units.within_in, 12);
    EXPECT_TRUE(step<RecordSelect>(e, 0).units.visible);
    GameState gs = battle("Ambush Predators", {lictor()});
    Unit& t = unit_with(gs, Side::B, "Aspiring Champion");
    ActiveRuleEffect x;
    x.record = record_index(gs, "HYPERSENSORY ADAPTATIONS");
    x.side = Side::A;
    x.unit = id_of(gs, Side::A, "Lictor");
    x.selected = {t.id};
    gs.rule_effects.push_back(x);
    EXPECT_EQ(value_shift(gs, t, t.models.front(), ModifiedValue::DetectionRange), 6);
}

TEST(AR_ScannerGheist, AnUnengagedLictorIntoStrategicReserves) {
    GameState gs = at(battle("Ambush Predators", {lictor(), leapers(20.0f)}), Stage::EndOfFightPhase, Side::B);
    const StratagemMoment m = moment(WindowTiming::EndOfPhase);
    EXPECT_EQ(use_problem(gs, Side::A, "SCANNER GHEIST", m, id_of(gs, Side::A, "Lictor")), "");
    EXPECT_NE(use_problem(gs, Side::A, "SCANNER GHEIST", m, id_of(gs, Side::A, "Von Ryan's Leaper")), "");
}

// ==== Assimilation Swarm ====

TEST(AR_FeedTheSwarm, SelectsAUnitWithin6ThenWoundsOrReturnedModels) {
    const RuleRecord record = parsed("feed_the_swarm");
    const RecordEffect& e = record.effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(step<RecordSelect>(e, 0).units.within_in, 6);
    EXPECT_TRUE(step<RecordSelect>(e, 0).once_each);
    EXPECT_EQ(step<RecordChoose>(e, 1).options, 2u);
    EXPECT_EQ(step<RecordHeal>(e, 2).amount, parse_dice_expr("D3+1"));
    EXPECT_TRUE(step<RecordHeal>(e, 2).one_model);
    EXPECT_TRUE(step<RecordHeal>(e, 3).return_models);
    EXPECT_EQ(step<RecordHeal>(e, 4).amount, DiceExpr::fixed(3));
    EXPECT_EQ(step<RecordHeal>(e, 4).units, RecordUnits::Selected);
}

TEST(AR_InstinctiveDefense, FightsFirstAndHeroicInterventionCheaperNearAHarvester) {
    Json tyrant = enhanced(hive_tyrant(45.0f), "Instinctive Defense", "Hive Tyrant");
    GameState gs = battle("Assimilation Swarm", {tyrant, haruspex(52.0f)}, {legionaries()}, "Instinctive Defense");
    Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    row_at(t, 30.0f, 6.0f);
    row_at(unit_with(gs, Side::A, "Haruspex"), 35.0f, 6.0f);
    const std::uint32_t idx = record_index(gs, "Instinctive Defense");
    const auto ours = [&](const GameState& g) {
        const std::vector<RuleBlockRef> d = stratagem_discounts(g, Side::A, 1, {t.id}, Stratagem::HeroicIntervention);
        return std::any_of(d.begin(), d.end(), [idx](const RuleBlockRef& r) { return r.record == idx; });
    };
    EXPECT_TRUE(is_fights_first_unit(gs, t));
    EXPECT_TRUE(ours(gs));
    row_at(unit_with(gs, Side::A, "Haruspex"), 50.0f, 6.0f);
    EXPECT_FALSE(is_fights_first_unit(gs, t));
    EXPECT_FALSE(ours(gs));
}

// Codex on PR 122: "while the bearer is within 6\" of one or more HARVESTER units" is measured from the bearer for the
// Heroic Intervention discount too (as for Fights First), not from the rest of its unit.
TEST(AR_InstinctiveDefense, TheDiscountIsMeasuredFromTheBearer) {
    Json w = enhanced(warriors(30.0f), "Instinctive Defense", "Tyranid Prime");
    GameState gs = battle("Assimilation Swarm", {w, haruspex(10.0f)}, {legionaries()}, "Instinctive Defense");
    const std::uint32_t idx = record_index(gs, "Instinctive Defense");
    const auto offered = [&](bool bearer_near) {
        GameState g = gs;
        Unit& u = unit_with(g, Side::A, "Tyranid Prime");
        const Position at_h = unit_with(g, Side::A, "Haruspex").models.front().position;
        for (std::size_t i = 0; i < u.models.size(); ++i) {
            const bool is_bearer = u.models[i].type_name == "Tyranid Prime";
            const float dy = wh40k::test::in(is_bearer && !bearer_near ? 20.0f : 4.0f);
            u.models[i].position = Position{at_h.x + wh40k::test::in(2.0f * static_cast<float>(i)), at_h.y + dy, 0.0f};
        }
        const std::vector<RuleBlockRef> d = stratagem_discounts(g, Side::A, 1, {u.id}, Stratagem::HeroicIntervention);
        return std::any_of(d.begin(), d.end(), [idx](const RuleBlockRef& r) { return r.record == idx; });
    };
    EXPECT_TRUE(offered(true));
    EXPECT_FALSE(offered(false));
}

TEST(AR_ParasiticBiomorphology, PlusOneMeleeSThenPlusOneAOnceAUnitIsDestroyedNearAHarvester) {
    Json tyrant = enhanced(hive_tyrant(), "Parasitic Biomorphology", "Hive Tyrant");
    GameState gs = battle("Assimilation Swarm", {tyrant}, {legionaries()}, "Parasitic Biomorphology");
    Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    EXPECT_EQ(record_shift(gs, t, t.models.front(), ModifiedValue::Strength, "Parasitic Biomorphology", WeaponKind::Melee), 1);
    const RecordEffect& e = record_of(gs, "Parasitic Biomorphology").effects.at(1);
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::DestroysUnit);
    // "The first time": a battle-long effect with no steps is not made again while in force (D-170).
    EXPECT_EQ(e.limit, RuleLimit::None);
    EXPECT_FALSE(e.cumulative);
    EXPECT_EQ(e.lifetime, RuleLifetime::Battle);
}

// Codex on PR 122: "while the bearer is within 6\" of one or more HARVESTER units" is measured from the bearer, not
// from the rest of its unit.
TEST(AR_ParasiticBiomorphology, TheHarvesterIsMeasuredFromTheBearer) {
    const auto triggers = [](bool bearer_near) {
        Json w = enhanced(warriors(30.0f), "Parasitic Biomorphology", "Tyranid Prime");
        GameState gs = at(battle("Assimilation Swarm", {w, haruspex(10.0f)}, {legionaries()}, "Parasitic Biomorphology"),
                          Stage::Fight, Side::A, 2);
        Unit& u = unit_with(gs, Side::A, "Tyranid Prime");
        const Unit& h = unit_with(gs, Side::A, "Haruspex");
        const Position at_h = h.models.front().position;
        for (std::size_t i = 0; i < u.models.size(); ++i) {
            // The bearer 4" or 20" from the Haruspex; every other model of its unit 4" from it.
            const bool is_bearer = u.models[i].type_name == "Tyranid Prime";
            const float dy = wh40k::test::in(is_bearer && !bearer_near ? 20.0f : 4.0f);
            u.models[i].position = Position{at_h.x + wh40k::test::in(2.0f * static_cast<float>(i)), at_h.y + dy, 0.0f};
        }
        detail::Trigger t;
        t.kind = RecordTrigger::DestroysUnit;
        t.unit = u.id;
        t.other = id_of(gs, Side::B, "Aspiring Champion");
        const std::uint32_t record = record_index(gs, "Parasitic Biomorphology");
        const std::vector<TriggeredRule> found = detail::triggered_rules(gs, t);
        return std::any_of(found.begin(), found.end(), [&](const TriggeredRule& r) { return r.record == record; });
    };
    EXPECT_TRUE(triggers(true));
    EXPECT_FALSE(triggers(false));
}

TEST(AR_RapaciousHunger, ItRegeneratesItselfAHarvestersModelRegains3) {
    const RuleRecord record = parsed("rapacious_hunger");
    const RecordEffect& e = record.effects.front();
    EXPECT_EQ(step<RecordChoose>(e, 0).options, 2u);
    EXPECT_TRUE(e.step_unless.at(1));
    EXPECT_EQ(step<RecordHeal>(e, 1).amount, parse_dice_expr("D3+1"));
    EXPECT_FALSE(e.step_unless.at(2));
    EXPECT_EQ(step<RecordHeal>(e, 2).amount, DiceExpr::fixed(3));
    EXPECT_EQ(e.step_option, (std::vector<std::uint32_t>{0, 1, 1, 2, 2}));
}

TEST(AR_SecureBiomass, MeleeLethalHitsAndCriticalHitsOn5ForHarvesters) {
    GameState gs = battle("Assimilation Swarm", {haruspex(), carnifex()});
    Unit& h = unit_with(gs, Side::A, "Haruspex");
    Unit& c = unit_with(gs, Side::A, "Carnifex");
    use(gs, "SECURE BIOMASS", {h.id});
    use(gs, "SECURE BIOMASS", {c.id});
    const Unit& t = unit_with(gs, Side::B, "Aspiring Champion");
    const Model& hm = gs.find_unit(h.id)->models.front();
    const Model& cm = gs.find_unit(c.id)->models.front();
    EXPECT_TRUE(weapon_abilities(gs, *gs.find_unit(c.id), cm, weapon_of(cm, "Carnifex scything talons")).has<ability::LethalHits>());
    const AttackProfile hp = attack_profile(gs, hm, "Shovelling claws", t, kFighting);
    const AttackProfile cp = attack_profile(gs, cm, "Carnifex scything talons", t, kFighting);
    EXPECT_EQ(std::min(hp.critical_hit_on, hp.critical_hit_on_success), 5);
    EXPECT_EQ(std::min(cp.critical_hit_on, cp.critical_hit_on_success), 6);
}

TEST(AR_Tyrannoformed, AHarvesterOnAControlledObjectiveSecuresIt) {
    const RuleRecord r = parsed("tyrannoformed");
    EXPECT_EQ(r.stratagem->target.units.objective, RecordObjectiveRange::Controlled);
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(r.effects.front().steps.front()));
}

// ==== Crusher Stampede ====

TEST(AR_EnragedBehemoths, HitAndWoundPlusOneBelowStrengthOCPlus2AtStartingStrength) {
    GameState gs = battle("Crusher Stampede", {carnifex(), termagants()});
    Unit& c = unit_with(gs, Side::A, "Carnifex");
    const Model& m = c.models.front();
    EXPECT_EQ(value_shift(gs, c, m, ModifiedValue::ObjectiveControl), 2);
    EXPECT_EQ(value_shift(gs, c, m, ModifiedValue::HitRoll), 0);
    Unit& g = unit_with(gs, Side::A, "Termagants");
    EXPECT_EQ(value_shift(gs, g, g.models.front(), ModifiedValue::ObjectiveControl), 0);  // not a MONSTER
    c.battle_shocked = true;
    EXPECT_EQ(value_shift(gs, c, m, ModifiedValue::ObjectiveControl), 0);
    c.battle_shocked = false;
    c.starting_strength = 2;  // a second Carnifex destroyed: below its Starting Strength and Below Half-strength
    EXPECT_EQ(value_shift(gs, c, m, ModifiedValue::HitRoll), 1);
    EXPECT_EQ(value_shift(gs, c, m, ModifiedValue::WoundRoll), 0);  // 1 of 2 is not below half
    c.starting_strength = 3;
    EXPECT_EQ(value_shift(gs, c, m, ModifiedValue::WoundRoll), 1);
}

TEST(AR_EnragedReserves, DestroyedByAMeleeAttackFightsOnA3) {
    Json tyrant = enhanced(hive_tyrant(), "Enraged Reserves", "Hive Tyrant");
    GameState gs = battle("Crusher Stampede", {tyrant}, {legionaries()}, "Enraged Reserves");
    Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    const auto f = record_fight_on_death(gs, t, true, &t.models.front());
    ASSERT_TRUE(f.has_value());
    EXPECT_EQ(f->on, 3);
    EXPECT_FALSE(record_fight_on_death(gs, t, false, &t.models.front()).has_value());
}

TEST(AR_MonstrousNemesis, MeleeWoundPlusOneAgainstMonstersAndVehicles) {
    Json tyrant = enhanced(hive_tyrant(), "Monstrous Nemesis", "Hive Tyrant");
    const Json helbrute = unit_json("chaos_chaos_space_marines/helbrute.json",
                                    {{"Helbrute", 1, {"Close combat weapon", "Missile launcher", "Multi-melta"}}}, 10.0f);
    GameState gs = battle("Crusher Stampede", {tyrant}, {legionaries(), helbrute}, "Monstrous Nemesis");
    const Model& m = unit_with(gs, Side::A, "Hive Tyrant").models.front();
    EXPECT_EQ(attack_profile(gs, m, "Monstrous bonesword and lash whip", unit_with(gs, Side::B, "Helbrute"), kFighting)
                  .wound_modifier,
              1);
    EXPECT_EQ(attack_profile(gs, m, "Monstrous bonesword and lash whip", unit_with(gs, Side::B, "Aspiring Champion"),
                             kFighting)
                  .wound_modifier,
              0);
}

TEST(AR_OminousPresence, PlusThreeOC) {
    Json tyrant = enhanced(hive_tyrant(), "Ominous Presence", "Hive Tyrant");
    GameState gs = battle("Crusher Stampede", {tyrant}, {legionaries()}, "Ominous Presence");
    Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    EXPECT_EQ(value_shift(gs, t, t.models.front(), ModifiedValue::ObjectiveControl), 3 + 2);  // and Enraged Behemoths'
}

TEST(AR_MassiveImpact, SixDiceOn4PlusAgainstAnEngagedEnemy) {
    const RuleRecord r = parsed("massive_impact");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::EndsChargeMove);
    const RecordPool& p = step<RecordPool>(r.effects.front(), 1);
    EXPECT_EQ(p.dice, 6);
    EXPECT_EQ(p.on, 4);
}

TEST(AR_RampagingMonstrosities, HitReRolls) {
    GameState gs = battle("Crusher Stampede", {carnifex()});
    Unit& c = unit_with(gs, Side::A, "Carnifex");
    EXPECT_FALSE(rerolls(gs, c, RecordRoll::Hit));
    use(gs, "RAMPAGING MONSTROSITIES", {c.id});
    EXPECT_TRUE(rerolls(gs, *gs.find_unit(c.id), RecordRoll::Hit));
}

TEST(AR_SavageRoar, TheAttackersTestThenMinusOneHitAndWoundIfFailed) {
    GameState gs = battle("Crusher Stampede", {carnifex()});
    Unit& c = unit_with(gs, Side::A, "Carnifex");
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    EXPECT_EQ(step<RecordTest>(record_of(gs, "SAVAGE ROAR").effects.front(), 0).units, RecordUnits::Trigger);
    in_force(gs, "SAVAGE ROAR", c.id);
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Close combat weapon", c, kFighting).hit_modifier, -1);
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Close combat weapon", c, kFighting).wound_modifier, 0);
    gs.rule_effects.back().option = 0;  // the test was failed
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Close combat weapon", c, kFighting).wound_modifier, -1);
}

TEST(AR_SwarmGuidedSalvoes, IgnoresCoverAndDetrimentalHitModifiersIgnored) {
    GameState gs = battle("Crusher Stampede", {hive_tyrant()});
    Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    use(gs, "SWARM-GUIDED SALVOES", {t.id});
    const Model& m = gs.find_unit(t.id)->models.front();
    EXPECT_TRUE(weapon_abilities(gs, *gs.find_unit(t.id), m, weapon_of(m, "Heavy venom cannon")).has<ability::IgnoresCover>());
    EXPECT_FALSE(
        weapon_abilities(gs, *gs.find_unit(t.id), m, weapon_of(m, "Monstrous bonesword and lash whip")).has<ability::IgnoresCover>());
}

TEST(AR_UntrammelledFerocity, MovesThroughModelsButTitanicAndTerrainUpTo4Inches) {
    GameState gs = battle("Crusher Stampede", {carnifex()});
    Unit& c = unit_with(gs, Side::A, "Carnifex");
    use(gs, "UNTRAMMELLED FEROCITY", {c.id});
    const Unit& now = *gs.find_unit(c.id);
    const RecordMovePass pass = record_move_pass(gs, now, now.models.front(), MoveType::Normal);
    EXPECT_TRUE(pass.any());
    EXPECT_FALSE(record_move_pass(gs, now, now.models.front(), MoveType::Charge).any());
}

// ==== Subterranean Assault ====

TEST(AR_SynapticStrategy, RapidIngressFor0CPOncePerBattle) {
    const RuleRecord record = parsed("synaptic_strategy");
    const RecordEffect& e = record.effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(e.optional);
}

// Codex on PR 122: Rapid Ingress targets a unit in Strategic Reserves (15.07), so the bearer's unit is found there.
TEST(AR_SynapticStrategy, TheBearersUnitInReservesIsTargetedFor0CP) {
    GameState gs = at(battle("Subterranean Assault",
                             {termagants(), in_reserves(enhanced(hive_tyrant(), "Synaptic Strategy", "Hive Tyrant"), 220),
                              in_reserves(carnifex(), 125)},
                             {legionaries()}, "Synaptic Strategy"),
                      Stage::EndOfMovementPhase, Side::B, 2);
    std::vector<UnitId> reserve;
    for (const Unit& u : gs.reserves) {
        if (u.side == Side::A) reserve.push_back(u.id);
    }
    ASSERT_EQ(reserve.size(), 2u);
    const UnitId tyrant = reserve.at(0);
    const UnitId carnifex_id = reserve.at(1);
    const RuleBlockRef ref{record_index(gs, "Synaptic Strategy"), 0, 0};
    EXPECT_EQ(discount_problem(gs, Side::A, 1, {tyrant}, ref, Stratagem::RapidIngress), std::nullopt);
    EXPECT_EQ(discounted_cost(gs, 1, ref), 0);
    const std::vector<RuleBlockRef> offered = stratagem_discounts(gs, Side::A, 1, {tyrant}, Stratagem::RapidIngress);
    EXPECT_NE(std::find(offered.begin(), offered.end(), ref), offered.end());
    // Another unit in reserves, and another stratagem, are not changed.
    EXPECT_TRUE(has(discount_problem(gs, Side::A, 1, {carnifex_id}, ref, Stratagem::RapidIngress).value_or(""), "its unit"));
    EXPECT_TRUE(discount_problem(gs, Side::A, 1, {tyrant}, ref, Stratagem::CommandReroll).has_value());
}

TEST(AR_TremorSenses, UpToThreeTyranidsUnitsRedeployedOrIntoReserves) {
    const RuleRecord record = parsed("tremor_senses");
    const RecordRedeploy& r = step<RecordRedeploy>(record.effects.front(), 0);
    EXPECT_EQ(r.up_to, 3);
    EXPECT_TRUE(r.reserves);
}

TEST(AR_TrygonPrime, SynapseAndPlusOneMeleeSAndWS) {
    Json t = enhanced(trygon(), "Trygon Prime", "Trygon");
    GameState gs = battle("Subterranean Assault", {t}, {legionaries()}, "Trygon Prime");
    Unit& u = unit_with(gs, Side::A, "Trygon");
    EXPECT_TRUE(model_has_keyword(u, u.models.front(), "Synapse"));
    EXPECT_EQ(value_shift(gs, u, u.models.front(), ModifiedValue::Strength, WeaponKind::Melee), 1);
    const AttackProfile with_prime = attack_profile(gs, u.models.front(), "Trygon scything talons",
                                                    unit_with(gs, Side::B, "Aspiring Champion"), kFighting);
    GameState plain = battle("Subterranean Assault", {trygon()});
    const AttackProfile without = attack_profile(plain, unit_with(plain, Side::A, "Trygon").models.front(),
                                                 "Trygon scything talons", unit_with(plain, Side::B, "Aspiring Champion"),
                                                 kFighting);
    EXPECT_EQ(*with_prime.skill, *without.skill - 1);
}

TEST(AR_VanguardIntellect, DeepStrikeFromTheFirstBattleRound) {
    const RuleRecord record = parsed("vanguard_intellect");
    const RecordSetUpPermission& p = block<RecordSetUpPermission>(record.effects.front());
    EXPECT_TRUE(p.deep_strike);
    EXPECT_EQ(p.from_round, 1);
}

TEST(AR_AdaptiveOptimisation, AMawlocOrTrygonHasSynapseUntilTheNextCommandPhase) {
    GameState gs = at(battle("Subterranean Assault", {trygon(), carnifex(50.0f)}), Stage::CommandAbilities, Side::A);
    Unit& t = unit_with(gs, Side::A, "Trygon");
    EXPECT_NE(use_problem(gs, Side::A, "ADAPTIVE OPTIMISATION", moment(WindowTiming::CommandAbilities),
                          id_of(gs, Side::A, "Carnifex")),
              "");
    EXPECT_FALSE(model_has_keyword(t, t.models.front(), "Synapse"));
    use(gs, "ADAPTIVE OPTIMISATION", {t.id});
    EXPECT_TRUE(model_has_keyword(*gs.find_unit(t.id), gs.find_unit(t.id)->models.front(), "Synapse"));
    // The start of side A's next Command phase ends it, and the keyword with it.
    detail::end_rule_effects(gs, RuleLifetime::UntilYourNextCommandPhase, Side::A);
    EXPECT_FALSE(model_has_keyword(*gs.find_unit(t.id), gs.find_unit(t.id)->models.front(), "Synapse"));
}

TEST(AR_EnfiladingEmergence, SustainedHits1AndIgnoresCoverAfterArriving) {
    GameState gs = battle("Subterranean Assault", {trygon()});
    Unit& t = unit_with(gs, Side::A, "Trygon");
    const StratagemMoment m = moment(WindowTiming::EndOfPhase);
    GameState end = at(gs, Stage::EndOfMovementPhase, Side::A, 2);
    EXPECT_NE(use_problem(end, Side::A, "ENFILADING EMERGENCE", m, t.id), "");  // not set up this turn
    end.find_unit(t.id)->turn_flags.set_up_this_turn = true;
    EXPECT_EQ(use_problem(end, Side::A, "ENFILADING EMERGENCE", m, t.id), "");
    use(gs, "ENFILADING EMERGENCE", {t.id});
    const Model& mm = gs.find_unit(t.id)->models.front();
    const WeaponAbilities w = weapon_abilities(gs, *gs.find_unit(t.id), mm, weapon_of(mm, "Bio-electric pulse"));
    EXPECT_TRUE(w.has<ability::IgnoresCover>());
    EXPECT_TRUE(w.has<ability::SustainedHits>());
}

// ==== Synaptic Nexus ====

TEST(AR_SynapticImperatives, OneImperativeEachBattleRoundForUnitsInSynapseRange) {
    GameState gs = battle("Synaptic Nexus", {hive_tyrant(30.0f), termagants(36.0f), carnifex(10.0f)});
    Unit& g = unit_with(gs, Side::A, "Termagants");
    Unit& c = unit_with(gs, Side::A, "Carnifex");
    row_at(unit_with(gs, Side::A, "Hive Tyrant"), 30.0f, 6.0f);
    row_at(g, 34.0f, 6.0f);
    row_at(c, 2.0f, 6.0f);
    in_force(gs, "Synaptic Imperitives", std::nullopt, 0, 0);  // Synaptic Augmentation
    EXPECT_EQ(model_invuln_save(gs, g, g.models.front()).value, 5);
    EXPECT_FALSE(model_invuln_save(gs, c, c.models.front()).number().has_value());  // beyond Synapse Range
    gs.rule_effects.back().option = 2;  // Goaded to Slaughter
    EXPECT_EQ(value_shift(gs, g, g.models.front(), ModifiedValue::HitRoll, WeaponKind::Melee), 1);
    EXPECT_TRUE(step<RecordChoose>(record_of(gs, "Synaptic Imperitives").effects.front(), 0).once_each);
}

TEST(AR_PowerOfTheHiveMind, PsychicWeaponsPlusOneSAndAP) {
    Json emissary = enhanced(norn_emissary(), "Power of the Hive Mind", "Norn Emissary");
    GameState gs = battle("Synaptic Nexus", {emissary}, {legionaries()}, "Power of the Hive Mind");
    GameState plain = battle("Synaptic Nexus", {norn_emissary()});
    const auto profile = [](GameState& g) {
        return attack_profile(g, unit_with(g, Side::A, "Norn Emissary").models.front(), "Psychic tendril",
                              unit_with(g, Side::B, "Aspiring Champion"), kShooting);
    };
    EXPECT_EQ(profile(gs).strength, profile(plain).strength + 1);
    EXPECT_EQ(profile(gs).armour_penetration, profile(plain).armour_penetration - 1);
}

TEST(AR_SynapticControl, DamageMinusOneAsAnAttackIsAllocatedToTheBearer) {
    Json tyrant = enhanced(hive_tyrant(), "Synaptic Control", "Hive Tyrant");
    GameState gs = battle("Synaptic Nexus", {tyrant}, {legionaries()}, "Synaptic Control");
    const Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    EXPECT_EQ(record_allocated_damage(gs, t, t.models.front().id, 3), 2);
    EXPECT_EQ(record_allocated_damage(gs, t, t.models.front().id, 1), 1);  // 02.02.01: never below 1
}

TEST(AR_TheDirgeheartOfKharis, EnemyUnitsWithin9WorsenLeadership) {
    Json tyrant = enhanced(hive_tyrant(30.0f), "The Dirgeheart of Kharis (Aura)", "Hive Tyrant");
    GameState gs = battle("Synaptic Nexus", {tyrant}, {legionaries(30.0f)}, "The Dirgeheart of Kharis (Aura)");
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(unit_with(gs, Side::A, "Hive Tyrant"), 30.0f, 20.0f);
    row_at(l, 30.0f, 26.0f, 1);
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::Leadership), 1);  // a worse Ld is higher
    row_at(l, 30.0f, 34.0f, 1);
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::Leadership), 0);
}

TEST(AR_OverrideInstincts, ShootAndChargeAfterFallingBack) {
    GameState gs = battle("Synaptic Nexus", {termagants()});
    Unit& g = unit_with(gs, Side::A, "Termagants");
    in_force(gs, "OVERRIDE INSTINCTS", g.id);
    EXPECT_TRUE(record_eligible_after(gs, g, false, MoveType::FallBack));
    EXPECT_TRUE(record_eligible_after(gs, g, true, MoveType::FallBack));
    EXPECT_EQ(record_of(gs, "OVERRIDE INSTINCTS").stratagem->when.moves, std::vector<MoveType>{MoveType::FallBack});
}

TEST(AR_ReinforcedHiveNode, APWorsenedUntilTheAttacksAreResolved) {
    GameState gs = battle("Synaptic Nexus", {hive_tyrant()});
    Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    const Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    const int ap = attack_profile(gs, l.models.front(), "Boltgun", t, kShooting).armour_penetration;
    in_force(gs, "REINFORCED HIVE NODE", t.id);
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Boltgun", t, kShooting).armour_penetration, std::min(0, ap + 1));
    EXPECT_EQ(record_of(gs, "REINFORCED HIVE NODE").effects.front().lifetime, RuleLifetime::Attacks);
}

TEST(AR_SynapticChannelling, ASynapseUnitsRangeIs9InchesForTheTurn) {
    GameState gs = battle("Synaptic Nexus", {hive_tyrant(30.0f), termagants(40.0f)});
    Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    Unit& g = unit_with(gs, Side::A, "Termagants");
    row_at(t, 30.0f, 6.0f);
    row_at(g, 30.0f, 14.5f, 1);  // about 8" away
    EXPECT_FALSE(in_rule_aura(gs, Side::A, "Synapse", g));
    in_force(gs, "SYNAPTIC CHANNELLING", t.id);
    EXPECT_TRUE(in_rule_aura(gs, Side::A, "Synapse", g));
}

TEST(AR_TheSmotheringShadow, SixDiceOn3PlusOnTheUnitThatFailed) {
    const RuleRecord r = parsed("the_smothering_shadow");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::TestTaken);
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 12);
    const RecordPool& p = step<RecordPool>(r.effects.front(), 0);
    EXPECT_EQ(p.dice, 6);
    EXPECT_EQ(p.on, 3);
    EXPECT_EQ(p.units, RecordUnits::Trigger);
}

// ==== Talons of the Norn Queen ====

TEST(AR_HigherImperatives, TheNornsListedAbilityIsTheirDatasheets) {
    EXPECT_EQ(block<RecordHandWritten>(parsed("higher_imperatives").effects.front()).name, kRuleListed);
    EXPECT_TRUE(inert_hand_written(kRuleListed));
}

TEST(AR_DestabilisingPredation, RangedAttacksHaveAntiCharacter2) {
    Json emissary = enhanced(norn_emissary(), "Destabilising Predation", "Norn Emissary");
    GameState gs = battle("Talons of the Norn Queen", {emissary}, {legionaries()}, "Destabilising Predation");
    const Unit& e = unit_with(gs, Side::A, "Norn Emissary");
    const Model& m = e.models.front();
    EXPECT_TRUE(weapon_abilities(gs, e, m, weapon_of(m, "Psychic tendril")).has<ability::Anti>());
    EXPECT_FALSE(weapon_abilities(gs, e, m, weapon_of(m, "Monstrous rending claws")).has<ability::Anti>());
}

TEST(AR_Synaptoprescience, AFourPlusInvulnerableSave) {
    Json norn = enhanced(norn_assimilator(), "Synaptoprescience", "Norn Assimilator");
    GameState gs = battle("Talons of the Norn Queen", {norn}, {legionaries()}, "Synaptoprescience");
    const Unit& n = unit_with(gs, Side::A, "Norn Assimilator");
    EXPECT_EQ(model_invuln_save(gs, n, n.models.front()).value, 4);
}

TEST(AR_LesserPrey, MeleePlusTwoS) {
    GameState gs = battle("Talons of the Norn Queen", {norn_assimilator()});
    Unit& n = unit_with(gs, Side::A, "Norn Assimilator");
    in_force(gs, "LESSER PREY", n.id);
    EXPECT_EQ(value_shift(gs, n, n.models.front(), ModifiedValue::Strength, WeaponKind::Melee), 2);
    EXPECT_EQ(value_shift(gs, n, n.models.front(), ModifiedValue::Strength, WeaponKind::Ranged), 0);
}

TEST(AR_TanglestrikeRounds, AUnitHitIsTetheredMinus2M) {
    GameState gs = battle("Talons of the Norn Queen", {norn_assimilator()});
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    ActiveRuleEffect x;
    x.record = record_index(gs, "TANGLESTRIKE ROUNDS");
    x.side = Side::A;
    x.unit = id_of(gs, Side::A, "Norn Assimilator");
    x.selected = {l.id};
    gs.rule_effects.push_back(x);
    EXPECT_EQ(value_shift(gs, l, l.models.front(), ModifiedValue::Move), -2);
    EXPECT_EQ(record_of(gs, "TANGLESTRIKE ROUNDS").effects.front().lifetime, RuleLifetime::UntilYourNextCommandPhase);
}

// ==== Unending Swarm ====

TEST(AR_InsurmountableOdds, EndlessMultitudeUnitsSurgeD6WhenAModelIsDestroyed) {
    GameState gs = battle("Unending Swarm", {termagants(), carnifex()});
    const std::vector<RecordSurgeRule> s = record_surges(gs, unit_with(gs, Side::A, "Termagants"));
    ASSERT_EQ(s.size(), 1u);
    EXPECT_TRUE(record_surges(gs, unit_with(gs, Side::A, "Carnifex")).empty());
}

TEST(AR_AdrenalisedOnslaught, PileInAndConsolidationPlus3) {
    Json tyrant = enhanced(hive_tyrant(), "Adrenalised Onslaught", "Hive Tyrant");
    GameState gs = battle("Unending Swarm", {tyrant}, {legionaries()}, "Adrenalised Onslaught");
    const Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    const FightMoveDistance pile = record_fight_move_distance(gs, t, MoveType::PileIn);
    EXPECT_EQ(pile.add_in, 3);
}

TEST(AR_NaturalisedCamoflage, UpToThreeEndlessMultitudeUnitsInCoverForTheFirstBattleRound) {
    const RuleRecord record = parsed("naturalised_camoflage");
    const RecordEffect& e = record.effects.front();
    EXPECT_EQ(e.trigger->round, 1);
    EXPECT_EQ(step<RecordSelect>(e, 0).count, 3);
    EXPECT_TRUE(step<RecordSelect>(e, 0).up_to);
    EXPECT_TRUE(std::holds_alternative<RecordCover>(e.blocks.front()));
    GameState gs = battle("Unending Swarm", {termagants(), enhanced(hive_tyrant(), "Naturalised Camoflage", "Hive Tyrant")},
                          {legionaries()}, "Naturalised Camoflage");
    Unit& g = unit_with(gs, Side::A, "Termagants");
    EXPECT_FALSE(record_cover(gs, g));
    ActiveRuleEffect x;
    x.record = record_index(gs, "Naturalised Camoflage");
    x.side = Side::A;
    x.selected = {g.id};
    gs.rule_effects.push_back(x);
    EXPECT_TRUE(record_cover(gs, g));
}

TEST(AR_PiercingTalons, APImprovedOnACriticalWound) {
    const RuleRecord record = parsed("piercing_talons");
    const RecordModify& m = block<RecordModify>(record.effects.front());
    EXPECT_TRUE(m.attacks.critical_wound);
    EXPECT_EQ(m.value, ModifiedValue::ArmourPenetration);
}

TEST(AR_RelentlessHunger, PlusTwoInchesM) {
    Json tyrant = enhanced(hive_tyrant(), "Relentless Hunger", "Hive Tyrant");
    GameState gs = battle("Unending Swarm", {tyrant}, {legionaries()}, "Relentless Hunger");
    Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    EXPECT_EQ(value_shift(gs, t, t.models.front(), ModifiedValue::Move), 2);
}

TEST(AR_BoundingAdvance, NoAdvanceRollPlus6Instead) {
    GameState gs = battle("Unending Swarm", {termagants()});
    Unit& g = unit_with(gs, Side::A, "Termagants");
    EXPECT_FALSE(record_advance_instead(gs, g).has_value());
    in_force(gs, "BOUNDING ADVANCE", g.id);
    ASSERT_TRUE(record_advance_instead(gs, g).has_value());
    EXPECT_EQ(record_advance_instead(gs, g)->inches, 6);
}

TEST(AR_SwarmingMasses, SustainedHits1AndCriticalHitsOn5WithFifteenModels) {
    Json big = tyr("termagants", {{"Termagants", 15, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f);
    GameState gs = battle("Unending Swarm", {big});
    Unit& g = unit_with(gs, Side::A, "Termagants");
    in_force(gs, "SWARMING MASSES", g.id, 0);
    in_force(gs, "SWARMING MASSES", g.id, 1);
    const Unit& t = unit_with(gs, Side::B, "Aspiring Champion");
    EXPECT_EQ(attack_profile(gs, g.models.front(), "Fleshborer", t, kShooting).critical_hit_on, 5);
    while (g.models.size() > 14) g.models.pop_back();
    EXPECT_EQ(attack_profile(gs, g.models.front(), "Fleshborer", t, kShooting).critical_hit_on, 6);
}

TEST(AR_TeemingMasses, AttacksAtTheUnitMinusOneHit) {
    GameState gs = battle("Unending Swarm", {termagants()});
    Unit& g = unit_with(gs, Side::A, "Termagants");
    const Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    in_force(gs, "TEEMING MASSES", g.id);
    EXPECT_EQ(attack_profile(gs, l.models.front(), "Boltgun", g, kShooting).hit_modifier, -1);
}

// ==== Vanguard Onslaught ====

TEST(AR_QuestingTendrils, ChargeAfterFallingBackAndVanguardInvadersAfterAdvancing) {
    GameState gs = battle("Vanguard Onslaught", {termagants(), genestealers()});
    const Unit& g = unit_with(gs, Side::A, "Termagants");
    const Unit& s = unit_with(gs, Side::A, "Genestealer");
    EXPECT_TRUE(record_eligible_after(gs, g, true, MoveType::FallBack));
    EXPECT_FALSE(record_eligible_after(gs, g, true, MoveType::Advance));
    EXPECT_TRUE(record_eligible_after(gs, s, true, MoveType::Advance));
    EXPECT_FALSE(record_eligible_after(gs, s, false, MoveType::FallBack));  // shooting: not
}

TEST(AR_Chameleonic, TheBearersUnitHasStealth) {
    Json s = enhanced(genestealers(), "Chameleonic", "Genestealer");
    GameState gs = battle("Vanguard Onslaught", {s}, {legionaries()}, "Chameleonic");
    EXPECT_TRUE(has_stealth(gs, unit_with(gs, Side::A, "Genestealer")));
}

TEST(AR_Neuronode, UpToThreeVanguardInvadersRedeployed) {
    const RuleRecord record = parsed("neuronode");
    const RecordRedeploy& r = step<RecordRedeploy>(record.effects.front(), 0);
    EXPECT_EQ(r.up_to, 3);
    EXPECT_EQ(r.units.keywords, std::vector<std::string>{"VANGUARD INVADER"});
}

TEST(AR_Stalker, PlusOneHitAndWoundAgainstTheSelectedUnit) {
    Json s = enhanced(genestealers(), "Stalker", "Genestealer");
    GameState gs = battle("Vanguard Onslaught", {s}, {legionaries(), chaos_lord()}, "Stalker");
    Unit& g = unit_with(gs, Side::A, "Genestealer");
    const Unit& prey = unit_with(gs, Side::B, "Chaos Lord");
    ActiveRuleEffect x;
    x.record = record_index(gs, "Stalker");
    x.side = Side::A;
    x.unit = g.id;
    x.selected = {prey.id};
    x.name = "stalked";
    gs.rule_effects.push_back(x);
    const Model& bearer = g.models.front();
    EXPECT_EQ(attack_profile(gs, bearer, "Genestealers claws and talons", prey, kFighting).hit_modifier, 1);
    EXPECT_EQ(attack_profile(gs, bearer, "Genestealers claws and talons", prey, kFighting).wound_modifier, 1);
    EXPECT_EQ(attack_profile(gs, bearer, "Genestealers claws and talons", unit_with(gs, Side::B, "Aspiring Champion"),
                             kFighting)
                  .hit_modifier,
              0);
    EXPECT_EQ(attack_profile(gs, g.models.at(1), "Genestealers claws and talons", prey, kFighting).hit_modifier, 0);
}

TEST(AR_AssassinBeasts, MeleePrecision) {
    GameState gs = battle("Vanguard Onslaught", {genestealers()});
    Unit& g = unit_with(gs, Side::A, "Genestealer");
    use(gs, "ASSASSIN BEASTS", {g.id});
    const Model& m = gs.find_unit(g.id)->models.front();
    EXPECT_TRUE(weapon_abilities(gs, *gs.find_unit(g.id), m, weapon_of(m, "Genestealers claws and talons"))
                    .has<ability::Precision>());
}

TEST(AR_HypersensoryScillia, TwoVanguardInvadersOrOneTyranidsInfantryMakeANormalMove) {
    const RuleRecord r = parsed("hypersensory_scillia");
    EXPECT_EQ(r.stratagem->cp, 2);
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 8);
    EXPECT_TRUE(r.stratagem->target.unengaged);
    EXPECT_EQ(step<RecordMoveStep>(r.effects.front(), 0).up_to, DiceExpr::fixed(6));
}

TEST(AR_InvisibleHunter, IntoReservesMoreThan3InchesAway) {
    GameState gs = at(battle("Vanguard Onslaught", {genestealers(), lictor(30.0f), carnifex(50.0f)}),
                      Stage::EndOfFightPhase, Side::B);
    const StratagemMoment m = moment(WindowTiming::EndOfPhase);
    const UnitId s = id_of(gs, Side::A, "Genestealer");
    const UnitId l = id_of(gs, Side::A, "Lictor");
    EXPECT_EQ(use_problem(gs, Side::A, "INVISIBLE HUNTER", m, {s, l}), "");
    EXPECT_NE(use_problem(gs, Side::A, "INVISIBLE HUNTER", m, id_of(gs, Side::A, "Carnifex")), "");  // not INFANTRY
}

TEST(AR_SurpriseAssault, BattleShockThenPlusOneHitAndWoundIfFailed) {
    GameState gs = battle("Vanguard Onslaught", {genestealers()});
    Unit& g = unit_with(gs, Side::A, "Genestealer");
    const Unit& t = unit_with(gs, Side::B, "Aspiring Champion");
    ActiveRuleEffect x;
    x.record = record_index(gs, "SURPRISE ASSAULT");
    x.side = Side::A;
    x.unit = g.id;
    x.selected = {t.id};
    x.name = "surprised";
    gs.rule_effects.push_back(x);
    EXPECT_EQ(attack_profile(gs, g.models.front(), "Genestealers claws and talons", t, kFighting).hit_modifier, 1);
    EXPECT_EQ(attack_profile(gs, g.models.front(), "Genestealers claws and talons", t, kFighting).wound_modifier, 0);
    gs.rule_effects.back().option = 0;
    EXPECT_EQ(attack_profile(gs, g.models.front(), "Genestealers claws and talons", t, kFighting).wound_modifier, 1);
}

TEST(AR_UnseenLurkers, OnlyTargetableWithin18Inches) {
    const RuleRecord record = parsed("unseen_lurkers");
    const RecordTargetableWithin& t = block<RecordTargetableWithin>(record.effects.front());
    EXPECT_EQ(t.in, 18);
    EXPECT_EQ(t.lone_operative_in, 6);
}

// ==== Warrior Bioform Onslaught ====

TEST(AR_ElevatedMight, MeleeWoundReRollsAndPlusOneAP) {
    const RuleRecord r = parsed("elevated_might");
    EXPECT_TRUE(r.effects.at(0).optional);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).roll, RecordRoll::Wound);
    EXPECT_EQ(block<RecordModify>(r.effects.at(1)).value, ModifiedValue::ArmourPenetration);
}

TEST(AR_OcularAdaptation, MeleePlusOneHit) {
    Json tyrant = enhanced(hive_tyrant(), "Ocular Adaptation", "Hive Tyrant");
    GameState gs = battle("Warrior Bioform Onslaught", {tyrant}, {legionaries()}, "Ocular Adaptation");
    Unit& t = unit_with(gs, Side::A, "Hive Tyrant");
    EXPECT_EQ(value_shift(gs, t, t.models.front(), ModifiedValue::HitRoll, WeaponKind::Melee), 1);
}

TEST(AR_AlienPhysiology, WoundMinusOneWhenSIsGreaterThanT) {
    GameState gs = battle("Warrior Bioform Onslaught", {warriors()});
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, id_of(gs, Side::B, "Aspiring Champion"));
    const RecordModify& mod = block<RecordModify>(record_of(gs, "ALIEN PHYSIOLOGY").effects.front());
    EXPECT_TRUE(mod.attacks.s_greater_than_t);
    EXPECT_TRUE(mod.attacks.against);
    (void)m;
}

TEST(AR_ParasiticPayload, RangedIgnoresCover) {
    GameState gs = battle("Warrior Bioform Onslaught", {warriors()});
    Unit& w = unit_with(gs, Side::A, "Tyranid Warrior");
    use(gs, "PARASITIC PAYLOAD", {w.id});
    const Model& m = gs.find_unit(w.id)->models.front();
    EXPECT_TRUE(weapon_abilities(gs, *gs.find_unit(w.id), m, weapon_of(m, "Devourer")).has<ability::IgnoresCover>());
}

TEST(AR_SynapticMicronodes, SecuresTheObjective) {
    const RuleRecord r = parsed("synaptic_micronodes");
    EXPECT_EQ(r.stratagem->target.units.objective, RecordObjectiveRange::Controlled);
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(r.effects.front().steps.front()));
}

// ==== D171_Replay: tests/replays/m165_swarming_masses.json (army rules on, Unending Swarm) ====

namespace {

std::filesystem::path m165_path() { return repo_root() / "tests/replays/m165_swarming_masses.json"; }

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

// Unending Swarm with the stock Tyranid list's records: fifteen Termagants 12" from five Legionaries, seed 165.
GameState m165_initial() {
    Json gants = tyr("termagants", {{"Termagants", 15, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f);
    // M168 (D-174, Codex on PR 125): without M168's records, as the file recorded the game.
    GameState gs = build(without_records(battle_json("Unending Swarm", {gants}), later_rule_names()));
    row_at(unit_with(gs, Side::A, "Termagants"), 20, 14, -1);
    row_at(unit_with(gs, Side::B, "Aspiring Champion"), 20, 26, +1);
    gs.dice.seed = 165;
    return gs;
}

// The Termagants shoot their fleshborers at the Legionaries, with Swarming Masses (an ENDLESS MULTITUDE unit's:
// [SUSTAINED HITS 1], and critical hits on 5+ with fifteen models) used just after they are selected to shoot; every
// other answer neutral (every roll made, every other window declined, every unit stationary). It stops at the Charge
// phase.
Match m165_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId gants = unit_with(copy, Side::A, "Termagants").id;
    const UnitId legion = unit_with(copy, Side::B, "Aspiring Champion").id;
    bool masses = false;
    bool shot = false;
    for (int guard = 0; guard < 800 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (phase_of(gs.flow.stage) == Phase::Charge) break;
        GameAction a = neutral(gs);
        if (!masses && window_pending(gs) && window_info(gs)->timing == WindowTiming::AfterSelectedToShoot &&
            gs.pending->side == Side::A) {
            a = action::UseStratagem{stratagem_named(gs, Side::A, "SWARMING MASSES"), gants, std::nullopt};
            masses = true;
        } else if (!shot && std::holds_alternative<decision::Shoot>(gs.pending->kind) && gs.pending->side == Side::A) {
            a = fire(gs, gants, "Fleshborer", legion);
            shot = true;
        }
        const ValidationResult v = match.submit(wh40k::test::decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(masses);
    EXPECT_TRUE(shot);
    return match;
}

}  // namespace

TEST(D171_Replay, TheM165ReplayPlaysSwarmingMasses) {
    const Replay saved = load_replay(m165_path());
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
    const Match match = m165_match(m165_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m165_swarming_masses.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D171_Replay.DISABLED_RegenerateM165Replay
TEST(D171_Replay, DISABLED_RegenerateM165Replay) {
    const Match match = m165_match(m165_initial());
    Replay replay = match.to_replay(
        "M165 (D-171): a battle with army rules on and the Unending Swarm detachment: fifteen Termagants against five "
        "Legionaries, seed 165. Swarming Masses just after the Termagants are selected to shoot ([SUSTAINED HITS 1], and "
        "critical hits on 5+ with fifteen models), then their fleshborers at the Legionaries; every other answer neutral; "
        "it stops at the Charge phase.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m165_path());
}
