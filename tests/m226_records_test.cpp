// M226 (D-256): batch 4.6's Imperial Knights texts that need no new form (D-250 section 2, the survey's rows "M226"):
// the Valourstrike Lance, Questor Forgepact, Gate Warden Lance, Questoris Companions, Spearhead-at-Arms, Freeblade Company,
// Dominus Foebreakers and Throne-bonded Outriders detachment rules, enhancements and stratagems that today's forms
// express, and the abilities of the allied Adeptus Mechanicus datasheets an Imperial Knights army can take (Questor
// Forgepact's Mechanicus Allies): 49 records in data/rules/imperium_imperial_knights/ and
// data/rules/imperium_adeptus_mechanicus/, each tested as AR_<Rule>. Magos Questoris waits for Sacristan Pledge (M228,
// D-256 section 2): its extra heal is heard only through that rule's use.

#include <cmath>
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
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) out.all.push_back(catalogue_faction(root, e));
        return out;
    }();
    return f;
}

const std::string kIK = "imperium_imperial_knights";

const Faction& knights() {
    const Faction* f = find_faction(factions().all, kIK);
    if (f == nullptr) throw DataError("no faction " + kIK);
    return *f;
}
const Catalogue& catalogue() { return *knights().loaded.data; }

// The catalogue's default unit of the datasheet named `name` (an allied one too), as a list unit.
ArmyUnit default_of(const std::string& name) {
    const CatalogueDatasheet* d = find_offered(catalogue(), name);
    if (d == nullptr || !d->path) throw DataError("no datasheet " + name + " in " + kIK);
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
// The same unit, attached to the scenario's unit `bodyguard` (19.01).
Json leading(const std::string& name, std::size_t bodyguard) {
    Json u = unit_of(name, 30.0f);
    u["attached_to"] = bodyguard;
    u.erase("formation");
    return u;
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

// A Strike Force roster of `detachment`: a Knight Paladin (the Warlord, bearing `enhancement` when given) and the
// scenario's own units, so the inventory holds the detachment's rules, its stratagems, the enhancement and the
// datasheets' abilities (D-147).
ArmyList knights_list(const std::string& detachment, const std::vector<Json>& units, const std::string& enhancement = {}) {
    const Catalogue& c = catalogue();
    ArmyList l{"M226", kIK, {default_of("Knight Paladin")}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    if (!enhancement.empty()) l.units[0].enhancement = ArmyEnhancement{enhancement, detachment, l.units[0].models.front().type};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A the Imperial Knights' units in `detachment` (army rules on), side B the stock Tyranids' units `b`.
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

// A record of the milestone, by "<folder>/<file>" under data/rules/imperium_<folder>/.
Json record_json(const std::string& path) {
    return read_json_file(repo_root() / "data/rules" / ("imperium_" + path + ".json"));
}
RuleRecord parsed(const std::string& path) { return parse_rule_record(record_json(path), path); }
Json ik(const std::string& file) { return record_json("imperial_knights/" + file); }
RuleRecord ik_rule(const std::string& file) { return parsed("imperial_knights/" + file); }
RuleRecord am_rule(const std::string& file) { return parsed("adeptus_mechanicus/" + file); }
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
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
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

void settle(GameState& gs) {
    detail::Events events;
    for (int guard = 0; guard < 40 && detail::triggered_rules_pending(gs); ++guard) {
        ASSERT_FALSE(detail::triggered_rule_decision(gs).has_value());
        detail::triggered_rule_progress(gs, events);
    }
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

// The unit's first model's M, in whole inches, through the state (records' modifiers included).
int move_in(const GameState& gs, UnitId id) {
    const Unit& u = *gs.find_unit(id);
    return static_cast<int>(std::lround(model_move(gs, u, u.models.front()).value_mm / MM_PER_INCH));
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
    std::string folder;  // imperial_knights or adeptus_mechanicus
    std::string file;
    std::string kind;
    std::string name;
};

// The 49 records of M226 (D-256): the survey's 49 rows "M226" (Magos Questoris is M228's, with Sacristan Pledge).
const std::vector<Row>& m226_rows() {
    static const std::vector<Row> rows{
        {"adeptus_mechanicus", "doctrina_imperatives_not_in_play", "army_rule", "Doctrina Imperatives"},
        {"adeptus_mechanicus", "baffling_data_screed_not_in_play", "army_rule", "Baffling Data Screed"},
        {"imperial_knights", "bold_gallantry", "detachment_rule", "Bold Gallantry"},
        {"imperial_knights", "cogbound_alliance", "detachment_rule", "Cogbound Alliance"},
        {"imperial_knights", "mechanicus_allies", "detachment_rule", "Mechanicus Allies"},
        {"imperial_knights", "assisted_targeting_aura", "detachment_rule", "Assisted Targeting (Aura)"},
        {"imperial_knights", "keywords_spearhead_at_arms", "detachment_rule", "Keywords"},
        {"imperial_knights", "feel_no_pain_freeblade_company", "detachment_rule", "Feel No Pain"},
        {"imperial_knights", "rain_of_devastation", "detachment_rule", "Rain of Devastation"},
        {"imperial_knights", "thunderstomp", "stratagem", "THUNDERSTOMP"},
        {"imperial_knights", "full_tilt_valourstrike", "stratagem", "FULL TILT"},
        {"imperial_knights", "tactical_foil", "stratagem", "TACTICAL FOIL"},
        {"imperial_knights", "vow_of_retribution", "stratagem", "VOW OF RETRIBUTION"},
        {"imperial_knights", "run_them_through", "stratagem", "RUN THEM THROUGH!"},
        {"imperial_knights", "rotate_ion_shields", "stratagem", "ROTATE ION SHIELDS"},
        {"imperial_knights", "in_the_shadow_of_giants", "stratagem", "IN THE SHADOW OF GIANTS"},
        {"imperial_knights", "omnissiahs_grace", "stratagem", "OMNISSIAH\xE2\x80\x99S GRACE"},
        {"imperial_knights", "marshal_the_defence", "stratagem", "MARSHAL THE DEFENCE"},
        {"imperial_knights", "unstoppable_warrior", "stratagem", "UNSTOPPABLE WARRIOR"},
        {"imperial_knights", "driven_by_the_past", "stratagem", "DRIVEN BY THE PAST"},
        {"imperial_knights", "courageous_stand", "stratagem", "COURAGEOUS STAND"},
        {"imperial_knights", "titanic_duel", "stratagem", "TITANIC DUEL"},
        {"imperial_knights", "moment_of_glory", "stratagem", "MOMENT OF GLORY"},
        {"imperial_knights", "let_duty_be_your_shield", "stratagem", "LET DUTY BE YOUR SHIELD"},
        {"imperial_knights", "strength_from_exile", "stratagem", "STRENGTH FROM EXILE"},
        {"imperial_knights", "survivor_of_strife", "stratagem", "SURVIVOR OF STRIFE"},
        {"imperial_knights", "flanking_manoeuvres", "stratagem", "FLANKING MANOEUVRES"},
        {"imperial_knights", "full_tilt_freeblade", "stratagem", "FULL TILT"},
        {"imperial_knights", "ground_shaking_strides", "stratagem", "GROUND-SHAKING STRIDES"},
        {"imperial_knights", "foebreaker_firestorm", "stratagem", "FOEBREAKER FIRESTORM"},
        {"imperial_knights", "fire_shocked", "stratagem", "FIRE SHOCKED"},
        {"imperial_knights", "neural_lash", "stratagem", "NEURAL LASH"},
        {"adeptus_mechanicus", "galvanic_field", "datasheet_ability", "Galvanic Field"},
        {"adeptus_mechanicus", "defend_the_divine_work", "datasheet_ability", "Defend the Divine Work"},
        {"adeptus_mechanicus", "control_edict", "datasheet_ability", "Control Edict"},
        {"adeptus_mechanicus", "servo_skull_uplink", "datasheet_ability", "Servo-skull Uplink"},
        {"adeptus_mechanicus", "objective_scouted", "datasheet_ability", "Objective Scouted"},
        {"adeptus_mechanicus", "rad_saturation", "datasheet_ability", "Rad-saturation (Aura)"},
        {"adeptus_mechanicus", "lord_of_the_machine_cult", "datasheet_ability", "Lord of the Machine Cult"},
        {"adeptus_mechanicus", "data_spike", "datasheet_ability", "Data-spike"},
        {"imperial_knights", "knight_of_the_opus_machina_aura", "enhancement", "Knight of the Opus Machina (Aura)"},
        {"imperial_knights", "vengeful_tread", "enhancement", "Vengeful Tread"},
        {"imperial_knights", "bringer_of_justice", "enhancement", "Bringer of Justice"},
        {"imperial_knights", "hunters_eye", "enhancement", "Hunter's Eye"},
        {"imperial_knights", "sanctuary", "enhancement", "Sanctuary"},
        {"imperial_knights", "archeotech_autoloaders", "enhancement", "Archeotech Autoloaders"},
        {"imperial_knights", "blessed_plate", "enhancement", "Blessed Plate"},
        {"imperial_knights", "ancestral_overbleed", "enhancement", "Ancestral Overbleed"},
        {"imperial_knights", "gyro_optimised_actuators", "enhancement", "Gyro-optimised Actuators"}};
    return rows;
}

std::string path_of(const Row& r) { return r.folder + "/" + r.file; }

// The rules of the Imperial Knights catalogue in the coverage report, by kind and name: their statuses.
std::map<std::pair<std::string, std::string>, std::vector<std::string>> report_statuses() {
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> out;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != "data/catalogues/" + kIK + ".json") continue;
        for (const Json& r : entry.at("rules")) {
            out[{r.at("key").at("kind").get<std::string>(), r.at("key").value("name", std::string())}].push_back(
                r.at("status").get<std::string>());
        }
    }
    return out;
}

}  // namespace

// ==== The survey: every M226 row is applied, or not in play (22.02) ====

TEST(D256_Survey, EveryM226RowIsAppliedByItsRecord) {
    const auto statuses = report_statuses();
    const std::set<std::string> not_in_play{"Doctrina Imperatives", "Baffling Data Screed"};
    // The inert hand-written rows (D-256 section 1): "rule_listed", "limit_listed" and "core_definition".
    const std::set<std::string> listed{"Cogbound Alliance", "Mechanicus Allies", "Feel No Pain"};
    for (const Row& row : m226_rows()) {
        SCOPED_TRACE(row.name);
        const auto it = statuses.find({row.kind, row.name});
        ASSERT_NE(it, statuses.end());
        const std::string want = not_in_play.count(row.name) != 0 ? "not_in_play"
                                 : listed.count(row.name) != 0    ? "hand_written"
                                                                  : "record";
        for (const std::string& s : it->second) EXPECT_EQ(s, want);
    }
    // Magos Questoris waits for Sacristan Pledge (M228).
    const auto magos = statuses.find({"enhancement", "Magos Questoris"});
    ASSERT_NE(magos, statuses.end());
    for (const std::string& s : magos->second) EXPECT_EQ(s, "not_applied");
}

TEST(D256_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m226_rows().size(), 49u);
    std::set<std::string> files;
    for (const Row& row : m226_rows()) {
        SCOPED_TRACE(row.file);
        const Json j = record_json(path_of(row));
        const RuleRecord r = parse_rule_record(j, row.file);
        EXPECT_EQ(Json(r), j);
        EXPECT_EQ(r.key.kind == RuleKind::Stratagem, row.kind == "stratagem");
        EXPECT_TRUE(files.insert(path_of(row)).second);
    }
    // Every file in the two folders is one of the rows.
    for (const std::string folder : {"imperial_knights", "adeptus_mechanicus"}) {
        for (const auto& e : std::filesystem::directory_iterator(repo_root() / "data/rules" / ("imperium_" + folder))) {
            // M181d's (D-203): the Skitarii's wargear abilities its non-weapon wargear form keys.
            static const std::set<std::string> m181d{"omnispex", "enhanced_data_tether",
                                                     "enhanced_data_tether_skitarii_rangers"};
            if (m181d.count(e.path().stem().string()) != 0) continue;
            EXPECT_EQ(files.count(folder + "/" + e.path().stem().string()), 1u) << e.path();
        }
    }
}

// Each detachment's records are in play in a battle of its detachment: the rule's and each of its stratagems written here.
TEST(D256_Survey, EveryDetachmentsRecordsAreInPlayInABattleOfIt) {
    const std::vector<std::string> detachments{"Valourstrike Lance",   "Questor Forgepact", "Gate Warden Lance",
                                               "Questoris Companions", "Spearhead-at-Arms", "Freeblade Company",
                                               "Dominus Foebreakers",  "Throne-bonded Outriders"};
    std::set<std::string> written;
    for (const Row& row : m226_rows()) written.insert(row.name);
    int seen = 0;
    for (const std::string& detachment : detachments) {
        SCOPED_TRACE(detachment);
        const GameState gs = battle(detachment, {unit_of("Armiger Helverin")});
        ASSERT_TRUE(records_in_play(gs));
        for (const InventoryRule& r : gs.army_rules->sides[0].rules) {
            if (r.key.kind != RuleKind::DetachmentRule && r.key.kind != RuleKind::Stratagem) continue;
            if (written.count(r.name) == 0) continue;
            SCOPED_TRACE(r.name);
            ++seen;
            const bool inert = r.name == "Cogbound Alliance" || r.name == "Mechanicus Allies" ||
                               r.name == "Feel No Pain";
            EXPECT_EQ(r.status, inert ? RuleStatus::HandWritten : RuleStatus::Record);
        }
    }
    EXPECT_EQ(seen, 30);  // 7 detachment rules and 23 stratagems
}

// ==== Not in play (22.02): the Adeptus Mechanicus army rules on the allied Tech-Priests and Skitarii ====

TEST(AR_DoctrinaImperatives, NotInPlayInAnImperialKnightsArmy) {
    for (const std::string file : {"doctrina_imperatives_not_in_play", "baffling_data_screed_not_in_play"}) {
        const RuleRecord r = am_rule(file);
        EXPECT_EQ(r.not_in_play, "Adeptus Mechanicus") << file;
        EXPECT_TRUE(r.effects.empty()) << file;
    }
    const GameState gs = battle("Questor Forgepact", {unit_of("Skitarii Rangers"), unit_of("Tech-Priest Manipulus", 40)});
    int seen = 0;
    for (const InventoryRule& r : gs.army_rules->sides[0].rules) {
        if (r.name != "Doctrina Imperatives" && r.name != "Baffling Data Screed") continue;
        ++seen;
        EXPECT_EQ(r.status, RuleStatus::NotInPlay) << r.name;
    }
    EXPECT_GE(seen, 2);
}

// ==== Valourstrike Lance ====

TEST(AR_BoldGallantry, AnImperialKnightsUnitThatAdvancedHasAssaultRangedWeapons) {
    GameState gs = battle("Valourstrike Lance", {unit_of("Armiger Helverin")});
    Unit& h = unit_with(gs, Side::A, "Armiger Helverin");
    const std::string w = weapon_named(h.models.front(), WeaponKind::Ranged);
    EXPECT_FALSE(grants<ability::Assault>(gs, h, h.models.front(), w));
    h.turn_flags.advanced = true;
    EXPECT_TRUE(grants<ability::Assault>(gs, h, h.models.front(), w));
    const std::string melee = weapon_named(h.models.front(), WeaponKind::Melee);
    EXPECT_FALSE(grants<ability::Assault>(gs, h, h.models.front(), melee));
}

TEST(AR_Thunderstomp, FeetMakeEightOrTwelveAttacksWithBetterAp) {
    GameState gs = at(battle("Valourstrike Lance", {unit_of("Armiger Helverin", 20), unit_of("Knight Valiant", 40)},
                             {termagants(20)}),
                      Stage::Fight, Side::A);
    const UnitId helverin = id_of(gs, Side::A, "Armiger Helverin");
    const UnitId valiant = id_of(gs, Side::A, "Knight Valiant");
    EXPECT_TRUE(when_now(gs, "THUNDERSTOMP", moment(WindowTiming::AfterSelectedToFight, helverin)));
    EXPECT_FALSE(use(gs, "THUNDERSTOMP", {helverin}));
    EXPECT_FALSE(use(gs, "THUNDERSTOMP", {valiant}));
    const RuleRecord r = ik_rule("thunderstomp");
    const RecordModify& a8 = block<RecordModify>(r.effects.front(), 0);
    const RecordModify& a12 = block<RecordModify>(r.effects.front(), 1);
    EXPECT_EQ(a8.attacks.weapons, std::vector<std::string>{"Armoured feet"});
    EXPECT_EQ(a12.attacks.weapons, std::vector<std::string>{"Titanic feet"});
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& hm = gs.find_unit(helverin)->models.front();
    const Model& vm = gs.find_unit(valiant)->models.front();
    const std::vector<WeaponSelection> h_sel{select_weapon_target(gs, hm.id, wh40k::test::weapon_index(hm, "Armoured feet"), 0, t.id)};
    const std::vector<WeaponSelection> v_sel{select_weapon_target(gs, vm.id, wh40k::test::weapon_index(vm, "Titanic feet"), 0, t.id)};
    EXPECT_EQ(gather_attack_batches(gs, h_sel, kFighting).at(0).attack_dice, 8);
    EXPECT_EQ(gather_attack_batches(gs, v_sel, kFighting).at(0).attack_dice, 12);
    EXPECT_EQ(attack_profile(gs, hm, "Armoured feet", t, kFighting).armour_penetration,
              weapon_of(hm, "Armoured feet").armour_penetration - 1);
}

TEST(AR_FullTiltValourstrike, PlusTwoMoveAndPlusTwoToAdvanceRolls) {
    GameState gs = at(battle("Valourstrike Lance", {unit_of("Armiger Helverin")}), Stage::MoveUnits, Side::A);
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    const RuleRecord r = ik_rule("full_tilt_valourstrike");
    EXPECT_EQ(r.stratagem->cp, 2);
    const int before = move_in(gs, h);
    EXPECT_FALSE(use(gs, "FULL TILT", {h}));
    EXPECT_EQ(move_in(gs, h), before + 2);
    EXPECT_EQ(block<RecordModify>(r.effects.front(), 1).value, ModifiedValue::AdvanceRoll);
}

TEST(AR_TacticalFoil, AfterAnEnemyMoveWithin8ANormalMoveOfUpToD6) {
    const RuleRecord r = ik_rule("tactical_foil");
    const RecordStratagem& s = stratagem_of(r);
    EXPECT_EQ(s.when.on, std::vector<RecordTrigger>{RecordTrigger::EndsMove});
    EXPECT_EQ(s.target.near_trigger_unit, 8);
    EXPECT_EQ(step<RecordMoveStep>(r.effects.front(), 0).up_to, DiceExpr(1, 6, 0));
    GameState gs = at(battle("Valourstrike Lance", {unit_of("Armiger Helverin", 20)}, {termagants(20)}), Stage::MoveUnits,
                      Side::B);
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    const UnitId g = id_of(gs, Side::B, "Termagants");
    StratagemMoment m = moment(WindowTiming::AfterMoveEnded, g);
    m.move = MoveType::Normal;
    // Far away: not a TARGET.
    EXPECT_NE(use_problem(gs, "TACTICAL FOIL", m, {h}), "");
    const Position at_h = gs.find_unit(h)->models.front().position;
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    for (std::size_t n = 0; n < gants.models.size(); ++n) {
        gants.models[n].position = Position{at_h.x + in(1.2f * static_cast<float>(n)), at_h.y + in(7.0f), 0.0f};
    }
    EXPECT_EQ(use_problem(gs, "TACTICAL FOIL", m, {h}), "");
}

TEST(AR_VowOfRetribution, RangedWeaponsHaveLethalHits) {
    GameState gs = at(battle("Valourstrike Lance", {unit_of("Armiger Helverin")}), Stage::Shoot, Side::A);
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    StratagemMoment m;
    m.shoot_step = true;
    EXPECT_EQ(use_problem(gs, "VOW OF RETRIBUTION", m, {h}), "");
    EXPECT_FALSE(use(gs, "VOW OF RETRIBUTION", {h}));
    const Unit& u = *gs.find_unit(h);
    EXPECT_TRUE(grants<ability::LethalHits>(gs, u, u.models.front(), weapon_named(u.models.front(), WeaponKind::Ranged)));
    EXPECT_FALSE(grants<ability::LethalHits>(gs, u, u.models.front(), weapon_named(u.models.front(), WeaponKind::Melee)));
}

TEST(AR_RunThemThrough, MeleeWeaponsHaveLance) {
    GameState gs = at(battle("Valourstrike Lance", {unit_of("Armiger Helverin")}), Stage::Fight, Side::B);
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    EXPECT_TRUE(when_now(gs, "RUN THEM THROUGH!", moment(WindowTiming::AfterSelectedToFight, h)));
    EXPECT_FALSE(use(gs, "RUN THEM THROUGH!", {h}));
    const Unit& u = *gs.find_unit(h);
    EXPECT_TRUE(grants<ability::Lance>(gs, u, u.models.front(), weapon_named(u.models.front(), WeaponKind::Melee)));
    EXPECT_FALSE(grants<ability::Lance>(gs, u, u.models.front(), weapon_named(u.models.front(), WeaponKind::Ranged)));
}

TEST(AR_RotateIonShields, ATargetedUnitHasA4PlusInvulnerableSave) {
    GameState gs = at(battle("Valourstrike Lance", {unit_of("Knight Paladin")}), Stage::Shoot, Side::B);
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    const UnitId g = id_of(gs, Side::B, "Termagants");
    EXPECT_TRUE(when_now(gs, "ROTATE ION SHIELDS", moment(WindowTiming::AfterTargetsSelected, g)));
    const Unit& before = *gs.find_unit(p);
    EXPECT_EQ(model_invuln_save(gs, before, before.models.front(), WeaponKind::Melee).number(), std::nullopt);
    EXPECT_FALSE(use(gs, "ROTATE ION SHIELDS", {p}));
    const Unit& u = *gs.find_unit(p);
    EXPECT_EQ(model_invuln_save(gs, u, u.models.front(), WeaponKind::Ranged).number(), std::optional<int>(4));
    EXPECT_EQ(model_invuln_save(gs, u, u.models.front(), WeaponKind::Melee).number(), std::optional<int>(4));
}

// ==== Questor Forgepact ====

TEST(AR_CogboundAlliance, TheSentenceThatGivesTheTwoAbilitiesIsListedOnly) {
    EXPECT_EQ(block<RecordHandWritten>(ik_rule("cogbound_alliance").effects.front()).name, "rule_listed");
    EXPECT_EQ(block<RecordHandWritten>(ik_rule("mechanicus_allies").effects.front()).name, "limit_listed");
}

// "The combined points value of such units cannot exceed 500 points": BSData's category limit (D-154), so the record is
// listed only.
TEST(AR_MechanicusAllies, TheAlliedUnitsAreCappedAt500PointsByTheCatalogue) {
    ArmyList list = knights_list("Questor Forgepact", {});
    for (int i = 0; i < 6; ++i) list.units.push_back(default_of("Skitarii Rangers"));
    const std::vector<ArmyProblem> p = army_problems(list, knights(), factions().resolve);
    EXPECT_TRUE(std::any_of(p.begin(), p.end(), [](const ArmyProblem& x) { return x.reason.find("500") != std::string::npos; }));
    ArmyList two = knights_list("Questor Forgepact", {});
    two.units.push_back(default_of("Skitarii Rangers"));
    const std::vector<ArmyProblem> q = army_problems(two, knights(), factions().resolve);
    EXPECT_FALSE(std::any_of(q.begin(), q.end(), [](const ArmyProblem& x) { return x.reason.find("500") != std::string::npos; }));
}

TEST(AR_AssistedTargetingAura, AdeptusMechanicusUnitsWithin6HavePlusOneBsAndHeavy) {
    GameState gs = battle("Questor Forgepact", {unit_of("Knight Paladin", 20), unit_of("Skitarii Rangers", 40)},
                          {carnifex(30)});
    const Unit& knight = unit_with(gs, Side::A, "Knight Paladin");
    const Position k = knight.models.front().position;
    place(gs, Side::A, "Skitarii Ranger Alpha", k.x / 25.4f + 8.0f, k.y / 25.4f);
    const Unit& r = unit_with(gs, Side::A, "Skitarii Ranger Alpha");
    const Model& alpha = r.models.front();
    const Unit& c = unit_with(gs, Side::B, "Carnifex");
    EXPECT_TRUE(grants<ability::Heavy>(gs, r, alpha, "Galvanic rifle"));
    EXPECT_EQ(attack_profile(gs, alpha, "Galvanic rifle", c, kShooting).skill, std::optional<int>(weapon_of(alpha, "Galvanic rifle").skill.value() - 1));
    // Out of range: neither.
    place(gs, Side::A, "Skitarii Ranger Alpha", 55.0f, k.y / 25.4f);
    const Unit& far = unit_with(gs, Side::A, "Skitarii Ranger Alpha");
    EXPECT_FALSE(grants<ability::Heavy>(gs, far, far.models.front(), "Galvanic rifle"));
    EXPECT_EQ(attack_profile(gs, far.models.front(), "Galvanic rifle", c, kShooting).skill, weapon_of(alpha, "Galvanic rifle").skill);
}

TEST(AR_InTheShadowOfGiants, AnAdvancingOrFallingBackUnitCanStartAnAction) {
    const RuleRecord r = ik_rule("in_the_shadow_of_giants");
    EXPECT_EQ(stratagem_of(r).when.on, std::vector<RecordTrigger>{RecordTrigger::SelectedToMove});
    EXPECT_EQ(first_block(ik("in_the_shadow_of_giants")).at("eligible").at("action").size(), 2u);
}

TEST(AR_OmnissiahsGrace, AKnightSufferingMortalWoundsHasFeelNoPain5PlusAgainstThem) {
    GameState gs = battle("Questor Forgepact", {unit_of("Knight Paladin")});
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    EXPECT_FALSE(use(gs, "OMNISSIAH\xE2\x80\x99S GRACE", {p}));
    const Unit& u = *gs.find_unit(p);
    EXPECT_EQ(unit_feel_no_pain(gs, u, WoundOrigin{true, false}), std::optional<int>(5));
    EXPECT_EQ(unit_feel_no_pain(gs, u), std::nullopt);
}

// ==== Gate Warden Lance ====

TEST(AR_MarshalTheDefence, UpToTwoUnitsHavePlusThreeMove) {
    GameState gs = at(battle("Gate Warden Lance", {unit_of("Armiger Helverin", 20), unit_of("Knight Paladin", 40)}),
                      Stage::MoveUnits, Side::A);
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    const int hm = move_in(gs, h);
    const int pm = move_in(gs, p);
    StratagemMoment m = moment(WindowTiming::StartOfPhase);
    EXPECT_EQ(use_problem(gs, "MARSHAL THE DEFENCE", m, {h, p}), "");
    EXPECT_FALSE(use(gs, "MARSHAL THE DEFENCE", {h, p}));
    EXPECT_EQ(move_in(gs, h), hm + 3);
    EXPECT_EQ(move_in(gs, p), pm + 3);
}

TEST(AR_VengefulTread, OncePerTurnCrushingImpactFor0CP) {
    const RecordEffect e = ik_rule("vengeful_tread").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    EXPECT_TRUE(e.cost_free);
    EXPECT_EQ(e.cost_stratagems, std::vector<Stratagem>{Stratagem::CrushingImpact});
    GameState gs = battle("Gate Warden Lance", {bearing(unit_of("Knight Paladin"), "Vengeful Tread", "Knight Paladin")}, {termagants()},
                          "Vengeful Tread");
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    const std::vector<RuleBlockRef> d = stratagem_discounts(gs, Side::A, 1, {p}, Stratagem::CrushingImpact);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(discounted_cost(gs, 1, d[0]), 0);
    EXPECT_TRUE(stratagem_discounts(gs, Side::A, 1, {p}, Stratagem::FireOverwatch).empty());
}

// ==== Questoris Companions ====

TEST(AR_UnstoppableWarrior, AKnightThatFellBackCanShootAndCharge) {
    const RuleRecord r = ik_rule("unstoppable_warrior");
    EXPECT_EQ(stratagem_of(r).cp, 2);
    GameState gs = at(battle("Questoris Companions", {unit_of("Knight Paladin")}), Stage::MoveUnits, Side::A);
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    StratagemMoment m = moment(WindowTiming::AfterMoveEnded, p);
    m.move = MoveType::FallBack;
    EXPECT_EQ(use_problem(gs, "UNSTOPPABLE WARRIOR", m, {p}), "");
    m.move = MoveType::Advance;
    EXPECT_NE(use_problem(gs, "UNSTOPPABLE WARRIOR", m, {p}), "");
    gs.find_unit(p)->turn_flags.fell_back = true;
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(p), false, MoveType::FallBack));
    EXPECT_FALSE(use(gs, "UNSTOPPABLE WARRIOR", {p}));
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(p), false, MoveType::FallBack));
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(p), true, MoveType::FallBack));
}

