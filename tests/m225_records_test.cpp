// M225 (D-255): batch 4.6's Chaos Knights texts that need no new form (D-250 section 2, the survey's rows "M225"): the
// Traitoris Lance, Iconoclast Fiefdom, Lords of Dread, Houndpack Lance, Infernal Lance, Helhunt Lance, Bastions of
// Tyranny and Hunting Warpack detachment rules, enhancements and stratagems that today's forms express: 40 records in
// data/rules/chaos_chaos_knights/, each tested as AR_<Rule>. The rest of the catalogue's texts wait for the new cases
// (M227) or the long tail (M230).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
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
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::in;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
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
        out.all = catalogue_factions(root, faction_index(root, load_factions(root)));
        return out;
    }();
    return f;
}

const std::string kCK = "chaos_chaos_knights";

const Faction& knights() {
    const Faction* f = find_faction(factions().all, kCK);
    if (f == nullptr) throw DataError("no faction " + kCK);
    return *f;
}
const Catalogue& catalogue() { return *knights().loaded.data; }

// The catalogue's default unit of the datasheet named `name` (an allied one too), as a list unit.
ArmyUnit default_of(const std::string& name) {
    const CatalogueDatasheet* d = find_offered(catalogue(), name);
    if (d == nullptr || !d->path) throw DataError("no datasheet " + name + " in " + kCK);
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(*d->path), *d->path);
    if (!u) throw DataError("no default unit of " + name);
    return *u;
}

