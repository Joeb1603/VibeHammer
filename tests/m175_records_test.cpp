// M175 (D-191): the shared detachments of batch 4.3: Gladius Task Force and the fifteen 1-DP forces of the Space Marines
// catalogues (Anvil Siege Force aside), their rules, enhancements and stratagems (108 records in
// data/rules/imperium_space_marines/, read for every chapter's catalogue by their keys). Tactical Focus waits for M181 (a
// consolidation move of up to D3+3"), and Thief of Secrets, a Deathwatch enhancement sharing the Imperium's Sword row's
// empty text, for M177. The record forms they needed (D-191): a Normal move of up to M (F1), a fight on death that stays
// with its unit (F2), a TARGET that lost models to the attacks (F3), a stratagem's roll change (F4), 15.12's EFFECT as a
// step (F5), an end-of-phase rule made for each unit of a filter in a state (F6) and an attack's target within N" of the
// attacking unit (F7).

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
#include "core/engine/movement.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::add_test_record;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::model_of;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::small_battle;
using wh40k::test::test_record;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::weapon_of;
using Json = nlohmann::json;

namespace {

// ---- the factions: every catalogue's (the Space Marines' and the stock lists') ----

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        out.all = catalogue_factions(root, faction_index(root, load_factions(root)));
        return out;
    }();
    return f;
}

const Catalogue& space_marines() {
    const Faction* f = find_faction(factions().all, "imperium_space_marines");
    if (f == nullptr) throw DataError("no Space Marines faction");
    return *f->loaded.data;
}

// A Space Marines Strike Force roster of `detachment`: a Chaplain (the Warlord; BSData gives the Captain no list data),
// with `enhancement` (of that detachment) when given, so the inventory lists the detachment's rule, its stratagems and
// that enhancement.
ArmyList sm_list(const std::string& detachment, const std::string& enhancement = {}) {
    const Catalogue& c = space_marines();
    const CatalogueDatasheet* d = find_offered(c, "Chaplain");
    if (d == nullptr || !d->path) throw DataError("no Chaplain");
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(*d->path), *d->path);
    if (!chaplain) throw DataError("no default Chaplain (" + *d->path + ")");
    ArmyList l{"M175", "imperium_space_marines", {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    if (!enhancement.empty()) l.units[0].enhancement = ArmyEnhancement{enhancement, detachment, std::string("Chaplain")};
    return l;
}

// ---- the units ----

Json sm(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json("imperium_space_marines/" + file + ".json", models, x);
}
Json intercessors(float x = 10.0f) {
    return sm("intercessor_squad", {{"Intercessor Sergeant", 1, {"Bolt pistol", "Bolt Rifle", "Knives and Fists"}},
                                    {"Intercessor", 4, {"Knives and Fists", "Bolt pistol", "Bolt Rifle"}}},
              x);
}
Json captain(float x = 20.0f) { return sm("captain", {{"Captain", 1, {"Heavy Bolt Pistol", "Master-crafted bolter"}}}, x); }
Json infiltrators(float x = 30.0f) {
    return sm("infiltrator_squad", {{"Infiltrator Sergeant", 1, {"Marksman Bolt Carbine", "Bolt pistol", "Ceramite Fists"}},
                                    {"Infiltrator", 4, {"Marksman Bolt Carbine", "Bolt pistol", "Ceramite Fists"}}},
              x);
}
Json outriders(float x = 40.0f) {
    return sm("outrider_squad", {{"Outrider Sergeant", 1, {"Twin bolt rifle", "Chainsword", "Heavy Bolt Pistol"}},
                                 {"Outrider", 2, {"Chainsword", "Heavy Bolt Pistol", "Twin bolt rifle"}}},
              x);
}
Json aggressors(float x = 50.0f) {
    return sm("aggressor_squad", {{"Aggressor Sergeant", 1, {"Twin power fist", "Flamestorm Gauntlets (Aggressor Sergeant)"}},
                                  {"Aggressors", 2, {"Twin power fist", "Flamestorm Gauntlets"}}},
              x);
}
Json terminators(float x = 10.0f) {
    return sm("terminator_squad", {{"Terminator Sergeant", 1, {"Storm bolter", "Power fist"}},
                                   {"Terminator w/ Power Fist", 4, {"Power fist", "Storm bolter"}}},
              x);
}
Json redemptor(float x = 30.0f) {
    return sm("redemptor_dreadnought",
              {{"Redemptor Dreadnought", 1, {"Redemptor Fist", "Heavy Onslaught Gatling Cannon", "Heavy Flamer"}}}, x);
}
Json kill_team(float x = 20.0f) {
    // A KILL TEAM unit of one model type (the Fortis Kill Team takes ten of a fixed mix).
    return sm("deathwatch_veterans", {{"Veteran w/ boltgun and power weapon", 5, {"Boltgun", "Power weapon"}}}, x);
}
Json lancer(float x = 40.0f) {
    return sm("gladiator_lancer", {{"Gladiator Lancer", 1, {"Lancer Laser Destroyer", "Armoured Hull", "Defensive Array"}}}, x);
}
Json speeder(float x = 50.0f) {
    return sm("land_speeder", {{"Land Speeder", 1, {"Stormfury Missile Launcher", "Armoured Impact", "Multi-melta"}}}, x);
}
Json scouts(float x = 40.0f) {
    return sm("scout_squad", {{"Scout Sergeant", 1, {"Bolt pistol", "Boltgun", "Combat Knife"}},
                              {"Scouts w/ Boltgun", 4, {"Combat Knife", "Boltgun", "Bolt pistol"}}},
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

Json with(Json unit, const std::string& key, Json value) {
    unit[key] = std::move(value);
    return unit;
}
Json bearing(Json unit, const std::string& name, const std::string& model) {
    return with(std::move(unit), "enhancement", Json{{"name", name}, {"model", model}});
}

// Side A the Space Marines (the detachment's, and the enhancement's when given), side B the stock Tyranids; with
// `doctrines`, D-180's test definitions of the three Combat Doctrines (M178 writes the army rule that defines them).
Json battle_json(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& enhancement = {}, bool doctrines = false) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    add_army_rules(scenario, sm_list(detachment, enhancement), tyranids_strike_force(), factions().all, factions().resolve);
    if (doctrines) add_test_record(scenario, Side::A, "d180_doctrines", {});
    return scenario;
}
GameState battle(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& enhancement = {}, bool doctrines = false) {
    return build(battle_json(detachment, a, b, enhancement, doctrines));
}

// ---- the records ----

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}
const RuleRecord& record_of(const GameState& gs, const std::string& name) { return gs.army_rules->records.at(record_index(gs, name)); }

Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules/imperium_space_marines" / (file + ".json"));
}
RuleRecord parsed(const std::string& file) { return parse_rule_record(record_json(file), file); }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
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

std::string use_problem(const GameState& gs, Side side, const std::string& name, const StratagemMoment& m, UnitId target) {
    return faction_stratagem_problem(gs, side, stratagem_named(gs, side, name), m, {target}, std::nullopt).value_or("");
}

// The stratagem used now on `targets` (its effects without steps hold from now; its steps queued).
bool use(GameState& gs, const std::string& name, const std::vector<UnitId>& targets, Side side = Side::A) {
    detail::Events events;
    return detail::start_faction_stratagem(gs, side, stratagem_named(gs, side, name), targets, std::nullopt, events);
}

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

// By value: the tests read records parsed in place (a temporary).
template <class T>
T step(const RecordEffect& e, std::size_t i) {
    return std::get<T>(e.steps.at(i));
}
template <class T>
T block(const RecordEffect& e, std::size_t i = 0) {
    return std::get<T>(e.blocks.at(i));
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// The 108 records of M175.
const std::vector<std::string>& m175_files() {
    static const std::vector<std::string> files{
        "a_worthy_death", "adamantine_terror", "adaptive_strategy", "adaptive_tactics", "adept_of_the_codex",
        "aggressive_disembarkation", "annihilating_force", "annihilating_force_siege", "armour_of_contempt",
        "armour_of_contempt_assault_brethren", "armour_of_contempt_black_spear", "armour_of_contempt_blade_of_ultramar",
        "armour_of_contempt_devastator_brethren", "armour_of_contempt_tactical_brethren", "armoured_impact",
        "artificer_armour", "artificer_sarcophagus", "assault_mastery", "auspex_triangulation_shrines", "beacon_angelis",
        "blackstar_extraction", "champion_of_the_first_company", "codex_discipline", "codex_fire_patterns",
        "combined_deployment", "corporeum_reliquary", "courage_and_honour", "cyber_familiar", "damocles_class_uplink",
        "death_blow", "devastator_mastery", "domination_fire", "dragonfire_rounds", "dragonfire_rounds_black_spear",
        "duty_in_death", "duty_is_never_done", "enduring_vengeance", "execute_and_redeploy", "exemplary_vigilance",
        "for_the_emperor", "furious_assault", "gene_wrought_might", "gunnery_honours", "gunship_extraction",
        "hail_of_vengeance", "headhunter_doctrine", "hellfire_rounds", "hellfire_rounds_black_spear",
        "honour_of_vigilance", "hurtling_targets", "immovable_conquerors", "imperiums_sword", "indefatigable_fortitude",
        "indomitable_defence", "ironstorm_auto_targeters", "kraken_rounds", "laurels_of_triumph", "laurels_of_vigilance",
        "layered_ceramite", "lightning_fast_strike", "linebreaker_onslaught", "martial_paragon", "master_forged_firearms",
        "masterful_tactics", "merciless_veterans", "mercy_is_weakness", "might_of_angels", "might_of_the_machine_spirit",
        "mission_tactics", "mortis_snares", "narthecis_gauntlet", "point_blank_brutality", "purgation_push",
        "redoubtable_machine_spirit", "relentless_advance", "relentless_assault", "relentless_assault_firestorm",
        "responsive_tactics", "seal_of_shrouding", "shadow_masters", "spearpoint_war_leader", "stand_unyielding",
        "standard_of_the_emperor_ascendant", "storm_and_secure", "storm_of_devastation", "storm_of_fire",
        "strike_from_the_shadows", "strike_from_the_shadows_shock", "sudden_onslaught", "supercharged_engines",
        "suppression_volleys", "tactical_dreadnought_fortitude", "tactical_insight", "tactical_mastery",
        "tactical_withdrawal", "tempered_in_battle", "transhuman_reactions", "transhuman_swiftness",
        "ultramarian_adaptivity", "umbral_evasion", "unstoppable_advance", "vanguard_ambushers",
        "venator_omni_auspex_shadow", "venator_omni_auspex_shock", "venerable_champion", "walking_fortress",
        "wind_swift_evasion", "wrath_of_the_chapter"};
    return files;
}

}  // namespace

