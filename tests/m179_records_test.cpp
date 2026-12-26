// M179 (D-196): the chapters' datasheet abilities of batch 4.3: 128 datasheet abilities, 5 army rules, 5 wargear
// abilities and a core ability the chapters' catalogues link (D-178's rows "M179"): 145 records in
// data/rules/imperium_<chapter>/ (the Chief Librarians' psychic abilities and the shared texts one record per
// datasheet), each tested as AR_<Rule>. One row has no catalogue key (Storm Shield: wargear whose 4+ invulnerable save
// the model's profile already has, display only). The record forms they needed (D-196): a surge move after the unit is
// hit (F1, Driven by Fury), an ends_move WHEN of an enemy unit that fell back from the rule's unit (F2, Exploit Their
// Cowardice), a destroyed unit measured from the rule's unit (F3, Storm of Vengeance), a failed test that makes its unit
// Remain Stationary (F4, Mephiston's Transfixing Gaze), a selection of units in Strategic Reserves with a set-up
// permission (F5, High King of Fenris), a datasheet's limit per army (F6, Chosen of the Emperor), army_problems'
// transport capacity read from the records (F7, Curse of the Wulfen and Faithful Cenobytes, D-189 section 2), an attack's
// target engaged with friendly units (F8, Judgement of the Omnissiah) and a fight on death in an aura (F9, Murder-maker).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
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
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::row_below;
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

const std::string kBT = "imperium_black_templars";
const std::string kBA = "imperium_blood_angels";
const std::string kDA = "imperium_dark_angels";
const std::string kIF = "imperium_imperial_fists";
const std::string kIH = "imperium_iron_hands";
const std::string kRG = "imperium_raven_guard";
const std::string kSal = "imperium_salamanders";
const std::string kSW = "imperium_space_wolves";
const std::string kUM = "imperium_ultramarines";
const std::string kWS = "imperium_white_scars";

const Faction& faction(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f;
}
const Catalogue& catalogue(const std::string& id) { return *faction(id).loaded.data; }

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

// The chapter's default unit of the datasheet named `name`.
Json unit_of(const std::string& name, const std::string& chapter, float x = 20.0f) {
    const CatalogueDatasheet* d = find_offered(catalogue(chapter), name);
    if (d == nullptr || !d->path) throw DataError("no datasheet " + name + " in " + chapter);
    return default_json(*d->path, x);
}

// The side's unit of that datasheet (its models' types vary with the default loadout).
Unit& unit_named(GameState& gs, Side side, const std::string& name) {
    for (Unit& u : gs.units) {
        if (u.side == side && u.name == name) return u;
    }
    throw std::logic_error("no unit " + name);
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

// A Strike Force roster of Gladius Task Force (of the chapter's catalogue) with a Chaplain (the Warlord) and the
// scenario's own units, so the inventory holds their datasheets' rules (D-147).
ArmyList list_with(const std::vector<Json>& units, const std::string& chapter) {
    const Catalogue& c = catalogue(chapter);
    const CatalogueDatasheet* d = find_offered(c, "Chaplain");
    if (d == nullptr || !d->path) throw DataError("no Chaplain in " + chapter);
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(*d->path), *d->path);
    if (!chaplain) throw DataError("no default Chaplain (" + *d->path + ")");
    ArmyList l{"M179", chapter, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{"Gladius Task Force"};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A the chapter's units (army rules on), side B the stock Tyranids.
Json battle_scenario(const std::vector<Json>& a, const std::vector<Json>& b, const std::string& chapter) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, list_with(a, chapter), tyranids_strike_force(), factions().all, factions().resolve);
    return scenario;
}
GameState battle(const std::vector<Json>& a, const std::string& chapter, const std::vector<Json>& b = {termagants()}) {
    return build(battle_scenario(a, b, chapter));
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

// A record of the milestone: "<chapter>/<file>" under data/rules/imperium_<chapter>/.
Json record_json(const std::string& file) {
    const std::size_t slash = file.find('/');
    return read_json_file(repo_root() / "data/rules" / ("imperium_" + file.substr(0, slash)) /
                          (file.substr(slash + 1) + ".json"));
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

// A survey row's name as the report's key spells it: one space where BSData has two, and the typographic apostrophe
// (U+2019, in "Calgar's Champion") as the survey's ASCII one.
std::string spaced(const std::string& name) {
    std::string out;
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (name.compare(i, 3, "\xE2\x80\x99") == 0) {
            out += '\'';
            i += 2;
            continue;
        }
        const char c = name[i];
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
              std::optional<std::uint32_t> option = std::nullopt, std::vector<UnitId> selected = {}) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = effect;
    x.side = Side::A;
    x.unit = unit;
    x.option = option;
    x.selected = std::move(selected);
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
T step(const RecordEffect& e, std::size_t i) {
    return std::get<T>(e.steps.at(i));
}
template <class T>
T block(const RecordEffect& e, std::size_t i = 0) {
    return std::get<T>(e.blocks.at(i));
}
Json first_block(const Json& record, std::size_t effect = 0) { return record.at("effects").at(effect).at("do").at(0); }

// Every die rolls `face`.
class Always final : public DiceSource {
public:
    explicit Always(int face) : face_(face) {}
    [[nodiscard]] int roll_d6() override { return face_; }

private:
    int face_;
};

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

template <class T>
bool has_attack_ability(const AttackProfile& p) {
    return std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<T>(a); });
}

// The model's first ranged (or melee) weapon.
std::string weapon_named(const Model& m, WeaponKind kind) {
    for (const Weapon& w : m.weapons) {
        if (w.kind == kind) return w.name;
    }
    throw std::logic_error("no weapon of that kind");
}

// The rules a trigger makes for `record` now, by effect.
std::set<std::uint32_t> triggered_effects(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::set<std::uint32_t> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.insert(r.effect);
    }
    return out;
}
detail::Trigger trigger_of(RecordTrigger kind, std::optional<UnitId> unit = std::nullopt) {
    detail::Trigger t;
    t.kind = kind;
    t.unit = unit;
    return t;
}

// The 145 records of M179.
const std::vector<std::string>& m179_files() {
    static const std::vector<std::string> files{
        "black_templars/aquilon_optics", "black_templars/armour_of_faith", "black_templars/chosen_of_the_emperor",
        "black_templars/condemnatory_annihilation", "black_templars/crusade_of_wrath", "black_templars/executioner",
        "black_templars/exploit_their_cowardice", "black_templars/faithful_cenobytes", "black_templars/high_marshal",
        "black_templars/inspirational_exemplar", "black_templars/martial_honour", "black_templars/pious_fervour",
        "black_templars/priority_target_acquisition", "black_templars/rapid_disembarkation", "black_templars/reaping_tally",
        "black_templars/remorseless_persecution", "black_templars/righteous_zeal", "black_templars/temple_relics",
        "black_templars/vehement_aggression", "black_templars/vengeful_exhortation", "black_templars/litanies_of_the_devout",
        "black_templars/sigismunds_heir",
        "blood_angels/black_rage", "blood_angels/an_honourable_death_in_combat", "blood_angels/angelic_visage",
        "blood_angels/aura_of_fervour", "blood_angels/blood_chalice", "blood_angels/death_mask_of_sanguinius",
        "blood_angels/driven_by_fury", "blood_angels/forlorn_hero", "blood_angels/fury_unbound",
        "blood_angels/guardian_of_the_lost", "blood_angels/heirs_of_azkaellon",
        "blood_angels/lord_regent_of_the_imperium_nihilus", "blood_angels/lost_to_fury", "blood_angels/mass_of_doom",
        "blood_angels/narthecium", "blood_angels/overcharged_engines", "blood_angels/redeemer_of_the_lost",
        "blood_angels/chief_librarian_mephiston", "blood_angels/savage_fury",
        "dark_angels/book_of_salvation", "dark_angels/braziers_of_judgement", "dark_angels/cut_off_their_escape",
        "dark_angels/dark_angels_bodyguard", "dark_angels/deathwing", "dark_angels/emnity_for_the_unworthy",
        "dark_angels/feared_interrogator", "dark_angels/grand_master_of_the_deathwing",
        "dark_angels/grand_master_of_the_ravenwing", "dark_angels/icon_of_old_caliban", "dark_angels/inner_circle",
        "dark_angels/intractable_will", "dark_angels/knights_of_caliban", "dark_angels/lightning_fast_manoeuvres",
        "dark_angels/master_strategist", "dark_angels/masterful_tactician", "dark_angels/stasis_bomb",
        "dark_angels/storm_of_vengeance", "dark_angels/strikes_of_retribution", "dark_angels/supreme_grand_master",
        "dark_angels/teleport_homer_deathwing_knights", "dark_angels/the_lion_helm", "dark_angels/the_spiritshield_helm",
        "dark_angels/watcher_in_the_dark", "dark_angels/astartes_banner_ravenwing", "dark_angels/honour_or_death_ravenwing",
        "dark_angels/narthecium_ravenwing", "dark_angels/chief_librarian_ezekiel", "dark_angels/exemplar_of_hate",
        "dark_angels/psychic_hood_ezekiel", "dark_angels/the_watchers",
        "imperial_fists/icon_of_obstinacy", "imperial_fists/rampart", "imperial_fists/siege_captain",
        "imperial_fists/signum_array",
        "iron_hands/cerebrex_logic_engine", "iron_hands/cold_and_calculating", "iron_hands/master_of_the_forge",
        "iron_hands/rites_of_tempering",
        "raven_guard/blackwing_mantle", "raven_guard/echo_of_the_ravenspire", "raven_guard/master_of_shadows",
        "raven_guard/trifold_path_of_shadow",
        "salamanders/forgefather", "salamanders/lord_of_the_pyroclasts", "salamanders/seeker_of_the_unfound",
        "salamanders/unto_the_anvil",
        "space_wolves/curse_of_the_wulfen", "space_wolves/headhunters", "space_wolves/hunting_hounds",
        "space_wolves/ancient_tactician", "space_wolves/anvil_of_endurance", "space_wolves/battle_lust",
        "space_wolves/berserk_charge", "space_wolves/bestial_fury", "space_wolves/bestial_rage",
        "space_wolves/champion_of_the_kingsguard", "space_wolves/cunning_hunters", "space_wolves/deadly_stalkers",
        "space_wolves/fervour_of_the_ancients", "space_wolves/force_of_untamed_destruction",
        "space_wolves/gift_of_the_iron_wolf", "space_wolves/guile_of_the_wolf", "space_wolves/hammer_blow",
        "space_wolves/heroic_last_stand", "space_wolves/high_king_of_fenris", "space_wolves/iron_priest",
        "space_wolves/judgement_of_the_omnissiah", "space_wolves/murder_maker", "space_wolves/oathbound",
        "space_wolves/predatory_instinct", "space_wolves/rugged_resilience", "space_wolves/savage_frenzy",
        "space_wolves/slayers_oath", "space_wolves/tempered_ferocity", "space_wolves/thunderous_charge",
        "space_wolves/violent_fury", "space_wolves/war_howl", "space_wolves/wind_walker", "space_wolves/death_totem",
        "space_wolves/high_rune_priest_njal",
        "ultramarines/codex_adept", "ultramarines/leader_of_astartes", "ultramarines/author_of_the_codex",
        "ultramarines/calgars_champion", "ultramarines/glory_of_ultramar", "ultramarines/honour_guard_of_macragge",
        "ultramarines/honour_of_ultramar", "ultramarines/honour_or_death", "ultramarines/knight_champion_of_macragge",
        "ultramarines/master_tactician", "ultramarines/press_the_attack", "ultramarines/primarch_of_the_xiii_aura",
        "ultramarines/righteous_fury", "ultramarines/strategium_command", "ultramarines/supreme_commander",
        "ultramarines/thunderhawk_insertion", "ultramarines/veteran_bodyguard", "ultramarines/chief_librarian_tigurius",
        "ultramarines/hood_of_hellfire",
        "white_scars/for_the_khan", "white_scars/skilled_riders", "white_scars/spear_of_chogoris",
        "white_scars/trophy_taker"};
    return files;
}

}  // namespace