TEST(AR_DrivenByThePast, ATitanicKnightThatAdvancedCanCharge) {
    GameState gs = at(battle("Questoris Companions", {unit_of("Knight Paladin", 20), unit_of("Armiger Helverin", 40)}),
                      Stage::StartOfChargePhase, Side::A);
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    const StratagemMoment m = moment(WindowTiming::StartOfPhase);
    EXPECT_NE(use_problem(gs, "DRIVEN BY THE PAST", m, {h}), "");  // not TITANIC
    EXPECT_FALSE(use(gs, "DRIVEN BY THE PAST", {p}));
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(p), true, MoveType::Advance));
    EXPECT_FALSE(record_eligible_after(gs, *gs.find_unit(p), false, MoveType::Advance));
}

TEST(AR_CourageousStand, ATargetedTitanicKnightHasFeelNoPain6Plus) {
    GameState gs = at(battle("Questoris Companions", {unit_of("Knight Paladin")}), Stage::Fight, Side::A);
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    const UnitId g = id_of(gs, Side::B, "Termagants");
    EXPECT_TRUE(when_now(gs, "COURAGEOUS STAND", moment(WindowTiming::AfterTargetsSelected, g)));
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(p)), std::nullopt);
    EXPECT_FALSE(use(gs, "COURAGEOUS STAND", {p}));
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(p)), std::optional<int>(6));
    // Not in the opponent's... own Shooting phase.
    const GameState own = at(gs, Stage::Shoot, Side::A);
    EXPECT_FALSE(when_now(own, "COURAGEOUS STAND", moment(WindowTiming::AfterTargetsSelected, g)));
}