// The same unit as a scenario unit (a row at the front of its zone at `x`).
Json unit_of(const std::string& name, float x = 20.0f) {
    const ArmyUnit u = default_of(name);
    Json models = Json::array();
    for (const ArmyModelGroup& g : u.models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    return {{"unit_file", u.unit_file},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}
// The scenario unit with enhancement `name` on its model `model`.
Json bearing(Json unit, const std::string& name, const std::string& model) {
    unit["enhancement"] = Json{{"name", name}, {"model", model}};
    return unit;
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
    return au;
}

// A Strike Force roster of `detachment`: a Knight Desecrator (the Warlord, listed with `enhancement` when given) and
// the scenario's own units, so the inventory holds the detachment's rules, its stratagems, the enhancement and the
// datasheets' abilities (D-147). The enhancement's bearer in play is the scenario unit `bearing` names.
ArmyList knights_list(const std::string& detachment, const std::vector<Json>& units, const std::string& enhancement = {}) {
    const Catalogue& c = catalogue();
    ArmyList l{"M225", kCK, {default_of("Knight Desecrator")}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    if (!enhancement.empty()) l.units[0].enhancement = ArmyEnhancement{enhancement, detachment, l.units[0].models.front().type};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A the Chaos Knights' units in `detachment` (army rules on), side B the stock Tyranids' units `b`.
GameState battle(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b = {termagants()},
                 const std::string& enhancement = {}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, knights_list(detachment, a, enhancement), tyranids_strike_force(), factions().all,
                   factions().resolve);
    return build(scenario);
}

// ---- the records ----

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// A record of the milestone, by its file under data/rules/chaos_chaos_knights/.
Json record_json(const std::string& file) {
    return read_json_file(repo_root() / "data/rules" / kCK / (file + ".json"));
}
RuleRecord ck_rule(const std::string& file) { return parse_rule_record(record_json(file), file); }
Json first_block(const Json& record, std::size_t effect = 0) { return record.at("effects").at(effect).at("do").at(0); }

template <class T>
const T& block(const RecordEffect& e, std::size_t i = 0) {
    return std::get<T>(e.blocks.at(i));
}
template <class T>
const T& step(const RecordEffect& e, std::size_t i) {
    return std::get<T>(e.steps.at(i));
}
const RecordStratagem& stratagem_of(const RuleRecord& r) {
    if (!r.stratagem) throw std::logic_error("not a stratagem");
    return *r.stratagem;
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    // Wahapedia's INSENSATE BLOODTHIRST ends with a space: names are compared without trailing spaces.
    const auto trimmed = [](std::string s) {
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s;
    };
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (trimmed(stratagem_label(gs, s)) == trimmed(name)) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

std::string use_problem(const GameState& gs, const std::string& name, const StratagemMoment& m,
                        const std::vector<UnitId>& targets) {
    return faction_stratagem_problem(gs, Side::A, stratagem_named(gs, Side::A, name), m, targets, std::nullopt).value_or("");
}
bool when_now(const GameState& gs, const std::string& name, const StratagemMoment& m) {
    return faction_when_problem(gs, Side::A, stratagem_named(gs, Side::A, name), m).value_or("").find("WHEN is not now") ==
           std::string::npos;
}

// Uses the stratagem now (its CP, its effects); true when steps were queued.
bool use(GameState& gs, const std::string& name, const std::vector<UnitId>& targets) {
    detail::Events events;
    return detail::start_faction_stratagem(gs, Side::A, stratagem_named(gs, Side::A, name), targets, std::nullopt, events);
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

template <class T>
bool grants(const GameState& gs, const Unit& u, const Model& m, const std::string& weapon) {
    return weapon_abilities(gs, u, m, weapon_of(m, weapon)).has<T>();
}

// The model's first ranged (or melee) weapon.
std::string weapon_named(const Model& m, WeaponKind kind) {
    for (const Weapon& w : m.weapons) {
        if (w.kind == kind) return w.name;
    }
    throw std::logic_error("no weapon of that kind");
}

UnitId id_of(const GameState& gs, Side side, const std::string& type) {
    return unit_with(const_cast<GameState&>(gs), side, type).id;
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// Moves every model of `side`'s unit with model type `type` to `x`, `y` (inches), in a row.
void place(GameState& gs, Side side, const std::string& type, float x_in, float y_in) {
    Unit& u = unit_with(gs, side, type);
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        u.models[i].position = Position{in(x_in + 1.5f * static_cast<float>(i)), in(y_in), 0.0f};
    }
}

// ---- the milestone's rows ----

struct Row {
    std::string file;
    std::string kind;
    std::string name;
};

// The 40 records of M225 (D-255): the survey's rows "M225", by detachment.
const std::vector<Row>& m225_rows() {
    static const std::vector<Row> rows{
        // Bastions of Tyranny
        {"annihilate_the_unworthy", "detachment_rule", "Annihilate the Unworthy"},
        {"hate_filled_dominion", "enhancement", "Hate-filled Dominion"},
        {"pterrorshade_rookery", "enhancement", "Pterrorshade Rookery"},
        {"intimidating_reminder", "stratagem", "INTIMIDATING REMINDER"},
        {"pitiless_focus", "stratagem", "PITILESS FOCUS"},
        {"rune_cursed_stronghold", "stratagem", "RUNE-CURSED STRONGHOLD"},
        // Helhunt Lance
        {"hunters_helm", "enhancement", "Hunter's Helm"},
        {"beasthide_manifestation", "stratagem", "BEASTHIDE MANIFESTATION"},
        {"contemptuous_volleys", "stratagem", "CONTEMPTUOUS VOLLEYS"},
        {"feral_arrogance", "stratagem", "FERAL ARROGANCE"},
        {"goaded_beast", "stratagem", "GOADED BEAST"},
        // Houndpack Lance
        {"final_howl", "enhancement", "Final Howl (Aura)"},
        {"loping_predator", "enhancement", "Loping Predator"},
        {"panoply_of_the_cursed_knights", "enhancement", "Panoply of the Cursed Knights"},
        {"cunning_hunter", "stratagem", "CUNNING HUNTER"},
        {"harrying_hounds", "stratagem", "HARRYING HOUNDS"},
        // Hunting Warpack
        {"scenting_fear", "detachment_rule", "Scenting Fear"},
        {"snarling_rivalry", "enhancement", "Snarling Rivalry"},
        {"soul_spoor_auspicator", "enhancement", "Soul-spoor Auspicator"},
        {"insensate_bloodthirst", "stratagem", "INSENSATE BLOODTHIRST "},
        {"stalking_focus", "stratagem", "STALKING FOCUS"},
        // Iconoclast Fiefdom
        {"wretched_thralls", "detachment_rule", "Wretched Thralls"},
        {"iconoclast_idol", "enhancement", "Iconoclast Idol"},
        {"coursing_thralls", "stratagem", "COURSING THRALLS"},
        // Infernal Lance
        {"diabolic_bulwark", "stratagem", "DIABOLIC BULWARK"},
        {"hellforged_construction", "stratagem", "HELLFORGED CONSTRUCTION"},
        {"warp_vision", "stratagem", "WARP VISION"},
        // Lords of Dread
        {"tyrannical_court", "detachment_rule", "Tyrannical Court"},
        {"blessing_of_the_dark_master", "enhancement", "Blessing of the Dark Master"},
        {"mirror_of_fates", "enhancement", "Mirror of Fates"},
        {"putrid_carapace", "enhancement", "Putrid Carapace"},
        {"throne_mechanicum_of_skulls", "enhancement", "Throne Mechanicum of Skulls"},
        {"warp_borne_stalker", "enhancement", "Warp-borne Stalker"},
        {"runes_of_disdain", "stratagem", "RUNES OF DISDAIN"},
        {"titanic_duel", "stratagem", "TITANIC DUEL"},
        {"trophy_hunter", "stratagem", "TROPHY HUNTER"},
        // Traitoris Lance
        {"nightmares_master", "enhancement", "Nightmare's Master"},
        {"veil_of_medrengard", "enhancement", "Veil of Medrengard"},
        {"conquerors_without_mercy", "stratagem", "CONQUERORS WITHOUT MERCY"},
        {"storm_of_darkness", "stratagem", "STORM OF DARKNESS"}};
    return rows;
}

// The rules of the Chaos Knights catalogue in the coverage report, by kind and name: their statuses.
std::map<std::pair<std::string, std::string>, std::vector<std::string>> report_statuses() {
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> out;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != "data/catalogues/" + kCK + ".json") continue;
        for (const Json& r : entry.at("rules")) {
            out[{r.at("key").at("kind").get<std::string>(), r.at("key").value("name", std::string())}].push_back(
                r.at("status").get<std::string>());
        }
    }
    return out;
}

// A Chaos Knights unit targeted by the Carnifex in the Tyranids' (side B's) phase `stage`.
struct Targeted {
    GameState gs;
    UnitId knight;
    UnitId carnifex;
};
Targeted targeted_by_carnifex(const std::string& detachment, const std::string& knight, Stage stage) {
    Targeted t{at(battle(detachment, {unit_of(knight)}, {carnifex(20)}), stage, Side::B), {}, {}};
    t.knight = id_of(t.gs, Side::A, knight);
    t.carnifex = id_of(t.gs, Side::B, "Carnifex");
    return t;
}
// The AP of the Carnifex's scything talons against the unit.
int talons_ap(const GameState& gs, UnitId carnifex, UnitId target) {
    return attack_profile(gs, gs.find_unit(carnifex)->models.front(), "Carnifex scything talons", *gs.find_unit(target),
                          kFighting)
        .armour_penetration;
}

}  // namespace

// ==== The survey: every M225 row is applied ====

TEST(D255_Survey, EveryM225RowIsAppliedByItsRecord) {
    const auto statuses = report_statuses();
    for (const Row& row : m225_rows()) {
        SCOPED_TRACE(row.name);
        const auto it = statuses.find({row.kind, row.name});
        ASSERT_NE(it, statuses.end());
        // Wretched Thralls' muster sentence is the inert "limit_listed" beside its re-rolls (D-153: hand_written).
        const std::string want = row.name == "Wretched Thralls" ? "hand_written" : "record";
        for (const std::string& s : it->second) EXPECT_EQ(s, want);
    }
}

TEST(D255_Survey, TheRecordsAreTheSurveysRows) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch46_survey.json");
    std::set<std::string> rows;
    for (const Json& r : survey.at("rows")) {
        if (r.at("record") == "M225") rows.insert(r.at("hash").get<std::string>());
    }
    EXPECT_EQ(rows.size(), 40u);
    std::set<std::string> written;
    for (const Row& row : m225_rows()) written.insert(record_json(row.file).at("source").at("hash").get<std::string>());
    EXPECT_EQ(written, rows);
}

TEST(D255_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m225_rows().size(), 40u);
    std::set<std::string> files;
    for (const Row& row : m225_rows()) {
        SCOPED_TRACE(row.file);
        const Json j = record_json(row.file);
        const RuleRecord r = parse_rule_record(j, row.file);
        EXPECT_EQ(Json(r), j);
        EXPECT_EQ(r.key.kind == RuleKind::Stratagem, row.kind == "stratagem");
        EXPECT_TRUE(files.insert(row.file).second);
    }
}

