// M177 (D-193): the chapters' detachments, part 2: Ultramarines (Blade of Ultramar), Imperial Fists (Ceramite Sentinels),
// Iron Hands (Medusa's Wrath), Raven Guard (Shadowmark Talon), Salamanders (Forgefather's Seekers), White Scars
// (Spearpoint Task Force) and Deathwatch (Black Spear Task Force): 66 records in data/rules/imperium_{ultramarines,
// imperial_fists,iron_hands,raven_guard,salamanders,white_scars,deathwatch}/ (Thief of Secrets, D-191's, among them).
// Adept of the Omnissiah waits for M181 (a rule heard when another friendly unit within 6" is targeted, lasting until the
// attacking unit has attacked). The record forms they needed (D-193): a unit that was eligible to fight this phase (F1),
// a cost change of named faction stratagems whatever their target (F2) and a stratagem's core ability granted under a
// "while" of keywords alone (F3).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::add_test_record;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::csm_strike_force;
using wh40k::test::in;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::row_below;
using wh40k::test::small_battle;
using wh40k::test::stock_factions;
using wh40k::test::stock_resolver;
using wh40k::test::test_record;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::weapon_of;
using Json = nlohmann::json;

namespace {

// ---- the factions: every catalogue's ----

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) out.all.push_back(catalogue_faction(root, e));
        return out;
    }();
    return f;
}

const Catalogue& catalogue(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f->loaded.data;
}

// A Strike Force roster of `detachment` in the chapter's catalogue `id`: a Chaplain (the Warlord), with `enhancement`
// when given, so the inventory lists the detachment's rule, its stratagems and that enhancement.
ArmyList chapter_list(const std::string& id, const std::string& detachment, const std::string& enhancement = {}) {
    const Catalogue& c = catalogue(id);
    const CatalogueDatasheet* d = find_offered(c, "Chaplain");
    if (d == nullptr || !d->path) throw DataError("no Chaplain in " + id);
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(*d->path), *d->path);
    if (!chaplain) throw DataError("no default Chaplain (" + *d->path + ")");
    ArmyList l{"M177", id, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    if (!enhancement.empty()) l.units[0].enhancement = ArmyEnhancement{enhancement, detachment, std::string("Chaplain")};
    return l;
}

const std::string kUM = "imperium_ultramarines";
const std::string kIF = "imperium_imperial_fists";
const std::string kIH = "imperium_iron_hands";
const std::string kRG = "imperium_raven_guard";
const std::string kSA = "imperium_salamanders";
const std::string kWS = "imperium_white_scars";
const std::string kDW = "imperium_deathwatch";

// ---- the units ----

Json sm(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json("imperium_space_marines/" + file + ".json", models, x);
}
Json chaplain(float x = 50.0f) { return sm("chaplain", {{"Chaplain", 1, {"Absolvor bolt pistol", "Crozius arcanum"}}}, x); }
Json intercessors(float x = 10.0f) {
    return sm("intercessor_squad", {{"Intercessor Sergeant", 1, {"Bolt pistol", "Bolt Rifle", "Knives and Fists"}},
                                    {"Intercessor", 4, {"Knives and Fists", "Bolt pistol", "Bolt Rifle"}}},
              x);
}
Json redemptor(float x = 30.0f) {
    return sm("redemptor_dreadnought",
              {{"Redemptor Dreadnought", 1, {"Redemptor Fist", "Heavy Onslaught Gatling Cannon", "Heavy Flamer"}}}, x);
}
Json outriders(float x = 40.0f) {
    return sm("outrider_squad", {{"Outrider Sergeant", 1, {"Twin bolt rifle", "Chainsword", "Heavy Bolt Pistol"}},
                                 {"Outrider", 2, {"Chainsword", "Heavy Bolt Pistol", "Twin bolt rifle"}}},
              x);
}
Json kill_team(float x = 20.0f) {
    return sm("deathwatch_veterans", {{"Veteran w/ boltgun and power weapon", 5, {"Boltgun", "Power weapon"}}}, x);
}
Json infernus(float x = 20.0f) {
    return sm("infernus_squad", {{"Infernus Sergeant", 1, {"Pyreblaster", "Bolt pistol", "Ceramite Fists"}},
                                 {"Infernus Marines", 4, {"Pyreblaster", "Ceramite Fists"}}},
              x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}
Json bearing(Json unit, const std::string& name, const std::string& model) {
    unit["enhancement"] = Json{{"name", name}, {"model", model}};
    return unit;
}

// Side A the chapter's army (the detachment's, and the enhancement's when given), side B the stock Tyranids; with
// `doctrines`, D-180's test definitions of the three Combat Doctrines (M178 writes the army rule that defines them).
GameState chapter_battle(const std::string& id, const std::string& detachment, const std::vector<Json>& a,
                         const std::vector<Json>& b = {termagants()}, const std::string& enhancement = {},
                         bool doctrines = false) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    add_army_rules(scenario, chapter_list(id, detachment, enhancement), tyranids_strike_force(), factions().all,
                   factions().resolve);
    if (doctrines) add_test_record(scenario, Side::A, "d180_doctrines", {});
    return build(scenario);
}

// ---- the records ----

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// A record of the milestone, by "<catalogue>/<file>" under data/rules/imperium_<catalogue>/.
Json record_json(const std::string& path) {
    return read_json_file(repo_root() / "data/rules" / ("imperium_" + path + ".json"));
}
RuleRecord parsed(const std::string& path) { return parse_rule_record(record_json(path), path); }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

std::string use_problem(const GameState& gs, Side side, const std::string& name, const StratagemMoment& m, UnitId target) {
    return faction_stratagem_problem(gs, side, stratagem_named(gs, side, name), m, {target}, std::nullopt).value_or("");
}