// ==== The survey: every M179 row with a catalogue key is applied ====

TEST(D196_Survey, EveryM179RowWithAKeyIsAppliedByItsRecord) {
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
        if (row.at("record") != "M179") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find(row.at("hash").get<std::string>() + "|" + spaced(name));
        if (it == status.end()) {  // no catalogue key: display-only wargear
            waiting.insert(name);
            continue;
        }
        for (const auto& [key, s] : it->second) {
            SCOPED_TRACE(key);
            // "This model cannot be your WARLORD" / "it must be your Warlord": the catalogue's Warlord rules (D-139).
            const bool listed = name == "Force of Untamed Destruction" || name == "Supreme Commander";
            EXPECT_EQ(s, listed ? "hand_written" : "record");
        }
        ++applied;
    }
    EXPECT_EQ(rows, 139);
    // M181d (D-203): the Storm Shield is keyed (carried wargear's ability) and applied by its record.
    EXPECT_EQ(applied, 139);
    EXPECT_TRUE(waiting.empty());
}

TEST(D196_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m179_files().size(), 145u);
    for (const std::string& file : m179_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

TEST(D196_Survey, EveryKeyHasOneRecord) {
    std::set<std::pair<std::string, std::string>> keys;
    for (const std::string& file : m179_files()) {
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

// Each datasheet ability attaches to its datasheet's unit in a battle of its chapter (a datasheet that loads).
TEST(D196_Survey, EveryRecordIsInPlayOnAUnitOfItsDatasheet) {
    int checked = 0;
    std::set<std::string> unloaded;
    for (const std::string& file : m179_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const Json& s = j.at("source");
        if (s.at("kind") != "datasheet_ability" || !j.contains("effects")) continue;
        const std::string chapter = "imperium_" + file.substr(0, file.find('/'));
        std::vector<std::string> ids;
        if (s.contains("datasheets")) ids = s.at("datasheets").get<std::vector<std::string>>();
        if (s.contains("datasheet")) ids.push_back(s.at("datasheet").get<std::string>());
        for (const std::string& id : ids) {
            SCOPED_TRACE(id);
            const auto d = std::find_if(catalogue(chapter).datasheets.begin(), catalogue(chapter).datasheets.end(),
                                        [&id](const CatalogueDatasheet& x) { return x.id == id; });
            ASSERT_NE(d, catalogue(chapter).datasheets.end());
            if (!d->path || d->error) {  // a datasheet that doesn't load (D-138's report)
                unloaded.insert(d->name);
                continue;
            }
            Json u = default_json(*d->path, 30.0f);
            int models = 0;
            for (const Json& g : u.at("models")) models += g.at("count").get<int>();
            if (models == 0) {  // no model type with a profile (D-138's report: Wolf Scouts)
                unloaded.insert(d->name);
                continue;
            }
            const Json sheet = read_json_file(repo_root() / *d->path);
            const auto kws = sheet.at("keywords").get<std::vector<std::string>>();
            if (std::find(kws.begin(), kws.end(), "Aircraft") != kws.end()) {  // 23.01
                u["reserves"] = true;
                u["points"] = 200;  // 20.01 (D-112): the 50% limit counts a unit in reserves
                u.erase("formation");
            }
            std::vector<Json> units{u};
            if (std::find(kws.begin(), kws.end(), "Dedicated Transport") != kws.end()) {  // 18.01: one unit embarked
                Json passengers = unit_of("Intercessor Squad", chapter, 50.0f);
                passengers["embarked_in"] = 0;
                passengers.erase("formation");
                units.push_back(std::move(passengers));
            }
            const GameState gs = battle(units, chapter);
            std::optional<std::uint32_t> record;
            for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
                const RuleRecord& rr = gs.army_rules->records[i];
                const bool for_id = rr.key.id == id || std::find(rr.also_ids.begin(), rr.also_ids.end(), id) != rr.also_ids.end();
                if (for_id && rr.key.name == s.at("name").get<std::string>()) record = i;
            }
            ASSERT_TRUE(record.has_value());
            EXPECT_TRUE(std::any_of(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                                    [&](const RecordAttachment& a) { return a.record == *record && a.unit; }));
            ++checked;
        }
    }
    EXPECT_GE(checked, 120);
    EXPECT_EQ(unloaded, std::set<std::string>{"Wolf Scouts"});
}

// ==== D-196's forms ====

// F1: a surge move after the unit is hit.
TEST(AR_DrivenByFury, ASurgeMoveOfD6Plus1AfterTheUnitIsHit) {
    const RecordSurge s = block<RecordSurge>(parsed("blood_angels/driven_by_fury").effects.front());
    EXPECT_EQ(s.condition, SurgeCondition::Hit);
    EXPECT_EQ(s.distance, (DiceExpr{1, 6, 1}));
    Json bad = record_json("blood_angels/driven_by_fury");
    bad["effects"][0]["do"][0]["surge"]["if"] = "shot";
    EXPECT_NE(record_refusal(bad), "accepted");
}

// F2: an ends_move WHEN of an enemy unit's Fall Back move from the rule's unit, in the opponent's Movement phase.
TEST(AR_ExploitTheirCowardice, AnEnemyUnitThatFellBackFromThisUnitLetsItMove6) {
    GameState gs = battle({unit_of("Sword Brethren Squad", kBT, 30)}, kBT);
    Unit& sword = unit_with(gs, Side::A, "Sword Brother");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_below(gants, sword.models.front(), 6.0f);
    const std::uint32_t rec = record_index(gs, "Exploit Their Cowardice");
    detail::Trigger t = trigger_of(RecordTrigger::EndsMove, gants.id);
    t.move = MoveType::FallBack;
    t.left = {sword.id};
    // The opponent's Movement phase: the Termagants were engaged with the Sword Brethren as their Fall Back began.
    EXPECT_EQ(triggered_effects(at(gs, Stage::MoveUnits, Side::B), t, rec), std::set<std::uint32_t>{0});
    // Not in the player's own Movement phase, nor after a Fall Back move from another unit, nor after a Normal move.
    EXPECT_TRUE(triggered_effects(at(gs, Stage::MoveUnits, Side::A), t, rec).empty());
    detail::Trigger other = t;
    other.left.clear();
    EXPECT_TRUE(triggered_effects(at(gs, Stage::MoveUnits, Side::B), other, rec).empty());
    detail::Trigger normal = t;
    normal.move = MoveType::Normal;
    EXPECT_TRUE(triggered_effects(at(gs, Stage::MoveUnits, Side::B), normal, rec).empty());
    // "if this unit is unengaged" is no part of the WHEN: the rule's Normal move needs it unengaged (09.05, D-196).
    // The Fall Back move records the units it left, with this record in play (M176's F6, read by D-196's F2).
    GameState gs2 = at(gs, Stage::MoveUnits, Side::B);
    row_below(*gs2.find_unit(gants.id), gs2.find_unit(sword.id)->models.front(), 0.5f);
    ScriptedDice dice{std::vector<int>{}};
    detail::Events events;
    detail::begin_move(gs2, action::StartMove{gants.id, MoveType::FallBack, FallBackMode::OrderedRetreat, {}}, dice, events);
    ASSERT_TRUE(gs2.flow.move.has_value());
    EXPECT_EQ(gs2.flow.move->left, std::vector<UnitId>{sword.id});
}

TEST(D196_FellBackFrom, OnlyAnEndsMoveTriggerOfAnEnemyFallBackMove) {
    Json r = record_json("black_templars/exploit_their_cowardice");
    EXPECT_EQ(record_refusal(r), "accepted");
    Json normal = r;
    normal["effects"][0]["when"]["moves"] = Json::array({"normal"});
    EXPECT_TRUE(has(record_refusal(normal), "D-196")) << record_refusal(normal);
    Json friendly = r;
    friendly["effects"][0]["when"]["units"]["side"] = "friendly";
    EXPECT_TRUE(has(record_refusal(friendly), "D-196")) << record_refusal(friendly);
}

// F3: the unit those attacks destroyed, within 6" of the rule's unit where it was destroyed.
TEST(AR_StormOfVengeance, AFriendlyUnitDestroyedWithin6LetsThisUnitShootTheShooter) {
    // "a friendly DARK ANGELS unit": a keyword (D-192 section 3), the Dark Angels' own datasheets'.
    GameState gs = battle({unit_of("Land Speeder Vengeance", kDA, 20), unit_of("Ravenwing Black Knights", kDA, 40)}, kDA);
    Unit& speeder = unit_with(gs, Side::A, "Land Speeder Vengeance");
    Unit& squad = unit_with(gs, Side::A, "Ravenwing Huntmaster");
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const std::uint32_t rec = record_index(gs, "Storm of Vengeance");
    const auto destroyed_at = [&](float gap_in) {
        GameState g = at(gs, Stage::Shoot, Side::B);
        Unit& s = *g.find_unit(squad.id);
        row_below(s, g.find_unit(speeder.id)->models.front(), gap_in);
        detail::Trigger t = trigger_of(RecordTrigger::HasShot, gants);
        for (const Model& m : s.models) t.destroyed.push_back(AttackVictim{s.id, m});
        s.models.clear();  // destroyed (the Rules Appendix: its last model removed)
        return triggered_effects(g, t, rec);
    };
    EXPECT_EQ(destroyed_at(3.0f), std::set<std::uint32_t>{0});
    EXPECT_TRUE(destroyed_at(10.0f).empty());
    // Read by "within_in" alone: the shape refuses it elsewhere.
    Json bad = record_json("dark_angels/storm_of_vengeance");
    bad["effects"][0]["when"]["if"]["destroyed"] = {{"models", {{"within_in", 6}}}};
    EXPECT_NE(record_refusal(bad), "accepted");
}

// F3, the code review: only a trigger that names enemy units hears an enemy unit's shooting; the rule's own unit's
// has_shot rule with a "destroyed" condition and no "units" (M159's Blooded) is not about it.
TEST(D196_Forms, AnOwnHasShotRuleDoesNotHearAnEnemyUnitsShooting) {
    Json scenario = battle_scenario({unit_of("Land Speeder Vengeance", kDA, 20), unit_of("Intercessor Squad", kDA, 40)},
                                    {termagants()}, kDA);
    wh40k::test::add_test_record(scenario, Side::A, "d165_blooded", {"Land Speeder Vengeance"});
    GameState gs = at(build(scenario), Stage::Shoot, Side::B);
    const std::uint32_t blooded = record_index(gs, "Blooded");
    Unit& squad = unit_with(gs, Side::A, "Intercessor Sergeant");
    detail::Trigger t = trigger_of(RecordTrigger::HasShot, unit_with(gs, Side::B, "Termagants").id);
    for (const Model& m : squad.models) t.destroyed.push_back(AttackVictim{squad.id, m});
    squad.models.clear();
    EXPECT_TRUE(triggered_effects(gs, t, blooded).empty());
}

// F4: a failed test makes the trigger's unit, selected to Fall Back, Remain Stationary instead.
TEST(AR_ChiefLibrarianMephiston, QuickeningAndTransfixingGaze) {
    const RuleRecord r = parsed("blood_angels/chief_librarian_mephiston");
    ASSERT_EQ(r.effects.size(), 4u);
    EXPECT_EQ(block<RecordPsyker>(r.effects[0]).level, 3);
    EXPECT_EQ(r.effects[1].psychic_level, 1);  // Quickening
    EXPECT_TRUE(step<RecordDoctrineStep>(r.effects[1], 1).in_addition);
    EXPECT_EQ(r.effects[2].psychic_level, 2);  // Transfixing Gaze, at the start of the opponent's Movement phase
    EXPECT_EQ(r.effects[2].trigger->player, RecordPlayer::Opponent);
    const RecordTest test = step<RecordTest>(r.effects[3], 0);
    EXPECT_TRUE(test.fail_stationary);
    EXPECT_FALSE(test.battle_shock);
    // A failed battle-shock test is battle-shock (01.07), and the tested unit is the trigger's.
    Json bad = record_json("blood_angels/chief_librarian_mephiston");
    bad["effects"][3]["do"][0]["test"]["kind"] = "battle_shock";
    EXPECT_NE(record_refusal(bad), "accepted");
    Json own = record_json("blood_angels/chief_librarian_mephiston");
    own["effects"][3]["do"][0]["test"].erase("units");
    EXPECT_TRUE(has(record_refusal(own), "D-196")) << record_refusal(own);
}

TEST(AR_ChiefLibrarianMephiston, AFailedLeadershipTestMakesTheFallingBackUnitRemainStationary) {
    for (const int face : {1, 6}) {
        SCOPED_TRACE(face);
        GameState gs = battle({unit_of("Chief Librarian Mephiston", kBA, 30)}, kBA);
        const UnitId meph = unit_with(gs, Side::A, "Chief Librarian Mephiston").id;
        const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
        row_below(*gs.find_unit(gants), gs.find_unit(meph)->models.front(), 0.5f);  // engaged: it can Fall Back
        gs = at(gs, Stage::MoveUnits, Side::B);
        // Transfixing Gaze was used this phase (its psychic roll at the start of the phase).
        gs.find_unit(meph)->phase_flags.rules_used.push_back("Chief Librarian (Psyker level 3)");
        const std::uint32_t rec = record_index(gs, "Chief Librarian (Psyker level 3)");
        ScriptedDice dice{std::vector<int>{}};
        detail::Events events;
        detail::begin_move(gs, action::StartMove{gants, MoveType::FallBack, FallBackMode::OrderedRetreat, {}}, dice, events);
        ASSERT_TRUE(gs.flow.move.has_value());
        detail::Trigger t = trigger_of(RecordTrigger::SelectedToMove, gants);
        t.move = MoveType::FallBack;
        EXPECT_EQ(triggered_effects(gs, t, rec), std::set<std::uint32_t>{3});
        // The Fall Back move's selection fired the trigger at its site (begin_move): the rule is queued once, behind
        // the windows of the optional rules it also triggers (declined here, as inline play declines them).
        EXPECT_EQ(std::count_if(gs.flow.rule_queue.begin(), gs.flow.rule_queue.end(),
                                [rec](const QueuedRule& q) { return !q.offer && q.rule.record == rec; }),
                  1);
        std::erase_if(gs.flow.rule_queue, [](const QueuedRule& q) { return q.offer.has_value(); });
        for (int guard = 0; guard < 20 && detail::triggered_rules_pending(gs); ++guard) {
            if (const auto d = detail::triggered_rule_decision(gs)) {
                const auto* roll = std::get_if<decision::RollDice>(&d->kind);
                ASSERT_NE(roll, nullptr);
                Always faces{face};
                detail::make_rule_roll(gs, roll->roll, faces, events);
                continue;
            }
            detail::triggered_rule_progress(gs, events);
        }
        const bool stationary = !wh40k::test::events_of<event::UnitRemainedStationary>(events).empty();
        EXPECT_EQ(stationary, face == 1);  // 2D6 of 2 against Ld 7+ fails; 12 passes
        EXPECT_EQ(gs.flow.move.has_value(), face != 1);
    }
}

// F5: a selection of units in Strategic Reserves, with a set-up permission for its lifetime.
TEST(AR_HighKingOfFenris, AUnitInReservesArrivesAsIfTheBattleRoundWereOneHigher) {
    Json reserve = unit_of("Grey Hunters", kSW, 40);
    reserve["reserves"] = true;
    reserve["points"] = 100;  // 20.01 (D-112): the 50% limit counts it
    reserve.erase("formation");
    GameState gs = battle({unit_of("Logan Grimnar", kSW, 20), reserve}, kSW);
    gs = at(gs, Stage::MoveUnits, Side::A, 1);
    ASSERT_EQ(gs.reserves.size(), 1u);
    const Unit& hunters = gs.reserves.front();
    EXPECT_FALSE(arrival_rules(gs, hunters).open);  // 20.03: not in battle round 1
    const UnitId logan = unit_with(gs, Side::A, "Logan Grimnar").id;
    in_force(gs, "High King of Fenris", logan, 0, std::nullopt, {hunters.id});
    EXPECT_TRUE(arrival_rules(gs, gs.reserves.front()).open);
    // The selection offers the units in reserves alone.
    const RecordSelect sel = step<RecordSelect>(parsed("space_wolves/high_king_of_fenris").effects.front(), 0);
    EXPECT_TRUE(sel.in_reserves);
    Json bad = record_json("space_wolves/high_king_of_fenris");
    bad["effects"][0]["do"][0]["select"]["units"]["within_in"] = 6;
    EXPECT_TRUE(has(record_refusal(bad), "D-196")) << record_refusal(bad);
    // Its WHEN is your Movement phase, once a battle round.
    const RecordEffect e = parsed("space_wolves/high_king_of_fenris").effects.front();
    EXPECT_EQ(e.trigger->player, RecordPlayer::Self);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
}

// F6: one EMPEROR'S CHAMPION per army.
TEST(AR_ChosenOfTheEmperor, AnArmyCanIncludeOneEmperorsChampion) {
    const RuleRecord r = parsed("black_templars/chosen_of_the_emperor");
    ASSERT_TRUE(r.muster.has_value());
    ASSERT_EQ(r.muster->at_most.size(), 1u);
    EXPECT_EQ(r.muster->at_most.front().count, 1);
    const Json champion = unit_of("Emperor's Champion", kBT, 20);
    const auto limit = [&](int champions) {
        std::vector<Json> units(static_cast<std::size_t>(champions), champion);
        const ArmyList l = list_with(units, kBT);
        std::vector<const Datasheet*> sheets;
        std::vector<Datasheet> owned;
        owned.reserve(l.units.size());
        for (const ArmyUnit& u : l.units) owned.push_back(factions().resolve(u.unit_file));
        for (const Datasheet& d : owned) sheets.push_back(&d);
        int found = 0;
        for (const ArmyProblem& p : selection_problems(l, roster_muster(faction(kBT), l), sheets)) {
            if (has(p.reason, "D-196") && has(p.reason, "Chosen of the Emperor")) ++found;
        }
        return found;
    };
    EXPECT_EQ(limit(1), 0);
    EXPECT_EQ(limit(2), 1);
    Json bad = record_json("black_templars/chosen_of_the_emperor");
    bad["muster"]["at_most"][0]["count"] = 0;
    EXPECT_TRUE(has(record_refusal(bad), "D-196")) << record_refusal(bad);
}

// F7: army_problems' transport capacity reads the records' "transport_spaces" (D-189, TP2).
TEST(AR_CurseOfTheWulfen, EachWulfenModelTakesUpTheSpaceOfTwoModels) {
    const Faction& sw = faction(kSW);
    const CatalogueDatasheet* rhino = find_offered(catalogue(kSW), "Land Raider");
    ASSERT_NE(rhino, nullptr);
    Json wulfen = unit_of("Wulfen", kSW, 40);
    ArmyList l = list_with({unit_of("Land Raider", kSW, 20), wulfen}, kSW);
    l.units[2].embarked_in = 1;
    int wulfen_models = 0;
    for (const ArmyModelGroup& g : l.units[2].models) wulfen_models += g.count;
    const auto spaces = [&](const Faction* f) {
        for (const ArmyProblem& p : transport_problems(l, factions().resolve, f)) {
            if (p.unit == std::optional<std::size_t>(2)) return p.reason;
        }
        return std::string("fits");
    };
    // The Land Raider carries 14: five Wulfen fit as five models (the datasheets alone) and as ten (the records).
    EXPECT_EQ(spaces(nullptr), "fits");
    EXPECT_EQ(spaces(&sw), "fits");
    l.units[2].models.front().count += 3;  // eight Wulfen: 16 spaces by the record, 8 by the datasheets
    EXPECT_EQ(spaces(nullptr), "fits");
    EXPECT_TRUE(has(spaces(&sw), "space of 16 models")) << spaces(&sw);
    EXPECT_GE(wulfen_models, 5);
}

TEST(AR_FaithfulCenobytes, ServitorsTakeUpNoTransportCapacityAndDieWithGrimaldus) {
    const RuleRecord r = parsed("black_templars/faithful_cenobytes");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(block<RecordTransportSpaces>(r.effects[1]).spaces, 0);
    const Catalogue& c = catalogue(kBT);
    const CatalogueDatasheet* g = find_offered(c, "Chaplain Grimaldus");
    ASSERT_NE(g, nullptr);
    const ArmyUnit grimaldus = army_unit(unit_of("Chaplain Grimaldus", kBT, 20));
    const Datasheet sheet = factions().resolve(grimaldus.unit_file);
    EXPECT_EQ(roster_transport_spaces(c, faction(kBT).loaded.records.get(), grimaldus, sheet, "Cenobyte Servitor"),
              std::optional<int>(0));
    EXPECT_FALSE(roster_transport_spaces(c, faction(kBT).loaded.records.get(), grimaldus, sheet, "Chaplain Grimaldus"));
    // The servitors are destroyed when Grimaldus is: a model_destroyed rule while the unit has no Grimaldus.
    const RecordDestroyModel d = step<RecordDestroyModel>(r.effects[0], 0);
    EXPECT_EQ(d.models.types, std::vector<std::string>{"Cenobyte Servitor"});
}

// F8: an attack's target engaged with friendly units.
TEST(AR_JudgementOfTheOmnissiah, WoundRollsReRolledAgainstAUnitEngagedWithASpaceWolvesVehicle) {
    const RecordReroll x = block<RecordReroll>(parsed("space_wolves/judgement_of_the_omnissiah").effects.front());
    EXPECT_EQ(x.roll, RecordRoll::Wound);
    EXPECT_EQ(x.dice, RecordDice::Any);
    ASSERT_EQ(x.attacks.target.near.size(), 1u);
    EXPECT_TRUE(x.attacks.target.near_engaged);
    EXPECT_EQ(x.attacks.target.near.front().friendly, std::optional<bool>(true));
    EXPECT_FALSE(x.attacks.target.friendly.has_value());  // an attack's target filter has no side
    // "a friendly SPACE WOLVES VEHICLE": keywords (D-192 section 3), a Space Wolves datasheet's.
    GameState gs = battle({unit_of("Iron Priest", kSW, 20), unit_of("Wulfen Dreadnought", kSW, 40)}, kSW);
    Unit& priest = unit_with(gs, Side::A, "Iron Priest");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    const auto rerolls = [&](GameState& g) {
        const Unit& p = *g.find_unit(priest.id);
        const AttackProfile a = attack_profile(g, p.models.front(), weapon_named(p.models.front(), WeaponKind::Melee),
                                               *g.find_unit(gants.id), kFighting);
        return !a.roll_rules.empty();
    };
    row_below(gants, priest.models.front(), 8.0f);
    EXPECT_FALSE(rerolls(gs));
    row_below(*gs.find_unit(gants.id), unit_with(gs, Side::A, "Wulfen Dreadnought").models.front(), 0.5f);
    EXPECT_TRUE(rerolls(gs));
}

// F9: a fight on death in an aura on friendly units.
TEST(AR_MurderMaker, AWulfenModelWithin6OfMurderfangFightsOnDeathOnA4) {
    GameState gs = battle({unit_of("Murderfang", kSW, 20), unit_of("Wulfen", kSW, 30)}, kSW);
    Unit& fang = unit_with(gs, Side::A, "Murderfang");
    Unit& wulfen = unit_named(gs, Side::A, "Wulfen");
    row_below(wulfen, fang.models.front(), 2.0f);
    auto fod = record_fight_on_death(gs, *gs.find_unit(wulfen.id), true, &gs.find_unit(wulfen.id)->models.front());
    ASSERT_TRUE(fod.has_value());
    EXPECT_EQ(fod->on, 4);
    EXPECT_TRUE(fod->with_unit);
    row_below(*gs.find_unit(wulfen.id), gs.find_unit(fang.id)->models.front(), 12.0f);
    EXPECT_FALSE(record_fight_on_death(gs, *gs.find_unit(wulfen.id), true, &gs.find_unit(wulfen.id)->models.front()));
    // An aura on enemy units is refused.
    Json bad = record_json("space_wolves/murder_maker");
    bad["effects"][0]["when"]["aura"]["units"]["side"] = "enemy";
    EXPECT_NE(record_refusal(bad), "accepted");
}

// ==== Black Templars ====

TEST(AR_AquilonOptics, OneHitWoundAndDamageRollAgainstMonstersAndVehiclesReRolled) {
    // D-270: three optional effects, each once per phase (as D-195's Aqullon Optics).
    const RuleRecord r = parsed("black_templars/aquilon_optics");
    ASSERT_EQ(r.effects.size(), 3u);
    for (const RecordEffect& e : r.effects) {
        EXPECT_TRUE(e.optional);
        EXPECT_EQ(e.limit, RuleLimit::OncePerPhase);
        EXPECT_EQ(block<RecordReroll>(e, 0).dice, RecordDice::One);
    }
    EXPECT_EQ(block<RecordReroll>(r.effects[0], 0).roll, RecordRoll::Hit);
    EXPECT_EQ(block<RecordReroll>(r.effects[2], 0).roll, RecordRoll::Damage);
}

TEST(AR_ArmourOfFaith, AttacksAllocatedToTheChampionHaveMinusOneDamage) {
    const RecordModify m = block<RecordModify>(parsed("black_templars/armour_of_faith").effects.front());
    EXPECT_EQ(m.value, ModifiedValue::Damage);
    EXPECT_TRUE(m.attacks.against);
}

TEST(AR_CondemnatoryAnnihilation, EngagedEnemyUnitsTakeABattleShockTestAtMinusOne) {
    const RecordEffect e = parsed("black_templars/condemnatory_annihilation").effects.front();
    ASSERT_TRUE(e.trigger);
    EXPECT_EQ(e.trigger->on, std::vector<RecordTrigger>{RecordTrigger::HasFought});
    const RecordTest t = step<RecordTest>(e, 0);
    EXPECT_TRUE(t.battle_shock);
    EXPECT_TRUE(t.filter.engaged);
}

TEST(AR_CrusadeOfWrath, MeleeAttacksHavePlusOneAAndS) {
    GameState gs = battle({unit_of("High Marshal Helbrecht", kBT)}, kBT);
    const Unit& h = unit_with(gs, Side::A, "High Marshal Helbrecht");
    EXPECT_EQ(record_shift(gs, h, h.models.front(), ModifiedValue::Attacks, "Crusade of Wrath", WeaponKind::Melee), 1);
    EXPECT_EQ(record_shift(gs, h, h.models.front(), ModifiedValue::Strength, "Crusade of Wrath", WeaponKind::Melee), 1);
    EXPECT_EQ(record_shift(gs, h, h.models.front(), ModifiedValue::Strength, "Crusade of Wrath", WeaponKind::Ranged), 0);
}

TEST(AR_ExecutionerBlackTemplars, PlusOneToHitAgainstUnitsNotBelowHalfStrength) {
    const RecordModify m = block<RecordModify>(parsed("black_templars/executioner").effects.front());
    EXPECT_EQ(m.value, ModifiedValue::HitRoll);
    EXPECT_EQ(m.attacks.type, std::optional<WeaponKind>(WeaponKind::Ranged));
}

TEST(AR_HighMarshal, AtTheStartOfTheFightPhaseAnEngagedEnemyUnitSuffersMortalWounds) {
    const RecordEffect e = parsed("black_templars/high_marshal").effects.front();
    EXPECT_EQ(e.trigger->player, RecordPlayer::Any);  // "At the start of the Fight phase": either player's
    EXPECT_TRUE(step<RecordSelect>(e, 0).units.engaged);
    EXPECT_EQ(step<RecordRollStep>(e, 1).table.size(), 4u);
}

TEST(AR_InspirationalExemplar, MeleeAttacksHavePlusOneToHit) {
    EXPECT_EQ(first_block(record_json("black_templars/inspirational_exemplar")).at("modify").at("value"), "hit");
}

TEST(AR_MartialHonour, OnceABattleAfterDestroyingAUnitPlusFiveOC) {
    const RecordEffect e = parsed("black_templars/martial_honour").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(e.lifetime, RuleLifetime::Battle);
    EXPECT_TRUE(e.trigger->destroyed_units.has_value());
}

TEST(AR_PiousFervour, PlusOneAPerEnemyUnitWithin6UpToThree) {
    const RecordModify m = block<RecordModify>(parsed("black_templars/pious_fervour").effects.front());
    EXPECT_EQ(m.value, ModifiedValue::Attacks);
    ASSERT_EQ(m.per.size(), 1u);
    EXPECT_EQ(m.per.front().within_in, 6);
    EXPECT_EQ(m.per_max, 3);
}

TEST(AR_PriorityTargetAcquisition, PlusOneSAgainstUnitsWithin12) {
    EXPECT_EQ(first_block(record_json("black_templars/priority_target_acquisition")).at("modify").at("attacks").at("target"),
              Json({{"within_in", 12}}));
}

TEST(AR_RapidDisembarkation, UnitsCanShockDisembarkAfterAnAdvanceMove) {
    const RecordDisembark d = block<RecordDisembark>(parsed("black_templars/rapid_disembarkation").effects.front());
    EXPECT_EQ(d.mode, std::optional<DisembarkMode>(DisembarkMode::Shock));
    EXPECT_EQ(d.after, MoveType::Advance);
}

TEST(AR_ReapingTallyBlackTemplars, PlusOneAPAgainstNonMonsterNonVehicleUnits) {
    EXPECT_EQ(first_block(record_json("black_templars/reaping_tally")).at("modify").at("value"), "AP");
}

TEST(AR_RemorselessPersecutionAndBerserkCharge, ChargeAfterAdvancing) {
    for (const std::string file : {"black_templars/remorseless_persecution", "space_wolves/berserk_charge"}) {
        SCOPED_TRACE(file);
        EXPECT_EQ(first_block(record_json(file)).at("eligible").at("charge"), Json::array({"advanced"}));
    }
    GameState gs = battle({unit_of("Blood Claws", kSW)}, kSW);
    EXPECT_TRUE(record_eligible_after(gs, unit_with(gs, Side::A, "Blood Claw"), true, MoveType::Advance));
}

TEST(AR_RighteousZeal, ASurgeMoveOfD6Plus1AfterLosingAModel) {
    const RecordSurge s = block<RecordSurge>(parsed("black_templars/righteous_zeal").effects.front());
    EXPECT_EQ(s.condition, SurgeCondition::ModelDestroyed);
}

TEST(AR_TempleRelics, OneOfThreeRelicsWhileServitorsRemain) {
    const RecordEffect e = parsed("black_templars/temple_relics").effects.front();
    EXPECT_EQ(e.trigger->player, RecordPlayer::Self);
    EXPECT_EQ(step<RecordChoose>(e, 0).options, 3u);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextCommandPhase);
}

TEST(AR_VehementAggression, ALeadershipTestThenHitAndWoundReRolls) {
    const RecordEffect e = parsed("black_templars/vehement_aggression").effects.front();
    EXPECT_TRUE(std::holds_alternative<RecordTest>(e.steps.at(0)));
    EXPECT_TRUE(e.block_if_passed);
}

TEST(AR_VengefulExhortationAndTheFightsOnDeath, EachFightsOnDeathWithItsUnit) {
    for (const auto& [file, on] : std::vector<std::pair<std::string, int>>{{"black_templars/vengeful_exhortation", 4},
                                                                          {"dark_angels/intractable_will", 4},
                                                                          {"dark_angels/strikes_of_retribution", 2},
                                                                          {"space_wolves/anvil_of_endurance", 4},
                                                                          {"space_wolves/heroic_last_stand", 2},
                                                                          {"ultramarines/honour_of_ultramar", 2}}) {
        SCOPED_TRACE(file);
        const RecordFightOnDeath f = block<RecordFightOnDeath>(parsed(file).effects.front());
        EXPECT_EQ(f.on, on);
        EXPECT_TRUE(f.with_unit);
    }
}

TEST(AR_LitaniesOfTheDevoutAndExemplarOfHate, MeleeHitRollsReRolled) {
    EXPECT_EQ(record_json("black_templars/litanies_of_the_devout").at("effects"),
              record_json("dark_angels/exemplar_of_hate").at("effects"));
    EXPECT_EQ(block<RecordReroll>(parsed("black_templars/litanies_of_the_devout").effects.front()).dice, RecordDice::Any);
}

TEST(AR_SigismundsHeirAndSavageFury, PlusOneToChargeRolls) {
    EXPECT_EQ(record_json("black_templars/sigismunds_heir").at("effects"), record_json("blood_angels/savage_fury").at("effects"));
}

// ==== Blood Angels ====

// ==== Blood Angels ====

TEST(AR_BlackRage, MeleeHitRollsOfOneReRolledAndAwayFromItsLeadersBattleShocked) {
    const RuleRecord r = parsed("blood_angels/black_rage");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(block<RecordReroll>(r.effects[0]).dice, RecordDice::Ones);
    ASSERT_TRUE(r.effects[1].while_unit.has_value());
    EXPECT_EQ(r.effects[1].while_unit->all_of.size(), 2u);  // within neither range (D-196)
}

TEST(AR_AnHonourableDeathInCombat, SustainedHitsOneBelowStartingStrengthTwoBelowHalf) {
    const RuleRecord r = parsed("blood_angels/an_honourable_death_in_combat");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_TRUE(block<RecordGrant>(r.effects[0]).weapon_ability.has_value());
    EXPECT_TRUE(block<RecordGrant>(r.effects[1]).weapon_ability.has_value());
}

TEST(AR_AngelicVisageAndBraziers, MeleeAttacksAtTheUnitHaveMinusOneToHit) {
    for (const std::string file : {"blood_angels/angelic_visage", "dark_angels/braziers_of_judgement"}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        const RecordModify m = block<RecordModify>(r.effects[0], r.effects[0].blocks.size() - 1);
        EXPECT_EQ(m.value, ModifiedValue::HitRoll);
        EXPECT_TRUE(m.attacks.against);
        EXPECT_EQ(m.attacks.type, std::optional<WeaponKind>(WeaponKind::Melee));
    }
    GameState gs = battle({unit_of("Inner Circle Companions", kDA)}, kDA);
    EXPECT_TRUE(has_stealth(gs, unit_with(gs, Side::A, "Inner Circle Companion")));
}

TEST(AR_AuraOfFervour, FriendlyUnitsWithin12CanReRollOneLeadershipDie) {
    const RecordEffect e = parsed("blood_angels/aura_of_fervour").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Aura);
    EXPECT_EQ(block<RecordReroll>(e).roll, RecordRoll::Leadership);
}

