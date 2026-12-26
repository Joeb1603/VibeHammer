// M178 (D-195): the Space Marines' shared abilities of batch 4.3: 100 datasheet abilities, 16 army rules and 2 wargear
// abilities the twelve Space Marines catalogues link (D-178's rows "M178"): 114 records in
// data/rules/imperium_space_marines/, read for every chapter's catalogue by their keys. Five rows have no catalogue key
// (Deployment Complete, Drop Pod Assault, the Drop Pod's Transport, Aggressive Reconnaissance and Thunderhawk Cluster
// Bombs: datasheets that don't load, D-179 section 3, and a non-weapon wargear that is display only) and wait for their
// datasheets. The record forms they needed (D-195): a Rapid Disembark's charge eligibility for some disembarking units
// (F1, Aerial Assault), a triggered modifier against the rule's own unit (F2: Bladeguard, Shrouding), a selection's
// Ignore Modifiers (F3: Blessing of the Omnissiah), a once-per limit shared by two effects (F4: Haywire Mine, Tactical
// Fluidity, Special-issue Optics and Ammunition), a cost change that only waives once per phase (F5: Sentinel
// Protocols), a triggered roll change (F6: Veil of Time) and the inert hand-written "transport_listed" (the Transport
// capacities the fetch tool already reads); the review of PR 166's: an attack's target visible to the attacking model
// (F7: Targeter Optics) and a cost change's per-unit limit (F8: Veiling Smoke).

#include <gtest/gtest.h>

#include <algorithm>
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
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/terrain.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::add_test_record;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::repo_root;
using wh40k::test::row_at;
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

const std::string kSM = "imperium_space_marines";

const Catalogue& catalogue(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f->loaded.data;
}

// The catalogue's default unit of the datasheet at `path`, as a scenario unit (a row at `x`).
// A datasheet with no list data (BSData's, D-138) takes each model type's minimum with its default weapons.
Json default_json(const std::string& path, float x) {
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(path), path);
    Json models = Json::array();
    if (u && !u->models.empty()) {
        for (const ArmyModelGroup& g : u->models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    } else {
        const Json sheet = read_json_file(repo_root() / path);
        std::vector<int> counts;
        int total = 0;
        for (const Json& t : sheet.at("model_types")) {
            counts.push_back(t.at("min").get<int>());
            total += counts.back();
        }
        // The unit's minimum size (02.06), the model types in order filled to their maximum.
        const int least = sheet.at("composition").at("min_models").get<int>();
        for (std::size_t i = 0; i < counts.size() && total < least; ++i) {
            const int room = std::min(sheet.at("model_types")[i].at("max").get<int>() - counts[i], least - total);
            counts[i] += room;
            total += room;
        }
        for (std::size_t i = 0; i < counts.size(); ++i) {
            const Json& t = sheet.at("model_types")[i];
            if (counts[i] > 0) {
                models.push_back({{"type", t.at("name")}, {"count", counts[i]}, {"weapons", t.at("default_weapons")}});
            }
        }
    }
    return {{"unit_file", path},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}

// The catalogue's default unit of the datasheet named `name`.
Json sm_unit(const std::string& name, float x = 20.0f, const std::string& id = kSM) {
    const CatalogueDatasheet* d = find_offered(catalogue(id), name);
    if (d == nullptr || !d->path) throw DataError("no datasheet " + name + " in " + id);
    return default_json(*d->path, x);
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json carnifex(float x = 40.0f) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", 1, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}

// A DEDICATED TRANSPORT with an Intercessor Squad embarked within it (18.01).
std::vector<Json> carried(Json transport) {
    Json passengers = sm_unit("Intercessor Squad", 50);
    passengers["embarked_in"] = 0;
    passengers.erase("formation");
    return {std::move(transport), std::move(passengers)};
}

// The model's first ranged weapon.
std::string ranged_weapon(const Model& m) {
    for (const Weapon& w : m.weapons) {
        if (w.kind == WeaponKind::Ranged) return w.name;
    }
    throw std::logic_error("no ranged weapon");
}

// A Strike Force roster of Gladius Task Force (of the chapter's catalogue `id`) with a Chaplain (the Warlord) and the
// scenario's own units, so the inventory holds their datasheets' rules (D-147).
ArmyList list_with(const std::vector<Json>& units, const std::string& id = kSM) {
    const Catalogue& c = catalogue(id);
    const CatalogueDatasheet* d = find_offered(c, "Chaplain");
    if (d == nullptr || !d->path) throw DataError("no Chaplain in " + id);
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(*d->path), *d->path);
    if (!chaplain) throw DataError("no default Chaplain (" + *d->path + ")");
    ArmyList l{"M178", id, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{"Gladius Task Force"};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) {
        ArmyUnit au;
        au.unit_file = u.at("unit_file").get<std::string>();
        for (const Json& m : u.at("models")) {
            au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                               m.at("weapons").get<std::vector<std::string>>()});
        }
        l.units.push_back(au);
    }
    return l;
}

// Side A the Space Marines' units (army rules on), side B the stock Tyranids.
GameState battle(const std::vector<Json>& a, const std::vector<Json>& b = {termagants()}, const std::string& id = kSM) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;  // room for a Thunderhawk
    add_army_rules(scenario, list_with(a, id), tyranids_strike_force(), factions().all, factions().resolve);
    return build(scenario);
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

// A record of the milestone: a file under data/rules/imperium_space_marines/, or "<catalogue>/<file>" under
// data/rules/imperium_<catalogue>/ (the Wardens of Ultramar's Raise the Banner).
Json record_json(const std::string& file) {
    const std::size_t slash = file.find('/');
    if (slash != std::string::npos) {
        return read_json_file(repo_root() / "data/rules" / ("imperium_" + file.substr(0, slash)) /
                              (file.substr(slash + 1) + ".json"));
    }
    return read_json_file(repo_root() / "data/rules" / kSM / (file + ".json"));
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

// A name with its runs of spaces made one (the survey's rows read "Raise the  Banner" as "Raise the Banner").
std::string spaced(const std::string& name) {
    std::string out;
    for (const char c : name) {
        if (c != ' ' || out.empty() || out.back() != ' ') out += c;
    }
    return out;
}

GameState at(GameState gs, Stage stage, Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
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
// By value: the tests read records parsed in place (a temporary).
template <class T>
T step(const RecordEffect& e, std::size_t i) {
    return std::get<T>(e.steps.at(i));
}
template <class T>
T block(const RecordEffect& e, std::size_t i = 0) {
    return std::get<T>(e.blocks.at(i));
}
// By value: the tests read records loaded in place (a temporary).
Json first_block(const Json& record, std::size_t effect = 0) { return record.at("effects").at(effect).at("do").at(0); }

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// The rules a trigger of `kind` makes for `record` now, by effect.
std::set<std::uint32_t> triggered_effects(const GameState& gs, RecordTrigger kind, std::uint32_t record,
                                         std::optional<UnitId> unit = std::nullopt) {
    detail::Trigger t;
    t.kind = kind;
    t.unit = unit;
    std::set<std::uint32_t> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.insert(r.effect);
    }
    return out;
}

// The 115 records of M178.
const std::vector<std::string>& m178_files() {
    static const std::vector<std::string> files{
        "assault_ramp", "combat_doctrines", "death_to_the_alien", "demi_company_commander", "finest_hour",
        "librarian_psyker_level_1", "librarius", "litany_of_hate", "psychic_hood", "raise_the_banner",
        "spiritual_leader", "strategic_acumen", "tactical_precision", "teleport_homer", "transhuman_strategist",
        "invulnerable_save_judiciar", "force_dome", "might_of_heroes", "shrouding", "soul_sight", "thunderous_force",
        "veil_of_time", "aerial_assault", "angels_wrath", "aqullon_optics", "ballistus_strike",
        "blackstar_cluster_launcher", "bladeguard", "blessing_of_the_omnissiah", "bolter_discipline", "brutalis_charge",
        "catechism_of_fire", "chameleoline_cloaks", "close_quarters_firepower", "command_squad",
        "damaged_1_10_wounds_remaining_thunderhawk", "damaged_1_5_wounds_remaining_corvus",
        "damaged_1_8_wounds_remaining_astraeus", "deeds_of_legend", "divinator_class_auspexes", "driven_from_cover",
        "duty_eternal", "evade_and_survive", "executioner_repulsor", "exhortation_of_rage", "fearsome_assault",
        "flexible_asset", "fortis_doctrines", "forward_assault_warsuit", "full_throttle_assault", "fury_of_the_first",
        "fury_of_the_machine_spirit", "hailstrike", "hammer_of_wrath", "hammerstrike", "haywire_mine",
        "honour_of_the_company", "indomitor_doctrines", "into_the_fray", "meteoric_descent", "narthecium",
        "never_shall_the_standard_fall", "omni_scramblers", "overlapping_detonations", "parabolic_jetleap",
        "spectrus_doctrines", "power_of_the_machine_spirit_land_raider", "priority_target_acquisition",
        "priority_target_identified", "purgation_run", "purgatus_quarry", "purgatus_quarry_deathwatch",
        "rapid_disembarkation", "reaping_tally", "refuse_to_yield", "rites_of_thermal_appeasement",
        "sentinel_protocols", "shattered_defences", "sternguard_focus", "strategic_acumen_watch_master",
        "strategic_knowledge", "tactical_instinct", "tactical_mainstay", "talonstrike_doctrines",
        "targeted_intercession", "targeter_optics", "techmarine", "teleport_homer_deathwatch", "tempormortis",
        "terminatus_assault_deathwatch", "terminatus_assault", "terror_troops", "thunderstrike", "total_obliteration",
        "transport_land_raider_crusader", "transport_land_raider", "transport_rhino", "transport_impulsor",
        "transport_repulsor", "transport_repulsor_executioner", "unstoppable_champion", "unstoppable_champion_artemis",
        "unstoppable_valour", "unyielding_in_the_face_of_the_foe", "vanguard_assault", "veiling_smoke",
        "vivispectral_analysis_targeting", "watch_master", "watch_master_deathwatch", "wrath_of_the_machine_spirit",
        "zealous_fortitude", "suppression_fire", "tactical_fluidity", "special_issue_optics_and_ammunition",
        "ultramarines/raise_the_banner_wardens"};
    return files;
}

}  // namespace