TEST(AR_TitanicDuel, PlusOneToHitAndWoundAgainstMonstersTitanicAndWalkers) {
    GameState gs = at(battle("Questoris Companions", {unit_of("Knight Paladin", 20)}, {carnifex(20), termagants(45)}),
                      Stage::Shoot, Side::A);
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    const Unit& c = unit_with(gs, Side::B, "Carnifex");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& km = gs.find_unit(p)->models.front();
    const std::string w = weapon_named(km, WeaponKind::Ranged);
    const AttackProfile before = attack_profile(gs, km, w, c, kShooting);
    EXPECT_FALSE(use(gs, "TITANIC DUEL", {p}));
    const AttackProfile after = attack_profile(gs, gs.find_unit(p)->models.front(), w, c, kShooting);
    EXPECT_EQ(after.hit_modifier, before.hit_modifier + 1);
    EXPECT_EQ(after.wound_modifier, before.wound_modifier + 1);
    const AttackProfile gants = attack_profile(gs, gs.find_unit(p)->models.front(), w, t, kShooting);
    EXPECT_EQ(gants.hit_modifier, 0);
    EXPECT_EQ(gants.wound_modifier, 0);
}

TEST(AR_MomentOfGlory, JustBeforeATitanicKnightConsolidatesAnExtra3InchesEndingEngaged) {
    const RuleRecord r = ik_rule("moment_of_glory");
    EXPECT_TRUE(stratagem_of(r).target.about_to_consolidate);
    const RecordConsolidation& c = block<RecordConsolidation>(r.effects.front());
    EXPECT_EQ(c.add, 3);
    EXPECT_TRUE(c.end_engaged);
    EXPECT_EQ(c.normal_move_in, 0);
}

