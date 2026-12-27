// M206 (D-236): the Astra Militarum army rules, datasheet abilities and the Engine Speaker enhancement: the 50 texts of
// the survey's M206 rows (D-230) with a record in data/rules/imperium_astra_militarum/ (51 records: Signal Flares is
// also Designation Force's detachment rule, a hand-written copy), each tested as AR_<Rule>. Airborne Insertion moved to
// M208 (case EM1, built in M204). Two small forms: a triggered core ability of the rule's unit for its entry's lifetime
// (Covert Stealth Team's Deep Strike) and a model_destroyed rule that hears a friendly unit lose a model within range
// (Vengeance for the Omnissiah).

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
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::decider;
using wh40k::test::in;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::row_below;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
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
        out.all = catalogue_factions(root, faction_index(root, load_factions(root)));
        return out;
    }();
    return f;
}

const std::string kAM = "imperium_astra_militarum";

const Catalogue& am_catalogue() {
    const Faction* f = find_faction(factions().all, kAM);
    if (f == nullptr) throw DataError("no faction " + kAM);
    return *f->loaded.data;
}

std::string sheet(const std::string& file) { return "data/units/imperium_astra_militarum_library/" + file + ".json"; }

// The catalogue's default unit of the datasheet file `file`, as a scenario unit (a row at `x`). A datasheet with no
// list data (BSData's, D-138) takes each model type's minimum with its default weapons, filled to the unit's minimum.
Json am(const std::string& file, float x) {
    const std::string path = sheet(file);
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(path), path);
    Json models = Json::array();
    if (u && !u->models.empty()) {
        for (const ArmyModelGroup& g : u->models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    } else {
        const Json s = read_json_file(repo_root() / path);
        std::vector<int> counts;
        int total = 0;
        for (const Json& t : s.at("model_types")) {
            counts.push_back(t.at("min").get<int>());
            total += counts.back();
        }
        const int least = s.at("composition").at("min_models").get<int>();
        for (std::size_t i = 0; i < counts.size() && total < least; ++i) {
            const int room = std::min(s.at("model_types")[i].at("max").get<int>() - counts[i], least - total);
            counts[i] += room;
            total += room;
        }
        for (std::size_t i = 0; i < counts.size(); ++i) {
            const Json& t = s.at("model_types")[i];
            if (counts[i] > 0) models.push_back({{"type", t.at("name")}, {"count", counts[i]}, {"weapons", t.at("default_weapons")}});
        }
    }
    return {{"unit_file", path},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}

ArmyUnit army_unit(const Json& u) {
    ArmyUnit au;
    au.unit_file = u.at("unit_file").get<std::string>();
    for (const Json& m : u.at("models")) {
        au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                           m.at("weapons").get<std::vector<std::string>>()});
    }
    if (u.contains("enhancement")) {
        au.enhancement = ArmyEnhancement{u.at("enhancement").at("name").get<std::string>(), u.at("detachment").get<std::string>(),
                                         u.at("enhancement").at("model").get<std::string>()};
    }
    return au;
}

// A Strike Force roster of `detachment`: a Cadian Castellan (the Warlord) and the scenario's own units, so the
// inventory lists the detachment's rules and the units' datasheets' rules (D-147).
ArmyList list_with(const std::vector<Json>& units, const std::string& detachment) {
    const Catalogue& c = am_catalogue();
    const CatalogueDatasheet* d = find_offered(c, "Cadian Castellan");
    if (d == nullptr || !d->path) throw DataError("no Cadian Castellan");
    const std::optional<ArmyUnit> castellan = default_unit(factions().resolve(*d->path), *d->path);
    if (!castellan) throw DataError("no default Cadian Castellan");
    ArmyList l{"M206", kAM, {*castellan}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A the Astra Militarum units (army rules on), side B the stock Tyranids' units `b`.
Json battle_json(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& detachment = "Combined Arms") {
    std::vector<Json> scenario_units;
    for (Json u : a) {
        u.erase("detachment");
        scenario_units.push_back(u);
    }
    Json scenario = small_battle(scenario_units, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, list_with(a, detachment), tyranids_strike_force(), factions().all, factions().resolve);
    return scenario;
}
GameState battle(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& detachment = "Combined Arms") {
    return build(battle_json(a, b, detachment));
}

// ---- the records ----

std::optional<std::uint32_t> find_record(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    return std::nullopt;
}
std::uint32_t record_index(const GameState& gs, const std::string& name) {
    const auto i = find_record(gs, name);
    if (!i) throw std::logic_error("no record " + name);
    return *i;
}

Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules/imperium_astra_militarum" / (file + ".json"));
}

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

GameState at(GameState gs, Stage stage, Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

template <class T>
bool has_kind(const AttackProfile& p) {
    return std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<T>(a); });
}

bool rolls_with(const AttackProfile& p, std::uint32_t record) {
    return std::any_of(p.roll_rules.begin(), p.roll_rules.end(), [record](const RuleBlockRef& r) { return r.record == record; });
}

std::string weapon_named(const Model& m, WeaponKind kind) {
    for (const Weapon& w : m.weapons) {
        if (w.kind == kind) return w.name;
    }
    throw std::logic_error("no weapon of that kind");
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// The rules a trigger makes for `record` now, by effect.
std::set<std::uint32_t> triggered_effects(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::set<std::uint32_t> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.insert(r.effect);
    }
    return out;
}

// ---- paced play ----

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
    return wh40k::test::neutral_action(gs);
}

template <typename Stop>
void drive(GameState& gs, Stop stop, int guard = 2000) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    const ValidationResult v = validate_action(gs, gs.pending->side, a);
    EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

std::optional<action::UseRule> rule_offer(const GameState& gs, Side side, std::uint32_t record, std::uint32_t effect) {
    if (!gs.pending || gs.pending->side != side) return std::nullopt;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == record && u->effect == effect) return *u;
    }
    return std::nullopt;
}