// ==== The survey: every M178 row with a catalogue key is applied ====

TEST(D195_Survey, EveryM178RowWithAKeyIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch43_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::set<std::string> catalogues;
    for (const Json& c : survey.at("catalogues")) catalogues.insert(c.get<std::string>());
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (catalogues.count(entry.at("catalogue").get<std::string>()) == 0) continue;
        for (const Json& r : entry.at("rules")) {
            status[r.at("hash").get<std::string>() + "|" + spaced(r.at("key").value("name", std::string()))].emplace_back(
                r.at("key").value("name", std::string()), r.at("status").get<std::string>());
        }
    }
    int rows = 0;
    int applied = 0;
    std::set<std::string> waiting;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M178") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find(row.at("hash").get<std::string>() + "|" + spaced(name));
        if (it == status.end()) {  // no catalogue key: a datasheet that doesn't load, or display-only wargear
            waiting.insert(name);
            continue;
        }
        for (const auto& [key, s] : it->second) {
            SCOPED_TRACE(key);
            // A Transport capacity is played by its datasheet's "transport" block (D-178 section 4.3: X3).
            EXPECT_EQ(s, name == "Transport" ? "hand_written" : "record");
        }
        ++applied;
    }
    EXPECT_EQ(rows, 118);
    // M181d (D-203): Thunderhawk Cluster Bombs is keyed (a wargear option's ability) and applied by its record, and the
    // Drop Pod loads with its three records (its Transport sentence the inert "transport_listed").
    EXPECT_EQ(applied, 117);
    EXPECT_EQ(waiting, (std::set<std::string>{"Aggressive Reconnaissance"}));
}

TEST(D195_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m178_files().size(), 115u);
    for (const std::string& file : m178_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

TEST(D195_Survey, EveryKeyHasOneRecord) {
    std::set<std::pair<std::string, std::string>> keys;
    for (const std::string& file : m178_files()) {
        const Json j = record_json(file);
        const Json& s = j.at("source");
        std::vector<std::string> ids;
        if (s.contains("datasheets")) ids = s.at("datasheets").get<std::vector<std::string>>();
        if (s.contains("datasheet")) ids.push_back(s.at("datasheet").get<std::string>());
        if (ids.empty()) ids.push_back("");  // an army rule: by its name
        for (const std::string& id : ids) {
            EXPECT_TRUE(keys.insert({id, s.at("name").get<std::string>()}).second) << file << ": a key has one record";
        }
    }
}

// Each datasheet ability attaches to its datasheet's unit in a battle of a chapter that offers it, and each army rule
// to a unit whose datasheet links it.
TEST(D195_Survey, EveryRecordIsInPlayOnAUnitOfItsDatasheet) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch43_survey.json");
    std::vector<std::string> chapters;
    for (const Json& c : survey.at("catalogues")) {
        std::string id = c.get<std::string>();
        id = id.substr(id.find_last_of('/') + 1);
        chapters.push_back(id.substr(0, id.size() - 5));
    }
    // A datasheet's (catalogue, path) by BSData id, among the chapters' offers.
    const auto offer = [&](const std::string& id) -> std::optional<std::pair<std::string, std::string>> {
        for (const std::string& ch : chapters) {
            for (const CatalogueDatasheet& d : catalogue(ch).datasheets) {
                if (d.id == id && d.path && !d.error) return std::make_pair(ch, *d.path);
            }
        }
        return std::nullopt;
    };
    int checked = 0;
    for (const std::string& file : m178_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const Json& s = j.at("source");
        if (s.at("kind") != "datasheet_ability") continue;
        std::vector<std::string> ids;
        if (s.contains("datasheets")) ids = s.at("datasheets").get<std::vector<std::string>>();
        if (s.contains("datasheet")) ids.push_back(s.at("datasheet").get<std::string>());
        for (const std::string& id : ids) {
            SCOPED_TRACE(id);
            const auto o = offer(id);
            ASSERT_TRUE(o.has_value());
            SCOPED_TRACE(o->first + " " + o->second);
            Json u = default_json(o->second, 30.0f);
            const Json sheet = read_json_file(repo_root() / o->second);
            const auto kws = sheet.at("keywords").get<std::vector<std::string>>();
            const auto keyword = [&kws](const char* k) { return std::find(kws.begin(), kws.end(), k) != kws.end(); };
            if (keyword("Aircraft")) {  // 23.01
                u["reserves"] = true;
                u.erase("formation");
            }
            const GameState gs = battle(keyword("Dedicated Transport") ? carried(u) : std::vector<Json>{u}, {termagants()},
                                        o->first);
            std::optional<std::uint32_t> record;
            for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
                const RuleKey& k = gs.army_rules->records[i].key;
                const RuleRecord& rr = gs.army_rules->records[i];
                const bool for_id = k.id == id || std::find(rr.also_ids.begin(), rr.also_ids.end(), id) != rr.also_ids.end();
                if (for_id && k.name == s.at("name").get<std::string>()) record = i;
            }
            ASSERT_TRUE(record.has_value());
            EXPECT_TRUE(std::any_of(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                                    [&](const RecordAttachment& a) { return a.record == *record && a.unit; }));
            ++checked;
        }
    }
    EXPECT_GE(checked, 100);
}

// ==== The army rules ====

TEST(AR_CombatDoctrines, TheThreeDoctrinesAndTheCommandPhaseSelection) {
    const RuleRecord r = parsed("combat_doctrines");
    ASSERT_EQ(r.effects.size(), 4u);
    EXPECT_EQ(r.effects[0].doctrine, "assault");
    EXPECT_EQ(r.effects[1].doctrine, "devastator");
    EXPECT_EQ(r.effects[2].doctrine, "tactical");
    const RecordDoctrineStep& d = step<RecordDoctrineStep>(r.effects[3], 0);
    EXPECT_TRUE(d.select);
    EXPECT_EQ(d.filter.has_ability, "Combat Doctrines");  // "friendly ADEPTUS ASTARTES units with this ability"
    EXPECT_EQ(r.effects[3].lifetime, RuleLifetime::UntilYourNextCommandPhase);
    GameState gs = battle({sm_unit("Intercessor Squad")});
    Unit& i = unit_with(gs, Side::A, "Intercessor Sergeant");
    const Model& m = i.models.front();
    EXPECT_FALSE(record_eligible_after(gs, i, true, MoveType::Advance));
    in_force(gs, "Combat Doctrines", i.id, 0);  // assault: an Advance move doesn't prevent a charge
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(i.id), true, MoveType::Advance));
    gs.rule_effects.clear();
    in_force(gs, "Combat Doctrines", i.id, 1);  // devastator: ranged weapons have [ASSAULT]
    EXPECT_TRUE(grants<ability::Assault>(gs, *gs.find_unit(i.id), m, "Bolt Rifle"));
    gs.rule_effects.clear();
    in_force(gs, "Combat Doctrines", i.id, 2);  // tactical: shoot and charge after Falling Back
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(i.id), false, MoveType::FallBack));
    EXPECT_TRUE(record_eligible_after(gs, *gs.find_unit(i.id), true, MoveType::FallBack));
}