// ==== Spearhead-at-Arms ====

TEST(AR_KeywordsSpearheadAtArms, ArmigersGainBattleline) {
    ArmyList list = knights_list("Spearhead-at-Arms", {});
    list.units.push_back(default_of("Armiger Helverin"));
    std::vector<Datasheet> keep;
    std::vector<const Datasheet*> sheets;
    for (const ArmyUnit& u : list.units) keep.push_back(factions().resolve(u.unit_file));
    for (const Datasheet& d : keep) sheets.push_back(&d);
    const std::vector<const RecordMuster*> muster = roster_muster(knights(), list);
    ASSERT_EQ(muster.size(), 1u);
    EXPECT_EQ(muster_gains(muster, list, 1, sheets).keywords, std::vector<std::string>{"BATTLELINE"});
    EXPECT_TRUE(muster_gains(muster, list, 0, sheets).empty());  // the Knight Paladin
}

TEST(AR_LetDutyBeYourShield, AttacksAtATargetedArmigerWorsenApByOne) {
    GameState gs = at(battle("Spearhead-at-Arms", {unit_of("Armiger Helverin")}, {carnifex(20)}), Stage::Shoot, Side::B);
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    const UnitId c = id_of(gs, Side::B, "Carnifex");
    EXPECT_TRUE(when_now(gs, "LET DUTY BE YOUR SHIELD", moment(WindowTiming::AfterTargetsSelected, c)));
    EXPECT_FALSE(when_now(at(gs, Stage::Fight, Side::B), "LET DUTY BE YOUR SHIELD", moment(WindowTiming::AfterTargetsSelected, c)));
    const Model& talons = gs.find_unit(c)->models.front();
    const AttackProfile before = attack_profile(gs, talons, "Carnifex scything talons", *gs.find_unit(h), kFighting);
    ASSERT_LT(before.armour_penetration, 0);
    EXPECT_FALSE(use(gs, "LET DUTY BE YOUR SHIELD", {h}));
    const AttackProfile after =
        attack_profile(gs, gs.find_unit(c)->models.front(), "Carnifex scything talons", *gs.find_unit(h), kFighting);
    EXPECT_EQ(after.armour_penetration, before.armour_penetration + 1);
}