// ==== The survey: every M175 row is applied (Tactical Focus by M181, D-198; Thief of Secrets' key by M177) ====

TEST(D191_Survey, EveryM175RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch43_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::set<std::string> catalogues;
    for (const Json& c : survey.at("catalogues")) catalogues.insert(c.get<std::string>());
    // Each key's status in the twelve catalogues, by (hash, kind).
    std::map<std::pair<std::string, std::string>, std::vector<std::pair<std::string, std::string>>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (catalogues.count(entry.at("catalogue").get<std::string>()) == 0) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].emplace_back(
                r.at("key").value("name", std::string()), r.at("status").get<std::string>());
        }
    }
    int rows = 0;
    int applied = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M175") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        ASSERT_NE(it, status.end());
        for (const auto& [key, s] : it->second) {
            SCOPED_TRACE(key);
            // Thief of Secrets (Black Spear Task Force's, a Deathwatch enhancement with the same empty text) is M177's
            // record (D-193); Tactical Focus is M181's (a consolidation move of up to D3+3", D-198).
            EXPECT_EQ(s, "record");
        }
        ++applied;
    }
    EXPECT_EQ(rows, 92);
    EXPECT_EQ(applied, 92);
}

TEST(D191_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m175_files().size(), 108u);
    for (const std::string& file : m175_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

TEST(D191_Survey, EveryKeyHasOneRecord) {
    // A record's key is the catalogue's: the stratagems by their Wahapedia ids (one per detachment that lists the text).
    std::set<std::string> keys;
    for (const std::string& file : m175_files()) {
        const RuleRecord r = parsed(file);
        EXPECT_TRUE(keys.insert(r.key.id).second) << file << ": a key has one record";
    }
}

// ==== The detachment rules ====

TEST(AR_AssaultMastery, TheAssaultDoctrineCanBeSelectedOnceMore) {
    const RuleRecord r = parsed("assault_mastery");
    const auto& x = block<RecordDoctrine>(r.effects.front());
    EXPECT_EQ(x.extra, std::vector<std::string>{"assault"});
    EXPECT_FALSE(x.one_of);
    GameState gs = battle("Assault Brethren", {intercessors()}, {termagants()}, {}, true);
    EXPECT_TRUE(doctrine_selectable(gs, Side::A, "assault"));
}

TEST(AR_DevastatorMastery, TheDevastatorDoctrineCanBeSelectedOnceMore) {
    EXPECT_EQ(block<RecordDoctrine>(parsed("devastator_mastery").effects.front()).extra, std::vector<std::string>{"devastator"});
}

TEST(AR_TacticalMastery, TheTacticalDoctrineCanBeSelectedOnceMore) {
    EXPECT_EQ(block<RecordDoctrine>(parsed("tactical_mastery").effects.front()).extra, std::vector<std::string>{"tactical"});
}

TEST(AR_CodexDiscipline, OneOfTheThreeDoctrinesCanBeSelectedOnceMore) {
    const auto& x = block<RecordDoctrine>(parsed("codex_discipline").effects.front());
    EXPECT_EQ(x.extra, (std::vector<std::string>{"assault", "devastator", "tactical"}));
    EXPECT_TRUE(x.one_of);
}

TEST(AR_MissionTactics, KillTeamsGainAnAbilityByTheirDoctrineAndDeathwatchAlliesAreMustered) {
    const RuleRecord r = parsed("mission_tactics");
    ASSERT_TRUE(r.muster);
    ASSERT_TRUE(r.muster->allies);
    EXPECT_EQ(r.muster->allies->points, 500);
    EXPECT_TRUE(r.muster->allies->not_warlord);
    GameState gs = battle("Deathwatch Support", {kill_team(), intercessors(40)}, {carnifex(25)}, {}, true);
    Unit& k = unit_with(gs, Side::A, "Veteran w/ boltgun and power weapon");
    const Model& m = k.models.front();
    EXPECT_FALSE(grants<ability::SustainedHits>(gs, k, m, "Boltgun"));
    doctrine_on(gs, k.id, "devastator");
    EXPECT_TRUE(grants<ability::SustainedHits>(gs, *gs.find_unit(k.id), m, "Boltgun"));
    gs.rule_effects.clear();
    doctrine_on(gs, k.id, "tactical");
    EXPECT_TRUE(grants<ability::LethalHits>(gs, *gs.find_unit(k.id), m, "Boltgun"));
    // Purgatus Tactics (F7): [PRECISION] only for attacks at an enemy unit within 9" of the Kill Team.
    gs.rule_effects.clear();
    doctrine_on(gs, k.id, "assault");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    row_at(*gs.find_unit(k.id), 20, 10);
    row_at(c, 20, 10.0f + 1.0f + mm_to_inches(m.base.diameter_mm) + 5.0f);  // about 5" away
    const auto precise = [&gs, &k, &c] {
        const AttackProfile p = attack_profile(gs, gs.find_unit(k.id)->models.front(), "Boltgun", c, kShooting);
        return std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                           [](const WeaponAbility& a) { return std::holds_alternative<ability::Precision>(a); });
    };
    EXPECT_TRUE(precise());
    row_at(c, 20, 30);  // about 20" away
    EXPECT_FALSE(precise());
    // Intercessors are no KILL TEAM.
    Unit& i = unit_with(gs, Side::A, "Intercessor Sergeant");
    doctrine_on(gs, i.id, "tactical");
    EXPECT_FALSE(grants<ability::LethalHits>(gs, *gs.find_unit(i.id), i.models.front(), "Bolt Rifle"));
}

TEST(AR_CombinedDeployment, ATransportsTargetIsAssailedForUnitsThatDisembarked) {
    const RuleRecord r = parsed("combined_deployment");
    const RecordSelect& s = step<RecordSelect>(r.effects.at(0), 0);
    EXPECT_EQ(s.as, "assailed");
    EXPECT_TRUE(s.hit);
    EXPECT_TRUE(r.effects.at(0).optional);
    const RecordGrant& g = block<RecordGrant>(r.effects.at(1));
    EXPECT_EQ(g.attacks.target.selected, "assailed");
    ASSERT_TRUE(g.attacks.attacker);
    EXPECT_EQ(g.attacks.attacker->this_turn, std::vector<RecordEvent>{RecordEvent::Disembarked});
}

TEST(AR_WalkingFortress, AfterANormalMoveGravisRangedAttacksLoseHeavyAndHavePlusOneToHit) {
    GameState gs = battle("Gravis Linebreaker Force", {aggressors()}, {termagants()});
    Unit& a = unit_with(gs, Side::A, "Aggressor Sergeant");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& m = a.models.front();
    const int before = attack_profile(gs, m, "Flamestorm Gauntlets (Aggressor Sergeant)", t, kShooting).hit_modifier;
    gs.find_unit(a.id)->turn_flags.made_normal_move = true;
    EXPECT_EQ(attack_profile(gs, m, "Flamestorm Gauntlets (Aggressor Sergeant)", t, kShooting).hit_modifier, before + 1);
    EXPECT_TRUE(std::holds_alternative<RecordRemoveAbility>(parsed("walking_fortress").effects.front().blocks.at(0)));
}

TEST(AR_IndomitableDefence, GravisOnAnObjectiveAreHarderToWoundByStrongerAttacks) {
    const RuleRecord r = parsed("indomitable_defence");
    const RecordModify& x = block<RecordModify>(r.effects.front());
    EXPECT_TRUE(x.attacks.against);
    EXPECT_TRUE(x.attacks.s_greater_than_t);
    ASSERT_TRUE(r.effects.front().while_unit);
    EXPECT_TRUE(r.effects.front().while_unit->objective.has_value());
}

TEST(AR_EnduringVengeance, DreadnoughtsReRollHitRollsOfOne) {
    GameState gs = battle("Ironclad Champions", {redemptor(), intercessors()});
    EXPECT_TRUE(rerolls(gs, unit_with(gs, Side::A, "Redemptor Dreadnought"), RecordRoll::Hit));
    const RecordReroll& x = block<RecordReroll>(parsed("enduring_vengeance").effects.front());
    EXPECT_EQ(x.dice, RecordDice::Ones);
    ASSERT_TRUE(x.attacks.attacker);
    EXPECT_EQ(x.attacks.attacker->keywords, (std::vector<std::string>{"ADEPTUS ASTARTES", "DREADNOUGHT"}));
}

TEST(AR_IronstormAutoTargeters, VehiclesButWalkersReRollOneHitAndOneWound) {
    const RuleRecord r = parsed("ironstorm_auto_targeters");
    // D-270: one hit roll and one wound roll each time the unit shoots: two optional effects, each once per phase (as
    // D-195's Aqullon Optics), not one effect that re-rolled one die of each roll of each batch.
    ASSERT_EQ(r.effects.size(), 2u);
    for (const RecordEffect& e : r.effects) {
        EXPECT_EQ(e.limit, RuleLimit::OncePerPhase);
        EXPECT_EQ(e.blocks.size(), 1u);
        EXPECT_EQ(block<RecordReroll>(e, 0).dice, RecordDice::One);
        EXPECT_EQ(block<RecordReroll>(e, 0).attacks.attacker->not_keywords, std::vector<std::string>{"WALKER"});
    }
    EXPECT_EQ(block<RecordReroll>(r.effects[0], 0).roll, RecordRoll::Hit);
    EXPECT_EQ(block<RecordReroll>(r.effects[1], 0).roll, RecordRoll::Wound);
    GameState gs = battle("Ironstorm Spearhead", {lancer(), redemptor(10)});
    EXPECT_TRUE(rerolls(gs, unit_with(gs, Side::A, "Gladiator Lancer"), RecordRoll::Hit));
}