// Each detachment's records are in play in a battle of it: its rule and each of its stratagems written here.
TEST(D255_Survey, EveryDetachmentsRecordsAreInPlayInABattleOfIt) {
    const std::vector<std::string> detachments{"Traitoris Lance", "Iconoclast Fiefdom", "Lords of Dread",
                                               "Houndpack Lance", "Infernal Lance",     "Helhunt Lance",
                                               "Bastions of Tyranny", "Hunting Warpack"};
    std::set<std::string> written;
    for (const Row& row : m225_rows()) written.insert(row.name);
    int seen = 0;
    for (const std::string& detachment : detachments) {
        SCOPED_TRACE(detachment);
        const GameState gs = battle(detachment, {unit_of("War Dog Karnivore")});
        ASSERT_TRUE(records_in_play(gs));
        for (const InventoryRule& r : gs.army_rules->sides[0].rules) {
            if (r.key.kind != RuleKind::DetachmentRule && r.key.kind != RuleKind::Stratagem) continue;
            if (written.count(r.name) == 0) continue;
            SCOPED_TRACE(r.name);
            ++seen;
            EXPECT_EQ(r.status, r.name == "Wretched Thralls" ? RuleStatus::HandWritten : RuleStatus::Record);
        }
    }
    EXPECT_EQ(seen, 24);  // 4 detachment rules and 20 stratagems
}

// ==== Bastions of Tyranny ====

TEST(AR_AnnihilateTheUnworthy, KnightTyrantAttacksAtABattleShockedUnitHavePlusOneToHit) {
    GameState gs = battle("Bastions of Tyranny", {unit_of("Knight Tyrant", 15), unit_of("Knight Desecrator", 45)});
    const Model tyrant = unit_with(gs, Side::A, "Knight Tyrant").models.front();
    const Model desecrator = unit_with(gs, Side::A, "Knight Desecrator").models.front();
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    const auto hit = [&](const Model& m) {
        return attack_profile(gs, m, weapon_named(m, WeaponKind::Ranged), gants, kShooting).hit_modifier;
    };
    EXPECT_EQ(hit(tyrant), 0);
    gants.battle_shocked = true;
    EXPECT_EQ(hit(tyrant), 1);
    EXPECT_EQ(hit(desecrator), 0);  // not a KNIGHT TYRANT (app 02.01.01: the datasheet's name)
}

TEST(AR_HateFilledDominion, TheBearersUnitReRollsItsRandomAttacks) {
    const GameState gs = battle("Bastions of Tyranny",
                                {bearing(unit_of("Knight Tyrant"), "Hate-filled Dominion", "Knight Tyrant")},
                                {termagants()}, "Hate-filled Dominion");
    EXPECT_FALSE(record_roll_rules(gs, unit_with(const_cast<GameState&>(gs), Side::A, "Knight Tyrant"), nullptr,
                                   RecordRoll::Attacks)
                     .empty());
    const RecordEffect e = ck_rule("hate_filled_dominion").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(block<RecordReroll>(e).roll, RecordRoll::Attacks);
}

TEST(AR_PterrorshadeRookery, SelectedToShootAnEnemyWithin24HasPlusSixDetectionUntilItHasShot) {
    const Json r = record_json("pterrorshade_rookery");
    const Json& e = r.at("effects").at(0);
    EXPECT_EQ(e.at("when").at("on"), "selected_to_shoot");
    EXPECT_EQ(e.at("for"), "until_has_shot");
    EXPECT_EQ(e.at("do").at(0).at("select").at("units").at("within_in"), 24);
    EXPECT_EQ(e.at("do").at(1).at("modify").at("value"), "detection");
    EXPECT_EQ(e.at("do").at(1).at("modify").at("add"), 6);
}