bool deep_strike_granted(const Unit& u) {
    return std::all_of(u.models.begin(), u.models.end(), [](const Model& m) {
        return std::any_of(m.granted.begin(), m.granted.end(), [](const GrantedRule& g) {
            return g.ability && g.ability->ability && std::holds_alternative<unit_ability::DeepStrike>(*g.ability->ability);
        });
    });
}

// The 51 records of M206, by file.
const std::vector<std::string>& m206_files() {
    static const std::vector<std::string> files{
        "aquiline_prow",
        "assault",
        "bring_it_down",
        "brutal_disciplinarian",
        "brutal_disciplinarian_on_foot",
        "cadia_stands",
        "covering_fire",
        "covert_stealth_team",
        "damaged_1_5_wounds_remaining_avenger_strike_fighter",
        "damaged_1_5_wounds_remaining_valkyrie",
        "daring_recon",
        "engine_speaker",
        "enginseer",
        "get_back_in_the_fight",
        "grenadiers",
        "grim_demeanour",
        "gung_ho_command",
        "holy_piety",
        "horsemasters",
        "icon_of_discipline",
        "leading_the_charge",
        "like_fighting_a_shadow",
        "malign_wardings_psychic",
        "mobile_hunter_killers",
        "ogryn_bodyguard",
        "omnissiahs_blessing",
        "one_man_army",
        "point_blank_barrage",
        "political_overwatch",
        "precision_drop",
        "psychic_barrier_psychic",
        "screening_line",
        "senior_officer",
        "shock_troops",
        "shoot_sharp_and_scarper",
        "signal_flares",
        "signal_flares_designation_force",
        "storm_troopers",
        "summary_execution",
        "supreme_commander",
        "tactical_genius",
        "tanith_camo_cloaks",
        "tempestor_prime",
        "the_collegiate_astrolex",
        "the_lord_solar",
        "thunderous_head_butt",
        "using_commissar_graves",
        "vengeance_for_the_omnissiah",
        "wall_of_muscle",
        "war_hymns",
        "will_of_iron",
    };
    return files;
}

}  // namespace

// ==== The survey: every M206 row is applied ====

TEST(D236_Survey, EveryM206RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch45_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != survey.at("catalogue")) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
        }
    }
    int rows = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record").get<std::string>() != "M206") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        ASSERT_NE(it, status.end());
        // Assault and Supreme Commander restate a core rule and a Warlord rule: inert hand-written records (X3).
        const bool inert = name == "Assault" || name == "Supreme Commander";
        for (const std::string& s : it->second) EXPECT_EQ(s, inert ? "hand_written" : "record");
    }
    EXPECT_EQ(rows, 50);
}

// Airborne Insertion (a set-up within 6" of a Valkyrie that moved, after the transport's move) is case EM1, built by
// M204: its row moved to M208 (D-236 section 3).
TEST(D236_Survey, AirborneInsertionMovedToM208) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch45_survey.json");
    bool found = false;
    for (const Json& row : survey.at("rows")) {
        if (row.at("name").get<std::string>() != "Airborne Insertion") continue;
        found = true;
        EXPECT_EQ(row.at("record").get<std::string>(), "M208");
        EXPECT_EQ(row.at("engine"), Json::array({"M204"}));
        EXPECT_EQ(row.at("cases"), Json::array({"EM1"}));
    }
    EXPECT_TRUE(found);
}