bool use(GameState& gs, const std::string& name, const std::vector<UnitId>& targets, Side side = Side::A) {
    detail::Events events;
    return detail::start_faction_stratagem(gs, side, stratagem_named(gs, side, name), targets, std::nullopt, events);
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

void settle(GameState& gs) {
    detail::Events events;
    for (int guard = 0; guard < 40 && detail::triggered_rules_pending(gs); ++guard) {
        ASSERT_FALSE(detail::triggered_rule_decision(gs).has_value());
        detail::triggered_rule_progress(gs, events);
    }
}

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

// D-180's test doctrine `name` active for `unit` (an entry of its definition: assault 0, devastator 1, tactical 2).
void doctrine_on(GameState& gs, UnitId unit, const std::string& name) {
    const std::uint32_t effect = name == "assault" ? 0 : name == "devastator" ? 1 : 2;
    in_force(gs, "d180_doctrines", unit, effect);
}

// The fixed shift `name`'s record makes to `v` of `m` (its adds less its subtracts).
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

bool rerolls(const GameState& gs, const Unit& unit, RecordRoll roll) { return !record_roll_rules(gs, unit, nullptr, roll).empty(); }

template <class T>
bool grants(const GameState& gs, const Unit& u, const Model& m, const std::string& weapon) {
    return weapon_abilities(gs, u, m, weapon_of(m, weapon)).has<T>();
}

bool deep_strike_granted(const Unit& u) {
    return std::all_of(u.models.begin(), u.models.end(), [](const Model& m) {
        return std::any_of(m.granted.begin(), m.granted.end(), [](const GrantedRule& g) {
            return g.ability && g.ability->ability && std::holds_alternative<unit_ability::DeepStrike>(*g.ability->ability);
        });
    });
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

UnitId id_of(GameState& gs, Side side, const std::string& type) { return unit_with(gs, side, type).id; }

const Json& first_block(const Json& record, std::size_t effect = 0) { return record.at("effects").at(effect).at("do").at(0); }

// The 66 records of M177, by "<catalogue>/<file>".
const std::vector<std::string>& m177_files() {
    static const std::vector<std::string> files{
        "deathwatch/mission_tactics_black_spear", "deathwatch/osseus_key", "deathwatch/the_tome_of_ectoclades",
        "deathwatch/kraken_rounds_black_spear", "deathwatch/site_to_site_teleportation", "deathwatch/thief_of_secrets",
        "imperial_fists/adaptive_defence", "imperial_fists/castellum_omnivox", "imperial_fists/defensive_mastery",
        "imperial_fists/honour_indefatigable", "imperial_fists/spy_skull_datalink", "imperial_fists/augmented_targeting",
        "imperial_fists/establish_supremacy", "imperial_fists/evasive_repositioning", "imperial_fists/priority_strike",
        "imperial_fists/stand_to_the_end", "iron_hands/new_rule_medusas_wrath", "iron_hands/master_of_the_machine_war",
        "iron_hands/target_augury_web", "iron_hands/the_flesh_is_weak", "iron_hands/ancient_fury",
        "iron_hands/methodical_brutality", "iron_hands/power_of_the_machine_spirit", "iron_hands/spirits_of_iron",
        "iron_hands/unbowed_conviction", "iron_hands/vengeful_animus", "raven_guard/masters_of_shadow",
        "raven_guard/blackwing_shroud", "raven_guard/coronal_susurrant", "raven_guard/hunters_instincts",
        "raven_guard/umbral_raptor", "raven_guard/feint_and_thrust", "raven_guard/into_darkness",
        "raven_guard/lay_low_the_tyrants", "raven_guard/murderous_fusillade", "raven_guard/raptorial_vigilance",
        "raven_guard/suppressed_weapons", "salamanders/vulkans_quest", "salamanders/adamantine_mantle",
        "salamanders/forged_in_battle", "salamanders/immolator", "salamanders/war_tempered_artifice",
        "salamanders/blazing_earth", "salamanders/burning_vengeance", "salamanders/crucible_of_battle",
        "salamanders/forged_in_fire", "salamanders/immolation_protocols", "salamanders/wrath_and_ruin",
        "ultramarines/mastered_doctrines", "ultramarines/armour_of_antoninus", "ultramarines/oath_of_macragge",
        "ultramarines/student_of_the_codex", "ultramarines/veteran_of_behemoth", "ultramarines/practical_tactics",
        "ultramarines/tactical_foresight", "white_scars/storm_swift_onslaught", "white_scars/chogorian_huntmaster",
        "white_scars/hunters_eye", "white_scars/spearpoint_paragon", "white_scars/stormseers_wisdom",
        "white_scars/evasive_manoeuvers", "white_scars/flawless_riders", "white_scars/hunters_instincts",
        "white_scars/mobile_lethality", "white_scars/spear_thrust_and_sabre_swing", "white_scars/withdraw_and_regroup"};
    return files;
}

// The text that waits for M181.
bool waits(const std::string& name) { return name == "Adept of the Omnissiah"; }

}  // namespace

// ==== The survey: every M177 row is applied but Adept of the Omnissiah (M181) ====

TEST(D193_Survey, EveryM177RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch43_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::set<std::string> catalogues;
    for (const Json& c : survey.at("catalogues")) catalogues.insert(c.get<std::string>());
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (catalogues.count(entry.at("catalogue").get<std::string>()) == 0) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
        }
    }
    int rows = 0;
    int applied = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M177") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        ASSERT_NE(it, status.end());
        for (const std::string& s : it->second) EXPECT_EQ(s, waits(name) ? "not_applied" : "record");
        if (!waits(name)) ++applied;
    }
    EXPECT_EQ(rows, 66);
    EXPECT_EQ(applied, 65);
    // Thief of Secrets (D-191 left it to M177): no row of its own (its text is empty, the hash of Imperium's Sword's
    // row), a record in the Deathwatch catalogue.
    int thief = 0;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != "data/catalogues/imperium_deathwatch.json") continue;
        for (const Json& r : entry.at("rules")) {
            if (r.at("key").value("name", std::string()) != "Thief of Secrets") continue;
            ++thief;
            EXPECT_EQ(r.at("status"), "record");
        }
    }
    EXPECT_EQ(thief, 1);
}

TEST(D193_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m177_files().size(), 66u);
    for (const std::string& file : m177_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

TEST(D193_Survey, EveryKeyHasOneRecord) {
    std::set<std::string> keys;
    for (const std::string& file : m177_files()) {
        const RuleRecord r = parsed(file);
        EXPECT_TRUE(keys.insert(r.key.id).second) << file << ": a key has one record";
    }
}

// Each detachment's rules, enhancements and stratagems are records in a battle of its chapter (attached when it is built).
TEST(D193_Survey, EveryDetachmentsRulesAreInPlayInABattleOfItsChapter) {
    const std::vector<std::pair<std::string, std::string>> detachments{
        {kUM, "Blade of Ultramar"},     {kIF, "Ceramite Sentinels"},    {kIH, "Medusa's Wrath"},
        {kRG, "Shadowmark Talon"},      {kSA, "Forgefather's Seekers"}, {kWS, "Spearpoint Task Force"},
        {kDW, "Black Spear Task Force"}};
    for (const auto& [id, detachment] : detachments) {
        SCOPED_TRACE(detachment);
        const GameState gs = chapter_battle(id, detachment, {chaplain()});
        ASSERT_TRUE(records_in_play(gs));
        int listed = 0;
        int records = 0;
        for (const InventoryRule& r : gs.army_rules->sides[0].rules) {
            if (r.key.kind != RuleKind::DetachmentRule && r.key.kind != RuleKind::Stratagem) continue;
            ++listed;
            if (r.status == RuleStatus::Record) ++records;
        }
        EXPECT_GE(listed, 4) << "its rule and its stratagems";
        EXPECT_EQ(records, listed) << "its rule and its stratagems";
    }
}

// The chapters' restriction ("it cannot include any ADEPTUS ASTARTES units drawn from any other Chapter", AS1): the four
// detachment rules whose text says so; none on Medusa's Wrath, Mastered Doctrines or Masters of Shadow.
TEST(D193_Survey, TheChaptersRestrictionIsOnEveryDetachmentRuleThatSaysSo) {
    const std::vector<std::pair<std::string, std::string>> rules{
        {"deathwatch/mission_tactics_black_spear", "DEATHWATCH"},
        {"imperial_fists/adaptive_defence", "IMPERIAL FISTS"},
        {"salamanders/vulkans_quest", "SALAMANDERS"},
        {"white_scars/storm_swift_onslaught", "WHITE SCARS"}};
    for (const auto& [file, own] : rules) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        ASSERT_TRUE(r.muster.has_value());
        ASSERT_GE(r.muster->cannot_include.size(), 1u);
        const RecordUnitFilter& f = r.muster->cannot_include.front();
        EXPECT_EQ(f.keywords, std::vector<std::string>{"ADEPTUS ASTARTES"});
        EXPECT_EQ(f.any_keywords.size(), 12u);
        EXPECT_EQ(std::count(f.any_keywords.begin(), f.any_keywords.end(), own), 0);
    }
    for (const std::string& file :
         {"iron_hands/new_rule_medusas_wrath", "ultramarines/mastered_doctrines", "raven_guard/masters_of_shadow"}) {
        EXPECT_FALSE(parsed(file).muster.has_value()) << file;
    }
}

// ==== Deathwatch: Black Spear Task Force ====

TEST(AR_MissionTacticsBlackSpear, KillTeamsGainAnAbilityByTheirDoctrineAndNoAgentsDeathwatch) {
    const RuleRecord r = parsed("deathwatch/mission_tactics_black_spear");
    ASSERT_EQ(r.muster->cannot_include.size(), 2u);
    EXPECT_EQ(r.muster->cannot_include.at(1).keywords, (std::vector<std::string>{"AGENTS OF THE IMPERIUM", "DEATHWATCH"}));
    GameState gs = chapter_battle(kDW, "Black Spear Task Force", {kill_team(), intercessors(40)}, {carnifex(25)}, {}, true);
    Unit& k = unit_with(gs, Side::A, "Veteran w/ boltgun and power weapon");
    const Model& m = k.models.front();
    EXPECT_FALSE(grants<ability::SustainedHits>(gs, k, m, "Boltgun"));
    doctrine_on(gs, k.id, "devastator");
    EXPECT_TRUE(grants<ability::SustainedHits>(gs, *gs.find_unit(k.id), m, "Boltgun"));
    gs.rule_effects.clear();
    doctrine_on(gs, k.id, "tactical");
    EXPECT_TRUE(grants<ability::LethalHits>(gs, *gs.find_unit(k.id), m, "Boltgun"));
    Unit& i = unit_with(gs, Side::A, "Intercessor Sergeant");
    doctrine_on(gs, i.id, "tactical");
    EXPECT_FALSE(grants<ability::LethalHits>(gs, *gs.find_unit(i.id), i.models.front(), "Bolt Rifle"));
}