TEST(AR_AssaultRamp, UnitsCanAssaultDisembarkAfterANormalMove) {
    const RecordDisembark d = block<RecordDisembark>(parsed("assault_ramp").effects.front());
    EXPECT_EQ(d.mode, DisembarkMode::Assault);
    EXPECT_EQ(d.after, MoveType::Normal);
}

TEST(AR_DeathToTheAlien, HitRollsOfOneAndEveryHitAgainstXenosReRolled) {
    const RuleRecord r = parsed("death_to_the_alien");
    EXPECT_EQ(block<RecordReroll>(r.effects[0]).dice, RecordDice::Ones);
    EXPECT_TRUE(r.effects[1].optional);
    EXPECT_EQ(block<RecordReroll>(r.effects[1]).dice, RecordDice::Any);
    EXPECT_EQ(block<RecordReroll>(r.effects[1]).attacks.target.not_keywords,
              (std::vector<std::string>{"IMPERIUM", "CHAOS"}));
}

TEST(AR_DemiCompanyCommander, AfterAFriendlyCaptainsStrategicAcumenTheSameDoctrine) {
    const RecordEffect e = parsed("demi_company_commander").effects.front();
    ASSERT_TRUE(e.trigger);
    EXPECT_TRUE(step<RecordDoctrineStep>(e, 0).copy);
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
}

TEST(AR_FinestHour, OnceABattlePlusThreeAAndDevastatingWoundsInMelee) {
    const RecordEffect e = parsed("finest_hour").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(block<RecordModify>(e, 0).value, ModifiedValue::Attacks);
    EXPECT_TRUE(block<RecordGrant>(e, 1).weapon_ability.has_value());
}

TEST(AR_LibrarianPsykerLevel1AndLibrarius, ALibrarianIsAPsykerOfLevelOneWithItsLimit) {
    GameState gs = battle({sm_unit("Librarian")});
    const Unit& l = unit_with(gs, Side::A, "Librarian");
    const PsykerLevel p = psyker_level(gs, l);
    EXPECT_EQ(p.level, 1);
    EXPECT_TRUE(p.limited);
}

TEST(AR_LitanyOfHate, MeleeWeaponsHaveLance) {
    EXPECT_EQ(first_block(record_json("litany_of_hate")).at("grant").at("weapon_ability"), "Lance");
}

TEST(AR_PsychicHood, FeelNoPainFourPlusAgainstPsychicAttacks) {
    GameState gs = battle({sm_unit("Librarian")});
    const Unit& l = unit_with(gs, Side::A, "Librarian");
    EXPECT_EQ(unit_feel_no_pain(gs, l, WoundOrigin{false, true}), std::optional<int>(4));
    EXPECT_FALSE(unit_feel_no_pain(gs, l, WoundOrigin{}).has_value());
}

TEST(AR_RaiseTheBanner, AtTheEndOfYourMovementPhaseItsObjectiveIsSecured) {
    const RecordEffect e = parsed("raise_the_banner").effects.front();
    ASSERT_TRUE(e.trigger);
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(e.steps.at(0)));
    // The Wardens of Ultramar's own ability of the same text ("Raise the  Banner", BSData's spelling) is the same record.
    EXPECT_EQ(record_json("ultramarines/raise_the_banner_wardens").at("effects"), record_json("raise_the_banner").at("effects"));
}

TEST(AR_SpiritualLeader, OnceARoundABattleShockedUnitWithin6IsNoLonger) {
    const RecordEffect e = parsed("spiritual_leader").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
    EXPECT_TRUE(step<RecordSelect>(e, 0).units.battle_shocked.value_or(false));
    EXPECT_TRUE(std::holds_alternative<RecordEndBattleShock>(e.steps.at(1)));
}

TEST(AR_StrategicAcumen, InYourCommandPhaseOneDoctrineForThisUnit) {
    const RecordEffect e = parsed("strategic_acumen").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_FALSE(step<RecordDoctrineStep>(e, 0).select);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextCommandPhase);
    EXPECT_EQ(record_json("strategic_acumen_watch_master").at("effects"), record_json("strategic_acumen").at("effects"));
}

TEST(AR_TacticalPrecision, LethalHitsAgainstNonMonsterNonVehicleUnits) {
    GameState gs = battle({sm_unit("Lieutenant in Phobos Armour")}, {termagants(20), carnifex(40)});
    const Unit& l = unit_with(gs, Side::A, "Lieutenant in Phobos Armour");
    const Model& m = l.models.front();
    const auto lethal = [&](const std::string& target) {
        const AttackProfile p = attack_profile(gs, m, ranged_weapon(m), unit_with(gs, Side::B, target), kShooting);
        return std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                           [](const WeaponAbility& a) { return std::holds_alternative<ability::LethalHits>(a); });
    };
    EXPECT_TRUE(lethal("Termagants"));
    EXPECT_FALSE(lethal("Carnifex"));
}

TEST(AR_TeleportHomer, OnceABattleATokenAndRapidIngressForOneLessNearIt) {
    const RuleRecord r = parsed("teleport_homer");
    EXPECT_EQ(r.effects[0].limit, RuleLimit::OncePerBattle);
    const RecordPlaceMarker p = step<RecordPlaceMarker>(r.effects[0], 0);
    EXPECT_TRUE(p.anywhere);
    EXPECT_TRUE(p.own);
    EXPECT_EQ(r.effects[1].stratagem_cost, std::optional<int>(-1));
    EXPECT_EQ(parsed("teleport_homer_deathwatch").effects.size(), 3u);
}

TEST(AR_TransHumanStrategist, AsYourWarlordOneCPAtTheStartOfEachBattleRound) {
    const RecordEffect e = parsed("transhuman_strategist").effects.front();
    ASSERT_TRUE(e.trigger);
    ASSERT_TRUE(e.trigger->unit_if);
    EXPECT_EQ(e.trigger->unit_if->keywords, std::vector<std::string>{"WARLORD"});
    EXPECT_EQ(step<RecordCp>(e, 0).amount, 1);
}

// ==== The datasheet abilities ====

TEST(AR_InvulnerableSaveJudiciar, AFourPlusInvulnerableSaveAgainstMeleeAttacksOnly) {
    GameState gs = battle({sm_unit("Judiciar")});
    const Unit& j = unit_with(gs, Side::A, "Judiciar");
    EXPECT_EQ(model_invuln_save(gs, j, j.models.front(), WeaponKind::Melee).number(), std::optional<int>(4));
    EXPECT_FALSE(model_invuln_save(gs, j, j.models.front(), WeaponKind::Ranged).number().has_value());
}

TEST(AR_Tempormortis, TheJudiciarHasFightsFirst) {
    GameState gs = battle({sm_unit("Judiciar")});
    EXPECT_TRUE(is_fights_first_unit(gs, unit_with(gs, Side::A, "Judiciar")));
}

TEST(AR_PsychicAbilities, EachIsAnOptionalLevelOneUseWithItsPsychicRollFirst) {
    for (const std::string file : {"force_dome", "might_of_heroes", "shrouding", "soul_sight", "thunderous_force",
                                   "veil_of_time"}) {
        SCOPED_TRACE(file);
        const RecordEffect e = parsed(file).effects.front();
        EXPECT_EQ(e.psychic_level, 1);
        EXPECT_TRUE(e.optional);
        EXPECT_TRUE(std::holds_alternative<RecordPsychicRoll>(e.steps.at(0)));
        ASSERT_TRUE(e.trigger && e.trigger->unit_if);
        EXPECT_EQ(e.trigger->unit_if->battle_shocked, std::optional<bool>(false));  // "if this unit is not battle-shocked"
    }
    EXPECT_EQ(block<RecordModify>(parsed("force_dome").effects.front()).value, ModifiedValue::InvulnSave);
    EXPECT_EQ(block<RecordModify>(parsed("thunderous_force").effects.front()).value, ModifiedValue::Range);
    EXPECT_TRUE(std::holds_alternative<RecordNoCover>(parsed("soul_sight").effects.front().blocks.at(0)));
}

// F2: a triggered modifier of the attacks that target the rule's own unit.
TEST(AR_Shrouding, AttacksThatTargetTheLibrarianHaveMinusOneToHit) {
    GameState gs = battle({sm_unit("Librarian in Phobos Armour", 30)}, {termagants(30)});
    Unit& l = unit_with(gs, Side::A, "Librarian in Phobos Armour");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    const Model& tm = t.models.front();
    EXPECT_EQ(attack_profile(gs, tm, "Fleshborer", l, kShooting).hit_modifier, 0);
    in_force(gs, "[Psychic Abilities] - Shrouding (Psychic Level 1)", l.id);
    EXPECT_EQ(attack_profile(gs, tm, "Fleshborer", *gs.find_unit(l.id), kShooting).hit_modifier, -1);
}