TEST(D236_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m206_files().size(), 51u);
    for (const std::string& file : m206_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

// ==== The forms ====

// A triggered core ability is the bearer's for the battle (D-150), or the rule's unit's for its entry's lifetime
// (Covert Stealth Team's Deep Strike, until the start of the next Shooting phase); for the battle it is still refused.
TEST(D236_Forms, ATriggeredCoreAbilityOfTheUnitForItsEntrysLifetime) {
    Json ok = record_json("covert_stealth_team");
    EXPECT_EQ(record_refusal(ok), "accepted");
    Json bad = ok;
    bad["effects"][0]["for"] = "battle";
    EXPECT_TRUE(has(record_refusal(bad), "for the battle")) << record_refusal(bad);
    bad = ok;
    bad["effects"][0]["who"] = "army";
    EXPECT_NE(record_refusal(bad), "accepted");
}

TEST(D236_Forms, AModelDestroyedRuleOfFriendlyUnitsMeasuresToWhereTheModelWas) {
    Json ok = record_json("vengeance_for_the_omnissiah");
    EXPECT_EQ(record_refusal(ok), "accepted");
    Json bad = ok;
    bad["effects"][0]["when"]["units"].erase("within_in");
    EXPECT_EQ(record_refusal(bad), "accepted");  // any friendly VEHICLE model, wherever
    bad = ok;
    bad["effects"][0]["who"] = "army";
    EXPECT_NE(record_refusal(bad), "accepted");
}

// ==== Behaviour: the records in play ====

// "While this model is leading a unit, ranged weapons equipped by models in that unit have [SUSTAINED HITS 1]."
TEST(AR_SeniorOfficer, WhileLeadingTheUnitsRangedWeaponsHaveSustainedHits) {
    Json castellan = am("cadian_castellan", 30.0f);
    castellan["attached_to"] = 0;
    castellan.erase("formation");
    GameState gs = battle({am("kasrkin", 20.0f), castellan});
    Unit& k = unit_with(gs, Side::A, "Kasrkin Trooper");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_below(t, k.models.front(), 8.0f);
    const Model& trooper = *std::find_if(k.models.begin(), k.models.end(), [](const Model& m) { return m.type_name == "Kasrkin Trooper"; });
    EXPECT_TRUE(has_kind<ability::SustainedHits>(attack_profile(gs, trooper, weapon_named(trooper, WeaponKind::Ranged), t, kShooting)));
    // Get Back in the Fight: the led unit can shoot after falling back.
    EXPECT_TRUE(record_eligible_after(gs, k, false, MoveType::FallBack));

    GameState alone = battle({am("kasrkin", 20.0f)});
    Unit& k2 = unit_with(alone, Side::A, "Kasrkin Trooper");
    Unit& t2 = unit_with(alone, Side::B, "Termagants");
    row_below(t2, k2.models.front(), 8.0f);
    const Model& t2r = *std::find_if(k2.models.begin(), k2.models.end(), [](const Model& m) { return m.type_name == "Kasrkin Trooper"; });
    EXPECT_FALSE(has_kind<ability::SustainedHits>(attack_profile(alone, t2r, weapon_named(t2r, WeaponKind::Ranged), t2, kShooting)));
    EXPECT_FALSE(record_eligible_after(alone, k2, false, MoveType::FallBack));
}

// "While this unit contains a Catachan Commander (an OFFICER model), ranged weapons ... have [ASSAULT]."
TEST(AR_GungHoCommand, ACatachanCommandSquadsRangedWeaponsHaveAssault) {
    GameState gs = battle({am("catachan_command_squad", 20.0f)});
    Unit& s = unit_with(gs, Side::A, "Catachan Commander");
    for (const Model& m : s.models) {
        SCOPED_TRACE(m.type_name);
        EXPECT_TRUE(weapon_abilities(gs, s, m, wh40k::test::weapon_of(m, weapon_named(m, WeaponKind::Ranged))).has<ability::Assault>());
        EXPECT_FALSE(weapon_abilities(gs, s, m, wh40k::test::weapon_of(m, weapon_named(m, WeaponKind::Melee))).has<ability::Assault>());
    }
    // Without the Catachan Commander (an Infantry Squad has no OFFICER), none.
    GameState other = battle({am("kasrkin", 20.0f)});
    const Unit& k = unit_with(other, Side::A, "Kasrkin Trooper");
    const Model& km = k.models.back();
    EXPECT_FALSE(weapon_abilities(other, k, km, wh40k::test::weapon_of(km, weapon_named(km, WeaponKind::Ranged))).has<ability::Assault>());
}

TEST(AR_TempestorPrime, WhileTheUnitContainsATempestorPrimeItsRangedWeaponsHaveSustainedHits) {
    GameState gs = battle({am("militarum_tempestus_command_squad", 20.0f)});
    Unit& s = unit_with(gs, Side::A, "Tempestor Prime");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_below(t, s.models.front(), 8.0f);
    for (const Model& m : s.models) {
        SCOPED_TRACE(m.type_name);
        EXPECT_TRUE(has_kind<ability::SustainedHits>(attack_profile(gs, m, weapon_named(m, WeaponKind::Ranged), t, kShooting)));
    }
}

TEST(AR_TanithCamoCloaks, GauntsGhostsHaveTheBenefitOfCover) {
    GameState gs = battle({am("gaunts_ghosts", 20.0f), am("kasrkin", 40.0f)});
    EXPECT_TRUE(record_cover(gs, unit_with(gs, Side::A, "Ibram Gaunt")));
    EXPECT_FALSE(record_cover(gs, unit_with(gs, Side::A, "Kasrkin Trooper")));
}

// "While this model is within 3\" of one or more friendly ASTRA MILITARUM VEHICLE units, it has Lone Operative."
TEST(AR_Enginseer, LoneOperativeWithinThreeInchesOfAVehicle) {
    GameState gs = battle({am("tech_priest_enginseer", 20.0f), am("scout_sentinels", 40.0f)});
    Unit& e = unit_with(gs, Side::A, "Tech-Priest Enginseer");
    Unit& s = unit_with(gs, Side::A, "Scout Sentinel");
    row_at(e, 20.0f, 10.0f);
    row_at(s, 20.0f, 20.0f);
    EXPECT_FALSE(lone_operative_mm(gs, e).has_value());
    row_at(s, 20.0f, 12.5f);
    EXPECT_TRUE(lone_operative_mm(gs, e).has_value());
}

// Covering Fire: Fire Overwatch hits on 5+, or on 4+ within 6" of a friendly PLATOON unit (a Catachan Command Squad).
TEST(AR_CoveringFire, SnapShotsHitOnFivesOrFoursNearAPlatoon) {
    GameState gs = battle({am("cadian_heavy_weapons_squad", 15.0f), am("catachan_command_squad", 40.0f)});
    Unit& h = unit_with(gs, Side::A, "Heavy Weapons Team w/ Heavy bolter");
    Unit& c = unit_with(gs, Side::A, "Catachan Commander");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(h, 20.0f, 10.0f);
    row_at(c, 50.0f, 10.0f);
    row_below(t, h.models.front(), 10.0f);
    AttackContext snap = kShooting;
    snap.snap_shooting = true;
    const Model& m = h.models.front();
    EXPECT_EQ(attack_profile(gs, m, weapon_named(m, WeaponKind::Ranged), t, snap).snap_hits_on, std::optional<int>(5));
    row_at(unit_with(gs, Side::A, "Catachan Commander"), 25.0f, 10.0f);
    const Unit& h2 = unit_with(gs, Side::A, "Heavy Weapons Team w/ Heavy bolter");
    EXPECT_EQ(attack_profile(gs, h2.models.front(), weapon_named(h2.models.front(), WeaponKind::Ranged),
                             unit_with(gs, Side::B, "Termagants"), snap)
                  .snap_hits_on,
              std::optional<int>(4));
}

// "Each time a model in this unit makes a ranged attack that targets the closest eligible target, improve the AP."
TEST(AR_PointBlankBarrage, RangedAttacksAtTheClosestTargetImproveAp) {
    GameState gs = battle({am("ogryn_squad", 20.0f)}, {termagants(), carnifex()});
    Unit& o = unit_with(gs, Side::A, "Ogryn");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    row_below(t, o.models.front(), 4.0f);
    row_below(c, o.models.front(), 10.0f);
    const Model& m = o.models.front();
    const std::string gun = weapon_named(m, WeaponKind::Ranged);
    const int base = attack_profile(gs, m, gun, c, kShooting).armour_penetration;
    EXPECT_EQ(wh40k::test::weapon_of(m, gun).armour_penetration, base);
    EXPECT_EQ(attack_profile(gs, m, gun, t, kShooting).armour_penetration, base - 1);
}

TEST(AR_BringItDown, RangedAttacksAtMonstersAndVehiclesRerollOnesToHitAndWound) {
    GameState gs = battle({am("catachan_heavy_weapons_squad", 20.0f)}, {termagants(), carnifex()});
    const std::uint32_t rec = record_index(gs, "Bring it Down!");
    Unit& h = unit_with(gs, Side::A, "Heavy Weapons Team w/ Heavy bolter");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    row_below(t, h.models.front(), 6.0f);
    row_below(c, h.models.front(), 12.0f);
    const Model& m = h.models.front();
    const std::string gun = weapon_named(m, WeaponKind::Ranged);
    EXPECT_TRUE(rolls_with(attack_profile(gs, m, gun, c, kShooting), rec));
    EXPECT_FALSE(rolls_with(attack_profile(gs, m, gun, t, kShooting), rec));
}

// Covert Stealth Team: at the end of the opponent's turn, unengaged, into Strategic Reserves; Deep Strike until the
// start of its next Shooting phase, and it must be set up again in its next Movement phase (in the first battle round
// too).
TEST(AR_CovertStealthTeam, AtTheEndOfTheOpponentsTurnIntoReservesWithDeepStrikeAndItMustArrive) {
    GameState gs = battle({am("gaunts_ghosts", 20.0f)});
    const UnitId ghosts = unit_with(gs, Side::A, "Ibram Gaunt").id;
    const std::uint32_t record = record_index(gs, "Covert Stealth Team");
    gs.first_turn = Side::B;
    start_game_paced(gs);
    drive(gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 0).has_value(); });
    EXPECT_EQ(gs.flow.battle_round, 1);
    paced(gs, *rule_offer(gs, Side::A, record, 0));
    ASSERT_NE(find_in_reserves(gs, ghosts), nullptr);
    EXPECT_TRUE(deep_strike_granted(*find_in_reserves(gs, ghosts)));
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    EXPECT_EQ(gs.flow.battle_round, 1);
    bool deploys = false;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (const auto* d = std::get_if<action::DeployUnit>(&a); d != nullptr && d->unit == ghosts) deploys = true;
    }
    EXPECT_TRUE(deploys);
    const std::string stays = refusal(gs, Side::A, action::StartMove{ghosts, MoveType::RemainStationary, std::nullopt, {}});
    EXPECT_TRUE(has(stays, "must make an ingress move")) << stays;
}