TEST(AR_BloodChalice, PlusOneT) {
    GameState gs = battle({unit_of("Sanguinary Priest", kBA)}, kBA);
    const Unit& p = unit_with(gs, Side::A, "Sanguinary Priest");
    EXPECT_EQ(record_shift(gs, p, p.models.front(), ModifiedValue::Toughness, "Blood Chalice"), 1);
}

TEST(AR_DeathMaskAndFearedInterrogator, EnemyUnitsWithin6TestAtMinusOneAtTheStartOfEitherFightPhase) {
    for (const std::string file : {"blood_angels/death_mask_of_sanguinius", "dark_angels/feared_interrogator"}) {
        SCOPED_TRACE(file);
        const RecordEffect e = parsed(file).effects.front();
        EXPECT_EQ(e.trigger->player, RecordPlayer::Any);
        EXPECT_EQ(step<RecordTest>(e, 0).filter.within_in, 6);
    }
    GameState gs = battle({unit_of("Commander Dante", kBA, 30)}, kBA);
    Unit& dante = unit_with(gs, Side::A, "Commander Dante");
    row_below(unit_with(gs, Side::B, "Termagants"), dante.models.front(), 3.0f);
    const std::uint32_t rec = record_index(gs, "Death Mask of Sanguinius");
    for (const Side turn : {Side::A, Side::B}) {
        EXPECT_EQ(triggered_effects(at(gs, Stage::StartOfFightPhase, turn), trigger_of(RecordTrigger::StartOfPhase), rec),
                  std::set<std::uint32_t>{0});
    }
}