TEST(D195_TriggeredAgainst, AnAgainstModifierOfTheRulesOwnUnitIsRead) {
    Json r = record_json("shrouding");
    EXPECT_EQ(record_refusal(r), "accepted");
    r["effects"][0]["who"] = "army";
    EXPECT_TRUE(has(record_refusal(r), "D-1")) << record_refusal(r);
}

// F6: a triggered roll change, the roller's decision.
TEST(AR_VeilOfTime, AnAdvanceRollIsSetToSix) {
    const RecordEffect e = parsed("veil_of_time").effects.front();
    const RecordSetRoll s = block<RecordSetRoll>(e);
    EXPECT_EQ(s.roll, RecordRoll::Advance);
    EXPECT_EQ(s.value, 6);
}

TEST(AR_AerialAssault, OnlyADeepStrikeUnitDisembarkingFromTheThunderhawkCanStillCharge) {
    GameState gs = battle({sm_unit("Thunderhawk Gunship", 30), sm_unit("Terminator Squad", 10),
                           sm_unit("Intercessor Squad", 50)});
    const Unit& th = unit_with(gs, Side::A, "Thunderhawk Gunship");
    const Unit& term = unit_with(gs, Side::A, "Terminator Sergeant");
    const Unit& inter = unit_with(gs, Side::A, "Intercessor Sergeant");
    EXPECT_TRUE(record_charges_after_rapid_disembark(gs, th, term));    // Deep Strike (24.09)
    EXPECT_FALSE(record_charges_after_rapid_disembark(gs, th, inter));  // no Deep Strike
}

// F1: "disembarking" goes with a charge's "rapid_disembark".
TEST(D195_Disembarking, TheFilterIsAChargeAfterARapidDisembarksOnly) {
    Json r = record_json("aerial_assault");
    r["effects"][0]["do"][0]["eligible"]["charge"] = Json::array({"advanced"});
    EXPECT_TRUE(has(record_refusal(r), "D-195")) << record_refusal(r);
}

TEST(AR_AngelsWrath, PlusOneToAdvanceAndChargeRolls) {
    GameState gs = battle({sm_unit("Captain with Jump Pack")});
    const Unit& c = unit_with(gs, Side::A, "Captain with Jump Pack");
    EXPECT_EQ(record_charge_bonus(gs, c, {}, false), 1);
    EXPECT_EQ(block<RecordModify>(parsed("angels_wrath").effects.front(), 0).value, ModifiedValue::AdvanceRoll);
}

TEST(AR_AqullonOptics, OneHitWoundAndDamageRollReRolledAgainstMonstersAndVehicles) {
    // The review (D-195): one of each a phase, each its own once-per limit.
    const RuleRecord r = parsed("aqullon_optics");
    ASSERT_EQ(r.effects.size(), 3u);
    const std::vector<RecordRoll> rolls{RecordRoll::Hit, RecordRoll::Wound, RecordRoll::Damage};
    for (std::size_t i = 0; i < 3; ++i) {
        const RecordEffect& e = r.effects[i];
        EXPECT_TRUE(e.optional);
        EXPECT_EQ(e.limit, RuleLimit::OncePerPhase);
        ASSERT_EQ(e.blocks.size(), 1u);
        EXPECT_EQ(block<RecordReroll>(e).roll, rolls[i]);
        EXPECT_EQ(block<RecordReroll>(e).dice, RecordDice::One);
    }
}

TEST(AR_BallistusStrike, SustainedHitsAgainstTargetsWithin24) {
    GameState gs = battle({sm_unit("Ballistus Dreadnought", 30)}, {termagants(30)});
    const Unit& b = unit_with(gs, Side::A, "Ballistus Dreadnought");
    const Model& m = b.models.front();
    const AttackProfile p = attack_profile(gs, m, ranged_weapon(m), unit_with(gs, Side::B, "Termagants"), kShooting);
    EXPECT_TRUE(std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                            [](const WeaponAbility& a) { return std::holds_alternative<ability::SustainedHits>(a); }));
}

TEST(AR_BlackstarClusterLauncher, AfterANormalMoveSixDiceAgainstAUnitMovedOver) {
    const RecordEffect e = parsed("blackstar_cluster_launcher").effects.front();
    EXPECT_TRUE(step<RecordSelect>(e, 0).units.moved_over);
    EXPECT_EQ(step<RecordPool>(e, 1).dice, 6);
    EXPECT_EQ(step<RecordPool>(e, 1).on, 4);
}

TEST(AR_Bladeguard, OnceATurnPlusOneToHitInMeleeOrMinusOneToBeHit) {
    const RecordEffect e = parsed("bladeguard").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    EXPECT_EQ(step<RecordChoose>(e, 0).options, 2u);
    // The second option's modifier is against the unit (F2).
    const Json opts = first_block(record_json("bladeguard")).at("choose").at("options");
    EXPECT_EQ(opts.at(1).at(0).at("modify").at("attacks").at("against"), true);
}

// F3: a selection's Ignore Modifiers.
TEST(AR_BlessingOfTheOmnissiah, AVehicleWithin3IsHealedAndIgnoresHitAndWoundModifiers) {
    const RecordEffect e = parsed("blessing_of_the_omnissiah").effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_EQ(step<RecordHeal>(e, 1).amount, parse_dice_expr("D3"));
    const RecordIgnoreModifiers ig = block<RecordIgnoreModifiers>(e);
    EXPECT_EQ(ig.values, (std::vector<ModifiedValue>{ModifiedValue::HitRoll, ModifiedValue::WoundRoll}));
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextMovementPhase);
    // The review of PR 166 (D-195): "at the start or end of this unit's move": two moments, one use a phase.
    const RuleRecord r = parsed("blessing_of_the_omnissiah");
    ASSERT_EQ(r.effects.size(), 2u);
    ASSERT_TRUE(r.effects[0].trigger && r.effects[1].trigger);
    EXPECT_EQ(r.effects[0].trigger->on, std::vector<RecordTrigger>{RecordTrigger::SelectedToMove});
    EXPECT_EQ(r.effects[1].trigger->on, std::vector<RecordTrigger>{RecordTrigger::EndsMove});
    EXPECT_EQ(r.effects[0].limit, RuleLimit::OncePerPhase);
    EXPECT_EQ(r.effects[1].limit_as, std::optional<std::uint32_t>(0));
}

TEST(D195_SelectedIgnoreModifiers, OnlyASelectionsOwnIgnoreModifiersIsTriggered) {
    Json r = record_json("blessing_of_the_omnissiah");
    EXPECT_EQ(record_refusal(r), "accepted");
    r["effects"][0]["do"][2]["ignore_modifiers"]["attacks"] = Json{{"against", true}};
    EXPECT_NE(record_refusal(r), "accepted");
}

TEST(AR_BolterDiscipline, PlusOneToHitWithinAnObjectivesRangeOrAtATargetThere) {
    const RuleRecord r = parsed("bolter_discipline");
    ASSERT_EQ(r.effects.size(), 2u);
    for (const RecordEffect& e : r.effects) {
        ASSERT_TRUE(e.trigger);
        EXPECT_EQ(e.lifetime, RuleLifetime::Phase);
        EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::HitRoll);
    }
    EXPECT_EQ(block<RecordModify>(r.effects[1]).attacks.target_within_objective, std::optional<bool>(true));
}

TEST(AR_BrutalisCharge, CrushingImpactForOneLessAndEvenIfAnotherUnitUsedIt) {
    const RecordEffect e = parsed("brutalis_charge").effects.front();
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(-1));
    EXPECT_TRUE(e.cost_regardless);
    // The review (D-195): once per phase, per unit, and not counted against 15.01's once per phase.
    EXPECT_EQ(e.limit, RuleLimit::OncePerPhase);
    EXPECT_TRUE(e.limit_unit);
    EXPECT_TRUE(e.cost_uncounted);
}

TEST(AR_CatechismOfFire, AVisibleEnemyUnitTargetedWithDevastatingWounds) {
    const RecordEffect e = parsed("catechism_of_fire").effects.front();
    EXPECT_EQ(step<RecordSelect>(e, 0).as, "catechism_of_fire");
    EXPECT_EQ(block<RecordGrant>(e).attacks.target.selected, "catechism_of_fire");
}