// "If a friendly ASTRA MILITARUM VEHICLE model is destroyed within 12\" of this model, ... its Enginseer Axe has A6
// for the rest of the battle": a Scout Sentinel lost within 12" is heard, one beyond is not.
TEST(AR_VengeanceForTheOmnissiah, AFriendlyVehicleModelDestroyedWithinTwelveInches) {
    GameState gs = battle({am("tech_priest_enginseer", 20.0f), am("scout_sentinels", 40.0f)});
    const std::uint32_t rec = record_index(gs, "Vengeance for the Omnissiah");
    Unit& e = unit_with(gs, Side::A, "Tech-Priest Enginseer");
    Unit& s = unit_with(gs, Side::A, "Scout Sentinel");
    ASSERT_GE(s.models.size(), 1u);
    row_at(e, 20.0f, 10.0f);
    row_at(s, 20.0f, 18.0f);
    detail::Trigger t;
    t.kind = RecordTrigger::ModelDestroyed;
    t.unit = s.id;
    t.victim = s.models.front();
    const GameState now = at(gs, Stage::Shoot, Side::B);
    EXPECT_EQ(triggered_effects(now, t, rec), std::set<std::uint32_t>{0});
    t.victim->position.y += in(20.0f);
    EXPECT_TRUE(triggered_effects(now, t, rec).empty());
    // An enemy model is not heard.
    t.unit = unit_with(gs, Side::B, "Termagants").id;
    t.victim = unit_with(gs, Side::B, "Termagants").models.front();
    t.victim->position = s.models.front().position;
    EXPECT_TRUE(triggered_effects(now, t, rec).empty());
}

// Every VEHICLE model counts, one lost together with the rest of its unit too: two Scout Sentinels destroyed at once, the
// first within 12" of the Enginseer and the last beyond it.
TEST(AR_VengeanceForTheOmnissiah, AModelLostWithItsWholeUnitIsHeardFromWhereItWas) {
    Json sentinels = am("scout_sentinels", 40.0f);
    sentinels["models"][0]["count"] = 2;
    const GameState start = at(battle({am("tech_priest_enginseer", 20.0f), sentinels}), Stage::Shoot, Side::B);
    const std::uint32_t rec = record_index(start, "Vengeance for the Omnissiah");
    // The rule's uses queued once both are destroyed by mortal wounds, the nearer first, its gap to the Enginseer `gap_in`.
    const auto heard = [&](float gap_in) {
        GameState gs = start;
        Unit& e = unit_with(gs, Side::A, "Tech-Priest Enginseer");
        Unit& s = unit_with(gs, Side::A, "Scout Sentinel");
        row_at(e, 10.0f, 5.0f);
        Model& near = s.models.at(0);
        Model& far = s.models.at(1);
        near.position = Position{in(10.0f), in(5.0f) + e.models.front().base.diameter_mm / 2.0f + in(gap_in) +
                                                near.base.diameter_mm / 2.0f};
        far.position = Position{near.position.x, near.position.y + near.base.diameter_mm + in(1.5f)};
        const int wounds = near.wounds_remaining + far.wounds_remaining;
        std::vector<GameEvent> events;
        detail::inflict_mortal_wounds_by_priority(gs, s, wounds, {near.id, far.id}, events);
        EXPECT_TRUE(is_destroyed(*gs.find_unit(s.id)));
        return std::count_if(gs.flow.rule_queue.begin(), gs.flow.rule_queue.end(),
                             [rec](const QueuedRule& q) { return !q.offer && q.rule.record == rec; });
    };
    EXPECT_EQ(heard(11.0f), 1);  // the last is more than 12" away
    EXPECT_EQ(heard(13.0f), 0);  // both are
}