TEST(AR_OsseusKey, EnemyVehiclesWithin6HaveMinusOneA) {
    const Json j = record_json("deathwatch/osseus_key");
    EXPECT_EQ(j.at("effects").at(0).at("when").at("aura").at("range"), 6);
    EXPECT_EQ(first_block(j).at("modify"), Json({{"value", "A"}, {"subtract", 1}}));
}

TEST(AR_TheTomeOfEctoclades, OnceABattleEveryDoctrineIsActiveForTheUnit) {
    const RuleRecord r = parsed("deathwatch/the_tome_of_ectoclades");
    EXPECT_EQ(r.effects.front().limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(first_block(record_json("deathwatch/the_tome_of_ectoclades")).at("doctrine").at("all").get<bool>());
}

TEST(AR_KrakenRoundsBlackSpear, AKillTeamsRangedAttacksHavePlusSixRAndPlusOneS) {
    GameState gs = at(chapter_battle(kDW, "Black Spear Task Force", {kill_team()}, {carnifex(30)}), Stage::Shoot, Side::A);
    const UnitId k = id_of(gs, Side::A, "Veteran w/ boltgun and power weapon");
    // The review (D-193): used at the Shoot step, before the unit is selected to shoot (D-169's Point Blank
    // Destruction), so the +6" reaches target selection (D-189's range, read by 10.03).
    StratagemMoment step;
    step.shoot_step = true;
    EXPECT_EQ(use_problem(gs, Side::A, "KRAKEN ROUNDS", step, k), "");
    EXPECT_NE(use_problem(gs, Side::A, "KRAKEN ROUNDS", moment(WindowTiming::AfterSelectedToShoot, k), k), "");
    const Unit& before = *gs.find_unit(k);
    const Model& vet = before.models.front();
    const float bolt = record_weapon_range_mm(gs, before, vet, weapon_of(vet, "Boltgun"))
                           .value_or(weapon_of(vet, "Boltgun").range_mm.value_or(0.0f));
    EXPECT_FALSE(use(gs, "KRAKEN ROUNDS", {k}));  // no steps queued: its blocks hold from now
    const Unit& u = *gs.find_unit(k);
    const std::optional<float> after = record_weapon_range_mm(gs, u, u.models.front(), weapon_of(u.models.front(), "Boltgun"));
    ASSERT_TRUE(after.has_value());
    EXPECT_NEAR(*after - bolt, in(6.0f), 0.01f);
    EXPECT_EQ(record_shift(gs, u, u.models.front(), ModifiedValue::Strength, "KRAKEN ROUNDS", WeaponKind::Ranged), 1);
    EXPECT_EQ(record_shift(gs, u, u.models.front(), ModifiedValue::Range, "KRAKEN ROUNDS", WeaponKind::Ranged), 6);
    EXPECT_EQ(record_shift(gs, u, u.models.front(), ModifiedValue::Strength, "KRAKEN ROUNDS", WeaponKind::Melee), 0);
}

TEST(AR_SiteToSiteTeleportation, AnInfantryUnitGoesIntoReservesAndAKillTeamHasDeepStrike) {
    GameState gs =
        at(chapter_battle(kDW, "Black Spear Task Force", {kill_team(), intercessors(40)}), Stage::EndOfFightPhase, Side::B);
    const UnitId k = id_of(gs, Side::A, "Veteran w/ boltgun and power weapon");
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    ASSERT_TRUE(use(gs, "SITE-TO-SITE TELEPORTATION", {k}));
    settle(gs);
    ASSERT_NE(find_in_reserves(gs, k), nullptr);
    EXPECT_TRUE(deep_strike_granted(*find_in_reserves(gs, k)));
    gs.stratagems = {};
    ASSERT_TRUE(use(gs, "SITE-TO-SITE TELEPORTATION", {i}));
    settle(gs);
    ASSERT_NE(find_in_reserves(gs, i), nullptr);
    EXPECT_FALSE(deep_strike_granted(*find_in_reserves(gs, i)));  // no KILL TEAM
}

// "If your unit has KILL TEAM, your unit has Deep Strike": the unit's keyword, so a leader without it (a Chaplain leading
// Deathwatch Veterans, 19.01) has it with its bodyguard, and the attached unit can be set up by Deep Strike (24.09).
TEST(AR_SiteToSiteTeleportation, AKillTeamLedByALeaderWithoutTheKeywordHasDeepStrike) {
    Json leader = chaplain(20.0f);
    leader["attached_to"] = 0;
    leader.erase("formation");
    GameState gs =
        at(chapter_battle(kDW, "Black Spear Task Force", {kill_team(), leader}), Stage::EndOfFightPhase, Side::B);
    const UnitId k = id_of(gs, Side::A, "Veteran w/ boltgun and power weapon");
    ASSERT_FALSE(gs.find_unit(k)->attached.empty());
    ASSERT_TRUE(use(gs, "SITE-TO-SITE TELEPORTATION", {k}));
    settle(gs);
    const Unit* in = find_in_reserves(gs, k);
    ASSERT_NE(in, nullptr);
    EXPECT_TRUE(deep_strike_granted(*in));
    EXPECT_TRUE(has_deep_strike(*in));
}

TEST(AR_ThiefOfSecrets, TheBearerHasTheThiefOfSecrets) {
    const Json w = first_block(record_json("deathwatch/thief_of_secrets")).at("weapon");
    EXPECT_EQ(w.at("type"), "melee");
    const Json& p = w.at("profiles").at(0);
    EXPECT_EQ(p.at("A"), 6);
    EXPECT_EQ(p.at("S"), 6);
    EXPECT_EQ(p.at("AP"), -3);
    EXPECT_EQ(p.at("D"), 2);
}

// ==== Imperial Fists: Ceramite Sentinels ====

TEST(AR_AdaptiveDefence, InTerrainWoundRollsOfOneAreReRolledAndAnUnmovedUnitIsEntrenched) {
    const RuleRecord r = parsed("imperial_fists/adaptive_defence");
    ASSERT_EQ(r.effects.size(), 3u);
    ASSERT_TRUE(r.effects.at(0).while_unit);
    EXPECT_EQ(r.effects.at(0).while_unit->terrain_area, std::optional<bool>(true));
    ASSERT_TRUE(r.effects.at(1).while_unit);
    EXPECT_EQ(r.effects.at(1).while_unit->none_of.size(), 2u);
    // Outside a terrain area: no re-roll.
    GameState gs = chapter_battle(kIF, "Ceramite Sentinels", {intercessors()});
    Unit& i = unit_with(gs, Side::A, "Intercessor Sergeant");
    EXPECT_FALSE(rerolls(gs, i, RecordRoll::Wound));
    EXPECT_FALSE(unit_entrenched(gs, i));
    // Darnath Lysander and Tor Garadon are always entrenched (Defensive Mastery).
    EXPECT_EQ(r.effects.at(2).while_unit->any_keywords, (std::vector<std::string>{"DARNATH LYSANDER", "TOR GARADON"}));
}

TEST(AR_CastellumOmnivox, TheUnitCanStartActionsAfterAdvancingOrFallingBack) {
    EXPECT_EQ(first_block(record_json("imperial_fists/castellum_omnivox")).at("eligible").at("action").size(), 2u);
}

TEST(AR_DefensiveMastery, AfterDeploymentUpToThreeInfantryUnitsRedeployedIntoReservesToo) {
    const Json r = first_block(record_json("imperial_fists/defensive_mastery")).at("redeploy");
    EXPECT_EQ(r.at("up_to"), 3);
    EXPECT_TRUE(r.at("reserves").get<bool>());
}

TEST(AR_HonourIndefatigable, OnceABattleTheBearerIsSetBackUpOnA2PlusWithThreeWounds) {
    const Json s = first_block(record_json("imperial_fists/honour_indefatigable")).at("set_back_up");
    EXPECT_EQ(s.at("on"), 2);
    EXPECT_EQ(s.at("wounds"), 3);
    EXPECT_EQ(parsed("imperial_fists/honour_indefatigable").effects.front().limit, RuleLimit::OncePerBattle);
}

TEST(AR_SpySkullDatalink, RangedWeaponsHaveIgnoresCover) {
    EXPECT_EQ(first_block(record_json("imperial_fists/spy_skull_datalink")).at("grant").at("weapon_ability"), "Ignores Cover");
}

TEST(AR_AugmentedTargeting, LethalHitsOrSustainedHitsOrBothWhileEntrenched) {
    const Json j = record_json("imperial_fists/augmented_targeting");
    EXPECT_EQ(first_block(j).at("choose").size(), 2u);
    EXPECT_EQ(first_block(j).at("unless"), Json({{"entrenched", true}}));
    EXPECT_EQ(j.at("effects").at(1).at("do").size(), 2u);
    EXPECT_EQ(parsed("imperial_fists/augmented_targeting").effects.at(1).while_unit->entrenched, std::optional<bool>(true));
}

TEST(D193_Review, YourShootingPhaseOrTheFightPhaseIsNotTheOpponentsShootingPhase) {
    // The review (D-193): "Your Shooting phase or the Fight phase" names the player of the Shooting phase only (as
    // D-174's Corrosive Viscera): a rule's shooting in the opponent's Shooting phase (Power of the Machine Spirit,
    // Burning Vengeance) is not when; "Your opponent's Shooting phase or the Fight phase" likewise.
    struct Case {
        std::string catalogue, detachment, name;
        bool yours;
    };
    const std::vector<Case> cases{{kIF, "Ceramite Sentinels", "AUGMENTED TARGETING", true},
                                  {kIF, "Ceramite Sentinels", "PRIORITY STRIKE", true},
                                  {kIH, "Medusa's Wrath", "METHODICAL BRUTALITY", true},
                                  {kSA, "Forgefather's Seekers", "CRUCIBLE OF BATTLE", true},
                                  {kIF, "Ceramite Sentinels", "STAND TO THE END", false},
                                  {kUM, "Blade of Ultramar", "TACTICAL FORESIGHT", false}};
    for (const Case& c : cases) {
        GameState base = chapter_battle(c.catalogue, c.detachment, {intercessors()});
        const UnitId own = id_of(base, Side::A, "Intercessor Sergeant");
        const UnitId gants = id_of(base, Side::B, "Termagants");
        // Crucible of Battle's WHEN: within 6" of an enemy unit.
        const Position near = unit_with(base, Side::A, "Intercessor Sergeant").models.front().position;
        Unit& g = unit_with(base, Side::B, "Termagants");
        for (std::size_t n = 0; n < g.models.size(); ++n) {
            g.models[n].position = Position{near.x + in(1.2f * static_cast<float>(n)), near.y + in(4.0f), 0.0f};
        }
        const StratagemMoment m = c.yours ? moment(WindowTiming::AfterSelectedToShoot, own)
                                          : moment(WindowTiming::AfterTargetsSelected, gants);
        const StratagemMoment f = c.yours ? moment(WindowTiming::AfterSelectedToFight, own)
                                          : moment(WindowTiming::AfterTargetsSelected, gants);
        const auto when_now = [&](Stage stage, Side turn, const StratagemMoment& at_moment) {
            const GameState gs = at(base, stage, turn);
            return faction_when_problem(gs, Side::A, stratagem_named(gs, Side::A, c.name), at_moment)
                       .value_or("")
                       .find("WHEN is not now") == std::string::npos;
        };
        EXPECT_EQ(when_now(Stage::Shoot, Side::A, m), c.yours) << c.name;
        EXPECT_EQ(when_now(Stage::Shoot, Side::B, m), !c.yours) << c.name;
        EXPECT_TRUE(when_now(Stage::Fight, Side::A, f)) << c.name;
        EXPECT_TRUE(when_now(Stage::Fight, Side::B, f)) << c.name;
    }
}

TEST(AR_EstablishSupremacy, AnEntrenchedInfantryUnitConsolidatesTowardAnObjective) {
    const RuleRecord r = parsed("imperial_fists/establish_supremacy");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(r.stratagem->target.units.entrenched, std::optional<bool>(true));
    EXPECT_TRUE(first_block(record_json("imperial_fists/establish_supremacy")).at("consolidation").at("objective_mode").get<bool>());
}

TEST(AR_EvasiveRepositioning, AWoundedUnitMovesD6OrD3Plus3IfEntrenchedAndCantEmbark) {
    const Json j = record_json("imperial_fists/evasive_repositioning");
    EXPECT_EQ(first_block(j).at("move").at("up_to"), "D6");
    EXPECT_EQ(first_block(j, 1).at("move").at("up_to"), "D3+3");
    EXPECT_TRUE(first_block(j, 2).at("ineligible").at("embark").get<bool>());
    EXPECT_TRUE(parsed("imperial_fists/evasive_repositioning").stratagem->target.wounded);
}

TEST(AR_PriorityStrike, AttacksAtMonstersAndVehiclesHavePlusOneToWound) {
    GameState gs = at(chapter_battle(kIF, "Ceramite Sentinels", {intercessors()}, {carnifex(30)}), Stage::Shoot, Side::A);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    const int before = attack_profile(gs, gs.find_unit(i)->models.front(), "Bolt Rifle", c, kShooting).wound_modifier;
    EXPECT_FALSE(use(gs, "PRIORITY STRIKE", {i}));  // no steps queued: its blocks hold from now
    EXPECT_EQ(attack_profile(gs, gs.find_unit(i)->models.front(), "Bolt Rifle", c, kShooting).wound_modifier, before + 1);
}

TEST(AR_StandToTheEnd, StrongerAttacksOrEveryAttackWhileEntrenchedHaveMinusOneToWound) {
    const RuleRecord r = parsed("imperial_fists/stand_to_the_end");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Attacks);
    EXPECT_EQ(r.effects.at(0).while_unit->none_of.size(), 1u);
    EXPECT_EQ(r.effects.at(1).while_unit->entrenched, std::optional<bool>(true));
    EXPECT_TRUE(first_block(record_json("imperial_fists/stand_to_the_end")).at("modify").at("attacks").at("s_greater_than_t").get<bool>());
}