TEST(AR_ChameleolineCloaks, MinusThreeToDetectionRange) {
    GameState gs = battle({sm_unit("Eliminator Squad")});
    const Unit& e = unit_with(gs, Side::A, "Eliminator Sergeant");
    EXPECT_EQ(record_shift(gs, e, e.models.front(), ModifiedValue::DetectionRange, "Chameleoline Cloaks"), -3);
}

TEST(AR_SpecialIssueOpticsAndAmmunition, IgnoresCoverOrAnEnemysDetectionRangeOneOrTheOther) {
    const RuleRecord r = parsed("special_issue_optics_and_ammunition");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(r.effects[1].limit_as, std::optional<std::uint32_t>(0));
    EXPECT_EQ(r.effects[0].lifetime, RuleLifetime::UntilHasShot);
    GameState gs = at(battle({sm_unit("Eliminator Squad")}), Stage::Shoot, Side::A);
    const Unit& e = unit_with(gs, Side::A, "Eliminator Sergeant");
    const std::uint32_t record = record_index(gs, "Special-issue Optics and Ammunition");
    EXPECT_EQ(triggered_effects(gs, RecordTrigger::SelectedToShoot, record, e.id), (std::set<std::uint32_t>{0, 1}));
    gs.rule_uses.push_back(RuleUse{record, 0, Side::A, e.id, RuleLimit::OncePerPhase});
    EXPECT_TRUE(triggered_effects(gs, RecordTrigger::SelectedToShoot, record, e.id).empty());
}

TEST(AR_CloseQuartersFirepower, PlusOneSWithin9) {
    EXPECT_EQ(first_block(record_json("close_quarters_firepower")).at("modify").at("attacks").at("target").at("within_in"), 9);
}

TEST(AR_CommandSquad, MinusOneToWoundAgainstThisUnit) {
    GameState gs = battle({sm_unit("Company Heroes", 30)}, {termagants(30)});
    Unit& h = *std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.side == Side::A; });
    const Model& tm = unit_with(gs, Side::B, "Termagants").models.front();
    EXPECT_EQ(attack_profile(gs, tm, "Fleshborer", h, kShooting).wound_modifier, -1);
}

TEST(AR_Damaged, ThunderhawkCorvusAndAstraeusHaveMinusOneToHitWhenDamaged) {
    EXPECT_EQ(parsed("damaged_1_10_wounds_remaining_thunderhawk").effects.front().wounds_to, 10);
    EXPECT_EQ(parsed("damaged_1_5_wounds_remaining_corvus").effects.front().wounds_to, 5);
    GameState gs = battle({sm_unit("Astraeus", 30)});
    Unit& a = unit_with(gs, Side::A, "Astraeus");
    EXPECT_EQ(record_shift(gs, a, a.models.front(), ModifiedValue::ObjectiveControl,
                           "Damaged: 1-8 wounds remaining"),
              0);
    a.models.front().wounds_remaining = 8;
    EXPECT_EQ(record_shift(gs, *gs.find_unit(a.id), gs.find_unit(a.id)->models.front(), ModifiedValue::ObjectiveControl,
                           "Damaged: 1-8 wounds remaining"),
              -4);
}

TEST(AR_DeedsOfLegend, PlusOneAInMeleeOnAnObjective) {
    const RecordEffect e = parsed("deeds_of_legend").effects.front();
    ASSERT_TRUE(e.while_unit);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::Attacks);
}

TEST(AR_DivinatorClassAuspexes, AScannedUnitsHitRollsOfOneAreReRolled) {
    const RuleRecord r = parsed("divinator_class_auspexes");
    EXPECT_EQ(step<RecordSelect>(r.effects[0], 0).as, "scanned");
    EXPECT_EQ(r.effects[1].who, RecordWho::Army);
    EXPECT_EQ(block<RecordReroll>(r.effects[1]).attacks.target.selected, "scanned");
}

TEST(AR_DrivenFromCoverHailstrikeShatteredDefences, AUnitHitIsMarkedForFriendlyRangedAttacks) {
    for (const std::string file : {"driven_from_cover", "hailstrike", "shattered_defences"}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        EXPECT_TRUE(step<RecordSelect>(r.effects[0], 0).hit);
        EXPECT_EQ(r.effects[1].who, RecordWho::Army);
        EXPECT_EQ(r.effects[1].lifetime, RuleLifetime::Phase);
    }
}

TEST(AR_DutyEternalAndNeverShallTheStandardFall, MinusOneToWoundForStrongerAttacks) {
    EXPECT_TRUE(block<RecordModify>(parsed("duty_eternal").effects.front()).attacks.s_greater_than_t);
    const RecordEffect n = parsed("never_shall_the_standard_fall").effects.front();
    EXPECT_TRUE(block<RecordModify>(n).attacks.s_greater_than_t);
    EXPECT_TRUE(n.while_unit.has_value());
}

TEST(AR_EvadeAndSurvive, AnEnemyMoveEndingWithin8LetsTheUnitMoveD3Plus3) {
    const RecordEffect e = parsed("evade_and_survive").effects.front();
    EXPECT_EQ(step<RecordMoveStep>(e, 0).up_to, parse_dice_expr("D3+3"));
    EXPECT_EQ(e.limit, RuleLimit::OncePerPhase);
}

TEST(AR_Executioner, PlusOneToHitAgainstUnitsNotBelowHalfStrength) {
    EXPECT_EQ(block<RecordModify>(parsed("executioner_repulsor").effects.front()).value, ModifiedValue::HitRoll);
}

TEST(AR_ExhortationOfRage, BelowHalfStrengthMeleeWoundRollsReRolled) {
    const RecordEffect e = parsed("exhortation_of_rage").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(block<RecordReroll>(e).roll, RecordRoll::Wound);
}

TEST(AR_FearsomeAssault, EngagedEnemyUnitsTestAtTheStartOfTheFightPhase) {
    const RecordEffect e = parsed("fearsome_assault").effects.front();
    ASSERT_TRUE(e.trigger);
    // The review (D-195): one roll for each enemy unit, however many units with the ability it is engaged with.
    EXPECT_TRUE(e.trigger->one_or_more);
    EXPECT_TRUE(std::holds_alternative<RecordTest>(e.steps.at(0)));
    const Json units = record_json("fearsome_assault").at("effects")[0].at("do")[0].at("test").at("units");
    EXPECT_EQ(units.at("near").at("units").at("has_ability"), "Fearsome Assault");
}

TEST(AR_FlexibleAssetAndTacticalMainstay, ActionsAfterMovingEngagedOrBattleShocked) {
    const RecordEligible f = block<RecordEligible>(parsed("flexible_asset").effects.front());
    EXPECT_TRUE(f.action_after_advance && f.action_after_fall_back);
    const RecordEligible t = block<RecordEligible>(parsed("tactical_mainstay").effects.front());
    EXPECT_TRUE(t.action_engaged && t.action_battle_shocked && t.shoot_after_action);
}

TEST(AR_FortisDoctrines, PlusOneToHitBelowStartingAndToWoundAtHalf) {
    const RecordEffect e = parsed("fortis_doctrines").effects.front();
    EXPECT_EQ(block<RecordModify>(e, 0).value, ModifiedValue::HitRoll);
    EXPECT_EQ(block<RecordModify>(e, 1).value, ModifiedValue::WoundRoll);
}

TEST(AR_QuarryRules, AnEnemyUnitMarkedAtTheStartAndAgainWhenDestroyed) {
    for (const std::string file : {"forward_assault_warsuit", "purgatus_quarry", "purgatus_quarry_deathwatch"}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        ASSERT_EQ(r.effects.size(), 3u);
        EXPECT_EQ(r.effects[0].lifetime, RuleLifetime::Battle);
        EXPECT_EQ(block<RecordReroll>(r.effects[2]).roll, RecordRoll::Wound);
    }
}

TEST(AR_FullThrottleAssault, AfterAChargeThunderHammersHitAndOtherWeaponsWound) {
    GameState gs = battle({sm_unit("Outrider Squad", 30)}, {termagants(30)});
    Unit& o = unit_with(gs, Side::A, "Outrider Sergeant");
    const Model& m = o.models.front();
    EXPECT_FALSE(grants<ability::SustainedHits>(gs, o, m, "Chainsword"));
    o.turn_flags.made_charge_move = true;
    const AttackProfile p =
        attack_profile(gs, gs.find_unit(o.id)->models.front(), "Chainsword", unit_with(gs, Side::B, "Termagants"), kFighting);
    EXPECT_TRUE(std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                            [](const WeaponAbility& a) { return std::holds_alternative<ability::SustainedHits>(a); }));
}