TEST(AR_ForlornHero, TheDeathCompanyCaptainHasScouts6) {
    EXPECT_EQ(first_block(record_json("blood_angels/forlorn_hero")).at("grant").at("core_ability"), "Scouts 6\"");
}

TEST(AR_FuryUnboundAndLostToFury, MeleeWeaponsHaveLethalOrSustainedHits) {
    EXPECT_EQ(first_block(record_json("blood_angels/fury_unbound")).at("grant").at("weapon_ability"), "Lethal Hits");
    EXPECT_EQ(first_block(record_json("blood_angels/lost_to_fury")).at("grant").at("weapon_ability"), "Sustained Hits 1");
}

TEST(AR_DamageReduction, AttacksAllocatedHaveMinusOneDamage) {
    for (const std::string file : {"blood_angels/guardian_of_the_lost", "dark_angels/inner_circle"}) {
        SCOPED_TRACE(file);
        const RecordModify m = block<RecordModify>(parsed(file).effects.front());
        EXPECT_EQ(m.value, ModifiedValue::Damage);
        EXPECT_TRUE(m.attacks.against);
    }
}

TEST(AR_WoundReduction, MinusOneToWoundWhenSIsGreaterThanT) {
    for (const std::string file : {"blood_angels/heirs_of_azkaellon", "iron_hands/rites_of_tempering",
                                   "space_wolves/rugged_resilience"}) {
        SCOPED_TRACE(file);
        const RecordModify m = block<RecordModify>(parsed(file).effects.front());
        EXPECT_EQ(m.value, ModifiedValue::WoundRoll);
        EXPECT_TRUE(m.attacks.s_greater_than_t);
    }
    // Lightning-fast Manoeuvres and Honour Guard of Macragge: every (ranged) attack.
    EXPECT_FALSE(block<RecordModify>(parsed("dark_angels/lightning_fast_manoeuvres").effects.front()).attacks.s_greater_than_t);
    EXPECT_FALSE(block<RecordModify>(parsed("ultramarines/honour_guard_of_macragge").effects.front()).attacks.s_greater_than_t);
}