// ==== Iron Hands: Medusa's Wrath ====

TEST(AR_NewRuleMedusasWrath, NearCaanokVarOrFeirrosEveryReRollOtherwiseOneOfThem) {
    // The review (D-193): "re-roll one hit roll" is once for the attacks of that selection, so each re-roll is its own
    // optional effect with a once-per-phase limit (as D-170's Ascended Daemon); away from both, the choice made as
    // the unit is selected names the one that holds ("as", read by "chosen").
    const RuleRecord r = parsed("iron_hands/new_rule_medusas_wrath");
    ASSERT_EQ(r.effects.size(), 7u);
    for (const std::size_t e : {0u, 1u, 2u, 4u, 5u, 6u}) {
        EXPECT_TRUE(r.effects[e].optional) << e;
        EXPECT_EQ(r.effects[e].limit, RuleLimit::OncePerPhase) << e;
        ASSERT_EQ(r.effects[e].blocks.size(), 1u) << e;
        EXPECT_EQ(std::get<RecordReroll>(r.effects[e].blocks[0]).dice, RecordDice::One) << e;
    }
    EXPECT_TRUE(r.effects[3].trigger.has_value());
    const Json j = record_json("iron_hands/new_rule_medusas_wrath");
    EXPECT_TRUE(first_block(j, 3).contains("unless"));
    EXPECT_EQ(first_block(j, 3).at("choose").at("options").size(), 3u);
    // A unit away from both re-rolls nothing until it has chosen, then only the roll it chose.
    GameState gs = chapter_battle(kIH, "Medusa's Wrath", {intercessors()});
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    EXPECT_FALSE(rerolls(gs, *gs.find_unit(i), RecordRoll::Hit));
    EXPECT_FALSE(rerolls(gs, *gs.find_unit(i), RecordRoll::Wound));
    ActiveRuleEffect chose;
    chose.record = record_index(gs, "New Rule");
    chose.effect = 3;
    chose.side = Side::A;
    chose.unit = i;
    chose.name = "medusas wrath";
    chose.option = 1;  // the second: one wound roll
    gs.rule_effects.push_back(chose);
    EXPECT_FALSE(rerolls(gs, *gs.find_unit(i), RecordRoll::Hit));
    EXPECT_TRUE(rerolls(gs, *gs.find_unit(i), RecordRoll::Wound));
    EXPECT_FALSE(rerolls(gs, *gs.find_unit(i), RecordRoll::Damage));
}