// ==== Freeblade Company ====

TEST(AR_FeelNoPainFreebladeCompany, TheCoreDefinitionIsListedOnly) {
    EXPECT_EQ(block<RecordHandWritten>(ik_rule("feel_no_pain_freeblade_company").effects.front()).name, "core_definition");
}

TEST(AR_StrengthFromExile, HitAndWoundRollsOfOneReRolledWithNoOtherFriendlyUnitWithin9) {
    GameState gs = at(battle("Freeblade Company", {unit_of("Knight Paladin", 15), unit_of("Armiger Helverin", 45)}),
                      Stage::Shoot, Side::A);
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    EXPECT_FALSE(use(gs, "STRENGTH FROM EXILE", {p}));
    EXPECT_FALSE(record_roll_rules(gs, *gs.find_unit(p), nullptr, RecordRoll::Hit).empty());
    EXPECT_FALSE(record_roll_rules(gs, *gs.find_unit(p), nullptr, RecordRoll::Wound).empty());
    // Another friendly unit within 9": none.
    const Position k = gs.find_unit(p)->models.front().position;
    place(gs, Side::A, "Armiger Helverin", k.x / 25.4f + 7.0f, k.y / 25.4f);
    EXPECT_TRUE(record_roll_rules(gs, *gs.find_unit(p), nullptr, RecordRoll::Hit).empty());
}