TEST(AR_ShadowMasters, AfterShootingHiddenStillOrANormalMoveAndNoCharge) {
    const RuleRecord r = parsed("shadow_masters");
    const RecordEffect& e = r.effects.front();
    EXPECT_EQ(step<RecordChoose>(e, 0).options, 2u);
    EXPECT_TRUE(std::holds_alternative<RecordKeepHidden>(e.steps.at(1)));
    EXPECT_EQ(e.step_option.at(1), 1u);
    EXPECT_EQ(step<RecordMoveStep>(e, 2).up_to, DiceExpr(1, 6, 0));
    EXPECT_EQ(e.step_option.at(2), 2u);
    EXPECT_TRUE(block<RecordIneligible>(e).charge);
    EXPECT_EQ(e.block_option.at(0), 2u);
}

TEST(AR_VanguardAmbushers, AHiddenPhobosUnitReRollsWoundRollsOfOneUntilTheEndOfTheTurn) {
    const RuleRecord r = parsed("vanguard_ambushers");
    const RecordEffect& e = r.effects.front();
    ASSERT_TRUE(e.trigger);
    ASSERT_TRUE(e.trigger->units);
    EXPECT_EQ(e.trigger->units->hidden, std::optional<bool>(true));
    EXPECT_EQ(e.lifetime, RuleLifetime::Turn);
    EXPECT_EQ(block<RecordReroll>(e).dice, RecordDice::Ones);
}

TEST(AR_LightningFastStrike, MountedAndSpeedersHavePlusTwoMove) {
    GameState gs = battle("Stormlance Task Force", {outriders(), speeder(), intercessors()});
    Unit& o = unit_with(gs, Side::A, "Outrider Sergeant");
    Unit& s = unit_with(gs, Side::A, "Land Speeder");
    Unit& i = unit_with(gs, Side::A, "Intercessor Sergeant");
    EXPECT_EQ(record_shift(gs, o, o.models.front(), ModifiedValue::Move, "Lightning-Fast Strike"), 2);
    EXPECT_EQ(record_shift(gs, s, s.models.front(), ModifiedValue::Move, "Lightning-Fast Strike"), 2);
    EXPECT_EQ(record_shift(gs, i, i.models.front(), ModifiedValue::Move, "Lightning-Fast Strike"), 0);
}

TEST(AR_WrathOfTheChapter, TacticusUnitsReRollOneAdvanceDie) {
    GameState gs = battle("Tacticus Attack Force", {intercessors(), aggressors()});
    EXPECT_TRUE(rerolls(gs, unit_with(gs, Side::A, "Intercessor Sergeant"), RecordRoll::Advance));
    EXPECT_FALSE(rerolls(gs, unit_with(gs, Side::A, "Aggressor Sergeant"), RecordRoll::Advance));
}

TEST(AR_CodexFirePatterns, TacticusRapidFireAtFullRange) {
    const RuleRecord r = parsed("codex_fire_patterns");
    EXPECT_TRUE(std::holds_alternative<RecordRapidFireRange>(r.effects.front().blocks.at(0)));
    EXPECT_EQ(r.effects.front().while_unit->keywords, std::vector<std::string>{"TACTICUS"});
}

TEST(AR_DeathBlow, TerminatorsHavePlusOneToChargeRolls) {
    GameState gs = battle("Terminator Storm Force", {terminators(), intercessors(40)});
    EXPECT_EQ(record_charge_bonus(gs, unit_with(gs, Side::A, "Terminator Sergeant"), {}), 1);
    EXPECT_EQ(record_charge_bonus(gs, unit_with(gs, Side::A, "Intercessor Sergeant"), {}), 0);
}

// ==== The enhancements ====

TEST(AR_FuriousAssault, MeleeAttacksAtUnitsOtherThanMonstersAndVehiclesHaveSustainedHits) {
    GameState gs = battle("Assault Brethren", {bearing(captain(), "Furious Assault (Upgrade)", "Captain")},
                          {termagants(), carnifex(40)}, "Furious Assault (Upgrade)");
    const RecordGrant& g = block<RecordGrant>(record_of(gs, "Furious Assault (Upgrade)").effects.front());
    EXPECT_EQ(g.attacks.type, std::optional<WeaponKind>(WeaponKind::Melee));
    EXPECT_EQ(g.attacks.target.not_keywords, (std::vector<std::string>{"MONSTER", "VEHICLE"}));
}

TEST(AR_ImperiumsSword, TheBearerHasTheSwordsProfile) {
    const RuleRecord r = parsed("imperiums_sword");
    EXPECT_EQ(r.key.id, "342a-2485-9ec0-b0a3");
    EXPECT_EQ(r.hash, "fnv1a64:cbf29ce484222325");  // BSData's empty text: the profile is Wahapedia's
    GameState gs = battle("Assault Brethren", {bearing(captain(), "Imperium's Sword", "Captain")}, {termagants()},
                          "Imperium's Sword");
    const Model& m = unit_with(gs, Side::A, "Captain").models.front();
    const auto it = std::find_if(m.weapons.begin(), m.weapons.end(), [](const Weapon& w) { return w.name == "Imperium's Sword"; });
    ASSERT_NE(it, m.weapons.end());
    const WeaponProfile& p = it->profiles.front();
    EXPECT_EQ(p.kind, WeaponKind::Melee);
    EXPECT_EQ(p.attacks, DiceExpr::fixed(6));
    EXPECT_EQ(p.strength, 7);
    EXPECT_EQ(p.armour_penetration, -3);
    EXPECT_EQ(p.damage, DiceExpr::fixed(3));
}

TEST(AR_VenatorOmniAuspex, WoundRollsOfOneAtHiddenTargetsOrOneAndTwoInTheAssaultDoctrine) {
    for (const std::string file : {"venator_omni_auspex_shadow", "venator_omni_auspex_shock"}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        EXPECT_EQ(r.hash, "fnv1a64:cbf29ce484222325");  // BSData's empty text: Wahapedia's
        ASSERT_EQ(r.effects.size(), 2u);
        EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).dice, RecordDice::Ones);
        EXPECT_TRUE(block<RecordReroll>(r.effects.at(0)).attacks.hidden);
        EXPECT_EQ(block<RecordReroll>(r.effects.at(1)).dice, RecordDice::OnesAndTwos);
        EXPECT_EQ(r.effects.at(1).while_unit->doctrine, "assault");
        EXPECT_TRUE(r.effects.at(0).optional);
    }
    EXPECT_EQ(record_json("venator_omni_auspex_shadow").at("effects"), record_json("venator_omni_auspex_shock").at("effects"));
}

TEST(AR_BeaconAngelis, KillTeamsHaveDeepStrikeAndRapidIngressCostsOneLess) {
    const RuleRecord r = parsed("beacon_angelis");
    EXPECT_EQ(r.effects.at(1).stratagem_cost, std::optional<int>(-1));
    EXPECT_EQ(r.effects.at(1).cost_stratagems, std::vector<Stratagem>{Stratagem::RapidIngress});
    GameState gs = battle("Deathwatch Support", {bearing(kill_team(), "Beacon Angelis", "Veteran w/ boltgun and power weapon")}, {termagants()},
                          "Beacon Angelis");
    EXPECT_TRUE(has_deep_strike(unit_with(gs, Side::A, "Veteran w/ boltgun and power weapon")));
}

TEST(AR_HonourOfVigilance, RangedLethalHitsAndInTheDevastatorDoctrineOneAdvanceDieReRolled) {
    GameState gs = battle("Devastator Brethren", {bearing(captain(), "Honour of Vigilance", "Captain")}, {termagants()},
                          "Honour of Vigilance", true);
    Unit& c = unit_with(gs, Side::A, "Captain");
    EXPECT_TRUE(grants<ability::LethalHits>(gs, c, c.models.front(), "Master-crafted bolter"));
    EXPECT_FALSE(rerolls(gs, c, RecordRoll::Advance));
    doctrine_on(gs, c.id, "devastator");
    EXPECT_TRUE(rerolls(gs, *gs.find_unit(c.id), RecordRoll::Advance));
}

TEST(AR_MasterForgedFirearms, TheBearersRangedWeaponsButPsychicHavePlusOneASApAndD) {
    GameState gs = battle("Devastator Brethren", {bearing(captain(), "Master-Forged Firearms", "Captain")}, {termagants()},
                          "Master-Forged Firearms");
    Unit& c = unit_with(gs, Side::A, "Captain");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    GameState plain = battle("Devastator Brethren", {captain()}, {termagants()});
    const AttackProfile with = attack_profile(gs, c.models.front(), "Master-crafted bolter", t, kShooting);
    const AttackProfile without = attack_profile(plain, unit_with(plain, Side::A, "Captain").models.front(),
                                                 "Master-crafted bolter", unit_with(plain, Side::B, "Termagants"), kShooting);
    EXPECT_EQ(with.strength, without.strength + 1);
    EXPECT_EQ(with.armour_penetration, without.armour_penetration - 1);
    for (const RecordBlock& b : record_of(gs, "Master-Forged Firearms").effects.front().blocks) {
        EXPECT_EQ(std::get<RecordModify>(b).attacks.without.size(), 1u);  // excluding [PSYCHIC] weapons
    }
}

TEST(AR_DamoclesClassUplink, FromItsTransportTheBearerSelectsInfantryForADoctrine) {
    const RuleRecord r = parsed("damocles_class_uplink");
    const RecordEffect& e = r.effects.front();
    EXPECT_EQ(step<RecordSelect>(e, 0).from, RecordFrom::Transport);
    EXPECT_EQ(step<RecordSelect>(e, 0).units.within_in, 6);
    EXPECT_TRUE(std::holds_alternative<RecordDoctrineStep>(e.steps.at(1)));
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextCommandPhase);
}

TEST(AR_LinebreakerOnslaught, AfterDisembarkingOneChargeDieReRolledAndNoSnapShootingAtIt) {
    const RuleRecord r = parsed("linebreaker_onslaught");
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).roll, RecordRoll::Charge);
    EXPECT_TRUE(block<RecordOverwatch>(r.effects.at(1)).forbidden);
    GameState gs = battle("Gauntlet Task Force", {bearing(captain(), "Linebreaker Onslaught", "Captain")}, {termagants()},
                          "Linebreaker Onslaught");
    Unit& c = unit_with(gs, Side::A, "Captain");
    EXPECT_FALSE(record_overwatch_forbidden(gs, c));
    gs.find_unit(c.id)->turn_flags.disembarked = true;
    EXPECT_TRUE(record_overwatch_forbidden(gs, *gs.find_unit(c.id)));
    EXPECT_TRUE(rerolls(gs, *gs.find_unit(c.id), RecordRoll::Charge));
}