TEST(AR_IntimidatingReminder, AnEnemyUnitHitByATyrantsAttacksHasMinusOneToHitUntilYourNextCommandPhase) {
    const RuleRecord r = ck_rule("intimidating_reminder");
    EXPECT_EQ(stratagem_of(r).when.on, std::vector<RecordTrigger>{RecordTrigger::HasShot});
    const Json j = record_json("intimidating_reminder");
    const Json& e = j.at("effects").at(0);
    EXPECT_EQ(e.at("for"), "until_your_next_command_phase");
    EXPECT_EQ(e.at("do").at(0).at("select").at("units").at("hit"), true);
    EXPECT_EQ(e.at("do").at(1).at("modify").at("subtract"), 1);
}

TEST(AR_PitilessFocus, AKnightTyrantThatFellBackCanShootButNotCharge) {
    GameState gs = at(battle("Bastions of Tyranny", {unit_of("Knight Tyrant")}), Stage::MoveUnits, Side::A);
    const UnitId t = id_of(gs, Side::A, "Knight Tyrant");
    EXPECT_EQ(stratagem_of(ck_rule("pitiless_focus")).when.on, std::vector<RecordTrigger>{RecordTrigger::SelectedToMove});
    gs.find_unit(t)->turn_flags.fell_back = true;
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(t), false, MoveType::FallBack));
    EXPECT_FALSE(use(gs, "PITILESS FOCUS", {t}));
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(t), false, MoveType::FallBack));
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(t), true, MoveType::FallBack));
}

TEST(AR_RuneCursedStronghold, AKnightTyrantSufferingMortalWoundsHasFeelNoPain5PlusAgainstThem) {
    GameState gs = battle("Bastions of Tyranny", {unit_of("Knight Tyrant")});
    const UnitId t = id_of(gs, Side::A, "Knight Tyrant");
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(t), WoundOrigin{true, false}), std::nullopt);
    EXPECT_FALSE(use(gs, "RUNE-CURSED STRONGHOLD", {t}));
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(t), WoundOrigin{true, false}), std::optional<int>(5));
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(t)), std::nullopt);
}

// ==== Helhunt Lance ====

TEST(AR_HuntersHelm, TheBearersUnitReRollsAdvanceAndChargeRolls) {
    const GameState gs = battle("Helhunt Lance", {bearing(unit_of("Knight Desecrator"), "Hunter's Helm", "Knight Desecrator")},
                                {termagants()}, "Hunter's Helm");
    const Unit& d = unit_with(const_cast<GameState&>(gs), Side::A, "Knight Desecrator");
    EXPECT_FALSE(record_roll_rules(gs, d, nullptr, RecordRoll::Advance).empty());
    EXPECT_FALSE(record_roll_rules(gs, d, nullptr, RecordRoll::Charge).empty());
    EXPECT_TRUE(record_roll_rules(gs, d, nullptr, RecordRoll::Hit).empty());
}

TEST(AR_BeasthideManifestation, AttacksAtATargetedKnightWorsenApInTheOpponentsShootingAndTheFightPhase) {
    Targeted t = targeted_by_carnifex("Helhunt Lance", "Knight Desecrator", Stage::Fight);
    EXPECT_TRUE(when_now(t.gs, "BEASTHIDE MANIFESTATION", moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    EXPECT_TRUE(when_now(at(t.gs, Stage::Shoot, Side::B), "BEASTHIDE MANIFESTATION",
                         moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    EXPECT_FALSE(when_now(at(t.gs, Stage::Shoot, Side::A), "BEASTHIDE MANIFESTATION",
                          moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    const int before = talons_ap(t.gs, t.carnifex, t.knight);
    ASSERT_LT(before, 0);
    EXPECT_FALSE(use(t.gs, "BEASTHIDE MANIFESTATION", {t.knight}));
    EXPECT_EQ(talons_ap(t.gs, t.carnifex, t.knight), before + 1);
}

TEST(AR_ContemptuousVolleysAndCunningHunter, AUnitThatFellBackCanShootAndCharge) {
    for (const auto& [detachment, name, unit] : std::vector<std::tuple<std::string, std::string, std::string>>{
             {"Helhunt Lance", "CONTEMPTUOUS VOLLEYS", "Knight Desecrator"},
             {"Houndpack Lance", "CUNNING HUNTER", "War Dog Karnivore"}}) {
        SCOPED_TRACE(name);
        GameState gs = at(battle(detachment, {unit_of(unit)}), Stage::MoveUnits, Side::A);
        const UnitId u = id_of(gs, Side::A, unit);
        StratagemMoment m = moment(WindowTiming::AfterMoveEnded, u);
        m.move = MoveType::FallBack;
        EXPECT_EQ(use_problem(gs, name, m, {u}), "");
        m.move = MoveType::Advance;
        EXPECT_NE(use_problem(gs, name, m, {u}), "");
        gs.find_unit(u)->turn_flags.fell_back = true;
        EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(u), false, MoveType::FallBack));
        EXPECT_FALSE(use(gs, name, {u}));
        EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(u), false, MoveType::FallBack));
        EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(u), true, MoveType::FallBack));
    }
}

TEST(AR_FeralArrogance, AKnightSufferingMortalWoundsHasFeelNoPain5PlusAgainstThem) {
    GameState gs = battle("Helhunt Lance", {unit_of("Knight Desecrator")});
    const UnitId d = id_of(gs, Side::A, "Knight Desecrator");
    EXPECT_EQ(stratagem_of(ck_rule("feral_arrogance")).when.on,
              std::vector<RecordTrigger>{RecordTrigger::SuffersMortalWounds});
    EXPECT_FALSE(use(gs, "FERAL ARROGANCE", {d}));
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(d), WoundOrigin{true, false}), std::optional<int>(5));
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(d)), std::nullopt);
}