TEST(AR_MasterOfTheMachineWar, AVehicleWithin6HasDevastatorOrTacticalUntilYourNextCommandPhase) {
    const Json j = record_json("iron_hands/master_of_the_machine_war");
    EXPECT_EQ(j.at("effects").at(0).at("for"), "until_your_next_command_phase");
    EXPECT_EQ(j.at("effects").at(0).at("do").at(1).at("doctrine").at("doctrines").size(), 2u);
    // The review (D-193): "then select the devastator doctrine or tactical doctrine" is a selection (D-180 section 2's
    // word): it counts against that doctrine's once per battle.
    EXPECT_TRUE(j.at("effects").at(0).at("do").at(1).at("doctrine").at("select").get<bool>());
}

TEST(AR_TargetAuguryWeb, AtTheStartOrEndOfTheMoveAVehicleWithin3HasLethalHits) {
    const Json j = record_json("iron_hands/target_augury_web");
    ASSERT_EQ(j.at("effects").size(), 2u);
    EXPECT_EQ(j.at("effects").at(0).at("when").at("on"), "selected_to_move");
    EXPECT_EQ(j.at("effects").at(1).at("when").at("on"), "ends_move");
    // Once a move: the end's selection is skipped where the start's was made.
    EXPECT_EQ(first_block(j, 1).at("unless").at("used").at("rule"), "Target Augury Web");
    EXPECT_TRUE(parsed("iron_hands/target_augury_web").reads_used);
}

TEST(AR_TheFleshIsWeak, TheBearerHasPlusOneTAndFeelNoPain5Plus) {
    const Json d = record_json("iron_hands/the_flesh_is_weak").at("effects").at(0).at("do");
    EXPECT_EQ(d.at(0).at("modify").at("value"), "T");
    EXPECT_EQ(d.at(1).at("grant").at("core_ability"), "Feel No Pain 5+");
}

TEST(AR_AncientFury, ADreadnoughtHasPlusOneMTLdOcAndHit) {
    GameState gs = at(chapter_battle(kIH, "Medusa's Wrath", {redemptor()}), Stage::CommandAbilities, Side::A);
    const UnitId r = id_of(gs, Side::A, "Redemptor Dreadnought");
    EXPECT_FALSE(use(gs, "ANCIENT FURY", {r}));  // no steps queued: its blocks hold from now
    const Unit& u = *gs.find_unit(r);
    EXPECT_EQ(record_shift(gs, u, u.models.front(), ModifiedValue::Move, "ANCIENT FURY"), 1);
    EXPECT_EQ(record_shift(gs, u, u.models.front(), ModifiedValue::Toughness, "ANCIENT FURY"), 1);
    EXPECT_EQ(record_shift(gs, u, u.models.front(), ModifiedValue::ObjectiveControl, "ANCIENT FURY"), 1);
    const std::uint32_t idx = record_index(gs, "ANCIENT FURY");
    const auto from_fury = [&](ModifiedValue v) {
        const std::vector<Modifier> mods = record_characteristic_effects(gs, u, u.models.front(), v).modifiers;
        return std::count_if(mods.begin(), mods.end(), [idx](const Modifier& x) { return x.source.record == idx; });
    };
    EXPECT_EQ(from_fury(ModifiedValue::Leadership), 1);
}

TEST(AR_MethodicalBrutality, SustainedHitsAndForAVehiclePlusOneToWound) {
    const RuleRecord r = parsed("iron_hands/methodical_brutality");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(r.effects.at(1).while_unit->keywords, std::vector<std::string>{"VEHICLE"});
}

TEST(AR_PowerOfTheMachineSpirit, AVehicleShotAtShootsBackSnapOrNormalAtHalfStrength) {
    const Json s = first_block(record_json("iron_hands/power_of_the_machine_spirit")).at("shoot");
    EXPECT_EQ(s.at("as"), "snap");
    EXPECT_EQ(s.at("normal_if"), Json({{"strength", "at_or_below_half"}}));
}

TEST(AR_SpiritsOfIron, AUnitSufferingMortalWoundsHasFeelNoPain5PlusAgainstThem) {
    EXPECT_EQ(first_block(record_json("iron_hands/spirits_of_iron")).at("grant").at("core_ability"),
              "Feel No Pain 5+ against mortal wounds");
}

TEST(AR_UnbowedConviction, ABelowStrengthUnitIgnoresModifiersToHitAndWound) {
    const RuleRecord r = parsed("iron_hands/unbowed_conviction");
    EXPECT_EQ(r.stratagem->target.units.strength, RecordStrength::BelowStarting);
    EXPECT_EQ(record_json("iron_hands/unbowed_conviction").at("effects").at(0).at("do").size(), 2u);
}

TEST(AR_VengefulAnimus, ADestroyedVehiclesDeadlyDemiseIsAutomatic) {
    EXPECT_TRUE(first_block(record_json("iron_hands/vengeful_animus")).at("deadly_demise").at("automatic").get<bool>());
}

// ==== Raven Guard: Shadowmark Talon ====

TEST(AR_MastersOfShadow, StealthDetectionAndUnparalleledTactician) {
    GameState gs = chapter_battle(kRG, "Shadowmark Talon", {intercessors()});
    Unit& i = unit_with(gs, Side::A, "Intercessor Sergeant");
    EXPECT_TRUE(has_stealth(gs, i));
    // Unparalleled Tactician (F2): Into Darkness at -1CP while an AETHON SHAAN unit is on the battlefield (none here).
    const Stratagem dark = stratagem_named(gs, Side::A, "INTO DARKNESS");
    EXPECT_TRUE(stratagem_discounts(gs, Side::A, 1, {i.id}, dark).empty());
    const Json c = first_block(record_json("raven_guard/masters_of_shadow"), 2).at("cp");
    EXPECT_EQ(c.at("wahapedia"), Json::array({"000010467002"}));
    EXPECT_TRUE(c.at("any_target").get<bool>());
}

TEST(AR_BlackwingShroud, TheUnitHasInfiltrators) {
    EXPECT_EQ(first_block(record_json("raven_guard/blackwing_shroud")).at("grant").at("core_ability"), "Infiltrators");
}