TEST(AR_AdeptOfTheCodex, TheTacticalDoctrineIsAlwaysActiveForTheBearersUnit) {
    EXPECT_EQ(block<RecordDoctrine>(parsed("adept_of_the_codex").effects.front()).active, std::vector<std::string>{"tactical"});
    GameState gs = battle("Gladius Task Force", {bearing(captain(), "Adept of the Codex", "Captain")}, {termagants()},
                          "Adept of the Codex", true);
    EXPECT_TRUE(doctrine_active(gs, unit_with(gs, Side::A, "Captain"), "tactical"));
}

TEST(AR_TacticalInsight, TheTacticalDoctrineIsAlwaysActiveForTheBearersUnit) {
    EXPECT_EQ(record_json("tactical_insight").at("effects"), record_json("adept_of_the_codex").at("effects"));
}

TEST(AR_ArtificerArmour, TheBearerHasA2PlusSaveAndFeelNoPain5Plus) {
    GameState gs = battle("Gladius Task Force", {bearing(captain(), "Artificer Armour", "Captain")}, {termagants()},
                          "Artificer Armour");
    Unit& c = unit_with(gs, Side::A, "Captain");
    EXPECT_EQ(save_characteristic(gs, c, c.models.front()), std::optional<int>(2));
    EXPECT_EQ(model_feel_no_pain(gs, c, c.models.front()), std::optional<int>(5));
}

TEST(AR_LaurelsOfTriumph, TheBearersMeleeAttacksHavePlusOneSAndApAndTwiceInTheAssaultDoctrine) {
    GameState gs = battle("Gladius Task Force", {bearing(captain(), "Laurels of Triumph", "Captain")}, {termagants()},
                          "Laurels of Triumph", true);
    Unit& c = unit_with(gs, Side::A, "Captain");
    const Model& m = c.models.front();
    EXPECT_EQ(record_shift(gs, c, m, ModifiedValue::Strength, "Laurels of Triumph", WeaponKind::Melee), 1);
    doctrine_on(gs, c.id, "assault");
    EXPECT_EQ(record_shift(gs, *gs.find_unit(c.id), m, ModifiedValue::Strength, "Laurels of Triumph", WeaponKind::Melee), 2);
    EXPECT_EQ(record_shift(gs, *gs.find_unit(c.id), m, ModifiedValue::Strength, "Laurels of Triumph", WeaponKind::Ranged), 0);
}

TEST(AR_StandardOfTheEmperorAscendant, TheBearersOcLdAndFeelNoPainAndOnceABattleTheUnitsPlusOneAttack) {
    const RuleRecord r = parsed("standard_of_the_emperor_ascendant");
    EXPECT_EQ(r.effects.at(1).limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(r.effects.at(1).optional);
    GameState gs = battle("Gladius Task Force", {bearing(captain(), "Standard of the Emperor Ascendant", "Captain")},
                          {termagants()}, "Standard of the Emperor Ascendant");
    Unit& c = unit_with(gs, Side::A, "Captain");
    EXPECT_EQ(record_shift(gs, c, c.models.front(), ModifiedValue::ObjectiveControl, "Standard of the Emperor Ascendant"), 1);
    EXPECT_EQ(model_feel_no_pain(gs, c, c.models.front()), std::optional<int>(5));
}

TEST(AR_IndefatigableFortitude, AttacksWithSGreaterThanTHaveMinusOneToWound) {
    const RecordModify& x = block<RecordModify>(parsed("indefatigable_fortitude").effects.front());
    EXPECT_TRUE(x.attacks.against);
    EXPECT_TRUE(x.attacks.s_greater_than_t);
}

TEST(AR_RelentlessAdvance, TheUnitHasScouts5) {
    GameState gs = battle("Gravis Linebreaker Force", {bearing(captain(), "Relentless Advance", "Captain")}, {termagants()},
                          "Relentless Advance");
    EXPECT_EQ(scout_move_mm(unit_with(gs, Side::A, "Captain")), std::optional<float>(wh40k::test::in(5)));
}

TEST(AR_SpearpointWarLeader, TheUnitHasScouts6) {
    GameState gs = battle("Tacticus Attack Force", {bearing(captain(), "Spearpoint War Leader", "Captain")}, {termagants()},
                          "Spearpoint War Leader");
    EXPECT_EQ(scout_move_mm(unit_with(gs, Side::A, "Captain")), std::optional<float>(wh40k::test::in(6)));
}

TEST(AR_ImmovableConquerors, TheUnitHasPlusOneOc) {
    GameState gs = battle("Gravis Siege Force", {bearing(aggressors(), "Immovable Conquerors (Upgrade)", "Aggressor Sergeant")},
                          {termagants()}, "Immovable Conquerors (Upgrade)");
    Unit& c = unit_with(gs, Side::A, "Aggressor Sergeant");
    EXPECT_EQ(record_shift(gs, c, c.models.front(), ModifiedValue::ObjectiveControl, "Immovable Conquerors (Upgrade)"), 1);
}

TEST(AR_NarthecisGauntlet, InTheCommandPhaseTheUnitHealsD3PlusOne) {
    const RecordEffect e = parsed("narthecis_gauntlet").effects.front();
    EXPECT_EQ(step<RecordHeal>(e, 0).amount, DiceExpr(1, 3, 1));
}

TEST(AR_ArtificerSarcophagus, AttacksAtTheUnitHaveMinusOneDamage) {
    const RecordModify& x = block<RecordModify>(parsed("artificer_sarcophagus").effects.front());
    EXPECT_EQ(x.value, ModifiedValue::Damage);
    EXPECT_TRUE(x.attacks.against);
}

TEST(AR_VenerableChampion, AuraHitRollsOfOneReRolled) {
    const RecordEffect e = parsed("venerable_champion").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Aura);
    EXPECT_EQ(block<RecordReroll>(e).roll, RecordRoll::Hit);
    EXPECT_EQ(block<RecordReroll>(e).dice, RecordDice::Ones);
}

TEST(AR_TemperedInBattle, AuraOneLeadershipDieReRolled) {
    const RecordEffect e = parsed("tempered_in_battle").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Aura);
    EXPECT_EQ(block<RecordReroll>(e).roll, RecordRoll::Leadership);
    EXPECT_EQ(block<RecordReroll>(e).dice, RecordDice::One);
}

TEST(AR_GunneryHonours, TheVehiclesRangedWeaponsHaveHeavy) {
    GameState gs = battle("Ironstorm Spearhead", {bearing(lancer(), "Gunnery Honours (Upgrade)", "Gladiator Lancer")},
                          {termagants()}, "Gunnery Honours (Upgrade)");
    Unit& l = unit_with(gs, Side::A, "Gladiator Lancer");
    EXPECT_TRUE(grants<ability::Heavy>(gs, l, l.models.front(), "Defensive Array"));  // [RAPID FIRE 6] of its own
    EXPECT_FALSE(grants<ability::Heavy>(gs, l, l.models.front(), "Armoured Hull"));
    GameState plain = battle("Ironstorm Spearhead", {lancer()});
    Unit& p = unit_with(plain, Side::A, "Gladiator Lancer");
    EXPECT_FALSE(grants<ability::Heavy>(plain, p, p.models.front(), "Defensive Array"));
}

TEST(AR_RedoubtableMachineSpirit, A5PlusInvulnerableSaveAndOneWoundHealedAtTheEndOfTheCommandPhase) {
    GameState gs = battle("Ironstorm Spearhead", {bearing(lancer(), "Redoubtable Machine Spirit (Upgrade)", "Gladiator Lancer")},
                          {termagants()}, "Redoubtable Machine Spirit (Upgrade)");
    Unit& l = unit_with(gs, Side::A, "Gladiator Lancer");
    EXPECT_EQ(invuln_save_characteristic(gs, l, l.models.front()), std::optional<int>(5));
    EXPECT_EQ(step<RecordHeal>(record_of(gs, "Redoubtable Machine Spirit (Upgrade)").effects.at(1), 0).amount, DiceExpr::fixed(1));
}

TEST(AR_ExecuteAndRedeploy, AfterShootingANormalMoveOfUpTo6AndNoCharge) {
    const RecordEffect e = parsed("execute_and_redeploy").effects.front();
    EXPECT_EQ(step<RecordMoveStep>(e, 0).up_to, DiceExpr::fixed(6));
    EXPECT_TRUE(block<RecordIneligible>(e).charge);
    EXPECT_TRUE(e.optional);
}

TEST(AR_SealOfShrouding, NoSnapShootingAtTheUnit) {
    GameState gs = battle("Phobos Shock Force", {bearing(captain(), "Seal of Shrouding", "Captain")}, {termagants()},
                          "Seal of Shrouding");
    EXPECT_TRUE(record_overwatch_forbidden(gs, unit_with(gs, Side::A, "Captain")));
}

TEST(AR_AuspexTriangulationShrines, AVisibleEnemyWithin12HasPlus3DetectionRange) {
    const RecordEffect e = parsed("auspex_triangulation_shrines").effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_EQ(step<RecordSelect>(e, 0).units.within_in, 12);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::DetectionRange);
}

TEST(AR_SuperchargedEngines, AMountedUnitReRollsItsAdvanceRoll) {
    GameState gs = battle("Stormlance Task Force", {bearing(outriders(), "Supercharged Engines (Upgrade)", "Outrider Sergeant")},
                          {termagants()}, "Supercharged Engines (Upgrade)");
    EXPECT_TRUE(rerolls(gs, unit_with(gs, Side::A, "Outrider Sergeant"), RecordRoll::Advance));
}

TEST(AR_LaurelsOfVigilance, OnceABattleRoundFireOverwatchOrHeroicInterventionOneLessNearBattleline) {
    const RecordEffect e = parsed("laurels_of_vigilance").effects.front();
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(-1));
    EXPECT_EQ(e.cost_stratagems, (std::vector<Stratagem>{Stratagem::FireOverwatch, Stratagem::HeroicIntervention}));
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
}