TEST(AR_GoadedBeast, AWoundedKnightMakesASurgeMoveOfUpToD6) {
    const RuleRecord r = ck_rule("goaded_beast");
    EXPECT_EQ(stratagem_of(r).when.on, std::vector<RecordTrigger>{RecordTrigger::HasShot});
    EXPECT_TRUE(stratagem_of(r).target.wounded);
    const Json j = record_json("goaded_beast");
    EXPECT_EQ(first_block(j).at("surge_move").at("distance"), "D6");
}

// ==== Houndpack Lance ====

TEST(AR_FinalHowl, WarDogModelsWithin6OfTheBearerReRollWoundRollsOfOne) {
    GameState gs = battle("Houndpack Lance",
                          {bearing(unit_of("War Dog Karnivore", 15), "Final Howl (Aura)", "War Dog Karnivore"),
                           unit_of("War Dog Stalker", 45)},
                          {termagants()}, "Final Howl (Aura)");
    const Unit& stalker = unit_with(gs, Side::A, "War Dog Stalker");
    EXPECT_TRUE(record_roll_rules(gs, stalker, &stalker.models.front(), RecordRoll::Wound).empty());
    const Position k = unit_with(gs, Side::A, "War Dog Karnivore").models.front().position;
    place(gs, Side::A, "War Dog Stalker", k.x / 25.4f + 6.0f, k.y / 25.4f);
    const Unit& near = unit_with(gs, Side::A, "War Dog Stalker");
    EXPECT_FALSE(record_roll_rules(gs, near, &near.models.front(), RecordRoll::Wound).empty());
    EXPECT_EQ(block<RecordReroll>(ck_rule("final_howl").effects.front()).dice, RecordDice::Ones);
}

TEST(AR_LopingPredator, TheBearersRangedWeaponsHaveAssault) {
    GameState gs = battle("Houndpack Lance", {bearing(unit_of("War Dog Karnivore"), "Loping Predator", "War Dog Karnivore")},
                          {termagants()}, "Loping Predator");
    const Unit& u = unit_with(gs, Side::A, "War Dog Karnivore");
    EXPECT_TRUE(grants<ability::Assault>(gs, u, u.models.front(), weapon_named(u.models.front(), WeaponKind::Ranged)));
    EXPECT_FALSE(grants<ability::Assault>(gs, u, u.models.front(), weapon_named(u.models.front(), WeaponKind::Melee)));
}

TEST(AR_PanoplyOfTheCursedKnights, AttacksAtTheBearerWorsenApByOne) {
    GameState gs = battle("Houndpack Lance",
                          {bearing(unit_of("War Dog Karnivore"), "Panoply of the Cursed Knights", "War Dog Karnivore")},
                          {carnifex(20)}, "Panoply of the Cursed Knights");
    const UnitId dog = id_of(gs, Side::A, "War Dog Karnivore");
    const UnitId c = id_of(gs, Side::B, "Carnifex");
    const Model& talons = gs.find_unit(c)->models.front();
    EXPECT_EQ(talons_ap(gs, c, dog), weapon_of(talons, "Carnifex scything talons").armour_penetration + 1);
}

TEST(AR_HarryingHounds, AfterAnEnemyMoveAWarDogWithin8MakesANormalMoveOfUpTo6) {
    const RuleRecord r = ck_rule("harrying_hounds");
    const RecordStratagem& s = stratagem_of(r);
    EXPECT_EQ(s.when.on, std::vector<RecordTrigger>{RecordTrigger::EndsMove});
    EXPECT_EQ(s.target.near_trigger_unit, 8);
    EXPECT_EQ(step<RecordMoveStep>(r.effects.front(), 0).up_to, DiceExpr::fixed(6));
}

// ==== Hunting Warpack ====

TEST(AR_ScentingFear, OncePerBattleRoundAVisibleEnemyNearAWarDogHasPlusSixDetection) {
    const RecordEffect e = ck_rule("scenting_fear").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
    const Json j = record_json("scenting_fear");
    const Json select = first_block(j).at("select").at("units");
    EXPECT_EQ(select.at("near").at("within_in"), 12);
    EXPECT_EQ(select.at("near").at("units").at("keywords"), Json::array({"WAR DOG"}));
    EXPECT_EQ(j.at("effects").at(0).at("do").at(1).at("modify").at("add"), 6);
}

TEST(AR_SnarlingRivalryAndSoulSpoorAuspicator, RangedAttacksIgnoreCoverOrHavePlusSixRange) {
    GameState gs = battle("Hunting Warpack",
                          {bearing(unit_of("War Dog Executioner", 15), "Snarling Rivalry", "War Dog Executioner"),
                           bearing(unit_of("War Dog Huntsman", 45), "Soul-spoor Auspicator", "War Dog Huntsman")},
                          {termagants()}, "Snarling Rivalry");
    const Unit& ex = unit_with(gs, Side::A, "War Dog Executioner");
    EXPECT_TRUE(grants<ability::IgnoresCover>(gs, ex, ex.models.front(), weapon_named(ex.models.front(), WeaponKind::Ranged)));
    EXPECT_FALSE(grants<ability::IgnoresCover>(gs, ex, ex.models.front(), weapon_named(ex.models.front(), WeaponKind::Melee)));
    const RuleRecord auspicator = ck_rule("soul_spoor_auspicator");
    EXPECT_EQ(block<RecordModify>(auspicator.effects.front()).value, ModifiedValue::Range);
}