namespace {

// An Enginseer (the bearer of Engine Speaker, or not) within 3" of both models of a Scout Sentinels unit, the second
// having lost 2 wounds, up to its Omnissiah's Blessing's choice of a model.
GameState blessing_offered(bool engine_speaker) {
    Json enginseer = am("tech_priest_enginseer", 20.0f);
    if (engine_speaker) {
        enginseer["enhancement"] = Json{{"name", "Engine Speaker"}, {"model", "Tech-Priest Enginseer"}};
        enginseer["detachment"] = "Steel Hammer";
    }
    Json sentinels = am("scout_sentinels", 30.0f);
    sentinels["models"][0]["count"] = 2;
    GameState gs = battle({enginseer, sentinels}, {termagants()}, "Steel Hammer");
    Unit& s = unit_with(gs, Side::A, "Scout Sentinel");
    row_at(s, 20.0f, 13.0f);
    s.models.at(1).wounds_remaining -= 2;
    const Position a = s.models.at(0).position;
    const Position b = s.models.at(1).position;
    unit_with(gs, Side::A, "Tech-Priest Enginseer").models.front().position = Position{(a.x + b.x) / 2.0f, a.y - in(3.0f)};
    gs.first_turn = Side::A;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A); });
    return gs;
}

}  // namespace

// Omnissiah's Blessing: "select one friendly ASTRA MILITARUM VEHICLE model within 3\" of this model": that model alone
// regains lost wounds and has the 4+ invulnerable save, not the unit's other model.
TEST(AR_OmnissiahsBlessing, TheSelectedModelAloneIsBlessed) {
    GameState gs = blessing_offered(false);
    const UnitId id = unit_with(gs, Side::A, "Scout Sentinel").id;
    const float before = model_move(gs, *gs.find_unit(id), gs.find_unit(id)->models.at(1)).value_mm;
    const int lost = gs.find_unit(id)->models.at(1).wounds_remaining;
    ASSERT_EQ(std::get<decision::ChooseRuleOption>(gs.pending->kind).options, 2u);  // each model of the unit
    paced(gs, action::ChooseRuleOption{1});
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    const Unit& s = *gs.find_unit(id);
    EXPECT_GT(s.models.at(1).wounds_remaining, lost);
    EXPECT_EQ(model_invuln_save(gs, s, s.models.at(1)).value, 4);
    EXPECT_NE(model_invuln_save(gs, s, s.models.at(0)).value, 4);
    EXPECT_NEAR(model_move(gs, s, s.models.at(1)).value_mm, before, 0.01f);  // without Engine Speaker, no Move bonus
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

// Engine Speaker: each time the bearer uses Omnissiah's Blessing, "the selected VEHICLE model" has +3" M until the start
// of the next Command phase, not its unit's other model.
TEST(AR_EngineSpeaker, TheBlessedModelAloneMovesThreeInchesFurther) {
    // The bearer's own Omnissiah's Blessing selection ("own"), not another Enginseer's.
    const RuleRecord r = parse_rule_record(record_json("engine_speaker"), "engine_speaker");
    const auto& sel = std::get<RecordSelect>(r.effects.at(0).steps.at(0));
    EXPECT_TRUE(sel.units.own);
    EXPECT_EQ(sel.units.selected, "omnissiahs_blessing");
    GameState gs = blessing_offered(true);
    const UnitId id = unit_with(gs, Side::A, "Scout Sentinel").id;
    const float before = model_move(gs, *gs.find_unit(id), gs.find_unit(id)->models.at(1)).value_mm;
    paced(gs, action::ChooseRuleOption{1});
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    const Unit& s = *gs.find_unit(id);
    EXPECT_NEAR(model_move(gs, s, s.models.at(1)).value_mm, before + in(3.0f), 0.01f);
    EXPECT_NEAR(model_move(gs, s, s.models.at(0)).value_mm, before, 0.01f);
    EXPECT_EQ(model_invuln_save(gs, s, s.models.at(1)).value, 4);
}

// M206 (D-236): "as" names a selected model; an empty name is refused.
TEST(D236_Forms, ASelectedModelsNameIsNotEmpty) {
    Json j = record_json("omnissiahs_blessing");
    const RuleRecord r = parse_rule_record(j, "blessing");
    EXPECT_EQ(std::get<RecordSelectModel>(r.effects.at(0).steps.at(0)).as, "omnissiahs_blessing");
    j["effects"][0]["do"][0]["select_model"]["as"] = "";
    EXPECT_THROW((void)parse_rule_record(j, "blessing"), std::runtime_error);
}

// "While a unit is designated, that unit has +3\" detection range": a state, so two units with Signal Flares never give
// one enemy unit +3" twice.
TEST(AR_SignalFlares, AUnitDesignatedTwiceStillHasThreeInchesOnly) {
    GameState gs = battle({am("scout_sentinels", 15.0f), am("scout_sentinels", 40.0f)});
    const std::uint32_t rec = record_index(gs, "Signal Flares");
    std::vector<UnitId> sentinels;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A) sentinels.push_back(u.id);
    }
    ASSERT_EQ(sentinels.size(), 2u);
    const UnitId target = unit_with(gs, Side::B, "Termagants").id;
    row_at(*gs.find_unit(sentinels[0]), 15.0f, 10.0f);
    row_at(*gs.find_unit(sentinels[1]), 25.0f, 10.0f);
    row_at(*gs.find_unit(target), 20.0f, 18.0f);
    gs.first_turn = Side::A;
    start_game_paced(gs);
    const auto offered = [rec](const GameState& g) { return rule_offer(g, Side::A, rec, 0).has_value(); };
    drive(gs, offered);
    paced(gs, *rule_offer(gs, Side::A, rec, 0));
    // Every further use the rules allow is made, until the units are selected to shoot.
    drive(gs, [&](const GameState& g) { return offered(g) || deciding<decision::Shoot>(g, Side::A); });
    for (int i = 0; i < 4 && offered(gs); ++i) {
        paced(gs, *rule_offer(gs, Side::A, rec, 0));
        drive(gs, [&](const GameState& g) { return offered(g) || deciding<decision::Shoot>(g, Side::A); });
    }
    const Unit& t = *gs.find_unit(target);
    EXPECT_EQ(record_characteristic_effects(gs, t, t.models.front(), ModifiedValue::DetectionRange).modifiers.size(), 1u);
}