TEST(AR_FuryOfTheFirst, PlusOneAPWithin9) {
    EXPECT_EQ(first_block(record_json("fury_of_the_first")).at("modify").at("attacks").at("target").at("within_in"), 9);
}

TEST(AR_MachineSpiritRules, LethalHitsDevastatingWoundsAndReRollsOfTheLandRaiders) {
    EXPECT_EQ(first_block(record_json("fury_of_the_machine_spirit")).at("grant").at("weapon_ability"), "Lethal Hits");
    EXPECT_EQ(first_block(record_json("wrath_of_the_machine_spirit")).at("grant").at("weapon_ability"),
              "Devastating Wounds");
    // The review of PR 166 (D-195): one hit roll and one wound roll a phase, each its own once-per limit.
    const RuleRecord p = parsed("power_of_the_machine_spirit_land_raider");
    ASSERT_EQ(p.effects.size(), 2u);
    const std::vector<RecordRoll> rolls{RecordRoll::Hit, RecordRoll::Wound};
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_TRUE(p.effects[i].optional);
        EXPECT_EQ(p.effects[i].limit, RuleLimit::OncePerPhase);
        EXPECT_EQ(block<RecordReroll>(p.effects[i]).roll, rolls[i]);
    }
}

TEST(AR_HammerOfWrath, AfterAChargeAD6PerModelOnAnEngagedEnemyUnit) {
    const RecordEffect e = parsed("hammer_of_wrath").effects.front();
    EXPECT_EQ(step<RecordPool>(e, 1).per, RecordPoolPer::ModelEngaged);
}

TEST(AR_Hammerstrike, SustainedHitsAgainstUnitsInTerrain) {
    EXPECT_EQ(first_block(record_json("hammerstrike")).at("grant").at("attacks").at("target").at("terrain_area"), true);
}

// F4: two effects of one once-per-battle limit.
TEST(AR_HaywireMine, OnceABattleD3MortalWoundsOr2D3OnAVehicle) {
    const RuleRecord r = parsed("haywire_mine");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(r.effects[1].limit_as, std::optional<std::uint32_t>(0));
    GameState gs = at(battle({sm_unit("Incursor Squad")}), Stage::StartOfShootingPhase, Side::A);
    const Unit& i = unit_with(gs, Side::A, "Incursor Sergeant");
    const std::uint32_t record = record_index(gs, "Haywire Mine");
    EXPECT_EQ(triggered_effects(gs, RecordTrigger::StartOfPhase, record), (std::set<std::uint32_t>{0, 1}));
    gs.rule_uses.push_back(RuleUse{record, 0, Side::A, i.id, RuleLimit::OncePerBattle});
    EXPECT_TRUE(triggered_effects(gs, RecordTrigger::StartOfPhase, record).empty());  // either use spends both
}

TEST(D195_SharedLimit, LimitAsNamesAnEarlierEffectWithTheSameLimit) {
    Json r = record_json("haywire_mine");
    EXPECT_EQ(record_refusal(r), "accepted");
    Json later = r;
    later["effects"][1]["limit_as"] = 2;
    EXPECT_TRUE(has(record_refusal(later), "D-195")) << record_refusal(later);
    Json other = r;
    other["effects"][1]["limit"] = "once_per_turn";
    EXPECT_TRUE(has(record_refusal(other), "D-195")) << record_refusal(other);
    Json none = r;
    none["effects"][1].erase("limit");
    EXPECT_TRUE(has(record_refusal(none), "D-195")) << record_refusal(none);
    // Not a chain: an effect named by a "limit_as" has none itself (each use counts as the one effect's).
    Json chain = r;
    chain["effects"].push_back(r["effects"][1]);
    chain["effects"][2]["limit_as"] = 2;
    EXPECT_TRUE(has(record_refusal(chain), "D-195")) << record_refusal(chain);
}

TEST(AR_TacticalFluidity, OnceARoundAD6MoveAfterShootingOrA6FallBackAfterTheirFight) {
    const RuleRecord r = parsed("tactical_fluidity");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(r.effects[0].limit, RuleLimit::OncePerBattleRound);
    EXPECT_EQ(r.effects[1].limit_as, std::optional<std::uint32_t>(0));
    EXPECT_EQ(step<RecordMoveStep>(r.effects[0], 0).up_to, parse_dice_expr("D6"));
    EXPECT_TRUE(step<RecordMoveStep>(r.effects[1], 0).fall_back_if_engaged);
}

TEST(AR_HonourOfTheCompany, PlusOneOC) {
    GameState gs = battle({sm_unit("Ancient")});
    const Unit& a = unit_with(gs, Side::A, "Ancient");
    EXPECT_EQ(record_shift(gs, a, a.models.front(), ModifiedValue::ObjectiveControl, "Honour of the Company"), 1);
}

TEST(AR_IndomitorDoctrines, PlusOneSAtTheClosestAndInMeleeAfterACharge) {
    const RuleRecord r = parsed("indomitor_doctrines");
    EXPECT_TRUE(block<RecordModify>(r.effects[0]).attacks.closest);
    EXPECT_TRUE(r.effects[1].while_unit.has_value());
}

TEST(AR_ChargedTurnRules, IntoTheFrayTargetedInterceptionVanguardAssaultAfterACharge) {
    for (const std::string file : {"into_the_fray", "targeted_intercession", "vanguard_assault", "terminatus_assault"}) {
        SCOPED_TRACE(file);
        const RecordEffect e = parsed(file).effects.front();
        ASSERT_TRUE(e.while_unit);
        EXPECT_EQ(e.while_unit->this_turn, std::vector<RecordEvent>{RecordEvent::Charged});
    }
}

TEST(AR_MeteoricDescent, PlusOneToHitInATurnItArrived) {
    EXPECT_EQ(parsed("meteoric_descent").effects.front().while_unit->this_turn, std::vector<RecordEvent>{RecordEvent::Arrived});
}

TEST(AR_Narthecium, AtYourCommandPhaseD3Plus1Healed) {
    EXPECT_EQ(step<RecordHeal>(parsed("narthecium").effects.front(), 0).amount, parse_dice_expr("D3+1"));
}

TEST(AR_OmniScramblers, AnEnemyWithin18HasPlusThreeDetectionRange) {
    const RecordEffect e = parsed("omni_scramblers").effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::DetectionRange);
}

TEST(AR_OverlappingDetonations, HeavyBoltersAtTheSelectedUnitHaveBlast) {
    const RecordEffect e = parsed("overlapping_detonations").effects.front();
    EXPECT_EQ(block<RecordGrant>(e).attacks.weapons, std::vector<std::string>{"Heavy bolter"});
}

TEST(AR_ParabolicJetleapAndSpectrusDoctrines, AnUnengagedUnitGoesIntoReservesAfterTheirFight) {
    for (const std::string file : {"parabolic_jetleap", "spectrus_doctrines"}) {
        SCOPED_TRACE(file);
        const RecordEffect e = parsed(file).effects.front();
        EXPECT_TRUE(e.trigger->unengaged);
        EXPECT_TRUE(std::holds_alternative<RecordToReserves>(e.steps.at(0)));
    }
}

TEST(AR_PriorityTargetAcquisition, PlusOneSWithin12) {
    EXPECT_EQ(first_block(record_json("priority_target_acquisition")).at("modify").at("attacks").at("target").at("within_in"),
              12);
}

TEST(AR_PriorityTargetIdentified, OnceABattleAFeatureSelectedForPlusThreeDetection) {
    const RecordEffect e = parsed("priority_target_identified").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(std::holds_alternative<RecordSelectFeature>(e.steps.at(0)));
}

TEST(AR_PurgationRun, AD6MoveAfterShootingThenNoCharge) {
    const RuleRecord r = parsed("purgation_run");
    EXPECT_EQ(step<RecordMoveStep>(r.effects[0], 0).up_to, parse_dice_expr("D6"));
    EXPECT_TRUE(std::holds_alternative<RecordIneligible>(r.effects[1].blocks.at(0)));
}

TEST(AR_RapidDisembarkation, ShockDisembarkAfterAnAdvance) {
    const RecordDisembark d = block<RecordDisembark>(parsed("rapid_disembarkation").effects.front());
    EXPECT_EQ(d.mode, DisembarkMode::Shock);
    EXPECT_EQ(d.after, MoveType::Advance);
}

TEST(AR_ReapingTally, PlusOneAPAgainstNonMonsterNonVehicleUnits) {
    EXPECT_EQ(block<RecordModify>(parsed("reaping_tally").effects.front()).value, ModifiedValue::ArmourPenetration);
}