TEST(AR_CoronalSusurrant, EnemyUnitsEngagedWithTheBearersUnitCantBeTargetedByStratagems) {
    const Json j = record_json("raven_guard/coronal_susurrant");
    EXPECT_EQ(j.at("effects").at(0).at("when").at("aura").at("range"), 2);
    EXPECT_TRUE(first_block(j).at("no_stratagems").at("all").get<bool>());
    // The review (D-193): "engaged with this unit" is measured from every model of the bearer's unit ("from": "unit"),
    // so an enemy unit engaged with a bodyguard model 10" from the bearer is in it.
    EXPECT_TRUE(parsed("raven_guard/coronal_susurrant").effects.at(0).aura.from_unit);
    Json leader = bearing(chaplain(20.0f), "Coronal Susurrant", "Chaplain");
    leader["attached_to"] = 0;
    leader.erase("formation");
    GameState gs = chapter_battle(kRG, "Shadowmark Talon", {intercessors(), leader}, {termagants()}, "Coronal Susurrant");
    Unit& led = unit_with(gs, Side::A, "Intercessor Sergeant");
    ASSERT_FALSE(led.attached.empty());
    float x = 12.0f;
    for (Model& m : led.models) {
        if (m.type_name == "Chaplain") {
            m.position = Position{in(10.0f), in(20.0f), 0.0f};
        } else {
            m.position = Position{in(x), in(20.0f), 0.0f};
            x += 2.0f;
        }
    }
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    const auto place_gants = [&gants](float y) {
        for (std::size_t i = 0; i < gants.models.size(); ++i) {
            gants.models[i].position = Position{in(20.0f + 1.2f * static_cast<float>(i)), in(y), 0.0f};
        }
    };
    place_gants(21.6f);  // engaged with the Intercessor at 20", 10" from the Chaplain
    EXPECT_TRUE(record_no_stratagems(gs, unit_with(gs, Side::B, "Termagants"), Stratagem::CommandReroll).has_value());
    place_gants(30.0f);
    EXPECT_FALSE(record_no_stratagems(gs, unit_with(gs, Side::B, "Termagants"), Stratagem::CommandReroll).has_value());
    // The bearer gone, the enhancement holds no more, from the rest of its unit either.
    place_gants(21.6f);
    std::erase_if(led.models, [](const Model& m) { return m.type_name == "Chaplain"; });
    EXPECT_FALSE(record_no_stratagems(gs, unit_with(gs, Side::B, "Termagants"), Stratagem::CommandReroll).has_value());
}

TEST(AR_HuntersInstinctsRavenGuard, TheUnitCanArriveFromTheFirstBattleRound) {
    EXPECT_EQ(first_block(record_json("raven_guard/hunters_instincts")).at("set_up").at("from_round"), 1);
}

TEST(AR_UmbralRaptor, TheBearerHasFightsFirstAndLoneOperative) {
    EXPECT_EQ(record_json("raven_guard/umbral_raptor").at("effects").at(0).at("do").size(), 2u);
}

TEST(AR_FeintAndThrust, TheTacticalDoctrineIsActiveInAddition) {
    EXPECT_TRUE(first_block(record_json("raven_guard/feint_and_thrust")).at("doctrine").at("in_addition").get<bool>());
}

TEST(AR_IntoDarkness, AnUnengagedInfantryUnitGoesIntoStrategicReserves) {
    GameState gs = at(chapter_battle(kRG, "Shadowmark Talon", {intercessors()}), Stage::EndOfFightPhase, Side::B);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    ASSERT_TRUE(use(gs, "INTO DARKNESS", {i}));
    settle(gs);
    EXPECT_NE(find_in_reserves(gs, i), nullptr);
}

TEST(AR_LayLowTheTyrants, MeleeWeaponsHavePrecision) {
    EXPECT_EQ(first_block(record_json("raven_guard/lay_low_the_tyrants")).at("grant").at("weapon_ability"), "Precision");
}

TEST(AR_MurderousFusillade, AUnitThatArrivedThisTurnHasBetterBsAndAp) {
    const RuleRecord r = parsed("raven_guard/murderous_fusillade");
    ASSERT_TRUE(r.stratagem);
    EXPECT_EQ(record_json("raven_guard/murderous_fusillade").at("effects").at(0).at("do").size(), 2u);
}

TEST(AR_RaptorialVigilance, AnInfantryUnitWithin8MovesD6OrSixForPhobosAndScouts) {
    const Json j = record_json("raven_guard/raptorial_vigilance");
    EXPECT_EQ(first_block(j).at("move").at("up_to"), "D6");
    EXPECT_EQ(first_block(j, 1).at("move").at("up_to"), 6);
    EXPECT_EQ(parsed("raven_guard/raptorial_vigilance").stratagem->target.near_trigger_unit, 8);
}

TEST(AR_SuppressedWeapons, TheUnitStaysHiddenAfterShooting) {
    EXPECT_TRUE(first_block(record_json("raven_guard/suppressed_weapons")).at("keep_hidden").get<bool>());
}

// ==== Salamanders: Forgefather's Seekers ====

TEST(AR_VulkansQuest, DevastatorExtraPlusOneSWithin12AndInfernusActions) {
    const Json j = record_json("salamanders/vulkans_quest");
    EXPECT_EQ(first_block(j).at("doctrine_extra").at("doctrines"), Json::array({"devastator"}));
    GameState gs = chapter_battle(kSA, "Forgefather's Seekers", {intercessors()}, {carnifex(30)});
    Unit& i = unit_with(gs, Side::A, "Intercessor Sergeant");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    row_below(c, i.models.front(), 6.0f);
    const int near = attack_profile(gs, i.models.front(), "Bolt Rifle", c, kShooting).strength;
    row_below(c, unit_with(gs, Side::A, "Intercessor Sergeant").models.front(), 18.0f);
    const int far = attack_profile(gs, unit_with(gs, Side::A, "Intercessor Sergeant").models.front(), "Bolt Rifle",
                                   unit_with(gs, Side::B, "Carnifex"), kShooting)
                        .strength;
    EXPECT_EQ(near, far + 1);
}

TEST(AR_AdamantineMantle, AttacksAtTheBearerHaveMinusOneDamage) {
    EXPECT_EQ(first_block(record_json("salamanders/adamantine_mantle")).at("modify").at("value"), "D");
}

TEST(AR_ForgedInBattle, TheUnitIgnoresModifiersToBsWsAndHitRolls) {
    EXPECT_EQ(record_json("salamanders/forged_in_battle").at("effects").at(0).at("do").size(), 2u);
}

TEST(AR_Immolator, TorrentWeaponsHavePlusOneA) {
    EXPECT_EQ(first_block(record_json("salamanders/immolator")).at("modify").at("attacks").at("ability"), "Torrent");
}

TEST(AR_WarTemperedArtifice, TheBearersMeleeWeaponsHavePlusOneSAndD) {
    EXPECT_EQ(record_json("salamanders/war_tempered_artifice").at("effects").at(0).at("do").size(), 2u);
}

TEST(AR_BlazingEarth, AVisibleEnemyWithin12HasMinusOneToChargeRolls) {
    const Json d = record_json("salamanders/blazing_earth").at("effects").at(0).at("do");
    EXPECT_EQ(d.at(0).at("select").at("units").at("within_in"), 12);
    EXPECT_EQ(d.at(1).at("modify").at("value"), "charge");
}

TEST(AR_BurningVengeance, AnEmbarkedUnitDisembarksAndShootsBack) {
    const Json d = record_json("salamanders/burning_vengeance").at("effects").at(0).at("do");
    EXPECT_TRUE(d.at(0).at("disembark").get<bool>());
    EXPECT_EQ(d.at(1).at("shoot").at("as"), "normal");
}

TEST(AR_CrucibleOfBattle, HitAndWoundRollsOfOneReRolledAgainstUnitsWithin6) {
    const Json d = record_json("salamanders/crucible_of_battle").at("effects").at(0).at("do");
    EXPECT_EQ(d.at(0).at("reroll").at("attacks").at("target").at("within_in"), 6);
    EXPECT_EQ(d.at(1).at("reroll").at("roll"), "wound");
}