// Signal Flares is the datasheet's own ability (BSData links it as a shared rule): 22.02 doesn't hold it to an ASTRA
// MILITARUM army, so a Genestealer Cults army's Scout Sentinels have it.
TEST(AR_SignalFlares, HoldsInAGenestealerCultsArmyToo) {
    const Json sentinels = am("scout_sentinels", 20.0f);
    const std::string gsc = "genestealer_cults";
    const Faction* f = find_faction(factions().all, gsc);
    ASSERT_NE(f, nullptr);
    ArmyList list{"M206", gsc, {army_unit(sentinels)}, BattleSize::StrikeForce, std::nullopt};
    list.roster = ArmyRoster{army_faction_keywords(*f->loaded.data).front(), {"Brood Brother Auxilia"},
                             available_dispositions(*f->loaded.data, std::vector<std::string>{"Brood Brother Auxilia"}).front(),
                             std::nullopt};
    Json scenario = small_battle({sentinels}, {termagants()});
    add_army_rules(scenario, list, tyranids_strike_force(), factions().all, factions().resolve);
    const GameState gs = build(scenario);
    const std::optional<std::uint32_t> rec = find_record(gs, "Signal Flares");
    ASSERT_TRUE(rec.has_value());
    EXPECT_TRUE(std::any_of(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                            [&](const RecordAttachment& a) { return a.record == *rec && a.side == Side::A; }));
}

// Leading the Charge: once Dreir's unit ends a charge move, its melee weapons have [DEVASTATING WOUNDS] this turn.
TEST(AR_LeadingTheCharge, AfterAChargeMoveMeleeWeaponsHaveDevastatingWounds) {
    GameState gs = battle({am("lord_marshal_dreir", 20.0f)});
    const std::uint32_t rec = record_index(gs, "Leading the Charge");
    Unit& d = unit_with(gs, Side::A, "Lord Marshal Dreir");
    detail::Trigger t;
    t.kind = RecordTrigger::EndsChargeMove;
    t.unit = d.id;
    EXPECT_EQ(triggered_effects(at(gs, Stage::Charge, Side::A), t, rec), std::set<std::uint32_t>{0});
}

TEST(AR_WillOfIron, YarrickIsSetBackUpOnceWithThreeWounds) {
    const RuleRecord r = parse_rule_record(record_json("will_of_iron"), "will_of_iron");
    const auto& b = std::get<RecordSetBackUp>(r.effects.at(0).blocks.at(0));
    EXPECT_EQ(b.wounds, 3);
    GameState gs = battle({am("commissar_yarrick", 20.0f)});
    EXPECT_TRUE(find_record(gs, "Will of Iron").has_value());
}

TEST(AR_UsingCommissarGraves, AtMostOneCommissarGravesInTheArmy) {
    const RuleRecord r = parse_rule_record(record_json("using_commissar_graves"), "using_commissar_graves");
    ASSERT_TRUE(r.muster.has_value());
    ASSERT_EQ(r.muster->at_most.size(), 1u);
    EXPECT_EQ(r.muster->at_most.front().count, 1);
}

// Every M206 record a loadable datasheet carries is attached in a battle with that datasheet (D-148).
TEST(D236_Survey, TheDatasheetsRecordsAreInPlayWithTheirUnits) {
    const std::vector<std::pair<std::string, std::string>> cases{
        {"commissar_graves", "Aquiline Prow"},       {"catachan_heavy_weapons_squad", "Bring it Down!"},
        {"commissar_graves", "Brutal Disciplinarian"}, {"cadian_heavy_weapons_squad", "Covering Fire"},
        {"gaunts_ghosts", "Covert Stealth Team"},     {"scout_sentinels", "Daring Recon"},
        {"tech_priest_enginseer", "Enginseer"},       {"cadian_castellan", "Get Back in the Fight"},
        {"krieg_combat_engineers", "Grenadiers"},     {"catachan_command_squad", "Gung-ho Command"},
        {"ministorum_priest", "Holy Piety"},          {"attilan_rough_riders", "Horsemasters"},
        {"lord_marshal_dreir", "Leading the Charge"}, {"sly_marbo", "Like Fighting a Shadow"},
        {"armoured_sentinels", "Mobile Hunter-killers"},
        {"sly_marbo", "One-man Army"},                {"ogryn_squad", "Point-blank Barrage"},
        {"tempestus_aquilons", "Precision Drop"},
        {"death_riders", "Screening Line"},           {"cadian_castellan", "Senior Officer"},
        {"lord_solar_leontus", "The Lord Solar"},     {"ursula_creed", "Tactical Genius"},
        {"nork_deddog", "Thunderous Head-butt"},      {"ministorum_priest", "War Hymns"},
        {"commissar_yarrick", "Will of Iron"},        {"valkyrie", "Damaged: 1-5 Wounds Remaining"},
    };
    for (const auto& [file, rule] : cases) {
        SCOPED_TRACE(file + ": " + rule);
        const GameState gs = battle({am(file, 20.0f)});
        const std::optional<std::uint32_t> rec = find_record(gs, rule);
        ASSERT_TRUE(rec.has_value());
        bool attached = false;
        for (const RecordAttachment& a : gs.army_rules->attachments) attached = attached || a.record == *rec;
        EXPECT_TRUE(attached);
    }
}