TEST(AR_LordRegentOfTheImperiumNihilus, AssaultAndTacticalAlwaysActive) {
    EXPECT_EQ(block<RecordDoctrine>(parsed("blood_angels/lord_regent_of_the_imperium_nihilus").effects.front()).active,
              (std::vector<std::string>{"assault", "tactical"}));
}

TEST(AR_MassOfDoom, AfterChargingDevastatingWoundsAgainstNonMonsterNonVehicle) {
    const RecordEffect e = parsed("blood_angels/mass_of_doom").effects.front();
    ASSERT_TRUE(e.while_unit.has_value());
    EXPECT_EQ(block<RecordGrant>(e).attacks.target.not_keywords, (std::vector<std::string>{"MONSTER", "VEHICLE"}));
}

TEST(AR_Narthecium, TheUnitHealsD3Plus1InYourCommandPhase) {
    for (const std::string file : {"blood_angels/narthecium", "dark_angels/narthecium_ravenwing"}) {
        SCOPED_TRACE(file);
        const RecordEffect e = parsed(file).effects.front();
        EXPECT_EQ(e.trigger->player, RecordPlayer::Self);
        EXPECT_EQ(step<RecordHeal>(e, 0).amount, (DiceExpr{1, 3, 1}));
    }
}

TEST(AR_OverchargedEnginesAndBestialFury, OneAdvanceDieReRolled) {
    EXPECT_EQ(block<RecordReroll>(parsed("blood_angels/overcharged_engines").effects.front()).roll, RecordRoll::Advance);
    const RecordEffect e = parsed("space_wolves/bestial_fury").effects.front();
    EXPECT_EQ(block<RecordReroll>(e, 1).roll, RecordRoll::Charge);
}

TEST(AR_RedeemerOfTheLost, FightsOnDeathOnA4OrA3EngagedWithATougherEnemy) {
    const RecordFightOnDeath f = block<RecordFightOnDeath>(parsed("blood_angels/redeemer_of_the_lost").effects.front());
    EXPECT_EQ(f.on, 4);
    ASSERT_EQ(f.modifiers.size(), 1u);
    EXPECT_EQ(f.modifiers.front().add, 1);
}

// ==== Dark Angels ====

TEST(AR_BookOfSalvation, PlusOneMeleeA) {
    GameState gs = battle({unit_of("Ezekiel", kDA)}, kDA);
    const Unit& e = unit_with(gs, Side::A, "Ezekiel");
    EXPECT_EQ(record_shift(gs, e, e.models.front(), ModifiedValue::Attacks, "Book of Salvation", WeaponKind::Melee), 1);
}

TEST(AR_EnemyFallBack, NonMonsterNonVehicleUnitsMustTakeDesperateEscapeTestsAtMinusOneIfBattleShocked) {
    for (const std::string file : {"dark_angels/cut_off_their_escape", "space_wolves/savage_frenzy"}) {
        SCOPED_TRACE(file);
        const RecordEnemyFallBack f = block<RecordEnemyFallBack>(parsed(file).effects.front());
        EXPECT_EQ(f.units.not_keywords, (std::vector<std::string>{"MONSTER", "VEHICLE"}));
        ASSERT_EQ(f.hazard.size(), 1u);
        EXPECT_EQ(f.hazard.front().add, -1);
    }
}