TEST(AR_SurvivorOfStrife, StrongerAttacksAtTheUnitHaveMinusOneToWound) {
    GameState gs = at(battle("Freeblade Company", {unit_of("Armiger Helverin")}, {carnifex(20), termagants(45)}),
                      Stage::Shoot, Side::B);
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    EXPECT_FALSE(use(gs, "SURVIVOR OF STRIFE", {h}));
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    // A Fleshborer (S5) at T9 isn't stronger: no change.
    EXPECT_EQ(attack_profile(gs, gants.models.front(), "Fleshborer", *gs.find_unit(h), kShooting).wound_modifier, 0);
    const RuleRecord r = ik_rule("survivor_of_strife");
    const RecordModify& x = block<RecordModify>(r.effects.front());
    EXPECT_TRUE(x.attacks.s_greater_than_t);
    EXPECT_TRUE(x.attacks.against);
}

TEST(AR_FlankingManoeuvres, AnArmigerNearAnEdgeGoesIntoStrategicReserves) {
    GameState gs = at(battle("Freeblade Company", {unit_of("Armiger Helverin")}), Stage::EndOfFightPhase, Side::B);
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    // Its zone's front is 20" from its edge: too far.
    EXPECT_NE(use_problem(gs, "FLANKING MANOEUVRES", moment(WindowTiming::EndOfPhase), {h}), "");
    place(gs, Side::A, "Armiger Helverin", 30.0f, 5.0f);
    EXPECT_EQ(use_problem(gs, "FLANKING MANOEUVRES", moment(WindowTiming::EndOfPhase), {h}), "");
    ASSERT_TRUE(use(gs, "FLANKING MANOEUVRES", {h}));
    settle(gs);
    EXPECT_NE(find_in_reserves(gs, h), nullptr);
}

TEST(AR_FullTiltFreeblade, AdvanceSixWithoutARollOrNineForArmigersAndDestriers) {
    const RuleRecord r = ik_rule("full_tilt_freeblade");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(block<RecordAdvance>(r.effects[0]).instead, 6);
    EXPECT_EQ(block<RecordAdvance>(r.effects[1]).instead, 9);
    GameState gs = at(battle("Freeblade Company", {unit_of("Armiger Helverin", 20), unit_of("Knight Paladin", 40)}),
                      Stage::MoveUnits, Side::A);
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    EXPECT_FALSE(use(gs, "FULL TILT", {h}));
    EXPECT_FALSE(use(gs, "FULL TILT", {p}));
    ASSERT_TRUE(record_advance_instead(gs, *gs.find_unit(h)).has_value());
    EXPECT_EQ(record_advance_instead(gs, *gs.find_unit(h))->inches, 9);
    ASSERT_TRUE(record_advance_instead(gs, *gs.find_unit(p)).has_value());
    EXPECT_EQ(record_advance_instead(gs, *gs.find_unit(p))->inches, 6);
}

TEST(AR_BringerOfJustice, MeleeWeaponsHavePlusTwoAttacksAndPlusOneToHit) {
    GameState gs = battle("Freeblade Company", {bearing(unit_of("Knight Paladin"), "Bringer of Justice", "Knight Paladin")},
                          {termagants()}, "Bringer of Justice");
    const Unit& k = unit_with(gs, Side::A, "Knight Paladin");
    const Model& m = k.models.front();
    EXPECT_EQ(record_shift(gs, k, m, ModifiedValue::Attacks, "Bringer of Justice", WeaponKind::Melee), 2);
    EXPECT_EQ(record_shift(gs, k, m, ModifiedValue::Attacks, "Bringer of Justice", WeaponKind::Ranged), 0);
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, m, weapon_named(m, WeaponKind::Melee), t, kFighting).hit_modifier, 1);
    EXPECT_EQ(attack_profile(gs, m, weapon_named(m, WeaponKind::Ranged), t, kShooting).hit_modifier, 0);
}

TEST(AR_HuntersEye, RangedWeaponsHaveIgnoresCover) {
    GameState gs = battle("Freeblade Company", {bearing(unit_of("Knight Paladin"), "Hunter's Eye", "Knight Paladin")},
                          {termagants()}, "Hunter's Eye");
    const Unit& k = unit_with(gs, Side::A, "Knight Paladin");
    EXPECT_TRUE(grants<ability::IgnoresCover>(gs, k, k.models.front(), weapon_named(k.models.front(), WeaponKind::Ranged)));
    EXPECT_FALSE(grants<ability::IgnoresCover>(gs, k, k.models.front(), weapon_named(k.models.front(), WeaponKind::Melee)));
}

TEST(AR_Sanctuary, TheBearerHasA5PlusInvulnerableSave) {
    GameState gs = battle("Freeblade Company", {bearing(unit_of("Knight Paladin"), "Sanctuary", "Knight Paladin")},
                          {termagants()}, "Sanctuary");
    const Unit& k = unit_with(gs, Side::A, "Knight Paladin");
    EXPECT_EQ(model_invuln_save(gs, k, k.models.front(), WeaponKind::Melee).number(), std::optional<int>(5));
}

// ==== Dominus Foebreakers ====