TEST(AR_MartialParagon, OneHitAndOneWoundDieReRolled) {
    GameState gs = battle("Tacticus Attack Force", {bearing(captain(), "Martial Paragon", "Captain")}, {termagants()},
                          "Martial Paragon");
    Unit& c = unit_with(gs, Side::A, "Captain");
    EXPECT_TRUE(rerolls(gs, c, RecordRoll::Hit));
    EXPECT_TRUE(rerolls(gs, c, RecordRoll::Wound));
    // D-270: one of each per phase, as Ironstorm Auto-Targeters.
    const RuleRecord r = parsed("martial_paragon");
    ASSERT_EQ(r.effects.size(), 2u);
    for (const RecordEffect& e : r.effects) EXPECT_EQ(e.limit, RuleLimit::OncePerPhase);
}

TEST(AR_CyberFamiliar, AfterDeploymentUpToThreeUnitsRedeployedIntoReservesToo) {
    const RecordEffect e = parsed("cyber_familiar").effects.front();
    EXPECT_EQ(step<RecordRedeploy>(e, 0).up_to, 3);
    EXPECT_TRUE(step<RecordRedeploy>(e, 0).reserves);
}

TEST(AR_ChampionOfTheFirstCompany, MeleeWeaponsHaveLethalHits) {
    GameState gs = battle("Terminator Storm Force",
                          {bearing(sm("captain_in_terminator_armour", {{"Captain in Terminator Armour", 1, {"Storm bolter", "Relic Weapon"}}}, 20),
                                   "Champion of the First Company", "Captain in Terminator Armour")},
                          {termagants()}, "Champion of the First Company");
    Unit& c = unit_with(gs, Side::A, "Captain in Terminator Armour");
    EXPECT_TRUE(grants<ability::LethalHits>(gs, c, c.models.front(), "Relic Weapon"));
    EXPECT_FALSE(grants<ability::LethalHits>(gs, c, c.models.front(), "Storm bolter"));
}

TEST(AR_CorporeumReliquary, TheUnitCanArriveFromTheFirstBattleRound) {
    EXPECT_EQ(block<RecordSetUpPermission>(parsed("corporeum_reliquary").effects.front()).from_round, 1);
}

// ==== The stratagems ====

namespace {

UnitId id_of(GameState& gs, Side side, const std::string& type) { return unit_with(gs, side, type).id; }

const RecordStratagem& stratagem_of(const RuleRecord& r) {
    if (!r.stratagem) throw std::logic_error("not a stratagem");
    return *r.stratagem;
}

}  // namespace

// A text listed by several detachments (Armour of Contempt by six; nine texts in all) is a record per Wahapedia id: the
// same record each time.
TEST(D191_Stratagems, EveryRecordOfOneTextIsTheSame) {
    std::map<std::string, std::vector<std::string>> by_hash;
    std::set<std::string> ids;
    for (const std::string& file : m175_files()) {
        const Json j = record_json(file);
        if (j.at("source").at("kind") != "stratagem") continue;
        EXPECT_TRUE(ids.insert(j.at("source").at("wahapedia").get<std::string>()).second) << file;
        by_hash[j.at("source").at("hash").get<std::string>()].push_back(file);
    }
    EXPECT_EQ(ids.size(), 59u);
    std::size_t shared = 0;
    for (const auto& [hash, files] : by_hash) {
        Json first = record_json(files.front());
        first.erase("source");
        for (const std::string& file : files) {
            Json j = record_json(file);
            j.erase("source");
            EXPECT_EQ(j, first) << file << " and " << files.front() << " have one text (" << hash << ")";
        }
        if (files.size() > 1) ++shared;
    }
    EXPECT_EQ(shared, 9u);
}

TEST(AR_StormOfDevastation, TheUnitsRangedWeaponsHaveIgnoresCover) {
    GameState gs = at(battle("Gladius Task Force", {intercessors()}), Stage::Shoot, Side::A);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    EXPECT_EQ(use_problem(gs, Side::A, "STORM OF DEVASTATION", moment(WindowTiming::AfterSelectedToShoot, i), i), "");
    const Model& m0 = gs.find_unit(i)->models.front();
    EXPECT_FALSE(grants<ability::IgnoresCover>(gs, *gs.find_unit(i), m0, "Bolt Rifle"));
    use(gs, "STORM OF DEVASTATION", {i});
    const Model& m = gs.find_unit(i)->models.front();
    EXPECT_TRUE(grants<ability::IgnoresCover>(gs, *gs.find_unit(i), m, "Bolt Rifle"));
    EXPECT_FALSE(grants<ability::IgnoresCover>(gs, *gs.find_unit(i), m, "Knives and Fists"));
}

TEST(AR_ExemplaryVigilance, IsStormOfDevastationsText) {
    EXPECT_EQ(record_json("exemplary_vigilance").at("effects"), record_json("storm_of_devastation").at("effects"));
}

TEST(AR_ResponsiveTactics, AfterAnEnemyMoveWithin8ANormalMoveOfUpToD6) {
    const RuleRecord r = parsed("responsive_tactics");
    const RecordStratagem& s = stratagem_of(r);
    EXPECT_EQ(s.when.on, std::vector<RecordTrigger>{RecordTrigger::EndsMove});
    EXPECT_EQ(s.target.near_trigger_unit, 8);
    EXPECT_TRUE(s.target.unengaged);
    EXPECT_EQ(step<RecordMoveStep>(r.effects.front(), 0).up_to, DiceExpr(1, 6, 0));
}

TEST(AR_AWorthyDeath, AModelDestroyedOnA4PlusFightsBeforeBeingRemovedWithItsUnit) {
    const RecordFightOnDeath& f = block<RecordFightOnDeath>(parsed("a_worthy_death").effects.front());
    EXPECT_EQ(f.on, 4);
    EXPECT_TRUE(f.with_unit);
    EXPECT_TRUE(stratagem_of(parsed("a_worthy_death")).target.targeted);
}

TEST(AR_DutyInDeath, AWorthyDeathPlusOneInTheAssaultDoctrine) {
    const RecordFightOnDeath& f = block<RecordFightOnDeath>(parsed("duty_in_death").effects.front());
    EXPECT_EQ(f.on, 4);
    EXPECT_TRUE(f.with_unit);
    ASSERT_EQ(f.modifiers.size(), 1u);
}

TEST(AR_ArmourOfContempt, AttacksAtTheUnitWorsenApByOne) {
    const RecordModify& x = block<RecordModify>(parsed("armour_of_contempt").effects.front());
    EXPECT_EQ(x.value, ModifiedValue::ArmourPenetration);
    EXPECT_TRUE(x.attacks.against);
    for (const std::string file : {"armour_of_contempt_assault_brethren", "armour_of_contempt_black_spear",
                                   "armour_of_contempt_blade_of_ultramar", "armour_of_contempt_devastator_brethren",
                                   "armour_of_contempt_tactical_brethren"}) {
        EXPECT_EQ(record_json(file).at("effects"), record_json("armour_of_contempt").at("effects")) << file;
    }
}

TEST(AR_MightOfAngels, TheUnitsMeleeWeaponsHaveLance) {
    GameState gs = at(battle("Gladius Task Force", {intercessors()}), Stage::Fight, Side::A);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    use(gs, "MIGHT OF ANGELS", {i});
    const Model& m = gs.find_unit(i)->models.front();
    EXPECT_TRUE(grants<ability::Lance>(gs, *gs.find_unit(i), m, "Knives and Fists"));
    EXPECT_FALSE(grants<ability::Lance>(gs, *gs.find_unit(i), m, "Bolt Rifle"));
    EXPECT_EQ(record_json("courage_and_honour").at("effects"), record_json("might_of_angels").at("effects"));
}

TEST(AR_AdaptiveStrategy, ACombatDoctrineActiveForTheUnitUntilYourNextCommandPhase) {
    for (const std::string file : {"adaptive_strategy", "adaptive_tactics", "ultramarian_adaptivity"}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        EXPECT_TRUE(std::holds_alternative<RecordDoctrineStep>(r.effects.front().steps.front()));
        EXPECT_EQ(r.effects.front().lifetime, RuleLifetime::UntilYourNextCommandPhase);
    }
    GameState gs = at(battle("Gladius Task Force", {intercessors()}, {termagants()}, {}, true), Stage::CommandAbilities, Side::A);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    EXPECT_EQ(use_problem(gs, Side::A, "ADAPTIVE STRATEGY", moment(WindowTiming::CommandAbilities), i), "");
    EXPECT_TRUE(use(gs, "ADAPTIVE STRATEGY", {i}));  // the doctrine is its player's choice
}

TEST(AR_MightOfTheMachineSpirit, AVehicleIgnoresModifiersToMBsHitAndWound) {
    GameState gs = at(battle("Ironstorm Spearhead", {lancer(), redemptor(45.0f)}), Stage::CommandAbilities, Side::A);
    const StratagemMoment m = moment(WindowTiming::CommandAbilities);
    EXPECT_EQ(use_problem(gs, Side::A, "MIGHT OF THE MACHINE SPIRIT", m, id_of(gs, Side::A, "Gladiator Lancer")), "");
    EXPECT_NE(use_problem(gs, Side::A, "MIGHT OF THE MACHINE SPIRIT", m, id_of(gs, Side::A, "Redemptor Dreadnought")), "");
    const RecordIgnoreModifiers& x = block<RecordIgnoreModifiers>(record_of(gs, "MIGHT OF THE MACHINE SPIRIT").effects.front());
    EXPECT_EQ(x.values.size(), 4u);
}

TEST(AR_LayeredCeramite, AVehicleSufferingMortalWoundsHasFeelNoPain5PlusAgainstThem) {
    const RuleRecord r = parsed("layered_ceramite");
    EXPECT_EQ(stratagem_of(r).when.on, std::vector<RecordTrigger>{RecordTrigger::SuffersMortalWounds});
    ASSERT_TRUE(block<RecordGrant>(r.effects.front()).core_ability.has_value());
    GameState gs = battle("Ironstorm Spearhead", {lancer()});
    const UnitId l = id_of(gs, Side::A, "Gladiator Lancer");
    use(gs, "LAYERED CERAMITE", {l});
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(l), WoundOrigin{true}), std::optional<int>(5));
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(l), WoundOrigin{false}), std::nullopt);
}