// "This unit" of an attached unit is the whole of it (19.01): each of these three is measured from every model, the part
// without the ability too.
namespace {

// The unit `file` with the leader `leader` attached.
GameState led_by(const std::string& file, const std::string& leader) {
    Json l = am(leader, 30.0f);
    l["attached_to"] = 0;
    l.erase("formation");
    return battle({am(file, 20.0f), l});
}
Unit& side_a_unit(GameState& gs) {
    return *std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.side == Side::A; });
}
// The models of the unit with the rule of `record` (`with`) or without it, set at `x`,`y` in a line across.
void place_part(GameState& gs, std::uint32_t record, bool with, float x, float y) {
    const auto a = std::find_if(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                                [record](const RecordAttachment& r) { return r.record == record && r.side == Side::A; });
    ASSERT_NE(a, gs.army_rules->attachments.end());
    ASSERT_FALSE(a->models.empty());
    float at_x = x;
    for (Model& m : side_a_unit(gs).models) {
        const bool has_it = std::find(a->models.begin(), a->models.end(), m.id) != a->models.end();
        if (has_it != with) continue;
        m.position = Position{in(at_x), in(y)};
        at_x += 2.0f;
    }
}

}  // namespace

// Cadia Stands!: "while ... this unit is within range of an objective, this unit can re-roll battle-shock rolls": the
// Shock Troops alone on it, their Command Squad off it.
TEST(AR_CadiaStands, TheLedUnitsModelsOnTheObjectiveCount) {
    GameState gs = led_by("cadian_shock_troops", "cadian_command_squad");
    const std::uint32_t rec = record_index(gs, "Cadia Stands!");
    place_part(gs, rec, false, 5.0f, 10.0f);
    place_part(gs, rec, true, 5.0f, 20.0f);
    const auto rerolls = [rec](const GameState& g, const Unit& u) {
        const std::vector<RuleBlockRef> r = record_roll_rules(g, u, nullptr, RecordRoll::BattleShock);
        return std::any_of(r.begin(), r.end(), [rec](const RuleBlockRef& x) { return x.record == rec; });
    };
    gs.mission = Mission{};
    gs.mission->objectives.push_back(ObjectiveArea{"Far", Position{in(50.0f), in(30.0f)}, in(6.0f)});
    EXPECT_FALSE(rerolls(gs, side_a_unit(gs)));
    gs.mission->objectives.push_back(ObjectiveArea{"Here", Position{in(5.0f), in(10.0f)}, in(6.0f)});
    EXPECT_TRUE(rerolls(gs, side_a_unit(gs)));
}

// Signal Flares: "this unit can select one visible enemy unit within 12\"": within 12" of the leader alone.
TEST(AR_SignalFlares, MeasuredFromTheWholeLedUnit) {
    // Whether the Termagants are designated once the unit used Signal Flares, its leader part at `leader_y`.
    const auto designated = [](float leader_y) {
        GameState gs = led_by("krieg_combat_engineers", "krieg_command_squad");
        const std::uint32_t rec = record_index(gs, "Signal Flares");
        place_part(gs, rec, true, 5.0f, 5.0f);
        place_part(gs, rec, false, 5.0f, leader_y);
        const UnitId target = unit_with(gs, Side::B, "Termagants").id;
        row_at(*gs.find_unit(target), 10.0f, 25.0f);
        gs.first_turn = Side::A;
        start_game_paced(gs);
        drive(gs, [rec](const GameState& g) { return rule_offer(g, Side::A, rec, 0).has_value(); });
        paced(gs, *rule_offer(gs, Side::A, rec, 0));
        drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
        const Unit& t = *gs.find_unit(target);
        return !record_characteristic_effects(gs, t, t.models.front(), ModifiedValue::DetectionRange).modifiers.empty();
    };
    EXPECT_TRUE(designated(17.0f));
    EXPECT_FALSE(designated(7.0f));
}

// Screening Line: "if an enemy unit ends a move within 8\" of this unit": within 8" of Lord Marshal Dreir alone.
TEST(AR_ScreeningLine, MeasuredFromTheWholeLedUnit) {
    const auto heard = [](float leader_y) {
        GameState gs = led_by("death_riders", "lord_marshal_dreir");
        const std::uint32_t rec = record_index(gs, "Screening Line");
        place_part(gs, rec, true, 5.0f, 5.0f);
        place_part(gs, rec, false, 9.0f, leader_y);
        Unit& t = unit_with(gs, Side::B, "Termagants");
        row_at(t, 10.0f, 22.0f);
        detail::Trigger trigger;
        trigger.kind = RecordTrigger::EndsMove;
        trigger.unit = t.id;
        trigger.move = MoveType::Normal;
        return triggered_effects(at(gs, Stage::MoveUnits, Side::B), trigger, rec);
    };
    EXPECT_EQ(heard(16.0f), std::set<std::uint32_t>{0});
    EXPECT_TRUE(heard(8.0f).empty());
}

// M206 (D-236): "from": "unit" goes with what it measures, and only "unit" is known.
TEST(D236_Forms, FromTheWholeUnitIsRefusedWithoutAMeasure) {
    Json cadia = record_json("cadia_stands");
    EXPECT_TRUE(parse_rule_record(cadia, "cadia").effects.at(0).while_from_unit);
    cadia["effects"][0]["while"]["from"] = "trigger";
    EXPECT_PRED2(has, record_refusal(cadia), "D-236");
    cadia["effects"][0]["while"] = Json{{"from", "unit"}};
    EXPECT_PRED2(has, record_refusal(cadia), "D-236");
    Json line = record_json("screening_line");
    EXPECT_TRUE(parse_rule_record(line, "line").effects.at(0).trigger->from_unit);
    line["effects"][0]["when"]["from"] = "trigger";
    EXPECT_PRED2(has, record_refusal(line), "D-233");
}