TEST(AR_LoneOperativeNearFriends, TheCharacterIsALoneOperativeWithin3OfItsKind) {
    for (const std::string file : {"dark_angels/dark_angels_bodyguard", "space_wolves/iron_priest",
                                   "ultramarines/leader_of_astartes"}) {
        SCOPED_TRACE(file);
        const RecordEffect e = parsed(file).effects.front();
        ASSERT_TRUE(e.while_unit.has_value());
        EXPECT_EQ(e.while_unit->near_in, 3);
    }
    GameState gs = battle({unit_of("Roboute Guilliman", kUM, 20), unit_of("Intercessor Squad", kUM, 40)}, kUM);
    Unit& g = unit_with(gs, Side::A, "Roboute Guilliman");
    row_below(unit_with(gs, Side::A, "Intercessor Sergeant"), g.models.front(), 1.0f);
    EXPECT_TRUE(lone_operative_mm(gs, *gs.find_unit(g.id)).has_value());
    row_below(unit_with(gs, Side::A, "Intercessor Sergeant"), gs.find_unit(g.id)->models.front(), 10.0f);
    EXPECT_FALSE(lone_operative_mm(gs, *gs.find_unit(g.id)).has_value());
}

TEST(AR_Deathwing, ModifiersToBSHitAndWSIgnored) {
    const RuleRecord r = parsed("dark_angels/deathwing");
    EXPECT_EQ(block<RecordIgnoreModifiers>(r.effects.front(), 0).values.size(), 2u);
    EXPECT_EQ(block<RecordIgnoreModifiers>(r.effects.front(), 1).skill, std::optional<WeaponKind>(WeaponKind::Melee));
}

TEST(AR_CharacterHunters, PlusOneToHitOrWoundAgainstCharacters) {
    EXPECT_EQ(block<RecordModify>(parsed("dark_angels/emnity_for_the_unworthy").effects.front()).value, ModifiedValue::HitRoll);
    EXPECT_EQ(block<RecordModify>(parsed("dark_angels/grand_master_of_the_deathwing").effects.front()).value,
              ModifiedValue::WoundRoll);
    for (const std::string file : {"space_wolves/champion_of_the_kingsguard", "ultramarines/calgars_champion",
                                   "white_scars/trophy_taker"}) {
        SCOPED_TRACE(file);
        const RecordEffect e = parsed(file).effects.front();
        EXPECT_EQ(block<RecordReroll>(e, 0).attacks.target.keywords, std::vector<std::string>{"CHARACTER"});
        EXPECT_EQ(block<RecordReroll>(e, 1).roll, RecordRoll::Wound);
    }
}

TEST(AR_GrandMasterOfTheRavenwing, MobileAndADoctrineEachCommandPhase) {
    const RuleRecord r = parsed("dark_angels/grand_master_of_the_ravenwing");
    EXPECT_EQ(block<RecordGrant>(r.effects[0]).keyword, "MOBILE");
    EXPECT_EQ(r.effects[1].lifetime, RuleLifetime::UntilYourNextCommandPhase);
    EXPECT_TRUE(step<RecordDoctrineStep>(r.effects[1], 0).select == false);
}

TEST(AR_IconOfOldCaliban, FriendlyDarkAngelsWithin6HaveTheBenefitOfCover) {
    GameState gs = battle({unit_of("Ravenwing Darkshroud", kDA, 20), unit_of("Deathwing Knights", kDA, 40),
                           unit_of("Intercessor Squad", kDA, 5)},
                          kDA);
    Unit& shroud = unit_with(gs, Side::A, "Ravenwing Darkshroud");
    Unit& squad = unit_with(gs, Side::A, "Deathwing Knight");
    // A generic datasheet has no chapter keyword (D-192 section 3).
    Unit& generic = unit_with(gs, Side::A, "Intercessor Sergeant");
    row_below(generic, shroud.models.front(), 2.0f);
    EXPECT_FALSE(record_cover(gs, *gs.find_unit(generic.id)));
    row_below(squad, shroud.models.front(), 2.0f);
    EXPECT_TRUE(record_cover(gs, *gs.find_unit(squad.id)));
    row_below(*gs.find_unit(squad.id), gs.find_unit(shroud.id)->models.front(), 12.0f);
    EXPECT_FALSE(record_cover(gs, *gs.find_unit(squad.id)));
}

TEST(AR_InnerCircle, NoTacticalDreadnoughtFortitude) {
    const RecordNoStratagems n = block<RecordNoStratagems>(parsed("dark_angels/inner_circle").effects[1]);
    EXPECT_EQ(n.wahapedia, std::vector<std::string>{"000011201002"});
}

TEST(AR_KnightsOfCaliban, AfterChargingAntiMonsterAndAntiVehicleFourPlus) {
    const RecordEffect e = parsed("dark_angels/knights_of_caliban").effects.front();
    EXPECT_EQ(e.blocks.size(), 2u);
    GameState gs = battle({unit_of("Ravenwing Black Knights", kDA, 20)}, kDA, {carnifex(20)});
    Unit& k = unit_with(gs, Side::A, "Ravenwing Huntmaster");
    const Unit& c = unit_with(gs, Side::B, "Carnifex");
    const std::string w = weapon_named(k.models.front(), WeaponKind::Melee);
    // [ANTI-MONSTER 4+] is a Critical Wound on a 4+ against the Carnifex (24.04).
    EXPECT_EQ(attack_profile(gs, k.models.front(), w, c, kFighting).critical_wound_on, 6);
    k.turn_flags.made_charge_move = true;
    EXPECT_EQ(attack_profile(gs, k.models.front(), w, c, kFighting).critical_wound_on, 4);
}

TEST(AR_Doctrines, MasterStrategistMasterfulTacticianMasterTacticianAuthorOfTheCodex) {
    EXPECT_TRUE(step<RecordDoctrineStep>(parsed("dark_angels/master_strategist").effects.front(), 0).in_addition);
    const RecordEffect m = parsed("dark_angels/masterful_tactician").effects.front();
    EXPECT_EQ(m.trigger->player, RecordPlayer::Self);
    EXPECT_EQ(step<RecordSelect>(m, 0).units.within_in, 9);
    EXPECT_EQ(record_json("dark_angels/masterful_tactician").at("effects"),
              record_json("ultramarines/master_tactician").at("effects"));
    const RecordEffect a = parsed("ultramarines/author_of_the_codex").effects.front();
    EXPECT_EQ(step<RecordSelect>(a, 0).units.within_in, 12);
    EXPECT_TRUE(step<RecordDoctrineStep>(a, 1).in_addition);
}

TEST(AR_StasisBomb, AVisibleEnemyWithin24IsSlowedAndRollsWhenItMoves) {
    const RuleRecord r = parsed("dark_angels/stasis_bomb");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(r.effects[0].trigger->player, RecordPlayer::Opponent);  // "At the end of your opponent's Fight phase"
    EXPECT_EQ(r.effects[0].lifetime, RuleLifetime::UntilEndOfOpponentsNextMovementPhase);
    EXPECT_EQ(step<RecordSelect>(r.effects[0], 0).as, "slowed");
    EXPECT_EQ(r.effects[1].trigger->player, RecordPlayer::Opponent);
    EXPECT_EQ(step<RecordRollStep>(r.effects[1], 1).table.size(), 2u);
}

TEST(AR_SupremeGrandMaster, SustainedHitsOne) {
    EXPECT_EQ(first_block(record_json("dark_angels/supreme_grand_master")).at("grant").at("weapon_ability"),
              "Sustained Hits 1");
}

TEST(AR_TeleportHomerDeathwingKnights, ATokenAtTheStartOfTheBattleAndRapidIngressNearIt) {
    const RuleRecord r = parsed("dark_angels/teleport_homer_deathwing_knights");
    EXPECT_TRUE(step<RecordPlaceMarker>(r.effects[0], 0).own);
    EXPECT_EQ(r.effects[1].stratagem_cost, std::optional<int>(-1));
}

TEST(AR_TheLionHelm, AFourPlusInvulnerableSave) {
    GameState gs = battle({unit_of("Azrael", kDA)}, kDA);
    const Unit& a = unit_with(gs, Side::A, "Azrael");
    EXPECT_EQ(model_invuln_save(gs, a, a.models.front(), WeaponKind::Ranged).number(), std::optional<int>(4));
}

TEST(AR_FeelNoPainAgainstMortalWounds, TheHoodsAndTheWatchers) {
    GameState gs = battle({unit_of("Chief Librarian Tigurius", kUM)}, kUM);
    const Unit& t = unit_with(gs, Side::A, "Chief Librarian Tigurius");
    EXPECT_EQ(unit_feel_no_pain(gs, t, WoundOrigin{false, true}), std::optional<int>(4));
    EXPECT_EQ(unit_feel_no_pain(gs, t, WoundOrigin{true, false}), std::optional<int>(4));
    EXPECT_FALSE(unit_feel_no_pain(gs, t, WoundOrigin{}).has_value());
    EXPECT_EQ(record_json("dark_angels/psychic_hood_ezekiel").at("effects"), record_json("dark_angels/the_watchers").at("effects"));
    EXPECT_EQ(first_block(record_json("dark_angels/the_spiritshield_helm")).at("grant").at("core_ability"),
              "Feel No Pain 3+ against psychic attacks");
}

TEST(AR_WatcherInTheDark, OnceABattleFeelNoPain4PlusAgainstMortalWoundsForThePhase) {
    const RecordEffect e = parsed("dark_angels/watcher_in_the_dark").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(e.lifetime, RuleLifetime::Phase);
    EXPECT_TRUE(step<RecordSelect>(e, 0).all);
}

TEST(AR_RavenwingCommandSquad, BannerAndChampionWhileTheyLive) {
    const RecordEffect b = parsed("dark_angels/astartes_banner_ravenwing").effects.front();
    EXPECT_EQ(b.while_unit->has_models, std::vector<std::string>{"Ravenwing Ancient"});
    const RuleRecord h = parsed("dark_angels/honour_or_death_ravenwing");
    EXPECT_EQ(h.effects[1].stratagem_cost, std::optional<int>(-1));
}