TEST(AR_HeadhunterDoctrine, RangedAttacksAtMonstersAndVehiclesHaveLethalHits) {
    const RuleRecord r = parsed("headhunter_doctrine");
    const RecordGrant& g = block<RecordGrant>(r.effects.front());
    EXPECT_EQ(g.attacks.type, std::optional<WeaponKind>(WeaponKind::Ranged));
    EXPECT_EQ(g.attacks.target.any_keywords, (std::vector<std::string>{"MONSTER", "VEHICLE"}));
    GameState gs = at(battle("Ironstorm Spearhead", {lancer(), redemptor(45.0f)}), Stage::Shoot, Side::A);
    const UnitId l = id_of(gs, Side::A, "Gladiator Lancer");
    const UnitId d = id_of(gs, Side::A, "Redemptor Dreadnought");
    EXPECT_EQ(use_problem(gs, Side::A, "HEADHUNTER DOCTRINE", moment(WindowTiming::AfterSelectedToShoot, l), l), "");
    EXPECT_NE(use_problem(gs, Side::A, "HEADHUNTER DOCTRINE", moment(WindowTiming::AfterSelectedToShoot, d), d), "");
}

TEST(AR_WindSwiftEvasion, AtTheEndOfTheFightPhaseANormalMoveOfUpToMOrAFallBack) {
    const RuleRecord r = parsed("wind_swift_evasion");
    const RecordMoveStep& mv = step<RecordMoveStep>(r.effects.front(), 0);
    EXPECT_TRUE(mv.up_to_m);
    EXPECT_TRUE(mv.fall_back_if_engaged);
    EXPECT_TRUE(stratagem_of(r).target.was_eligible_to_fight);
}

TEST(AR_SuddenOnslaught, TheAdvanceRollIsSixInstead) {
    const RecordSetRoll& x = block<RecordSetRoll>(parsed("sudden_onslaught").effects.front());
    EXPECT_EQ(x.roll, RecordRoll::Advance);
    EXPECT_EQ(x.value, 6);
    EXPECT_EQ(stratagem_of(parsed("sudden_onslaught")).when.moves, std::vector<MoveType>{MoveType::Advance});
}

TEST(AR_HurtlingTargets, RangedAttacksAtAMountedOrSpeederUnitHaveMinusOneToHit) {
    const RuleRecord r = parsed("hurtling_targets");
    const RecordModify& x = block<RecordModify>(r.effects.front());
    EXPECT_EQ(x.value, ModifiedValue::HitRoll);
    EXPECT_TRUE(x.attacks.against);
    EXPECT_EQ(stratagem_of(r).target.units.any_keywords, (std::vector<std::string>{"MOUNTED", "SPEEDER"}));
    EXPECT_EQ(record_json("umbral_evasion").at("effects"), record_json("hurtling_targets").at("effects"));
}

TEST(AR_UmbralEvasion, RangedAttacksAtAPhobosUnitHaveMinusOneToHit) {
    EXPECT_EQ(stratagem_of(parsed("umbral_evasion")).target.units.keywords, std::vector<std::string>{"PHOBOS"});
}

TEST(AR_GeneWroughtMight, LanceAndInTheAssaultDoctrineMeleeApImproved) {
    GameState gs = at(battle("Assault Brethren", {intercessors()}, {termagants()}, {}, true), Stage::Fight, Side::A);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    use(gs, "GENE-WROUGHT MIGHT", {i});
    const Model& m = gs.find_unit(i)->models.front();
    EXPECT_TRUE(grants<ability::Lance>(gs, *gs.find_unit(i), m, "Knives and Fists"));
    EXPECT_EQ(parsed("gene_wrought_might").effects.at(1).while_unit->doctrine, "assault");
}

TEST(AR_DominationFire, AnEnemyUnitHitHasMinusOneToHitUntilYourNextTurn) {
    const RecordEffect e = parsed("domination_fire").effects.front();
    EXPECT_TRUE(step<RecordSelect>(e, 0).hit);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::HitRoll);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextTurn);
}

TEST(AR_MasterfulTactics, ResponsiveTacticsWithSixInchesInTheTacticalDoctrine) {
    for (const std::string file : {"masterful_tactics", "transhuman_reactions"}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        ASSERT_EQ(r.effects.size(), 2u);
        EXPECT_EQ(step<RecordMoveStep>(r.effects.at(0), 0).up_to, DiceExpr(1, 6, 0));
        EXPECT_EQ(step<RecordMoveStep>(r.effects.at(1), 0).up_to, DiceExpr::fixed(6));
    }
}

TEST(AR_TranshumanReactions, MasterfulTacticsForAPhobosUnit) {
    EXPECT_EQ(record_json("transhuman_reactions").at("effects"), record_json("masterful_tactics").at("effects"));
    EXPECT_EQ(stratagem_of(parsed("transhuman_reactions")).target.units.keywords, std::vector<std::string>{"PHOBOS"});
}

TEST(AR_HailOfVengeance, AUnitThatLostModelsShootsBackAtTheEnemyUnit) {
    const RuleRecord r = parsed("hail_of_vengeance");
    EXPECT_EQ(stratagem_of(r).cp, 2);
    EXPECT_TRUE(stratagem_of(r).target.lost_models);
    EXPECT_EQ(step<RecordShootStep>(r.effects.front(), 0).as, RecordShootAs::Normal);
    GameState gs = at(battle("Devastator Brethren", {intercessors()}), Stage::Shoot, Side::B);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    StratagemMoment m = moment(trigger_timing(RecordTrigger::HasShot).value(), id_of(gs, Side::B, "Termagants"));
    EXPECT_TRUE(has(use_problem(gs, Side::A, "HAIL OF VENGEANCE", m, i), "destroyed none of its models"));
    m.lost_models = {i};
    EXPECT_EQ(use_problem(gs, Side::A, "HAIL OF VENGEANCE", m, i), "");
}

TEST(AR_StormOfFire, IgnoresCoverAndInTheDevastatorDoctrineRangedApImproved) {
    const RuleRecord r = parsed("storm_of_fire");
    EXPECT_EQ(r.effects.at(1).while_unit->doctrine, "devastator");
    EXPECT_EQ(block<RecordModify>(r.effects.at(1)).value, ModifiedValue::ArmourPenetration);
}

TEST(AR_TacticalDreadnoughtFortitude, AttacksAtATerminatorUnitHaveMinusOneDamage) {
    const RuleRecord r = parsed("tactical_dreadnought_fortitude");
    EXPECT_EQ(stratagem_of(r).cp, 2);
    EXPECT_EQ(block<RecordModify>(r.effects.front()).value, ModifiedValue::Damage);
}

TEST(AR_MercilessVeterans, RangedLethalHitsAndSustainedHits1) {
    GameState gs = at(battle("Terminator Storm Force", {terminators()}), Stage::Shoot, Side::A);
    const UnitId t = id_of(gs, Side::A, "Terminator Sergeant");
    use(gs, "MERCILESS VETERANS", {t});
    const Model& m = gs.find_unit(t)->models.front();
    EXPECT_TRUE(grants<ability::LethalHits>(gs, *gs.find_unit(t), m, "Storm bolter"));
    EXPECT_TRUE(grants<ability::SustainedHits>(gs, *gs.find_unit(t), m, "Storm bolter"));
    EXPECT_FALSE(grants<ability::LethalHits>(gs, *gs.find_unit(t), m, "Power fist"));
}

TEST(AR_GunshipExtraction, AnUnengagedTerminatorUnitIntoStrategicReserves) {
    for (const std::string file : {"gunship_extraction", "tactical_withdrawal", "blackstar_extraction"}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        EXPECT_TRUE(std::holds_alternative<RecordToReserves>(r.effects.front().steps.front()));
        EXPECT_TRUE(stratagem_of(r).target.unengaged);
        EXPECT_EQ(stratagem_of(r).when.player, RecordPlayer::Opponent);
    }
}

TEST(AR_TacticalWithdrawal, APhobosOrScoutSquadUnitIntoStrategicReserves) {
    EXPECT_EQ(stratagem_of(parsed("tactical_withdrawal")).target.units.any_keywords,
              (std::vector<std::string>{"PHOBOS", "SCOUT SQUAD"}));
}

TEST(AR_BlackstarExtraction, AKillTeamIntoStrategicReserves) {
    EXPECT_EQ(stratagem_of(parsed("blackstar_extraction")).target.units.keywords, std::vector<std::string>{"KILL TEAM"});
}

TEST(AR_RelentlessAssault, SustainedHitsAgainstInfantryOrLethalHitsAgainstMonstersAndVehicles) {
    const RecordChoose& c = step<RecordChoose>(parsed("relentless_assault").effects.front(), 0);
    EXPECT_EQ(c.options, 2u);
    EXPECT_EQ(record_json("relentless_assault_firestorm").at("effects"), record_json("relentless_assault").at("effects"));
}

TEST(AR_TranshumanSwiftness, AUnitOnAnObjectiveFightsNext) {
    const RuleRecord r = parsed("transhuman_swiftness");
    EXPECT_TRUE(std::holds_alternative<RecordFightNext>(r.effects.front().steps.front()));
    EXPECT_TRUE(stratagem_of(r).target.eligible_to_fight);
    EXPECT_EQ(stratagem_of(r).target.units.objective, RecordObjectiveRange::Any);
}