TEST(AR_InsensateBloodthirst, AWarDogTargetedInTheFightPhaseHasFeelNoPain5Plus) {
    Targeted t = targeted_by_carnifex("Hunting Warpack", "War Dog Karnivore", Stage::Fight);
    EXPECT_TRUE(when_now(t.gs, "INSENSATE BLOODTHIRST", moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    EXPECT_FALSE(when_now(at(t.gs, Stage::Shoot, Side::B), "INSENSATE BLOODTHIRST",
                          moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    EXPECT_EQ(unit_feel_no_pain(t.gs, *t.gs.find_unit(t.knight)), std::nullopt);
    EXPECT_FALSE(use(t.gs, "INSENSATE BLOODTHIRST", {t.knight}));
    EXPECT_EQ(unit_feel_no_pain(t.gs, *t.gs.find_unit(t.knight)), std::optional<int>(5));
}

TEST(AR_StalkingFocus, RangedAttacksAtATargetedWarDogOnAnObjectiveWorsenAp) {
    const RuleRecord r = ck_rule("stalking_focus");
    EXPECT_EQ(stratagem_of(r).when.on, std::vector<RecordTrigger>{RecordTrigger::TargetsSelected});
    const Json j = record_json("stalking_focus");
    EXPECT_EQ(j.at("target").at("units").at("objective"), "any");
    EXPECT_EQ(first_block(j).at("modify").at("worsen"), 1);
    EXPECT_EQ(first_block(j).at("modify").at("attacks").at("type"), "ranged");
}

// ==== Iconoclast Fiefdom ====

TEST(AR_WretchedThralls, TheDamnedAllowanceIsListedAndDamnedUnitsReRollLeadershipAndBattleShock) {
    const RuleRecord r = ck_rule("wretched_thralls");
    EXPECT_EQ(block<RecordHandWritten>(r.effects.at(0)).name, "limit_listed");
    GameState gs = battle("Iconoclast Fiefdom", {unit_of("Accursed Cultists"), unit_of("War Dog Karnivore", 40)});
    const Unit& cultists = unit_with(gs, Side::A, "Mutant");  // the Accursed Cultists
    EXPECT_FALSE(record_roll_rules(gs, cultists, nullptr, RecordRoll::BattleShock).empty());
    EXPECT_FALSE(record_roll_rules(gs, cultists, nullptr, RecordRoll::Leadership).empty());
    const Unit& dog = unit_with(gs, Side::A, "War Dog Karnivore");
    EXPECT_TRUE(record_roll_rules(gs, dog, nullptr, RecordRoll::BattleShock).empty());
}

TEST(AR_IconoclastIdol, HeroicInterventionOnADamnedUnitWithin6OfTheBearerIsMinusOneCP) {
    GameState gs = battle("Iconoclast Fiefdom",
                          {bearing(unit_of("Knight Desecrator", 15), "Iconoclast Idol", "Knight Desecrator"),
                           unit_of("Accursed Cultists", 45)},
                          {termagants()}, "Iconoclast Idol");
    const UnitId cultists = id_of(gs, Side::A, "Mutant");  // the Accursed Cultists
    EXPECT_TRUE(stratagem_discounts(gs, Side::A, 2, {cultists}, Stratagem::HeroicIntervention).empty());
    const Position k = unit_with(gs, Side::A, "Knight Desecrator").models.front().position;
    place(gs, Side::A, "Mutant", k.x / 25.4f - 6.0f, k.y / 25.4f + 5.0f);
    const std::vector<RuleBlockRef> d = stratagem_discounts(gs, Side::A, 2, {cultists}, Stratagem::HeroicIntervention);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(discounted_cost(gs, 2, d[0]), 1);
    EXPECT_TRUE(stratagem_discounts(gs, Side::A, 1, {cultists}, Stratagem::FireOverwatch).empty());
}

TEST(AR_CoursingThralls, AVisibleEnemyWithin12OfTheDamnedUnitHasPlusSixDetection) {
    const Json j = record_json("coursing_thralls");
    EXPECT_EQ(j.at("target").at("units").at("keywords"), Json::array({"DAMNED"}));
    const Json select = first_block(j).at("select").at("units");
    EXPECT_EQ(select.at("within_in"), 12);
    EXPECT_EQ(select.at("visible"), true);
    EXPECT_EQ(j.at("effects").at(0).at("do").at(1).at("modify").at("add"), 6);
}

// ==== Infernal Lance ====

TEST(AR_DiabolicBulwark, AKnightTargetedInTheOpponentsShootingPhaseHasA4PlusInvulnerableSave) {
    Targeted t = targeted_by_carnifex("Infernal Lance", "Knight Desecrator", Stage::Shoot);
    EXPECT_TRUE(when_now(t.gs, "DIABOLIC BULWARK", moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    EXPECT_FALSE(when_now(at(t.gs, Stage::Fight, Side::B), "DIABOLIC BULWARK",
                          moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    EXPECT_FALSE(use(t.gs, "DIABOLIC BULWARK", {t.knight}));
    const Unit& u = *t.gs.find_unit(t.knight);
    EXPECT_EQ(model_invuln_save(t.gs, u, u.models.front(), WeaponKind::Ranged).number(), std::optional<int>(4));
}

TEST(AR_HellforgedConstruction, AttacksAtAKnightTargetedInTheFightPhaseWorsenAp) {
    Targeted t = targeted_by_carnifex("Infernal Lance", "Knight Desecrator", Stage::Fight);
    EXPECT_TRUE(when_now(t.gs, "HELLFORGED CONSTRUCTION", moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    EXPECT_FALSE(when_now(at(t.gs, Stage::Shoot, Side::B), "HELLFORGED CONSTRUCTION",
                          moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    const int before = talons_ap(t.gs, t.carnifex, t.knight);
    EXPECT_FALSE(use(t.gs, "HELLFORGED CONSTRUCTION", {t.knight}));
    EXPECT_EQ(talons_ap(t.gs, t.carnifex, t.knight), before + 1);
}

TEST(AR_WarpVision, AKnightNotYetSelectedToShootHasIgnoresCoverRangedWeapons) {
    GameState gs = at(battle("Infernal Lance", {unit_of("Knight Desecrator")}), Stage::Shoot, Side::A);
    const UnitId d = id_of(gs, Side::A, "Knight Desecrator");
    StratagemMoment m;
    m.shoot_step = true;
    EXPECT_EQ(use_problem(gs, "WARP VISION", m, {d}), "");
    EXPECT_FALSE(use(gs, "WARP VISION", {d}));
    const Unit& u = *gs.find_unit(d);
    EXPECT_TRUE(grants<ability::IgnoresCover>(gs, u, u.models.front(), weapon_named(u.models.front(), WeaponKind::Ranged)));
    EXPECT_FALSE(grants<ability::IgnoresCover>(gs, u, u.models.front(), weapon_named(u.models.front(), WeaponKind::Melee)));
}

// ==== Lords of Dread ====

TEST(AR_TyrannicalCourt, ChaosKnightsCharacterModelsHavePlusTwoOcAndTheWarlordsClaimedForTheDarkGodsIsFree) {
    GameState gs = battle("Lords of Dread", {unit_of("Knight Desecrator", 15), unit_of("War Dog Karnivore", 45)});
    const Unit& d = unit_with(gs, Side::A, "Knight Desecrator");
    const Unit& dog = unit_with(gs, Side::A, "War Dog Karnivore");
    EXPECT_EQ(record_shift(gs, d, d.models.front(), ModifiedValue::ObjectiveControl, "Tyrannical Court"), 2);
    EXPECT_EQ(record_shift(gs, dog, dog.models.front(), ModifiedValue::ObjectiveControl, "Tyrannical Court"), 0);
    // The second sentence: CLAIMED FOR THE DARK GODS (its record is M227's) for 0CP once per battle round while the
    // WARLORD is on the battlefield (D-193's "any_target").
    const RecordEffect e = ck_rule("tyrannical_court").effects.at(1);
    EXPECT_TRUE(e.cost_free);
    EXPECT_TRUE(e.cost_any_target);
    EXPECT_EQ(e.cost_wahapedia, std::vector<std::string>{"000010309002"});
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
}

TEST(AR_BlessingOfTheDarkMaster, StealthAndOncePerBattleAnAttacksDamageSetToZero) {
    const GameState gs = battle("Lords of Dread",
                                {bearing(unit_of("Knight Desecrator"), "Blessing of the Dark Master", "Knight Desecrator")},
                                {termagants()}, "Blessing of the Dark Master");
    EXPECT_TRUE(has_stealth(gs, unit_with(const_cast<GameState&>(gs), Side::A, "Knight Desecrator")));
    const RecordEffect e = ck_rule("blessing_of_the_dark_master").effects.at(1);
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(e.trigger->on, std::vector<RecordTrigger>{RecordTrigger::AttackAllocated});
}

TEST(AR_MirrorOfFates, OncePerTurnAnEnemyStratagemOnAUnitWithin12CostsOneMore) {
    const RecordEffect e = ck_rule("mirror_of_fates").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    EXPECT_TRUE(e.cost_opponent);
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(1));
}

TEST(AR_PutridCarapace, A2PlusSaveAndOncePerBattleAHealOfD6) {
    const GameState gs = battle("Lords of Dread", {bearing(unit_of("Knight Desecrator"), "Putrid Carapace", "Knight Desecrator")},
                                {termagants()}, "Putrid Carapace");
    const Unit& d = unit_with(const_cast<GameState&>(gs), Side::A, "Knight Desecrator");
    EXPECT_EQ(model_save(gs, d, d.models.front()).value, 2);
    const RecordEffect e = ck_rule("putrid_carapace").effects.at(1);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(e.trigger->on, std::vector<RecordTrigger>{RecordTrigger::StartOfPhase});
}

TEST(AR_ThroneMechanicumOfSkulls, ChargeReRollsAndOncePerBattleAChargeAfterAdvancing) {
    GameState gs = at(battle("Lords of Dread",
                             {bearing(unit_of("Knight Desecrator"), "Throne Mechanicum of Skulls", "Knight Desecrator")},
                             {termagants()}, "Throne Mechanicum of Skulls"),
                      Stage::Charge, Side::A);
    const Unit& d = unit_with(gs, Side::A, "Knight Desecrator");
    EXPECT_FALSE(record_roll_rules(gs, d, nullptr, RecordRoll::Charge).empty());
    const RecordEffect e = ck_rule("throne_mechanicum_of_skulls").effects.at(1);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(block<RecordEligible>(e).charge_after_advance);
    EXPECT_FALSE(block<RecordEligible>(e).shoot_after_advance);
}

TEST(AR_WarpBorneStalker, DeepStrikeAndOncePerBattleBackIntoStrategicReserves) {
    const GameState gs = battle("Lords of Dread", {bearing(unit_of("Knight Desecrator"), "Warp-borne Stalker", "Knight Desecrator")},
                                {termagants()}, "Warp-borne Stalker");
    const Unit& d = unit_with(const_cast<GameState&>(gs), Side::A, "Knight Desecrator");
    EXPECT_TRUE(has_deep_strike(d));
    const RecordEffect e = ck_rule("warp_borne_stalker").effects.at(1);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(e.trigger->on, std::vector<RecordTrigger>{RecordTrigger::EndOfTurn});
}

TEST(AR_RunesOfDisdain, AttacksAllocatedToATargetedCharacterHaveMinusOneDamage) {
    const RuleRecord r = ck_rule("runes_of_disdain");
    EXPECT_EQ(stratagem_of(r).cp, 2);
    const RecordModify& m = block<RecordModify>(r.effects.front());
    EXPECT_EQ(m.value, ModifiedValue::Damage);
}

TEST(AR_TitanicDuel, OnesReRolledAgainstTheSelectedMonsterOrVehicleAndAnyAgainstATitanicOne) {
    const RuleRecord r = ck_rule("titanic_duel");
    const RecordStratagem& s = stratagem_of(r);
    EXPECT_EQ(s.when.on, (std::vector<RecordTrigger>{RecordTrigger::SelectedToShoot, RecordTrigger::SelectedToFight}));
    const Json j = record_json("titanic_duel");
    const Json& d = j.at("effects").at(0).at("do");
    ASSERT_EQ(d.size(), 5u);
    EXPECT_EQ(d.at(0).at("select").at("units").at("any_keywords"), Json::array({"MONSTER", "VEHICLE"}));
    EXPECT_EQ(d.at(1).at("reroll").at("dice"), "ones");
    EXPECT_EQ(d.at(3).at("reroll").at("dice"), "any");
    EXPECT_EQ(d.at(3).at("reroll").at("attacks").at("target").at("keywords"), Json::array({"TITANIC"}));
}

TEST(AR_TrophyHunter, JustBeforeACharacterConsolidatesAnExtra3InchesEndingEngaged) {
    const RuleRecord r = ck_rule("trophy_hunter");
    EXPECT_TRUE(stratagem_of(r).target.about_to_consolidate);
    const RecordConsolidation& c = block<RecordConsolidation>(r.effects.front());
    EXPECT_EQ(c.add, 3);
    EXPECT_TRUE(c.end_engaged);
}

// ==== Traitoris Lance ====

TEST(AR_NightmaresMaster, AtTheStartOfTheFightPhaseEnemyUnitsEngagedWithTheBearerTakeABattleShockTest) {
    const RecordEffect e = ck_rule("nightmares_master").effects.front();
    EXPECT_EQ(e.trigger->on, std::vector<RecordTrigger>{RecordTrigger::StartOfPhase});
    const Json j = record_json("nightmares_master");
    EXPECT_EQ(first_block(j).at("test").at("kind"), "battle_shock");
    EXPECT_EQ(first_block(j).at("test").at("units").at("engaged"), true);
}

TEST(AR_VeilOfMedrengard, A4PlusInvulnerableSaveAgainstRangedAnd5PlusAgainstMelee) {
    const GameState gs = battle("Traitoris Lance",
                                {bearing(unit_of("Knight Desecrator"), "Veil of Medrengard", "Knight Desecrator")},
                                {termagants()}, "Veil of Medrengard");
    const Unit& d = unit_with(const_cast<GameState&>(gs), Side::A, "Knight Desecrator");
    EXPECT_EQ(model_invuln_save(gs, d, d.models.front(), WeaponKind::Ranged).number(), std::optional<int>(4));
    EXPECT_EQ(model_invuln_save(gs, d, d.models.front(), WeaponKind::Melee).number(), std::optional<int>(5));
}

TEST(AR_ConquerorsWithoutMercy, MeleeApImprovedAndBattleShockTestsAroundAKnightThatDestroyedAUnit) {
    GameState gs = at(battle("Traitoris Lance", {unit_of("Knight Desecrator")}), Stage::Fight, Side::A);
    const UnitId d = id_of(gs, Side::A, "Knight Desecrator");
    gs.find_unit(d)->turn_flags.made_charge_move = true;
    EXPECT_TRUE(when_now(gs, "CONQUERORS WITHOUT MERCY", moment(WindowTiming::AfterSelectedToFight, d)));
    const Model m = gs.find_unit(d)->models.front();
    const std::string melee = weapon_named(m, WeaponKind::Melee);
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const int before = attack_profile(gs, m, melee, gants, kFighting).armour_penetration;
    EXPECT_FALSE(use(gs, "CONQUERORS WITHOUT MERCY", {d}));
    EXPECT_EQ(attack_profile(gs, gs.find_unit(d)->models.front(), melee, unit_with(gs, Side::B, "Termagants"), kFighting)
                  .armour_penetration,
              before - 1);
    const Json j = record_json("conquerors_without_mercy");
    EXPECT_EQ(j.at("effects").at(2).at("do").at(0).at("test").at("units").at("within_in"), 6);
}

TEST(AR_StormOfDarkness, ATargetedKnightHasStealthAndMeleeAttacksAtItHaveMinusOneToHit) {
    Targeted t = targeted_by_carnifex("Traitoris Lance", "Knight Desecrator", Stage::Fight);
    EXPECT_TRUE(when_now(t.gs, "STORM OF DARKNESS", moment(WindowTiming::AfterTargetsSelected, t.carnifex)));
    const auto hit = [&] {
        return attack_profile(t.gs, t.gs.find_unit(t.carnifex)->models.front(), "Carnifex scything talons",
                              *t.gs.find_unit(t.knight), kFighting)
            .hit_modifier;
    };
    const int before = hit();
    EXPECT_FALSE(has_stealth(t.gs, *t.gs.find_unit(t.knight)));
    EXPECT_FALSE(use(t.gs, "STORM OF DARKNESS", {t.knight}));
    EXPECT_TRUE(has_stealth(t.gs, *t.gs.find_unit(t.knight)));
    EXPECT_EQ(hit(), before - 1);
}