TEST(AR_ForgedInFire, AnEngagedUnitsTorrentWeaponsHaveCloseQuartersAndPlusOneA) {
    const Json d = record_json("salamanders/forged_in_fire").at("effects").at(0).at("do");
    EXPECT_EQ(d.at(0).at("remove").at("weapon_ability"), "Blast");
    EXPECT_EQ(d.at(1).at("grant").at("weapon_ability"), "Close-Quarters");
    // The review (D-193): used at the Shoot step, before the unit is selected to shoot, so 10.06's close-quarters check
    // of the selected weapons sees [CLOSE-QUARTERS] and no [BLAST] (an engaged unit with only Torrent weapons could
    // not be selected to shoot otherwise).
    GameState gs = at(chapter_battle(kSA, "Forgefather's Seekers", {infernus()}), Stage::Shoot, Side::A);
    Unit& i = unit_with(gs, Side::A, "Infernus Sergeant");
    Unit& g = unit_with(gs, Side::B, "Termagants");
    const Position p = i.models.front().position;
    for (std::size_t n = 0; n < g.models.size(); ++n) {
        g.models[n].position = Position{p.x + in(1.2f * static_cast<float>(n)), p.y + in(1.6f), 0.0f};
    }
    StratagemMoment step;
    step.shoot_step = true;
    EXPECT_EQ(use_problem(gs, Side::A, "FORGED IN FIRE", step, i.id), "");
    EXPECT_NE(use_problem(gs, Side::A, "FORGED IN FIRE", moment(WindowTiming::AfterSelectedToShoot, i.id), i.id), "");
    const Model& before = i.models.front();
    EXPECT_FALSE(weapon_abilities(gs, i, before, weapon_of(before, "Pyreblaster")).has<ability::CloseQuarters>());
    EXPECT_FALSE(use(gs, "FORGED IN FIRE", {i.id}));
    const Unit& u = unit_with(gs, Side::A, "Infernus Sergeant");
    const Model& m = u.models.front();
    const WeaponAbilities w = weapon_abilities(gs, u, m, weapon_of(m, "Pyreblaster"));
    EXPECT_TRUE(w.has<ability::CloseQuarters>());
    EXPECT_FALSE(w.has<ability::Blast>());
    EXPECT_FALSE(weapon_abilities(gs, u, m, weapon_of(m, "Bolt pistol")).has<ability::Blast>());
}

TEST(AR_ImmolationProtocols, RangedTorrentWeaponsHaveBetterAp) {
    EXPECT_EQ(first_block(record_json("salamanders/immolation_protocols")).at("modify").at("value"), "AP");
}

TEST(AR_WrathAndRuin, TheAssaultOrTacticalDoctrineUntilYourNextCommandPhase) {
    EXPECT_EQ(first_block(record_json("salamanders/wrath_and_ruin")).at("doctrine").at("doctrines").size(), 2u);
}

// ==== Ultramarines: Blade of Ultramar ====

TEST(AR_MasteredDoctrines, WithMarneusCalgarEachDoctrineOnceMore) {
    const RuleRecord r = parsed("ultramarines/mastered_doctrines");
    ASSERT_TRUE(r.effects.front().while_unit);
    EXPECT_EQ(r.effects.front().while_unit->army_includes.size(), 1u);
    EXPECT_EQ(first_block(record_json("ultramarines/mastered_doctrines")).at("doctrine_extra").at("doctrines").size(), 3u);
}

TEST(AR_ArmourOfAntoninus, TheBearerHasA2PlusSaveAndFeelNoPain5Plus) {
    const Json d = record_json("ultramarines/armour_of_antoninus").at("effects").at(0).at("do");
    EXPECT_EQ(d.at(0).at("modify").at("set"), 2);
    EXPECT_EQ(d.at(1).at("grant").at("core_ability"), "Feel No Pain 5+");
}

TEST(AR_OathOfMacragge, PlusOneSAndApAndAgainWithTheAssaultDoctrine) {
    EXPECT_EQ(parsed("ultramarines/oath_of_macragge").effects.at(1).while_unit->doctrine, "assault");
}

TEST(AR_StudentOfTheCodex, TheTacticalDoctrineIsAlwaysActive) {
    EXPECT_EQ(first_block(record_json("ultramarines/student_of_the_codex")).at("doctrine_active"), Json::array({"tactical"}));
}

TEST(AR_VeteranOfBehemoth, RangedWeaponsHaveSustainedHits1) {
    EXPECT_EQ(first_block(record_json("ultramarines/veteran_of_behemoth")).at("grant").at("weapon_ability"), "Sustained Hits 1");
}

TEST(AR_PracticalTactics, AnInfantryOrMountedUnitWithin8MovesD3Plus3) {
    EXPECT_EQ(parsed("ultramarines/practical_tactics").stratagem->target.near_trigger_unit, 8);
}

TEST(AR_TacticalForesight, StrongerAttacksAtTheUnitHaveMinusOneToWound) {
    EXPECT_TRUE(first_block(record_json("ultramarines/tactical_foresight")).at("modify").at("attacks").at("s_greater_than_t").get<bool>());
}

// ==== White Scars: Spearpoint Task Force ====

TEST(AR_StormSwiftOnslaught, AdvanceBonusAndSubodenKhansMoveAtTheEndOfTheFightPhase) {
    const RuleRecord r = parsed("white_scars/storm_swift_onslaught");
    ASSERT_EQ(r.effects.size(), 3u);
    ASSERT_TRUE(r.effects.at(2).trigger);
    ASSERT_TRUE(r.effects.at(2).trigger->units);
    EXPECT_EQ(r.effects.at(2).trigger->units->this_phase, std::vector<RecordEvent>{RecordEvent::EligibleToFight});
    GameState gs = chapter_battle(kWS, "Spearpoint Task Force", {outriders(), intercessors()});
    Unit& o = unit_with(gs, Side::A, "Outrider Sergeant");
    Unit& i = unit_with(gs, Side::A, "Intercessor Sergeant");
    o.phase_flags.advance_roll = 3;
    i.phase_flags.advance_roll = 3;
    EXPECT_EQ(advance_roll_total(gs, o), 4);
    EXPECT_EQ(advance_roll_total(gs, i), 3);
}

TEST(AR_ChogorianHuntmaster, TheUnitArrivesABattleRoundEarlier) {
    EXPECT_EQ(first_block(record_json("white_scars/chogorian_huntmaster")).at("set_up").at("round_plus"), 1);
}

TEST(AR_HuntersEye, RangedWeaponsHaveIgnoresCoverAndSustainedHits1) {
    EXPECT_EQ(record_json("white_scars/hunters_eye").at("effects").at(0).at("do").size(), 2u);
}

TEST(AR_SpearpointParagon, PlusOneSAndApAndAgainAfterACharge) {
    EXPECT_EQ(parsed("white_scars/spearpoint_paragon").effects.at(1).while_unit->this_turn,
              std::vector<RecordEvent>{RecordEvent::Charged});
}

TEST(AR_StormseersWisdom, TheUnitCanReRollAdvanceRolls) {
    GameState gs = chapter_battle(kWS, "Spearpoint Task Force", {bearing(chaplain(), "Stormseer's Wisdom", "Chaplain")}, {termagants()},
                                  "Stormseer's Wisdom");
    EXPECT_TRUE(rerolls(gs, unit_with(gs, Side::A, "Chaplain"), RecordRoll::Advance));
}

TEST(AR_EvasiveManoeuvers, RangedAttacksAtAMountedOrSpeederUnitHaveMinusOneToWound) {
    EXPECT_EQ(first_block(record_json("white_scars/evasive_manoeuvers")).at("modify").at("attacks").at("type"), "ranged");
}

TEST(AR_FlawlessRiders, AMountedUnitGainsMobile) {
    EXPECT_EQ(first_block(record_json("white_scars/flawless_riders")).at("grant").at("keyword"), "MOBILE");
}

TEST(AR_HuntersInstinctsWhiteScars, AUnitWithin8MovesD3Plus3) {
    EXPECT_EQ(parsed("white_scars/hunters_instincts").stratagem->target.near_trigger_unit, 8);
}

TEST(AR_MobileLethality, AnAdvancingOrFallingBackUnitCanShootWithAssault) {
    const Json d = record_json("white_scars/mobile_lethality").at("effects").at(0).at("do");
    EXPECT_EQ(d.at(0).at("eligible").at("shoot"), Json::array({"fell_back"}));
    EXPECT_EQ(d.at(1).at("grant").at("weapon_ability"), "Assault");
}