TEST(AR_PointBlankBrutality, RangedWeaponsWithoutBlastHaveCloseQuartersAndIgnoresCover) {
    const RecordEffect e = parsed("point_blank_brutality").effects.front();
    ASSERT_EQ(e.blocks.size(), 2u);
    EXPECT_EQ(block<RecordGrant>(e, 0).attacks.without.size(), 1u);
    EXPECT_EQ(block<RecordGrant>(e, 1).attacks.without.size(), 1u);
    // "when a friendly engaged Tacticus unit is selected to shoot": an unengaged one is no TARGET. M181 (D-198 section
    // 5, D-193 section 4): used at the Shoot step, before the unit is selected (D-169's Point Blank Destruction), so
    // [CLOSE-QUARTERS] reaches 10.06's check of the selected weapons.
    GameState gs = at(battle("Tacticus Firestorm Force", {intercessors()}), Stage::Shoot, Side::A);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    StratagemMoment m;
    m.shoot_step = true;
    EXPECT_NE(use_problem(gs, Side::A, "POINT-BLANK BRUTALITY", m, i), "");
    EXPECT_TRUE(stratagem_of(parsed("point_blank_brutality")).target.not_selected_to_shoot);
    const Model& sergeant = gs.find_unit(i)->models.front();
    for (Unit& u : gs.units) {
        if (u.side != Side::B) continue;
        for (Model& t : u.models) t.position = {sergeant.position.x + 30.0f, sergeant.position.y};
    }
    EXPECT_EQ(use_problem(gs, Side::A, "POINT-BLANK BRUTALITY", m, i), "");
    EXPECT_NE(use_problem(gs, Side::A, "POINT-BLANK BRUTALITY", moment(WindowTiming::AfterSelectedToShoot, i), i), "");
}

TEST(AR_ForTheEmperor, ATacticusUnitOnAnObjectiveHasPlusOneOcThisTurn) {
    const RuleRecord r = parsed("for_the_emperor");
    EXPECT_EQ(block<RecordModify>(r.effects.front()).value, ModifiedValue::ObjectiveControl);
    EXPECT_EQ(r.effects.front().lifetime, RuleLifetime::Turn);
    EXPECT_EQ(stratagem_of(r).target.units.objective, RecordObjectiveRange::Any);
}

TEST(AR_MortisSnares, AnObjectiveSnaredUntilAnEnemyUnitEndsAMoveThereD6MortalWoundsOnA2Plus) {
    const RuleRecord r = parsed("mortis_snares");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(step<RecordObjectiveState>(r.effects.at(0), 0).name, "snared");
    EXPECT_FALSE(step<RecordObjectiveState>(r.effects.at(0), 0).end);
    EXPECT_EQ(r.effects.at(1).trigger->on, std::vector<RecordTrigger>{RecordTrigger::EndsAnyMove});
    EXPECT_TRUE(step<RecordObjectiveState>(r.effects.at(1), 1).end);  // D-191: the snare ends however the roll goes
}

TEST(AR_StrikeFromTheShadows, AHiddenPhobosUnitHasPlusOneSAndLethalHits) {
    const RuleRecord r = parsed("strike_from_the_shadows");
    EXPECT_EQ(stratagem_of(r).when.units->hidden, std::optional<bool>(true));
    EXPECT_EQ(r.effects.front().blocks.size(), 2u);
    EXPECT_EQ(record_json("strike_from_the_shadows_shock").at("effects"), record_json("strike_from_the_shadows").at("effects"));
}

TEST(AR_ArmouredImpact, AfterAChargeMoveAD6PerModelEngagedMortalWoundOnA3Plus) {
    const RecordEffect e = parsed("armoured_impact").effects.front();
    EXPECT_EQ(step<RecordPool>(e, 1).on, 3);
    EXPECT_EQ(step<RecordPool>(e, 1).per, RecordPoolPer::ModelEngaged);
}

TEST(AR_AnnihilatingForce, AGravisUnitHasLethalHits) {
    GameState gs = at(battle("Gravis Linebreaker Force", {aggressors()}), Stage::Fight, Side::A);
    const UnitId a = id_of(gs, Side::A, "Aggressor Sergeant");
    use(gs, "ANNIHILATING FORCE", {a});
    const Model& m = gs.find_unit(a)->models.front();
    EXPECT_TRUE(grants<ability::LethalHits>(gs, *gs.find_unit(a), m, "Twin power fist"));
    EXPECT_EQ(record_json("annihilating_force_siege").at("effects"), record_json("annihilating_force").at("effects"));
}

TEST(AR_PurgationPush, AfterShootingAGravisUnitMovesUpTo5ToAnObjectiveAndCantChargeOrEmbark) {
    const RuleRecord r = parsed("purgation_push");
    EXPECT_TRUE(step<RecordMoveStep>(r.effects.at(0), 0).end_in_objective_range);
    EXPECT_EQ(step<RecordMoveStep>(r.effects.at(0), 0).up_to, DiceExpr::fixed(5));
    EXPECT_TRUE(block<RecordIneligible>(r.effects.at(1)).charge);
    EXPECT_TRUE(block<RecordIneligible>(r.effects.at(1)).embark);
}

TEST(AR_SuppressionVolleys, AnEnemyUnitHitTakesABattleShockTestAtMinusOne) {
    const RecordEffect e = parsed("suppression_volleys").effects.front();
    EXPECT_TRUE(step<RecordSelect>(e, 0).hit);
    EXPECT_TRUE(step<RecordTest>(e, 1).battle_shock);
    EXPECT_EQ(step<RecordTest>(e, 1).modifiers.size(), 1u);
}

TEST(AR_StandUnyielding, AGravisUnitSecuresItsObjective) {
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(parsed("stand_unyielding").effects.front().steps.front()));
}

TEST(AR_StormAndSecure, ATransportCarryingBattlelineSecuresItsObjective) {
    const RuleRecord r = parsed("storm_and_secure");
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(r.effects.front().steps.front()));
    EXPECT_FALSE(stratagem_of(r).target.units.carrying.empty());
}

TEST(AR_AdamantineTerror, EnemyUnitsEngagedWithTheDreadnoughtTakeABattleShockTestAtMinusOne) {
    const RecordTest& t = step<RecordTest>(parsed("adamantine_terror").effects.front(), 0);
    EXPECT_TRUE(t.battle_shock);
    EXPECT_EQ(t.modifiers.size(), 1u);
}

TEST(AR_UpstoppableAdvance, ADreadnoughtGainsMobile) {
    const RuleRecord r = parsed("unstoppable_advance");
    EXPECT_EQ(block<RecordGrant>(r.effects.front()).keyword, "MOBILE");
    EXPECT_EQ(stratagem_of(r).when.on, (std::vector<RecordTrigger>{RecordTrigger::SelectedToMove, RecordTrigger::DeclaresCharge}));
}

TEST(AR_MercyIsWeakness, LethalHitsOrSustainedHits1) {
    EXPECT_EQ(step<RecordChoose>(parsed("mercy_is_weakness").effects.front(), 0).options, 2u);
}

TEST(AR_DutyIsNeverDone, AnUnengagedUnitThatWasEligibleToFightEmbarks) {
    const RuleRecord r = parsed("duty_is_never_done");
    EXPECT_EQ(step<RecordEmbarkStep>(r.effects.front(), 0).wholly_within_in, 6);
    EXPECT_TRUE(stratagem_of(r).target.was_eligible_to_fight);
}

TEST(AR_AggressiveDisembarkation, AnEmbarkedUnitDisembarksWithinItsSetUpDistance) {
    const RuleRecord r = parsed("aggressive_disembarkation");
    EXPECT_TRUE(block<RecordDisembark>(r.effects.front()).within);
    EXPECT_TRUE(stratagem_of(r).target.embarked);
}

TEST(AR_KrakenRounds, RangedWeaponsHavePlus6RangeAndPlus1S) {
    GameState gs = at(battle("Deathwatch Support", {kill_team()}), Stage::Shoot, Side::A);
    const UnitId k = id_of(gs, Side::A, "Veteran w/ boltgun and power weapon");
    // M181 (D-198 section 5, D-193 section 4): used at the Shoot step, before the unit is selected to shoot, so the +6"
    // reaches target selection.
    StratagemMoment step;
    step.shoot_step = true;
    EXPECT_EQ(use_problem(gs, Side::A, "KRAKEN ROUNDS", step, k), "");
    EXPECT_NE(use_problem(gs, Side::A, "KRAKEN ROUNDS", moment(WindowTiming::AfterSelectedToShoot, k), k), "");
    use(gs, "KRAKEN ROUNDS", {k});
    const Unit& u = *gs.find_unit(k);
    EXPECT_EQ(record_shift(gs, u, u.models.front(), ModifiedValue::Strength, "KRAKEN ROUNDS", WeaponKind::Ranged), 1);
    EXPECT_EQ(record_shift(gs, u, u.models.front(), ModifiedValue::Strength, "KRAKEN ROUNDS", WeaponKind::Melee), 0);
}

TEST(AR_HellfireRounds, RangedWeaponsWithoutDevastatingWoundsHaveAntiNonVehicle4Plus) {
    const RecordGrant& g = block<RecordGrant>(parsed("hellfire_rounds").effects.front());
    EXPECT_EQ(g.attacks.without.size(), 1u);
    EXPECT_EQ(record_json("hellfire_rounds_black_spear").at("effects"), record_json("hellfire_rounds").at("effects"));
}

TEST(AR_DragonfireRounds, RangedWoundRollsOfOneReRolledAndIgnoresCover) {
    const RuleRecord r = parsed("dragonfire_rounds");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).roll, RecordRoll::Wound);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).dice, RecordDice::Ones);
    EXPECT_TRUE(block<RecordGrant>(r.effects.at(1)).weapon_ability.has_value());
    EXPECT_EQ(record_json("dragonfire_rounds_black_spear").at("effects"), record_json("dragonfire_rounds").at("effects"));
}

// ==== D-191's forms ====