// Precision Drop: only a set-up 24.09 (more than 8" from every enemy unit) would not allow is a precision drop, and bars
// the charge; an ordinary Deep Strike just beyond 8" does not.
TEST(AR_PrecisionDrop, OnlyASetUpWithinEightInchesBarsTheCharge) {
    GameState gs = battle({am("tempestus_aquilons", 20.0f)});
    const std::uint32_t rec = record_index(gs, "Precision Drop");
    const UnitId id = std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.side == Side::A; })->id;
    detail::Trigger t;
    t.kind = RecordTrigger::SetUp;
    t.unit = id;
    t.how = RecordSetUp::DeepStrike;
    row_at(*gs.find_unit(id), 20.0f, 20.0f, 1);  // its front rank nearest the enemy below
    row_below(unit_with(gs, Side::B, "Termagants"), gs.find_unit(id)->models.front(), 7.0f);
    EXPECT_EQ(triggered_effects(at(gs, Stage::MoveUnits, Side::A), t, rec), std::set<std::uint32_t>{1});
    row_below(unit_with(gs, Side::B, "Termagants"), gs.find_unit(id)->models.front(), 8.5f);
    const GameState beyond = at(gs, Stage::MoveUnits, Side::A);
    ASSERT_FALSE(is_engaged(beyond, *beyond.find_unit(id)));
    EXPECT_TRUE(triggered_effects(beyond, t, rec).empty());
}

// A Primaris Psyker leading a Kasrkin unit, on the battlefield, up to the start of side B's Shooting phase, its Psychic
// Barrier used: its D6 is pending.
GameState barrier_used() {
    Json psyker = am("primaris_psyker", 30.0f);
    psyker["attached_to"] = 0;
    psyker.erase("formation");
    GameState gs = battle({am("kasrkin", 20.0f), psyker});
    const std::uint32_t rec = record_index(gs, "Psychic Barrier (Psychic)");
    gs.first_turn = Side::B;
    start_game_paced(gs);
    drive(gs, [rec](const GameState& g) { return rule_offer(g, Side::A, rec, 0).has_value(); });
    EXPECT_EQ(gs.flow.stage, Stage::StartOfShootingPhase);
    EXPECT_EQ(turn_side(gs), Side::B);
    paced(gs, *rule_offer(gs, Side::A, rec, 0));
    EXPECT_TRUE(deciding<decision::RollDice>(gs, Side::A));
    return gs;
}

// Malign Wardings: "While this model is leading a unit, models in that unit have the Feel No Pain 4+ ability against
// Psychic Attacks."
TEST(AR_MalignWardings, TheLedUnitHasFeelNoPainAgainstPsychicAttacksOnly) {
    Json psyker = am("primaris_psyker", 30.0f);
    psyker["attached_to"] = 0;
    psyker.erase("formation");
    const GameState gs = battle({am("kasrkin", 20.0f), psyker});
    const Unit& k = *std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.side == Side::A; });
    for (const Model& m : k.models) {
        EXPECT_EQ(model_feel_no_pain(gs, k, m, WoundOrigin{false, true}), std::optional<int>(4)) << m.type_name;
        EXPECT_FALSE(model_feel_no_pain(gs, k, m, WoundOrigin{false, false}).has_value()) << m.type_name;
    }
}

// Psychic Barrier: "at the start of your opponent's Shooting phase, you can roll one D6 ... on a 2+, until the end of the
// phase, models in this PSYKER's unit have a 4+ invulnerable save."
TEST(AR_PsychicBarrier, OnATwoPlusTheUnitHasAFourPlusInvulnerableSaveForThePhase) {
    GameState gs = barrier_used();
    ScriptedDice two{std::vector<int>{2}};
    apply_action_paced(gs, Side::A, neutral(gs), two);
    const auto unit = [](const GameState& g) -> const Unit& {
        return *std::find_if(g.units.begin(), g.units.end(), [](const Unit& u) { return u.side == Side::A; });
    };
    for (const Model& m : unit(gs).models) EXPECT_EQ(model_invuln_save(gs, unit(gs), m).value, 4) << m.type_name;
    drive(gs, [](const GameState& g) { return g.flow.stage >= Stage::Charge; });
    const Model& trooper = unit(gs).models.front();
    EXPECT_NE(model_invuln_save(gs, unit(gs), trooper).value, 4);
}

// "... on a 1, this PSYKER's unit suffers D3 mortal wounds": a psychic ability's, so Malign Wardings' Feel No Pain 4+ is
// rolled against each (22.03).
TEST(AR_PsychicBarrier, OnAOneItsUnitSuffersPsychicMortalWounds) {
    GameState gs = barrier_used();
    ScriptedDice dice{std::vector<int>{1, 3}};  // the D6, then the D3: 2 mortal wounds
    apply_action_paced(gs, Side::A, neutral(gs), dice);
    for (int i = 0; i < 4 && dice.remaining() > 0; ++i) apply_action_paced(gs, decider(gs), neutral(gs), dice);
    EXPECT_EQ(dice.remaining(), 0u);
    drive(gs, [](const GameState& g) {
        const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
        return r != nullptr && r->roll == RollKind::FeelNoPain && g.pending->side == Side::A;
    }, 5);
}

// 22.03: a psychic ability's mortal wounds are inflicted by a psychic attack (Malign Wardings' Feel No Pain reads it).
TEST(AR_PsychicBarrier, TheMortalWoundsOnAOneArePsychic) {
    const Json j = record_json("psychic_barrier_psychic");
    const Json& on_one = j.at("effects").at(0).at("do").at(0).at("roll").at("table").at(0);
    EXPECT_EQ(on_one.at("do").at(0).at("mortal_wounds"), (Json{{"dice", "D3"}, {"psychic", true}}));
}

// Horsemasters: the Rough Riders can shoot and charge after falling back.
TEST(AR_Horsemasters, TheRoughRidersShootAndChargeAfterFallingBack) {
    GameState gs = battle({am("attilan_rough_riders", 20.0f), am("kasrkin", 40.0f)});
    const Unit& r = unit_with(gs, Side::A, "Rough Rider Sergeant");
    EXPECT_TRUE(record_eligible_after(gs, r, false, MoveType::FallBack));
    EXPECT_TRUE(record_eligible_after(gs, r, true, MoveType::FallBack));
    EXPECT_FALSE(record_eligible_after(gs, unit_with(gs, Side::A, "Kasrkin Trooper"), true, MoveType::FallBack));
}