TEST(AR_ChiefLibrarianEzekiel, EngulfingFearAndWhispersOfTheShadowForest) {
    const RuleRecord r = parsed("dark_angels/chief_librarian_ezekiel");
    ASSERT_EQ(r.effects.size(), 3u);
    EXPECT_TRUE(step<RecordTest>(r.effects[1], 2).battle_shock);
    EXPECT_EQ(r.effects[2].trigger->on, std::vector<RecordTrigger>{RecordTrigger::Targeted});
    GameState gs = battle({unit_of("Ezekiel", kDA)}, kDA);
    EXPECT_EQ(psyker_level(gs, unit_with(gs, Side::A, "Ezekiel")).level, 3);
}

// ==== Imperial Fists, Iron Hands, Raven Guard, Salamanders ====

TEST(AR_IconOfObstinacy, AttacksAtTheUnitHaveMinusOneToHit) {
    EXPECT_TRUE(block<RecordModify>(parsed("imperial_fists/icon_of_obstinacy").effects.front()).attacks.against);
}

TEST(AR_Rampart, OnceABattleATwoPlusInvulnerableSaveForThePhase) {
    const RecordEffect e = parsed("imperial_fists/rampart").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(e.limit_army);
    EXPECT_EQ(e.trigger->phases.size(), 5u);
}

TEST(AR_SiegeCaptain, PlusTwoSAPAndDAgainstFortificationsMonstersAndVehicles) {
    GameState gs = battle({unit_of("Tor Garadon", kIF)}, kIF, {carnifex(20)});
    const Unit& t = unit_with(gs, Side::A, "Tor Garadon");
    const Unit& c = unit_with(gs, Side::B, "Carnifex");
    const std::string w = weapon_named(t.models.front(), WeaponKind::Ranged);
    GameState other = battle({unit_of("Tor Garadon", kIF)}, kIF, {termagants(20)});
    const Unit& t2 = unit_with(other, Side::A, "Tor Garadon");
    const AttackProfile monster = attack_profile(gs, t.models.front(), w, c, kShooting);
    const AttackProfile infantry =
        attack_profile(other, t2.models.front(), w, unit_with(other, Side::B, "Termagants"), kShooting);
    EXPECT_EQ(monster.strength, infantry.strength + 2);
    EXPECT_EQ(std::abs(monster.armour_penetration - infantry.armour_penetration), 2);
    EXPECT_EQ(parsed("imperial_fists/siege_captain").effects.front().blocks.size(), 3u);
}

TEST(AR_SignumArray, AVisibleEnemyWithin18HasNoCoverThisPhase) {
    const RecordEffect e = parsed("imperial_fists/signum_array").effects.front();
    EXPECT_EQ(step<RecordSelect>(e, 0).units.within_in, 18);
    EXPECT_TRUE(std::holds_alternative<RecordNoCover>(e.blocks.at(0)));
}

TEST(AR_CerebrexLogicEngine, OneInfantryUnitHasScouts6) {
    const RuleRecord r = parsed("iron_hands/cerebrex_logic_engine");
    EXPECT_TRUE(r.effects.empty());
    ASSERT_TRUE(r.muster.has_value());
    EXPECT_EQ(r.muster->select.size(), 1u);
}

TEST(AR_ColdAndCalculating, LethalOrSustainedHitsAndBothWithTheTacticalDoctrine) {
    const RuleRecord r = parsed("iron_hands/cold_and_calculating");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(step<RecordChoose>(r.effects[0], 0).options, 2u);
    EXPECT_EQ(r.effects[1].blocks.size(), 2u);
    // D-270: "In your Shooting phase or the Fight phase": either player's Fight phase.
    for (const RecordEffect& e : r.effects) {
        EXPECT_EQ(e.trigger->player, RecordPlayer::Any);
        EXPECT_EQ(e.trigger->phase_players, (std::vector<RecordPlayer>{RecordPlayer::Self, RecordPlayer::Any}));
    }
}

TEST(AR_HealingVehicles, MasterOfTheForgeAndGiftOfTheIronWolf) {
    for (const std::string file : {"iron_hands/master_of_the_forge", "space_wolves/gift_of_the_iron_wolf"}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        ASSERT_EQ(r.effects.size(), 2u);
        EXPECT_EQ(r.effects[0].trigger->on, std::vector<RecordTrigger>{RecordTrigger::SelectedToMove});
        EXPECT_EQ(r.effects[1].trigger->on, std::vector<RecordTrigger>{RecordTrigger::EndsMove});
        EXPECT_EQ(r.effects[1].limit_as, std::optional<std::uint32_t>(0));  // at the start or the end: once a phase
    }
}

TEST(AR_BlackwingMantle, HeroicInterventionForOneLessRegardless) {
    const RecordEffect e = parsed("raven_guard/blackwing_mantle").effects.front();
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(-1));
    EXPECT_TRUE(e.cost_regardless);
    EXPECT_TRUE(e.cost_uncounted);
    EXPECT_TRUE(e.limit_army);
}

TEST(AR_EchoOfTheRavenspire, AtTheEndOfTheOpponentsFightPhaseIntoStrategicReserves) {
    const RecordEffect e = parsed("raven_guard/echo_of_the_ravenspire").effects.front();
    EXPECT_EQ(e.trigger->player, RecordPlayer::Opponent);
    EXPECT_TRUE(std::holds_alternative<RecordToReserves>(e.steps.at(0)));
}

TEST(AR_MasterOfShadows, OneInfantryUnitReRollsItsChargeRolls) {
    const RecordEffect e = parsed("raven_guard/master_of_shadows").effects.front();
    EXPECT_EQ(block<RecordReroll>(e).roll, RecordRoll::Charge);
}

TEST(AR_TrifoldPathOfShadow, StealthAndMinusThreeDetectionRange) {
    GameState gs = battle({unit_of("Kayvaan Shrike", kRG)}, kRG);
    const Unit& k = unit_with(gs, Side::A, "Kayvaan Shrike");
    EXPECT_TRUE(has_stealth(gs, k));
    EXPECT_EQ(record_shift(gs, k, k.models.front(), ModifiedValue::DetectionRange, "Trifold Path of Shadow"), -3);
}

TEST(AR_Forgefather, PlusTwoSToMeltaAndTorrentAttacksAtTheSelectedUnit) {
    const RuleRecord r = parsed("salamanders/forgefather");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(step<RecordSelect>(r.effects[0], 0).as, "forgefather");
    EXPECT_EQ(block<RecordModify>(r.effects[1]).attacks.any_ability.size(), 2u);
}

TEST(AR_LordOfThePyroclasts, EngagedEnemyUnitsHaveMinusOneOC) {
    const RecordEffect e = parsed("salamanders/lord_of_the_pyroclasts").effects.front();
    EXPECT_EQ(e.aura.range_in, 2);
    EXPECT_EQ(e.aura.units.friendly, std::optional<bool>(false));
    EXPECT_TRUE(e.aura.from_unit);  // D-270: "engaged with this unit": Adrax leads
}

TEST(AR_SeekerOfTheUnfound, TenOCFiveLdAndFeelNoPainWhileOnItsObjective) {
    const RuleRecord r = parsed("salamanders/seeker_of_the_unfound");
    EXPECT_TRUE(step<RecordChoose>(r.effects[0], 0).objectives);
    EXPECT_EQ(r.effects[1].blocks.size(), 3u);
}

TEST(AR_UntoTheAnvil, WoundRollsOfOneReRolledOrAnyWithTheAssaultDoctrine) {
    const RuleRecord r = parsed("salamanders/unto_the_anvil");
    EXPECT_EQ(block<RecordReroll>(r.effects[0]).dice, RecordDice::Ones);
    EXPECT_EQ(block<RecordReroll>(r.effects[1]).dice, RecordDice::Any);
    EXPECT_TRUE(r.effects[1].optional);
}

// ==== Space Wolves ====

TEST(AR_CurseOfTheWulfen, PlusOneOrThreeOCNearTheirLeaders) {
    const RuleRecord r = parsed("space_wolves/curse_of_the_wulfen");
    ASSERT_EQ(r.effects.size(), 3u);
    EXPECT_EQ(block<RecordModify>(r.effects[1]).modifier.amount, DiceExpr::fixed(3));
    EXPECT_EQ(block<RecordTransportSpaces>(r.effects[2]).spaces, 2);
}

TEST(AR_Headhunters, AQuarryWithDevastatingWoundsAndPrecisionAndANewOneOnItsDeath) {
    const RuleRecord r = parsed("space_wolves/headhunters");
    EXPECT_EQ(step<RecordSelect>(r.effects[0], 0).as, "quarry");
    EXPECT_EQ(r.effects[1].trigger->on, std::vector<RecordTrigger>{RecordTrigger::Destroyed});
}

TEST(AR_HuntingHounds, HuntingWolvesHavePlusOneOCNearTheirMasters) {
    const RecordEffect e = parsed("space_wolves/hunting_hounds").effects.front();
    ASSERT_TRUE(e.models.has_value());
    EXPECT_EQ(e.models->types.size(), 2u);
}

TEST(AR_AncientTactician, OnceATurnAStratagemOnThisUnitIsOneLess) {
    const RecordEffect e = parsed("space_wolves/ancient_tactician").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    EXPECT_TRUE(e.limit_army);
}

TEST(AR_BattleLustAndThunderousCharge, AfterChargingMoreAttacksOrSAndD) {
    GameState gs = battle({unit_of("Thunderwolf Cavalry", kSW)}, kSW);
    Unit& t = unit_named(gs, Side::A, "Thunderwolf Cavalry");
    EXPECT_EQ(record_shift(gs, t, t.models.front(), ModifiedValue::Damage, "Thunderous Charge", WeaponKind::Melee), 0);
    t.turn_flags.made_charge_move = true;
    EXPECT_EQ(record_shift(gs, t, t.models.front(), ModifiedValue::Damage, "Thunderous Charge", WeaponKind::Melee), 1);
    EXPECT_EQ(block<RecordModify>(parsed("space_wolves/battle_lust").effects.front()).modifier.amount, DiceExpr::fixed(2));
}

TEST(AR_BestialRage, ASurgeMoveAfterLosingAWound) {
    EXPECT_EQ(block<RecordSurge>(parsed("space_wolves/bestial_rage").effects.front()).condition, SurgeCondition::LostWound);
}

TEST(AR_CunningHunters, PlusOneSAndAPWhileOnAnObjective) {
    EXPECT_EQ(parsed("space_wolves/cunning_hunters").effects.front().blocks.size(), 2u);
}

TEST(AR_DeadlyStalkers, PlusOneToWoundAnIsolatedTarget) {
    const RecordModify m = block<RecordModify>(parsed("space_wolves/deadly_stalkers").effects.front());
    EXPECT_EQ(m.value, ModifiedValue::WoundRoll);
    EXPECT_TRUE(m.attacks.target.near_none);
}