// F1: a rule's Normal move of up to M (Wind-swift Evasion): the move's maximum is the model's M, as a Normal move's.
TEST(D191_MoveUpToM, ARulesNormalMoveOfUpToMReadsTheModelsMove) {
    Json j = record_json("wind_swift_evasion");
    EXPECT_EQ(Json(parse_rule_record(j, "t")), j);
    Json bad = j;
    bad["effects"][0]["do"][0]["move"]["up_to"] = "X";
    EXPECT_NE(record_refusal(bad), "accepted");
    GameState gs = at(battle("Stormlance Task Force", {outriders()}), Stage::EndOfFightPhase, Side::A);
    const UnitId o = id_of(gs, Side::A, "Outrider Sergeant");
    gs.find_unit(o)->phase_flags.eligible_to_fight_this_phase = true;
    EXPECT_EQ(use_problem(gs, Side::A, "WIND-SWIFT EVASION", moment(WindowTiming::EndOfPhase), o), "");
    ASSERT_TRUE(use(gs, "WIND-SWIFT EVASION", {o}));
    detail::Events events;
    for (int guard = 0; guard < 20 && !gs.flow.move && detail::triggered_rules_pending(gs); ++guard) {
        ASSERT_FALSE(detail::triggered_rule_decision(gs).has_value());
        detail::triggered_rule_progress(gs, events);
    }
    ASSERT_TRUE(gs.flow.move.has_value());
    EXPECT_TRUE(gs.flow.move->rule_normal);
    EXPECT_FALSE(gs.flow.move->rule_move_in.has_value());
    EXPECT_EQ(gs.flow.move->type, MoveType::Normal);
    const Unit& u = *gs.find_unit(o);
    const float m = model_move(gs, u, u.models.front()).value_mm;
    EXPECT_NEAR(max_move_distance_mm(gs, u.models.front().id).value(), m, 0.01f);
    // JSON: written only when set.
    EXPECT_EQ(Json(*gs.flow.move).get<MoveInProgress>(), *gs.flow.move);
    MoveInProgress plain = *gs.flow.move;
    plain.rule_normal = false;
    EXPECT_FALSE(Json(plain).contains("rule_normal"));
    EXPECT_TRUE(Json(*gs.flow.move).at("rule_normal").get<bool>());
}

// F2: a fight on death that stays with its unit (A Worthy Death, Duty in Death): back in its unit, not made to fight next.
TEST(D191_FightOnDeath, WithItsUnitTheModelStaysAndTheUnitIsNotForcedToFight) {
    GameState gs = at(battle("Gladius Task Force", {intercessors()}), Stage::Fight, Side::B);
    Unit& u = unit_with(gs, Side::A, "Intercessor Sergeant");
    const Model dead = u.models.back();
    u.models.pop_back();
    gs.flow.fights_on_death.push_back(FightOnDeathEntry{u.id, dead, 4, std::nullopt, true});
    detail::Events events;
    detail::settle_fight_on_death(gs, 4, events);
    const Unit& after = *gs.find_unit(u.id);
    EXPECT_EQ(after.models.size(), 5u);
    ASSERT_EQ(gs.flow.fighting_dead.size(), 1u);
    EXPECT_TRUE(gs.flow.fighting_dead.front().with_unit);
    EXPECT_TRUE(gs.flow.forced_fights.empty());
    EXPECT_FALSE(after.phase_flags.forced_to_fight);
    // Removed once its unit has fought (or at the end of the phase).
    detail::remove_fighting_dead(gs, u.id, events);
    EXPECT_EQ(gs.find_unit(u.id)->models.size(), 4u);
    // JSON: written only when set.
    FightOnDeathEntry e{u.id, dead, 4, 5, true};
    EXPECT_EQ(Json(e).get<FightOnDeathEntry>(), e);
    e.with_unit = false;
    EXPECT_FALSE(Json(e).contains("with_unit"));
    // On a failed roll the model is removed as before.
    gs.flow.fights_on_death.push_back(FightOnDeathEntry{u.id, dead, 4, std::nullopt, true});
    detail::settle_fight_on_death(gs, 3, events);
    EXPECT_EQ(gs.find_unit(u.id)->models.size(), 4u);
    EXPECT_TRUE(gs.flow.fighting_dead.empty());
}

TEST(D191_FightOnDeath, TheRecordsWithUnitAndADoctrineModifierParse) {
    Json j = record_json("duty_in_death");
    EXPECT_EQ(Json(parse_rule_record(j, "t")), j);
    Json bad = j;
    bad["effects"][0]["do"][0]["fight_on_death"]["with_unit"] = 1;
    EXPECT_NE(record_refusal(bad), "accepted");
}

// F3: a TARGET that lost models to the attacks (Hail of Vengeance): a has_shot WHEN's only.
TEST(D191_LostModels, ATargetThatLostModelsIsAHasShotStratagemsOnly) {
    Json j = record_json("hail_of_vengeance");
    Json bad = j;
    bad["when"]["on"] = "targets_selected";
    EXPECT_NE(record_refusal(bad), "accepted");
    StratagemWindow w;
    EXPECT_FALSE(Json(w).contains("lost_models"));
    w.lost_models = {UnitId{3}};
    EXPECT_EQ(Json(w).get<StratagemWindow>(), w);
}

// F4: a stratagem's roll change (Sudden Onslaught: "the Advance roll is 6").
TEST(D191_SetRoll, AStratagemMaySetARoll) {
    const RuleRecord r = parsed("sudden_onslaught");
    ASSERT_TRUE(r.stratagem.has_value());
    EXPECT_EQ(block<RecordSetRoll>(r.effects.front()).value, 6);
    // Used on its unit, the set is offered just after the Advance roll (D-149: setting a die is the roller's decision,
    // a UseRule in the AfterRoll window; a mandatory set is never offered).
    GameState gs = at(battle("Stormlance Task Force", {outriders()}), Stage::MoveUnits, Side::A);
    const UnitId o = id_of(gs, Side::A, "Outrider Sergeant");
    use(gs, "SUDDEN ONSLAUGHT", {o});
    const std::vector<RuleBlockRef> refs = record_roll_rules(gs, *gs.find_unit(o), nullptr, RecordRoll::Advance);
    ASSERT_EQ(refs.size(), 1u);
    EXPECT_TRUE(roll_rule_optional(gs, refs.front()));
}

// F5: 15.12's EFFECT as a step (Transhuman Swiftness): Fights First, and the next unit its player selects to fight.
TEST(D191_FightNext, TheUnitFightsFirstAndIsTheNextUnitSelectedToFight) {
    GameState gs = at(battle("Tacticus Attack Force", {intercessors()}), Stage::Fight, Side::B);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    gs.flow.fight_sequence = FightSequence{};
    gs.flow.fight_sequence->sub_step = FightSubStep::Remaining;
    ASSERT_TRUE(use(gs, "TRANSHUMAN SWIFTNESS", {i}));
    detail::Events events;
    for (int guard = 0; guard < 20 && detail::triggered_rules_pending(gs); ++guard) detail::triggered_rule_progress(gs, events);
    EXPECT_TRUE(gs.find_unit(i)->phase_flags.fights_first);
    EXPECT_EQ(gs.flow.fight_sequence->next_to_fight, std::optional<UnitId>(i));
    EXPECT_EQ(gs.flow.fight_sequence->sub_step, FightSubStep::FightsFirst);
    // Only a Fight phase stratagem's, with one target.
    Json bad = record_json("transhuman_swiftness");
    bad["when"]["phase"] = "shooting";
    bad["when"]["on"] = "has_shot";
    EXPECT_NE(record_refusal(bad), "accepted");
    Json rule = record_json("transhuman_swiftness");
    rule.erase("cp");
    rule.erase("when");
    rule.erase("target");
    rule["source"] = Json{{"kind", "detachment_rule"}, {"id", "x"}, {"hash", "fnv1a64:0000000000000000"}};
    EXPECT_NE(record_refusal(rule), "accepted");
}

// F6: an end-of-phase rule made for each unit of a filter in a state (Vanguard Ambushers: each hidden PHOBOS unit).
TEST(D191_EndOfPhaseUnits, TheRuleIsMadeForEachUnitInTheState) {
    Json scenario = battle_json("Gladius Task Force", {intercessors(10.0f), intercessors(40.0f)});
    add_test_record(scenario, Side::A, "d191_end_of_phase", {});
    GameState gs = at(build(scenario), Stage::EndOfMovementPhase, Side::A);
    std::vector<UnitId> marines;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A) marines.push_back(u.id);
    }
    ASSERT_EQ(marines.size(), 2u);
    gs.find_unit(marines[1])->battle_shocked = true;
    detail::Trigger t;
    t.kind = RecordTrigger::EndOfPhase;
    detail::Events events;
    ASSERT_TRUE(detail::fire_trigger(gs, t, events));
    for (int guard = 0; guard < 20 && detail::triggered_rules_pending(gs); ++guard) {
        ASSERT_FALSE(detail::triggered_rule_decision(gs).has_value());
        detail::triggered_rule_progress(gs, events);
    }
    const std::uint32_t rec = record_index(gs, "d191_end_of_phase");
    std::vector<UnitId> got;
    for (const ActiveRuleEffect& e : gs.rule_effects) {
        if (e.record == rec && e.unit) got.push_back(*e.unit);
    }
    EXPECT_EQ(got, std::vector<UnitId>{marines[1]});
    // Not a measured part: no "within_in" on an end-of-phase rule's units.
    Json bad = test_record("d191_end_of_phase").json;
    bad["effects"][0]["when"]["units"]["within_in"] = 6;
    EXPECT_NE(record_refusal(bad), "accepted");
}

// F7: an attack's target within N" of the attacking unit (Mission Tactics' Purgatus Tactics, tested above); refused
// where the attack is not yet aimed (a modify of A).
TEST(D191_TargetWithin, ATargetWithinNIsRefusedWhereNoTargetIsKnown) {
    Json j = record_json("mission_tactics");
    EXPECT_EQ(Json(parse_rule_record(j, "t")), j);
    Json bad = j;
    bad["effects"][2]["do"][0] = Json{{"modify", {{"value", "A"}, {"add", 1}, {"attacks", {{"target", {{"within_in", 9}}}}}}}};
    EXPECT_NE(record_refusal(bad), "accepted");
}

TEST(D191_FightOnDeath, DutyInDeathsRollIsThreePlusInTheAssaultDoctrine) {
    GameState gs = at(battle("Assault Brethren", {intercessors()}, {termagants()}, {}, true), Stage::Fight, Side::B);
    const UnitId i = id_of(gs, Side::A, "Intercessor Sergeant");
    EXPECT_FALSE(record_fight_on_death(gs, *gs.find_unit(i)).has_value());
    use(gs, "DUTY IN DEATH", {i});
    std::optional<RecordFightOnDeathInForce> f = record_fight_on_death(gs, *gs.find_unit(i));
    ASSERT_TRUE(f.has_value());
    EXPECT_EQ(f->on, 4);
    EXPECT_TRUE(f->with_unit);
    doctrine_on(gs, i, "assault");
    f = record_fight_on_death(gs, *gs.find_unit(i));
    ASSERT_TRUE(f.has_value());
    EXPECT_EQ(f->on, 3);
}