TEST(AR_SpearThrustAndSabreSwing, LethalHitsOrLanceOrBothForAMountedUnit) {
    const Json j = record_json("white_scars/spear_thrust_and_sabre_swing");
    EXPECT_EQ(first_block(j).at("choose").size(), 2u);
    EXPECT_EQ(j.at("effects").at(1).at("do").size(), 2u);
}

TEST(AR_WithdrawAndRegroup, AnUnengagedMountedOrSpeederUnitGoesIntoStrategicReserves) {
    EXPECT_EQ(first_block(record_json("white_scars/withdraw_and_regroup")).at("to_reserves"), "subject");
}

// ==== D-193's forms, on test-only records (tests/data/rules/d193_*.json) ====

namespace {

// Legionaries (side A) and Termagants (side B) with army rules on, none of the stock lists' records and the test records
// named (as M176's tests).
Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}

struct Battle {
    GameState gs;
    UnitId legion;
    UnitId gants;
};

// `unit_records` are attached to the Legionaries (a datasheet ability's).
Battle test_battle(const std::vector<std::string>& records, const std::vector<std::string>& unit_records = {}) {
    Json scenario = small_battle({legionaries()}, {termagants()});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "A";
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
    for (const std::string& r : records) add_test_record(scenario, Side::A, r, {});
    for (const std::string& r : unit_records) add_test_record(scenario, Side::A, r, {"Legionaries"});
    Battle out{build(scenario), {}, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    Unit& l = unit_with(out.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), 12.0f);
    out.legion = l.id;
    out.gants = t.id;
    return out;
}

}  // namespace

// F1: a unit that was eligible to fight this phase (12.02, read at the end of the Fight phase).
TEST(D193_EligibleToFight, TheConditionHoldsForAUnitEligibleToFightThisPhase) {
    Battle b = test_battle({"d193_eligible"});
    GameState gs = at(b.gs, Stage::EndOfFightPhase, Side::A);
    const Unit& l = *gs.find_unit(b.legion);
    EXPECT_EQ(record_shift(gs, l, l.models.front(), ModifiedValue::ObjectiveControl, "d193_eligible"), 0);
    gs.find_unit(b.legion)->phase_flags.eligible_to_fight_this_phase = true;
    const Unit& e = *gs.find_unit(b.legion);
    EXPECT_EQ(record_shift(gs, e, e.models.front(), ModifiedValue::ObjectiveControl, "d193_eligible"), 1);
    // The flag is cleared only as the next Fight or Movement phase starts: in the next turn's Command phase it is the
    // last Fight phase's, not this phase's.
    GameState next = at(gs, Stage::StartOfCommandPhase, Side::B);
    const Unit& n = *next.find_unit(b.legion);
    ASSERT_TRUE(n.phase_flags.eligible_to_fight_this_phase);
    EXPECT_EQ(record_shift(next, n, n.models.front(), ModifiedValue::ObjectiveControl, "d193_eligible"), 0);
    // A phase's event: not a turn's.
    Json bad = test_record("d193_eligible").json;
    bad["effects"][0]["while"] = Json{{"this_turn", Json::array({"eligible_to_fight"})}};
    EXPECT_NE(record_refusal(bad), "accepted");
}

// F2: a cost change of a named faction stratagem, whatever unit it targets, while a unit holding the rule is on the
// battlefield (Unparalleled Tactician).
TEST(D193_NamedFactionStratagem, TheChangeIsForThatStratagemWhateverItTargets) {
    Battle b = test_battle({"d193_strat", "d193_tactician"});
    GameState gs = at(b.gs, Stage::Shoot, Side::A);
    const Stratagem s = stratagem_named(gs, Side::A, "d193_strat");
    const std::vector<RuleBlockRef> d = stratagem_discounts(gs, Side::A, 1, {b.legion}, s);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(discounted_cost(gs, 1, d.front()), 0);
    StratagemMoment shoot;
    shoot.shoot_step = true;
    EXPECT_EQ(faction_stratagem_problem(gs, Side::A, s, shoot, {b.legion}, d.front()), std::nullopt);
    // Not for another stratagem, or one not named.
    EXPECT_TRUE(stratagem_discounts(gs, Side::A, 1, {b.legion}, Stratagem::HeroicIntervention).empty());
    EXPECT_TRUE(stratagem_discounts(gs, Side::A, 1, {b.legion}).empty());
    // Once per battle round for the army.
    gs.rule_uses.push_back(RuleUse{d.front().record, d.front().effect, Side::A, std::nullopt, RuleLimit::OncePerBattleRound});
    EXPECT_TRUE(stratagem_discounts(gs, Side::A, 1, {b.legion}, s).empty());
    // With no unit holding the rule on the battlefield (d193_tactician_none's TERMINATOR units), no change.
    Battle none = test_battle({"d193_strat", "d193_tactician_none"});
    GameState g2 = at(none.gs, Stage::Shoot, Side::A);
    EXPECT_TRUE(stratagem_discounts(g2, Side::A, 1, {none.legion}, stratagem_named(g2, Side::A, "d193_strat")).empty());
    // Refused: no names, names with the opponent's use, "any_target" without names.
    Json bad = test_record("d193_tactician").json;
    bad["effects"][0]["do"][0]["cp"]["wahapedia"] = Json::array();
    EXPECT_NE(record_refusal(bad), "accepted");
    bad = test_record("d193_tactician").json;
    bad["effects"][0]["do"][0]["cp"].erase("wahapedia");
    EXPECT_NE(record_refusal(bad), "accepted");
    bad = test_record("d193_tactician").json;
    bad["effects"][0]["do"][0]["cp"]["any_target"] = false;
    EXPECT_NE(record_refusal(bad), "accepted");
    // The review (D-193): a unit's rule reads the trigger's "units" on its holder too.
    for (const auto& [record, changed] : std::vector<std::pair<std::string, bool>>{{"d193_tactician_unit", true},
                                                                                   {"d193_tactician_unit_none", false}}) {
        SCOPED_TRACE(record);
        Battle u = test_battle({"d193_strat"}, {record});
        GameState g = at(u.gs, Stage::Shoot, Side::A);
        const UnitId l = u.legion;
        EXPECT_EQ(!stratagem_discounts(g, Side::A, 1, {l}, stratagem_named(g, Side::A, "d193_strat")).empty(), changed);
    }
}

// F3: a stratagem's core ability under a "while" of keywords alone, written into the models that have them.
TEST(D193_KeywordGrant, ACoreAbilityIsGrantedOnlyToAUnitWithTheKeywords) {
    for (const auto& [record, granted] :
         std::vector<std::pair<std::string, bool>>{{"d193_kill_team", true}, {"d193_kill_team_none", false}}) {
        SCOPED_TRACE(record);
        Battle b = test_battle({record});
        GameState gs = at(b.gs, Stage::EndOfFightPhase, Side::B);
        ASSERT_TRUE(use(gs, record, {b.legion}));
        settle(gs);
        const Unit* in = find_in_reserves(gs, b.legion);
        ASSERT_NE(in, nullptr);
        EXPECT_EQ(deep_strike_granted(*in), granted);
        EXPECT_EQ(Json(gs).get<GameState>(), gs);
    }
    // Still refused: a "while" that reads the unit's state.
    Json bad = test_record("d193_kill_team").json;
    bad["effects"][1]["while"] = Json{{"engaged", true}};
    EXPECT_NE(record_refusal(bad), "accepted");
    // The review (D-193): refused for selected units (the "while" would be read on them, not on the rule's unit).
    bad = test_record("d193_kill_team").json;
    bad["effects"][1]["who"] = "selected";
    bad["effects"][1]["do"] = Json::array({Json{{"select", {{"units", {{"side", "friendly"}}}, {"count", 1}}}},
                                           Json{{"grant", {{"core_ability", "Deep Strike"}}}}});
    EXPECT_NE(record_refusal(bad).find("D-193"), std::string::npos) << record_refusal(bad);
}