TEST(AR_FervourOfTheAncients, PlusOneToAdvanceAndChargeWithin6) {
    const RecordEffect e = parsed("space_wolves/fervour_of_the_ancients").effects.front();
    EXPECT_EQ(e.aura.range_in, 6);
    EXPECT_EQ(e.blocks.size(), 2u);
}

TEST(AR_WarlordRules, ForceOfUntamedDestructionAndSupremeCommanderAreTheCataloguesWarlordRules) {
    for (const std::string file : {"space_wolves/force_of_untamed_destruction", "ultramarines/supreme_commander"}) {
        SCOPED_TRACE(file);
        EXPECT_EQ(block<RecordHandWritten>(parsed(file).effects.front()).name, "warlord_listed");
    }
    const auto rule = [](const std::string& chapter, const std::string& sheet) {
        for (const WarlordEntry& w : catalogue(chapter).warlord) {
            if (w.datasheet == sheet) return std::optional<WarlordRule>(w.rule);
        }
        return std::optional<WarlordRule>();
    };
    EXPECT_EQ(rule(kSW, "Murderfang"), std::optional<WarlordRule>(WarlordRule::Cannot));
    EXPECT_EQ(rule(kUM, "Roboute Guilliman"), std::optional<WarlordRule>(WarlordRule::Must));
}

TEST(AR_GuileOfTheWolfAndCodexAdept, EveryDoctrineAlwaysActive) {
    EXPECT_EQ(record_json("space_wolves/guile_of_the_wolf").at("effects"), record_json("ultramarines/codex_adept").at("effects"));
    GameState gs = battle({unit_of("Logan Grimnar", kSW)}, kSW);
    const Unit& l = unit_with(gs, Side::A, "Logan Grimnar");
    EXPECT_TRUE(doctrine_active(gs, l, "devastator"));
}

TEST(AR_HammerBlow, AMonsterOrVehicleHitIsSuppressed) {
    const RecordEffect e = parsed("space_wolves/hammer_blow").effects.front();
    EXPECT_TRUE(step<RecordSelect>(e, 0).hit);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextTurn);
}

TEST(AR_Oathbound, PlusOneToHitAndToWoundTheSlayersOath) {
    const RuleRecord r = parsed("space_wolves/oathbound");
    EXPECT_EQ(block<RecordModify>(r.effects.front(), 1).attacks.target.selected, "slayer's oath");
    EXPECT_EQ(step<RecordSelect>(parsed("space_wolves/slayers_oath").effects.front(), 0).as, "slayer's oath");
}

TEST(AR_NormalMovesInTheOpponentsMovementPhase, PredatoryInstinctAndKnightChampionOfMacragge) {
    GameState gs = battle({unit_of("Cato Sicarius", kUM, 30)}, kUM);
    Unit& cato = unit_with(gs, Side::A, "Cato Sicarius");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_below(gants, cato.models.front(), 6.0f);
    const std::uint32_t rec = record_index(gs, "Knight Champion of Macragge");
    detail::Trigger t = trigger_of(RecordTrigger::EndsMove, gants.id);
    t.move = MoveType::Normal;
    EXPECT_EQ(triggered_effects(at(gs, Stage::MoveUnits, Side::B), t, rec), std::set<std::uint32_t>{0});
    EXPECT_TRUE(triggered_effects(at(gs, Stage::MoveUnits, Side::A), t, rec).empty());
    row_below(*gs.find_unit(gants.id), gs.find_unit(cato.id)->models.front(), 10.0f);
    EXPECT_TRUE(triggered_effects(at(gs, Stage::MoveUnits, Side::B), t, rec).empty());
    EXPECT_EQ(record_json("space_wolves/predatory_instinct").at("effects").at(0).at("when"),
              record_json("ultramarines/knight_champion_of_macragge").at("effects").at(0).at("when"));
}

TEST(AR_TemperedFerocity, SustainedHitsAndHitRollsOfOneReRolledWithin6) {
    const RuleRecord r = parsed("space_wolves/tempered_ferocity");
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(block<RecordReroll>(r.effects[1]).attacks.target_within_in, 6);
}

TEST(AR_ViolentFury, TwinLinkedWithTwoMeleeWeapons) {
    const RecordEffect e = parsed("space_wolves/violent_fury").effects.front();
    ASSERT_TRUE(e.models.has_value());
    EXPECT_EQ(e.models->armed_at_least, 2);
}

TEST(AR_WarHowl, BloodClawsAndTheHeadtakerGiveTheirBonuses) {
    const RuleRecord r = parsed("space_wolves/war_howl");
    // D-270: a Blood Claws unit with its Pack Leader alone left, and a Headtakers unit of either model type.
    ASSERT_EQ(r.effects[0].while_unit->any_of.size(), 2u);
    EXPECT_EQ(r.effects[0].while_unit->any_of[1].has_models, std::vector<std::string>{"Blood Claw Pack Leader"});
    ASSERT_EQ(r.effects[1].while_unit->any_of.size(), 2u);
    EXPECT_EQ(r.effects[1].while_unit->any_of[1].has_models,
              std::vector<std::string>{"Wolf Guard Headtaker w/ paired weapons"});
}

TEST(AR_WindWalker, AssaultAndAnAdvanceRollSetToSix) {
    const RuleRecord r = parsed("space_wolves/wind_walker");
    EXPECT_EQ(block<RecordSetRoll>(r.effects[1]).value, 6);
}

TEST(AR_DeathTotem, OneRecordForBothWulfenDatasheets) {
    EXPECT_EQ(record_json("space_wolves/death_totem").at("source").at("datasheets").size(), 2u);
}

TEST(AR_HighRunePriestNjal, MurderousHurricaneStormCallerAndTempestsWrath) {
    const RuleRecord r = parsed("space_wolves/high_rune_priest_njal");
    ASSERT_EQ(r.effects.size(), 4u);
    EXPECT_TRUE(block<RecordOverwatch>(r.effects[1]).forbidden);
    EXPECT_EQ(block<RecordModify>(r.effects[2]).value, ModifiedValue::DetectionRange);
    EXPECT_EQ(r.effects[3].lifetime, RuleLifetime::UntilYourNextTurn);
}

// ==== Ultramarines, White Scars ====

TEST(AR_GloryOfUltramar, ASurgeMoveOfD6AfterLosingAModel) {
    EXPECT_EQ(block<RecordSurge>(parsed("ultramarines/glory_of_ultramar").effects.front()).distance, (DiceExpr{1, 6, 0}));
}

TEST(AR_HonourOrDeath, HeroicInterventionForOneLess) {
    const RecordEffect e = parsed("ultramarines/honour_or_death").effects.front();
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(-1));
    EXPECT_FALSE(e.cost_regardless);
}

TEST(AR_PressTheAttack, SustainedHitsAgainstNonMonstersOrEveryTargetWithTheAssaultDoctrine) {
    const RuleRecord r = parsed("ultramarines/press_the_attack");
    EXPECT_EQ(block<RecordGrant>(r.effects[0]).attacks.target.not_keywords, (std::vector<std::string>{"MONSTER", "VEHICLE"}));
    EXPECT_EQ(block<RecordGrant>(r.effects[1]).weapons, std::optional<WeaponKind>(WeaponKind::Melee));
}

TEST(AR_PrimarchOfTheXIII, FriendlyUnitsWithin6ReRollHitAndWoundRollsOfOne) {
    const RecordEffect e = parsed("ultramarines/primarch_of_the_xiii_aura").effects.front();
    EXPECT_EQ(e.aura.range_in, 6);
    EXPECT_EQ(e.blocks.size(), 2u);
}

TEST(AR_RighteousFury, OnceABattlePlusOneSAndAHealWhenItHasFought) {
    const RuleRecord r = parsed("ultramarines/righteous_fury");
    ASSERT_EQ(r.effects.size(), 3u);
    EXPECT_EQ(r.effects[0].limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(step<RecordHeal>(r.effects[1], 0).amount, (DiceExpr{1, 3, 0}));
    EXPECT_EQ(step<RecordHeal>(r.effects[2], 0).amount, (DiceExpr{2, 3, 0}));
}

TEST(AR_StrategiumCommand, UpToThreeUnitsRedeployedIntoReservesRegardless) {
    const RecordRedeploy r = step<RecordRedeploy>(parsed("ultramarines/strategium_command").effects.front(), 0);
    EXPECT_EQ(r.up_to, 3);
    EXPECT_TRUE(r.reserves);
}

TEST(AR_ThunderhawkInsertion, AGravisPhobosOrTacticusUnitHasDeepStrike) {
    const RuleRecord r = parsed("ultramarines/thunderhawk_insertion");
    ASSERT_TRUE(r.muster.has_value());
    EXPECT_EQ(r.muster->select.front().units.any_keywords.size(), 3u);
}

TEST(AR_VeteranBodyguard, TheAttachedCharactersHaveFeelNoPain4Plus) {
    const RecordEffect e = parsed("ultramarines/veteran_bodyguard").effects.front();
    ASSERT_TRUE(e.models.has_value());
    EXPECT_EQ(e.models->keywords, std::vector<std::string>{"CHARACTER"});
}

TEST(AR_ChiefLibrarianTigurius, PrescienceAndTelepathicAssault) {
    const RuleRecord r = parsed("ultramarines/chief_librarian_tigurius");
    ASSERT_EQ(r.effects.size(), 3u);
    EXPECT_EQ(r.effects[1].psychic_level, 2);
    EXPECT_TRUE(step<RecordMortalWounds>(r.effects[2], 2).psychic);
}

TEST(AR_ForTheKhanAndSpearOfChogoris, AssaultRangedWeaponsAndMore) {
    const RuleRecord k = parsed("white_scars/for_the_khan");
    EXPECT_EQ(k.effects.front().blocks.size(), 2u);
    const RuleRecord s = parsed("white_scars/spear_of_chogoris");
    EXPECT_EQ(s.effects.size(), 2u);
    GameState gs = battle({unit_of("Suboden Khan", kWS)}, kWS);
    const Unit& u = unit_with(gs, Side::A, "Suboden Khan");
    EXPECT_TRUE(record_eligible_after(gs, u, true, MoveType::Advance));
}

TEST(AR_SkilledRiders, MobileKeyword) {
    EXPECT_EQ(first_block(record_json("white_scars/skilled_riders")).at("grant").at("keyword"), "MOBILE");
}

// ==== The client words every record (M169_Cards sweeps the files) ====

TEST(D196_Forms, TheNewFormsRoundTripAndTheirStateIsWrittenOnlyWhenSet) {
    for (const std::string file : {"black_templars/exploit_their_cowardice", "dark_angels/storm_of_vengeance",
                                   "blood_angels/chief_librarian_mephiston", "space_wolves/high_king_of_fenris",
                                   "black_templars/chosen_of_the_emperor"}) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    }
}