TEST(AR_RainOfDevastation, DominusKnightsHavePlusOneToHitAgainstUnitsInTerrain) {
    const RecordEffect e = ik_rule("rain_of_devastation").effects.front();
    ASSERT_TRUE(e.while_unit);
    EXPECT_EQ(e.while_unit->keywords, (std::vector<std::string>{"IMPERIAL KNIGHTS", "DOMINUS"}));
    EXPECT_EQ(block<RecordModify>(e).attacks.target.terrain_area, std::optional<bool>(true));
    GameState gs = battle("Dominus Foebreakers", {unit_of("Knight Valiant", 20), unit_of("Knight Paladin", 40)},
                          {termagants(20)});
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    for (const std::string knight : {"Knight Valiant", "Knight Paladin"}) {
        const Model& m = unit_with(gs, Side::A, knight).models.front();
        EXPECT_EQ(attack_profile(gs, m, weapon_named(m, WeaponKind::Ranged), t, kShooting).hit_modifier, 0) << knight;
    }
}

TEST(AR_GroundShakingStrides, ADominusKnightSelectedToMoveHasPlusTwoMove) {
    GameState gs = at(battle("Dominus Foebreakers", {unit_of("Knight Valiant", 20), unit_of("Knight Paladin", 40)}),
                      Stage::MoveUnits, Side::A);
    const UnitId v = id_of(gs, Side::A, "Knight Valiant");
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    EXPECT_NE(use_problem(gs, "GROUND-SHAKING STRIDES", moment(WindowTiming::AfterSelectedToMove, p), {p}), "");  // not DOMINUS
    EXPECT_EQ(use_problem(gs, "GROUND-SHAKING STRIDES", moment(WindowTiming::AfterSelectedToMove, v), {v}), "");
    const int before = move_in(gs, v);
    EXPECT_FALSE(use(gs, "GROUND-SHAKING STRIDES", {v}));
    EXPECT_EQ(move_in(gs, v), before + 2);
}

TEST(AR_FoebreakerFirestorm, AnEngagedDominusKnightsBlastWeaponsLoseBlastAndHavePlusOneAttack) {
    const RuleRecord r = ik_rule("foebreaker_firestorm");
    ASSERT_EQ(stratagem_of(r).target.units.near.size(), 1u);
    EXPECT_TRUE(stratagem_of(r).target.not_selected_to_shoot);
    GameState gs = at(battle("Dominus Foebreakers", {unit_of("Knight Castellan", 20)}, {termagants(20)}), Stage::Shoot, Side::A);
    const UnitId c = id_of(gs, Side::A, "Knight Castellan");
    const std::string blast = "Volcano lance";
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    const auto batch = [&](const GameState& g) {
        const Model& m = g.find_unit(c)->models.front();
        const std::vector<WeaponSelection> sel{select_weapon_target(g, m.id, wh40k::test::weapon_index(m, blast), 0, t.id)};
        return gather_attack_batches(g, sel, kShooting).at(0);
    };
    EXPECT_TRUE(grants<ability::Blast>(gs, *gs.find_unit(c), gs.find_unit(c)->models.front(), blast));
    const AttackBatch before = batch(gs);
    ASSERT_EQ(before.random_attacks.size(), 1u);
    EXPECT_FALSE(use(gs, "FOEBREAKER FIRESTORM", {c}));
    const Unit& u = *gs.find_unit(c);
    EXPECT_FALSE(grants<ability::Blast>(gs, u, u.models.front(), blast));
    const AttackBatch after = batch(gs);
    ASSERT_EQ(after.random_attacks.size(), 1u);
    // No more [BLAST] bonus against ten Termagants (24.05's +2 for 10+ models is gone), and D3 +1.
    EXPECT_EQ(before.random_attacks[0].bonus, 2);
    EXPECT_EQ(after.random_attacks[0].bonus, 0);
    EXPECT_EQ(after.random_attacks[0].attacks.modifier, before.random_attacks[0].attacks.modifier + 1);
}

TEST(AR_FireShocked, AnEnemyUnitHitTakesABattleShockTestAtMinusOne) {
    const RecordEffect e = ik_rule("fire_shocked").effects.front();
    EXPECT_TRUE(step<RecordSelect>(e, 0).hit);
    EXPECT_TRUE(step<RecordTest>(e, 1).battle_shock);
    EXPECT_EQ(step<RecordTest>(e, 1).modifiers.size(), 1u);
}

TEST(AR_ArcheotechAutoloaders, TheUnitCanReRollItsRandomAttacks) {
    const RecordEffect e = ik_rule("archeotech_autoloaders").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(block<RecordReroll>(e).roll, RecordRoll::Attacks);
    GameState gs = battle("Dominus Foebreakers", {bearing(unit_of("Knight Castellan"), "Archeotech Autoloaders", "Knight Castellan")},
                          {termagants()}, "Archeotech Autoloaders");
    EXPECT_FALSE(record_roll_rules(gs, unit_with(gs, Side::A, "Knight Castellan"), nullptr, RecordRoll::Attacks).empty());
}

TEST(AR_BlessedPlate, TheBearerHasPlusOneToughness) {
    GameState gs = battle("Dominus Foebreakers", {bearing(unit_of("Knight Castellan"), "Blessed Plate", "Knight Castellan")},
                          {termagants()}, "Blessed Plate");
    const Unit& k = unit_with(gs, Side::A, "Knight Castellan");
    EXPECT_EQ(model_toughness(gs, k, k.models.front()).value, model_toughness(k, k.models.front()).value + 1);
}

// ==== Throne-bonded Outriders ====

TEST(AR_NeuralLash, ABattleShockedArmigerWithin12IsNoLongerBattleShocked) {
    const RecordEffect e = ik_rule("neural_lash").effects.front();
    EXPECT_EQ(step<RecordSelect>(e, 0).units.within_in, 12);
    EXPECT_EQ(step<RecordSelect>(e, 0).units.battle_shocked, std::optional<bool>(true));
    GameState gs = at(battle("Throne-bonded Outriders", {unit_of("Knight Paladin", 20), unit_of("Armiger Helverin", 30)}),
                      Stage::CommandAbilities, Side::B);
    const UnitId p = id_of(gs, Side::A, "Knight Paladin");
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    gs.find_unit(h)->battle_shocked = true;
    EXPECT_TRUE(when_now(gs, "NEURAL LASH", moment(WindowTiming::CommandAbilities)));
    ASSERT_TRUE(use(gs, "NEURAL LASH", {p}));
    detail::Events events;
    ScriptedDice none{std::vector<int>{}};
    bool selected = false;
    for (int guard = 0; guard < 20 && detail::triggered_rules_pending(gs); ++guard) {
        if (const auto d = detail::triggered_rule_decision(gs)) {
            ASSERT_TRUE(std::holds_alternative<decision::SelectRuleTargets>(d->kind));
            const action::SelectRuleTargets pick{{h}};
            gs.pending = *d;
            ASSERT_TRUE(detail::validate_details(gs, d->side, pick).ok());
            detail::apply_details(gs, d->side, pick, none, events);
            selected = true;
            continue;
        }
        detail::triggered_rule_progress(gs, events);
    }
    EXPECT_TRUE(selected);
    EXPECT_FALSE(gs.find_unit(h)->battle_shocked);
}