TEST(AR_RefuseToYield, MinusOneDamageToAttacksAllocatedToThisModel) {
    const RecordEffect e = parsed("refuse_to_yield").effects.front();
    EXPECT_EQ(e.who, RecordWho::Models);
    EXPECT_TRUE(block<RecordModify>(e).attacks.against);
}

TEST(AR_RitesOfThermalAppeasement, PlusOneToHazardRollsOfThePlasmaWeapons) {
    EXPECT_EQ(block<RecordModify>(parsed("rites_of_thermal_appeasement").effects.front()).value, ModifiedValue::HazardRoll);
}

// F5: a cost change that only waives once per phase.
TEST(AR_SentinelProtocols, FireOverwatchEvenIfUsedThisPhaseAndHitsOnFourPlus) {
    const RuleRecord r = parsed("sentinel_protocols");
    EXPECT_TRUE(r.effects[0].cost_regardless);
    EXPECT_EQ(r.effects[0].stratagem_cost, std::optional<int>(0));
    EXPECT_TRUE(r.effects[0].limit_unit);
    EXPECT_TRUE(r.effects[0].cost_uncounted);
    EXPECT_EQ(block<RecordOverwatch>(r.effects[1]).hits_on, 4);
}

// The review of PR 166 (D-195): "If you do": the 4+ only once the unit has used the rule this phase, which a use of the
// change through Fire Overwatch records on its target.
TEST(AR_SentinelProtocols, SnapShotsHitOnFourPlusOnlyWhenTheRuleWasUsed) {
    GameState gs = at(battle({sm_unit("Firestrike Servo-Turrets", 20)}, {termagants(20)}), Stage::EndOfMovementPhase,
                      Side::B);
    UnitId turrets{0};
    UnitId gants{0};
    for (const Unit& u : gs.units) (u.side == Side::A ? turrets : gants) = u.id;
    AttackContext snap{AttackType::Shooting};
    snap.snap_shooting = true;
    const auto hits_on = [&gs, turrets, gants, &snap] {
        const Model& m = gs.find_unit(turrets)->models.front();
        return attack_profile(gs, m, ranged_weapon(m), *gs.find_unit(gants), snap).snap_hits_on;
    };
    EXPECT_EQ(hits_on(), std::nullopt);  // declined: 15.09's 6+
    const std::vector<RuleBlockRef> d = stratagem_discounts(gs, Side::A, 1, {turrets}, Stratagem::FireOverwatch);
    ASSERT_EQ(d.size(), 1u);
    gs.flow.window = StratagemWindow{WindowTiming::EndOfPhase, std::nullopt, std::nullopt, 0, {Side::A}, {}, {}};
    action::UseStratagem with;
    with.stratagem = Stratagem::FireOverwatch;
    with.unit = turrets;
    with.discount = d[0];
    ScriptedDice dice{std::vector<int>{}};
    detail::Events events;
    detail::apply_details(gs, Side::A, with, dice, events);
    const Unit& t = *gs.find_unit(turrets);
    EXPECT_NE(std::find(t.phase_flags.rules_used.begin(), t.phase_flags.rules_used.end(), "Sentinel Protocols"),
              t.phase_flags.rules_used.end());
    EXPECT_EQ(hits_on(), std::optional<int>(4));
    EXPECT_TRUE(gs.stratagems[0].used_this_phase.empty());  // "uncounted"
}

TEST(D195_Regardless, RegardlessAloneIsACostChangeAndFreeStillNeedsNoCost) {
    Json r = record_json("sentinel_protocols");
    EXPECT_EQ(record_refusal(r), "accepted");
    r["effects"][0]["do"][0]["cp"].erase("regardless");
    EXPECT_NE(record_refusal(r), "accepted");  // nothing left to change
}

TEST(AR_SternguardFocus, RangedHitRollsOfOneReRolled) {
    EXPECT_EQ(block<RecordReroll>(parsed("sternguard_focus").effects.front()).dice, RecordDice::Ones);
}

TEST(AR_StrategicKnowledge, AssaultAndEligibleAfterAdvancingOrFallingBack) {
    const RecordEligible e = block<RecordEligible>(parsed("strategic_knowledge").effects.front(), 1);
    EXPECT_TRUE(e.charge_after_advance && e.charge_after_fall_back && e.shoot_after_fall_back);
}

TEST(AR_TacticalInstinct, SustainedHitsOne) {
    EXPECT_EQ(first_block(record_json("tactical_instinct")).at("grant").at("weapon_ability"), "Sustained Hits 1");
}

TEST(AR_TalonstrikeDoctrines, InATurnItWasSetUpPlusOneAPAndLance) {
    EXPECT_EQ(parsed("talonstrike_doctrines").effects.front().while_unit->this_turn, std::vector<RecordEvent>{RecordEvent::SetUp});
}

TEST(AR_TargeterOptics, IgnoresCoverAtVisibleTargets) {
    // The review (D-195, F7): a target visible to the attacking model.
    const RecordGrant g = block<RecordGrant>(parsed("targeter_optics").effects.front());
    EXPECT_TRUE(g.attacks.target_visible);
    EXPECT_TRUE(g.attacks.target == RecordUnitFilter{});
}

TEST(AR_Techmarine, LoneOperativeWithin3OfAFriendlyVehicle) {
    GameState gs = battle({sm_unit("Techmarine", 20), sm_unit("Redemptor Dreadnought", 40)});
    Unit& t = unit_with(gs, Side::A, "Techmarine");
    Unit& r = unit_with(gs, Side::A, "Redemptor Dreadnought");
    row_at(t, 10, 10);
    row_at(r, 40, 10);
    EXPECT_FALSE(lone_operative_mm(gs, *gs.find_unit(t.id)).has_value());
    row_at(r, 14, 10);
    EXPECT_TRUE(lone_operative_mm(gs, *gs.find_unit(t.id)).has_value());
}

TEST(AR_TerminatusAssaultDeathwatch, ChargeReRollAndEngagedUnitsTestAfterTheCharge) {
    const RuleRecord r = parsed("terminatus_assault_deathwatch");
    EXPECT_EQ(block<RecordReroll>(r.effects[0]).roll, RecordRoll::Charge);
    EXPECT_TRUE(std::holds_alternative<RecordTest>(r.effects[1].steps.at(0)));
}

TEST(AR_TerrorTroops, EnemyModelsWithin3HaveMinusOneOC) {
    GameState gs = battle({sm_unit("Reiver Squad", 30)}, {termagants(30)});
    Unit& rv = unit_with(gs, Side::A, "Reiver Sergeant");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(rv, 30, 10);
    row_at(t, 30, 40);
    EXPECT_EQ(record_shift(gs, t, t.models.front(), ModifiedValue::ObjectiveControl, "Terror Troops (Aura)"), 0);
    row_at(t, 30, 10.0f + 3.0f);
    EXPECT_EQ(record_shift(gs, *gs.find_unit(t.id), gs.find_unit(t.id)->models.front(), ModifiedValue::ObjectiveControl,
                           "Terror Troops (Aura)"),
              -1);
}

TEST(AR_Thunderstrike, PlusOneToWoundAgainstMonstersAndVehicles) {
    EXPECT_EQ(block<RecordModify>(parsed("thunderstrike").effects.front()).value, ModifiedValue::WoundRoll);
}

TEST(AR_TotalObliteration, OneDamageRollReRolled) {
    EXPECT_EQ(block<RecordReroll>(parsed("total_obliteration").effects.front()).roll, RecordRoll::Damage);
}

TEST(AR_Transport, TheCapacityIsTheDatasheetsTransportBlock) {
    for (const std::string file : {"transport_land_raider_crusader", "transport_land_raider", "transport_rhino",
                                   "transport_impulsor", "transport_repulsor", "transport_repulsor_executioner"}) {
        SCOPED_TRACE(file);
        const RecordHandWritten h = block<RecordHandWritten>(parsed(file).effects.front());
        EXPECT_EQ(h.name, kTransportListed);
        EXPECT_TRUE(inert_hand_written(h.name));
    }
    GameState gs = battle(carried(sm_unit("Rhino", 30)));
    const Unit& r = unit_with(gs, Side::A, "Rhino");
    ASSERT_TRUE(r.transport.has_value());
    EXPECT_EQ(r.transport->capacity, 12);
}

TEST(AR_UnstoppableChampion, OnceABattleArtemisIsSetBackUpOnATwoWithThreeWounds) {
    for (const std::string file : {"unstoppable_champion", "unstoppable_champion_artemis"}) {
        const RecordSetBackUp s = block<RecordSetBackUp>(parsed(file).effects.front());
        EXPECT_EQ(parsed(file).effects.front().limit, RuleLimit::OncePerBattle);  // the review (D-195)
        EXPECT_EQ(s.on, 2);
        EXPECT_EQ(s.wounds, 3);
    }
}