TEST(AR_AncestralOverbleed, FireOverwatchAndHeroicInterventionCostOneLess) {
    const RecordEffect e = ik_rule("ancestral_overbleed").effects.front();
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(-1));
    EXPECT_EQ(e.cost_stratagems, (std::vector<Stratagem>{Stratagem::FireOverwatch, Stratagem::HeroicIntervention}));
    GameState gs = battle("Throne-bonded Outriders",
                          {bearing(unit_of("Armiger Helverin"), "Ancestral Overbleed", "Armiger Helverin")}, {termagants()},
                          "Ancestral Overbleed");
    const UnitId h = id_of(gs, Side::A, "Armiger Helverin");
    const std::vector<RuleBlockRef> d = stratagem_discounts(gs, Side::A, 1, {h}, Stratagem::FireOverwatch);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(discounted_cost(gs, 1, d[0]), 0);
    EXPECT_EQ(stratagem_discounts(gs, Side::A, 1, {h}, Stratagem::HeroicIntervention).size(), 1u);
    EXPECT_TRUE(stratagem_discounts(gs, Side::A, 1, {h}, Stratagem::CommandReroll).empty());
}

TEST(AR_GyroOptimisedActuators, TheUnitHasMobile) {
    GameState gs = battle("Throne-bonded Outriders",
                          {bearing(unit_of("Armiger Helverin"), "Gyro-optimised Actuators", "Armiger Helverin")},
                          {termagants()}, "Gyro-optimised Actuators");
    EXPECT_TRUE(has_keyword(unit_with(gs, Side::A, "Armiger Helverin"), "MOBILE"));
}

// ==== The allied Adeptus Mechanicus datasheets ====

TEST(AR_GalvanicField, WhileLeadingWeaponsInTheUnitHaveLethalHits) {
    GameState gs = battle("Questor Forgepact", {unit_of("Skitarii Rangers", 20), leading("Tech-Priest Manipulus", 0)});
    const Unit& u = unit_with(gs, Side::A, "Skitarii Ranger Alpha");
    for (const Model& m : u.models) {
        for (const Weapon& w : m.weapons) EXPECT_TRUE(grants<ability::LethalHits>(gs, u, m, w.name)) << m.type_name << " " << w.name;
    }
    GameState alone = battle("Questor Forgepact", {unit_of("Skitarii Rangers", 20), unit_of("Tech-Priest Manipulus", 40)});
    const Unit& r = unit_with(alone, Side::A, "Skitarii Ranger Alpha");
    EXPECT_FALSE(grants<ability::LethalHits>(alone, r, r.models.front(), "Galvanic rifle"));
}

TEST(AR_DefendTheDivineWork, OnceABattleTheUnitHasA4PlusInvulnerableSaveForThePhase) {
    const RecordEffect e = am_rule("defend_the_divine_work").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.trigger->phases.size(), 5u);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::InvulnSave);
}

TEST(AR_ControlEdict, WhileLeadingTheUnitCanReRollItsHitRolls) {
    GameState gs = battle("Questor Forgepact", {unit_of("Skitarii Rangers", 20), leading("Skitarii Marshal", 0)});
    EXPECT_FALSE(record_roll_rules(gs, unit_with(gs, Side::A, "Skitarii Ranger Alpha"), nullptr, RecordRoll::Hit).empty());
    GameState alone = battle("Questor Forgepact", {unit_of("Skitarii Rangers", 20), unit_of("Skitarii Marshal", 40)});
    EXPECT_TRUE(record_roll_rules(alone, unit_with(alone, Side::A, "Skitarii Ranger Alpha"), nullptr, RecordRoll::Hit).empty());
}

TEST(AR_ServoSkullUplink, OnceABattleABattleShockedSkitariiUnitWithin6IsNoLongerBattleShocked) {
    const RecordEffect e = am_rule("servo_skull_uplink").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(step<RecordSelect>(e, 0).units.within_in, 6);
    EXPECT_TRUE(std::holds_alternative<RecordEndBattleShock>(e.steps.at(1)));
}

TEST(AR_ObjectiveScouted, AtTheEndOfYourCommandPhaseTheObjectiveIsSecured) {
    const RecordEffect e = am_rule("objective_scouted").effects.front();
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(e.steps.front()));
}

TEST(AR_RadSaturationAura, EnemyUnitsButVehiclesWithin3HaveMinusOneOc) {
    GameState gs = battle("Questor Forgepact", {unit_of("Skitarii Vanguard", 20)}, {termagants(20)});
    const Unit& v = unit_with(gs, Side::A, "Skitarii Vanguard Alpha");
    const Position at_v = v.models.front().position;
    Unit& g = unit_with(gs, Side::B, "Termagants");
    const int oc = model_objective_control(gs, g, g.models.front()).value;
    for (std::size_t n = 0; n < g.models.size(); ++n) {
        g.models[n].position = Position{at_v.x + in(1.2f * static_cast<float>(n)), at_v.y + in(2.5f), 0.0f};
    }
    const Unit& near = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(model_objective_control(gs, near, near.models.front()).value, oc - 1);
}

TEST(AR_LordOfTheMachineCult, WhileLeadingTheUnitHasFeelNoPain5Plus) {
    GameState gs = battle("Questor Forgepact", {unit_of("Skitarii Vanguard", 20), leading("Tech-Priest Dominus", 0)});
    const Unit& u = unit_with(gs, Side::A, "Skitarii Vanguard Alpha");
    EXPECT_EQ(model_feel_no_pain(gs, u, u.models.front()), std::optional<int>(5));
    const RuleRecord r = am_rule("lord_of_the_machine_cult");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(r.effects[1].while_unit->keywords, std::vector<std::string>{"ELECTRO-PRIESTS"});
}

TEST(AR_DataSpike, AtTheStartOfTheFightPhaseAnEngagedVehicleSuffersD6MortalWoundsOnA4Plus) {
    const RecordEffect e = am_rule("data_spike").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_TRUE(step<RecordSelect>(e, 0).units.engaged);
}

TEST(AR_KnightOfTheOpusMachinaAura, AdeptusMechanicusUnitsWithin6HaveBetterWsAndAp) {
    GameState gs = battle("Questor Forgepact",
                          {bearing(unit_of("Knight Paladin", 20), "Knight of the Opus Machina (Aura)", "Knight Paladin"),
                           unit_of("Skitarii Rangers", 40)},
                          {termagants(20)}, "Knight of the Opus Machina (Aura)");
    const Position k = unit_with(gs, Side::A, "Knight Paladin").models.front().position;
    place(gs, Side::A, "Skitarii Ranger Alpha", k.x / 25.4f + 8.0f, k.y / 25.4f);
    const Unit& r = unit_with(gs, Side::A, "Skitarii Ranger Alpha");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& alpha = r.models.front();
    const AttackProfile melee = attack_profile(gs, alpha, "Close combat weapon", t, kFighting);
    EXPECT_EQ(melee.skill, std::optional<int>(weapon_of(alpha, "Close combat weapon").skill.value() - 1));
    EXPECT_EQ(melee.armour_penetration, weapon_of(alpha, "Close combat weapon").armour_penetration - 1);
}