TEST(AR_UnstoppableValour, OneChargeRollDieReRolled) {
    EXPECT_EQ(block<RecordReroll>(parsed("unstoppable_valour").effects.front()).roll, RecordRoll::Charge);
}

TEST(AR_UnyieldingInTheFaceOfTheFoe, PlusOneToSavesWhileControllingAnObjective) {
    const RecordEffect e = parsed("unyielding_in_the_face_of_the_foe").effects.front();
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::Save);
    ASSERT_TRUE(e.while_unit);
}

TEST(AR_VeilingSmoke, SmokescreenForOneLessEvenIfUsedThisPhase) {
    const RecordEffect e = parsed("veiling_smoke").effects.front();
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(-1));
    EXPECT_TRUE(e.cost_regardless);
    EXPECT_TRUE(e.limit_unit);
    EXPECT_TRUE(e.cost_uncounted);
}

TEST(AR_VivispectralAnalysisTargeting, LethalHitsAgainstNonVehicleUnits) {
    EXPECT_EQ(first_block(record_json("vivispectral_analysis_targeting")).at("grant").at("weapon_ability"), "Lethal Hits");
}

TEST(AR_WatchMaster, HitAndWoundRollsOfOneReRolledAgainstCharacters) {
    EXPECT_EQ(record_json("watch_master").at("effects"), record_json("watch_master_deathwatch").at("effects"));
    EXPECT_EQ(parsed("watch_master").effects.front().blocks.size(), 2u);
}

TEST(AR_ZealousFortitude, FeelNoPainFourPlusAgainstMortalWounds) {
    GameState gs = battle({sm_unit("Chaplain in Terminator Armour")});
    const Unit& c = unit_with(gs, Side::A, "Chaplain in Terminator Armour");
    EXPECT_EQ(unit_feel_no_pain(gs, c, WoundOrigin{true, false}), std::optional<int>(4));
}

TEST(AR_SuppressionFire, AUnitHitByTheMacroAcceleratorHasMinusOneToHitUntilYourNextTurn) {
    const RecordEffect e = parsed("suppression_fire").effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextTurn);
    EXPECT_TRUE(e.while_on_battlefield);
    EXPECT_EQ(step<RecordSelect>(e, 0).weapons, std::vector<std::string>{"Twin macro-accelerator cannon"});
    GameState gs = battle({sm_unit("Astraeus", 30), sm_unit("Intercessor Squad", 50)}, {termagants(30)});
    const UnitId a = unit_with(gs, Side::A, "Astraeus").id;
    const UnitId i = unit_with(gs, Side::A, "Intercessor Sergeant").id;
    const UnitId t = unit_with(gs, Side::B, "Termagants").id;
    ActiveRuleEffect x;
    x.record = record_index(gs, "Suppression Fire");
    x.side = Side::A;
    x.unit = a;
    x.selected = {t};
    x.until = RuleLifetime::UntilYourNextTurn;
    gs.rule_effects.push_back(x);
    const auto hit = [&gs, t, i] {
        return attack_profile(gs, gs.find_unit(t)->models.front(), "Fleshborer", *gs.find_unit(i), kShooting).hit_modifier;
    };
    EXPECT_EQ(hit(), -1);  // suppressed: each of its attacks
    // "while this model is on the battlefield": the Astraeus gone, the suppression ends.
    gs.units.erase(std::remove_if(gs.units.begin(), gs.units.end(), [a](const Unit& u) { return u.id == a; }),
                   gs.units.end());
    EXPECT_EQ(hit(), 0);
}


// ==== The review's forms (D-195) ====

// F7: "ranged attacks that target a visible enemy unit" (Targeter Optics): the target visible to the attacking model.
TEST(D195_TargetVisible, IgnoresCoverOnlyAtATargetTheAttackingModelCanSee) {
    GameState gs = battle({sm_unit("Desolation Squad", 20)}, {termagants(20)});
    Unit& d = unit_with(gs, Side::A, "Desolation Sergeant");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(d, 10, 10);
    row_at(t, 10, 30);
    const auto ignores_cover = [&gs, &d, &t] {
        const Unit& u = *gs.find_unit(d.id);
        const Model& m = u.models.front();
        return record_denies_cover(gs, u, m, weapon_of(m, ranged_weapon(m)), *gs.find_unit(t.id));
    };
    ASSERT_TRUE(unit_visible_to_model(gs, d.models.front(), t));
    EXPECT_TRUE(ignores_cover());
    // A solid wall (13.11: 5" Dense) between them: no line of sight, no [IGNORES COVER].
    TerrainFeature wall;
    wall.name = "Wall";
    wall.category = TerrainCategory::Dense;
    wall.height_mm = inches_to_mm(5.0f);
    const float y0 = inches_to_mm(20.0f);
    wall.shape = polygon_shape({Position{inches_to_mm(-10.0f), y0, 0}, Position{inches_to_mm(80.0f), y0, 0},
                                Position{inches_to_mm(80.0f), y0 + inches_to_mm(0.5f), 0},
                                Position{inches_to_mm(-10.0f), y0 + inches_to_mm(0.5f), 0}});
    TerrainArea area;
    area.name = "Ruin";
    area.shape = wall.shape;
    area.features.push_back(wall);
    gs.terrain.push_back(area);
    ASSERT_FALSE(unit_visible_to_model(gs, gs.find_unit(d.id)->models.front(), *gs.find_unit(t.id)));
    EXPECT_FALSE(ignores_cover());
    // Refused: "visible" other than true.
    Json bad = record_json("targeter_optics");
    bad["effects"][0]["do"][0]["grant"]["attacks"]["target"]["visible"] = false;
    EXPECT_NE(record_refusal(bad), "accepted");
}

// F8: "(Once per phase, per unit)" on a cost change (Veiling Smoke): each unit's own use, counted by its target.
TEST(D195_PerUnitCostLimit, OneRhinosUseLeavesTheOthersChange) {
    // Each DEDICATED TRANSPORT with a unit embarked within it (18.01).
    std::vector<Json> units = carried(sm_unit("Rhino", 15));
    for (Json& u : carried(sm_unit("Rhino", 45))) {
        if (u.contains("embarked_in")) u["embarked_in"] = 2;
        units.push_back(u);
    }
    GameState gs = battle(units);
    std::vector<UnitId> rhinos;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.models.front().type_name == "Rhino") rhinos.push_back(u.id);
    }
    ASSERT_EQ(rhinos.size(), 2u);
    const std::uint32_t veiling = record_index(gs, "Veiling Smoke");
    const auto changed = [&gs](UnitId target) {
        return !stratagem_discounts(gs, Side::A, 1, {target}, Stratagem::Smokescreen).empty();
    };
    EXPECT_TRUE(changed(rhinos[0]));
    EXPECT_TRUE(changed(rhinos[1]));
    gs.rule_uses.push_back(RuleUse{veiling, 0, Side::A, rhinos[0], RuleLimit::OncePerPhase});
    EXPECT_FALSE(changed(rhinos[0]));  // that Rhino's use this phase
    EXPECT_TRUE(changed(rhinos[1]));   // the other's own
    // Refused: "limit_for": "unit" without a cost change of the unit's own uses.
    Json bad = record_json("veiling_smoke");
    bad["effects"][0]["when"]["units"] = Json{{"side", "friendly"}};
    EXPECT_NE(record_refusal(bad), "accepted");
    bad = record_json("aqullon_optics");
    bad["effects"][0]["limit_for"] = "unit";
    EXPECT_NE(record_refusal(bad), "accepted");
}

// D-200 (found by M181c's soak): with a Combat Doctrine active for a unit, a query reads the doctrine only as its own
// blocks pick it; Explosives' range (D-189) found none in the devastator doctrine and read past its blocks.
TEST(D200_Doctrines, AQueryReadsAnActiveDoctrineOnlyForItsOwnBlocks) {
    GameState gs = battle({sm_unit("Intercessor Squad")});
    const Unit& i = unit_with(gs, Side::A, "Intercessor Sergeant");
    in_force(gs, "Combat Doctrines", i.id, 1);  // devastator: ranged weapons have [ASSAULT], no Explosives block
    const Unit& u = *gs.find_unit(i.id);
    EXPECT_FALSE(record_explosives(gs, u).has_value());
    EXPECT_TRUE(grants<ability::Assault>(gs, u, u.models.front(), "Bolt Rifle"));
    EXPECT_FALSE(record_eligible_after(gs, u, true, MoveType::Advance));
}
