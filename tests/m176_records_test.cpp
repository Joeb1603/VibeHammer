// M176 (D-192): the chapters' detachments, part 1: Black Templars (Vow-Sworn Crusaders, Fist of the God-Emperor, Marshal's
// Household), Blood Angels (Angelic Inheritors, Encarmine Speartip, Wrath of the Doomed), Dark Angels (Inner Circle Task
// Force, Wrath of the Rock, Darkflight Pursuit) and Space Wolves (Champions of Fenris, Saga of the Beastslayer, Saga of the
// Great Wolf): 90 records in data/rules/imperium_{black_templars,blood_angels,dark_angels,space_wolves,imperial_fists}/
// (Unyielding Might, Ceramite Sentinels' copy of Lion's Will, read for the Imperial Fists' catalogue by its key).
// DEVOUT PUSH and Singular Will wait for M181 (a pile-in or consolidation move of up to D3+3"). The record forms they
// needed (D-192): a has_shot TARGET the attacks targeted (F1), an army's choice read for every unit (F2), a choice of the
// objective markers alone (F3), a model set back up with N wounds (F4), a selection of every unit of a filter (F5), a
// TARGET its falling-back enemy unit was engaged with (F6), a fight on death's modifier read where its unit stands (F7)
// and a stratagem on a unit in Strategic Reserves that bars a charge once it is set up (F8).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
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
#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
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
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::add_test_record;
using wh40k::test::attack_profile;
using wh40k::test::build;
using wh40k::test::csm_strike_force;
using wh40k::test::decider;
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
    ArmyList l{"M176", id, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    if (!enhancement.empty()) l.units[0].enhancement = ArmyEnhancement{enhancement, detachment, std::string("Chaplain")};
    return l;
}

const std::string kBT = "imperium_black_templars";
const std::string kBA = "imperium_blood_angels";
const std::string kDA = "imperium_dark_angels";
const std::string kSW = "imperium_space_wolves";

// ---- the units ----

Json chapter_unit(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json(file + ".json", models, x);
}
Json chaplain(float x = 50.0f) {
    return chapter_unit("imperium_space_marines/chaplain", {{"Chaplain", 1, {"Absolvor bolt pistol", "Crozius arcanum"}}}, x);
}
Json sword_brethren(float x = 10.0f) {
    return chapter_unit("imperium_black_templars/sword_brethren_squad", {{"Sword Brother", 5, {"Heavy Bolt Pistol", "Chainsword"}}},
                        x);
}
Json ba_captain(float x = 20.0f) {
    return chapter_unit("imperium_blood_angels/blood_angels_captain",
                        {{"Blood Angels Captain", 1, {"Master-crafted Chainsword", "Heavy Bolt Pistol"}}}, x);
}
Json deathwing(float x = 10.0f) {
    return chapter_unit("imperium_dark_angels/deathwing_terminator_squad",
                        {{"Deathwing Sergeant", 1, {"Storm bolter", "Power fist"}},
                         {"Deathwing Terminator", 4, {"Storm bolter", "Power fist"}}},
                        x);
}
Json blood_claws(float x = 10.0f) {
    return chapter_unit("imperium_space_wolves/blood_claws",
                        {{"Blood Claw Pack Leader", 1, {"Bolt pistol", "Chainsword"}}, {"Blood Claw", 9, {"Chainsword", "Bolt pistol"}}},
                        x);
}
Json grey_hunters(float x = 30.0f) {
    return chapter_unit("imperium_space_wolves/grey_hunters",
                        {{"Grey Hunter Pack Leader", 1, {"Bolt Carbine", "Chainsword", "Bolt pistol"}},
                         {"Grey Hunter", 9, {"Bolt Carbine", "Bolt pistol", "Chainsword"}}},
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

// Side A the chapter's army (the detachment's, and the enhancement's when given), side B the stock Tyranids.
GameState chapter_battle(const std::string& id, const std::string& detachment, const std::vector<Json>& a,
                         const std::vector<Json>& b = {termagants()}, const std::string& enhancement = {}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    add_army_rules(scenario, chapter_list(id, detachment, enhancement), tyranids_strike_force(), factions().all,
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

bool rerolls(const GameState& gs, const Unit& unit, RecordRoll roll) { return !record_roll_rules(gs, unit, nullptr, roll).empty(); }

template <class T>
bool has_attack_ability(const AttackProfile& p) {
    return std::any_of(p.attack_time_abilities.begin(), p.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<T>(a); });
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

UnitId id_of(GameState& gs, Side side, const std::string& type) { return unit_with(gs, side, type).id; }

const Json& first_block(const Json& record, std::size_t effect = 0) { return record.at("effects").at(effect).at("do").at(0); }

// The 90 records of M176, by "<catalogue>/<file>".
const std::vector<std::string>& m176_files() {
    static const std::vector<std::string> files{
        "black_templars/angels_defiant", "black_templars/augury_servo_host", "black_templars/avowed_destruction",
        "black_templars/blade_of_detestation", "black_templars/consecrating_aura", "black_templars/doctrinal_flexibility",
        "black_templars/dread_crusaders", "black_templars/faith_fuelled_resolve", "black_templars/fervent_exemplars",
        "black_templars/fist_of_the_god_emperor", "black_templars/for_the_emperors_honour",
        "black_templars/heresy_begets_retribution", "black_templars/incendiary_animus",
        "black_templars/inheritors_of_sigismund", "black_templars/oathbound_exemplar", "black_templars/pious_enmity",
        "black_templars/righteous_fervour", "black_templars/slayers_of_abominations", "black_templars/spoor_of_the_unholy",
        "black_templars/templar_vows", "black_templars/unsparing_execution", "black_templars/zealous_vanguard",
        "blood_angels/angelic_executioner", "blood_angels/blazing_icon", "blood_angels/blinding_blurs_of_vengeance",
        "blood_angels/death_begets_vengeance", "blood_angels/focused_fury", "blood_angels/in_the_shadow_of_great_wings",
        "blood_angels/inexorable_valour", "blood_angels/instant_of_grace", "blood_angels/instinctive_interception",
        "blood_angels/judgement_of_the_golden_host", "blood_angels/legacy_of_the_angel", "blood_angels/measured_strategist",
        "blood_angels/no_barrier_to_retribution", "blood_angels/on_the_archtraitors_bridge",
        "blood_angels/ordained_sacrifice", "blood_angels/prescient_flash", "blood_angels/rage_fuelled_response",
        "blood_angels/sanguinius_fury", "blood_angels/shadow_of_abomination", "blood_angels/strike_now_for_glory",
        "blood_angels/unto_death", "blood_angels/unto_the_burning_skies", "blood_angels/wrath_of_angels",
        "dark_angels/ancient_weapons", "dark_angels/black_winged_vigilance", "dark_angels/champion_of_the_deathwing",
        "dark_angels/deathwing_assault", "dark_angels/dutiful_tenacity", "dark_angels/duty_unto_death",
        "dark_angels/in_sacrifice_victory", "dark_angels/inescapable_justice", "dark_angels/knights_of_iron",
        "dark_angels/lions_will", "dark_angels/lord_of_the_ravenwing", "dark_angels/nightforged_battery",
        "dark_angels/relic_teleportarium", "dark_angels/relics_of_the_dark_age", "dark_angels/skyborne_surveillance",
        "dark_angels/tactical_mastery_wrath_of_the_rock", "dark_angels/tempered_in_battle_wrath_of_the_rock",
        "dark_angels/thundercowl_turbines", "dark_angels/vowed_target", "dark_angels/we_are_vengeance",
        "dark_angels/wings_of_shadow", "dark_angels/wrath_of_the_lion", "imperial_fists/unyielding_might",
        "space_wolves/a_giant_amongst_giants", "space_wolves/battle_instincts", "space_wolves/birth_of_a_saga",
        "space_wolves/champions_guidance", "space_wolves/chariots_of_the_storm", "space_wolves/co_ordinated_strike",
        "space_wolves/eye_of_the_pack", "space_wolves/fangs_of_the_pack", "space_wolves/fenrisian_ferocity",
        "space_wolves/grimnars_command", "space_wolves/grimnars_mark", "space_wolves/heroic_resolve",
        "space_wolves/howlmaw", "space_wolves/hunters_guile", "space_wolves/impetuosity",
        "space_wolves/legendary_slayers", "space_wolves/preyslayer", "space_wolves/skjalds_foretelling",
        "space_wolves/the_great_wolf_watches", "space_wolves/unbridled_ferocity", "space_wolves/wolf_totems",
        "space_wolves/wolf_touched"};
    return files;
}


}  // namespace

// ==== The survey: every M176 row is applied (DEVOUT PUSH and Singular Will by M181, D-198) ====

TEST(D192_Survey, EveryM176RowIsAppliedByItsRecord) {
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
        if (row.at("record") != "M176") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        ASSERT_NE(it, status.end());
        for (const std::string& s : it->second) EXPECT_EQ(s, "record");
        ++applied;
    }
    EXPECT_EQ(rows, 91);
    EXPECT_EQ(applied, 91);
}

TEST(D192_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m176_files().size(), 90u);
    for (const std::string& file : m176_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

TEST(D192_Survey, EveryKeyHasOneRecord) {
    std::set<std::string> keys;
    for (const std::string& file : m176_files()) {
        const RuleRecord r = parsed(file);
        EXPECT_TRUE(keys.insert(r.key.id).second) << file << ": a key has one record";
    }
}

// Each detachment's rules, enhancements and stratagems are records in a battle of its chapter (attached when it is built).
TEST(D192_Survey, EveryDetachmentsRulesAreInPlayInABattleOfItsChapter) {
    const std::vector<std::pair<std::string, std::string>> detachments{
        {kBT, "Vow-Sworn Crusaders"},  {kBT, "Fist of the God-Emperor"}, {kBT, "Marshal's Household"},
        {kBA, "Angelic Inheritors"},   {kBA, "Encarmine Speartip"},      {kBA, "Wrath of the Doomed"},
        {kDA, "Inner Circle Task Force"}, {kDA, "Wrath of the Rock"},    {kDA, "Darkflight Pursuit"},
        {kSW, "Champions of Fenris"},  {kSW, "Saga of the Beastslayer"}, {kSW, "Saga of the Great Wolf"}};
    for (const auto& [id, detachment] : detachments) {
        SCOPED_TRACE(detachment);
        const GameState gs = chapter_battle(id, detachment, {chaplain()});
        ASSERT_TRUE(records_in_play(gs));
        // Its rule and its stratagems (at least the rule and three): every one a record (DEVOUT PUSH and Master of
        // Wolves, the survey's M181 row from the start, are M181's: D-198).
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

// The chapters' restriction ("it cannot include any ADEPTUS ASTARTES units drawn from any other Chapter", AS1): the nine
// detachment rules of the Black Templars, Blood Angels and Dark Angels, and M181's Master of Wolves (D-198); none on the
// other Space Wolves' rules (their texts say none).
TEST(D192_Survey, TheChaptersRestrictionIsOnEveryDetachmentRuleThatSaysSo) {
    const std::vector<std::pair<std::string, std::string>> rules{
        {"black_templars/templar_vows", "BLACK TEMPLARS"},          {"black_templars/fist_of_the_god_emperor", "BLACK TEMPLARS"},
        {"black_templars/faith_fuelled_resolve", "BLACK TEMPLARS"}, {"blood_angels/legacy_of_the_angel", "BLOOD ANGELS"},
        {"blood_angels/sanguinius_fury", "BLOOD ANGELS"},           {"blood_angels/wrath_of_angels", "BLOOD ANGELS"},
        {"dark_angels/vowed_target", "DARK ANGELS"},                {"dark_angels/dutiful_tenacity", "DARK ANGELS"},
        {"dark_angels/black_winged_vigilance", "DARK ANGELS"},      {"space_wolves/master_of_wolves", "SPACE WOLVES"}};
    for (const auto& [file, own] : rules) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(file);
        ASSERT_TRUE(r.muster.has_value());
        ASSERT_EQ(r.muster->cannot_include.size(), 1u);
        const RecordUnitFilter& f = r.muster->cannot_include.front();
        EXPECT_EQ(f.keywords, std::vector<std::string>{"ADEPTUS ASTARTES"});
        EXPECT_EQ(f.any_keywords.size(), 12u);
        EXPECT_EQ(std::count(f.any_keywords.begin(), f.any_keywords.end(), own), 0);
    }
    for (const std::string& file : {"space_wolves/legendary_slayers", "space_wolves/the_great_wolf_watches"}) {
        EXPECT_FALSE(parsed(file).muster.has_value()) << file;
    }
}

// ==== Black Templars ====

TEST(AR_TemplarVows, AVowChosenAtTheStartOfTheBattleHoldsForTheArmy) {
    const Json j = record_json("black_templars/templar_vows");
    EXPECT_EQ(j.at("effects").size(), 5u);
    EXPECT_EQ(first_block(j).at("choose").at("names").size(), 3u);
    GameState gs = chapter_battle(kBT, "Vow-Sworn Crusaders", {sword_brethren()}, {carnifex()});
    Unit& s = unit_with(gs, Side::A, "Sword Brother");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    const int before = attack_profile(gs, s.models.front(), "Chainsword", c, kFighting).wound_modifier;
    // Accept Any Challenge (the second vow), chosen by the army (F2: an entry with no unit).
    ActiveRuleEffect vow;
    vow.record = record_index(gs, "Templar Vows");
    vow.effect = 0;
    vow.side = Side::A;
    vow.name = "templar vow";
    vow.option = 1;
    gs.rule_effects.push_back(vow);
    EXPECT_EQ(attack_profile(gs, s.models.front(), "Chainsword", c, kFighting).wound_modifier, before + 1);
    gs.rule_effects.back().option = 0;  // Abhor the Witch: no wound modifier
    EXPECT_EQ(attack_profile(gs, s.models.front(), "Chainsword", c, kFighting).wound_modifier, before);
}

TEST(AR_FistOfTheGodEmperor, CrusaderSquadsSurgeToAnObjectiveInstead) {
    EXPECT_EQ(first_block(record_json("black_templars/fist_of_the_god_emperor")).at("surge_options").at("objective"), "instead");
}

TEST(AR_FaithFuelledResolve, SwordBrethrenOnAnObjectiveHavePlusOneAttack) {
    const RuleRecord r = parsed("black_templars/faith_fuelled_resolve");
    ASSERT_TRUE(r.effects.front().while_unit);
    EXPECT_EQ(r.effects.front().while_unit->objective, RecordObjectiveRange::Any);
}

TEST(AR_OathboundExemplar, TheUnitCanStartActionsAfterAdvancingOrFallingBack) {
    EXPECT_EQ(first_block(record_json("black_templars/oathbound_exemplar")).at("eligible").at("action").size(), 2u);
}

TEST(AR_RighteousFervour, TheUnitCanReRollAdvanceRolls) {
    EXPECT_EQ(first_block(record_json("black_templars/righteous_fervour")).at("reroll").at("roll"), "advance");
}

TEST(AR_FerventExemplars, TheUnitHasPlusOneToChargeRolls) {
    EXPECT_EQ(first_block(record_json("black_templars/fervent_exemplars")).at("modify").at("value"), "charge");
}

TEST(AR_InheritorsOfSigismund, TheUnitHasFightsFirst) {
    EXPECT_EQ(first_block(record_json("black_templars/inheritors_of_sigismund")).at("grant").at("core_ability"), "Fights First");
}

TEST(AR_AuguryServoHost, AVisibleEnemyUnitWithin18LosesCoverThisPhase) {
    const RuleRecord r = parsed("black_templars/augury_servo_host");
    EXPECT_TRUE(r.effects.front().optional);
    EXPECT_EQ(record_json("black_templars/augury_servo_host").at("effects").at(0).at("do").at(1), Json({{"no_cover", Json::object()}}));
}

TEST(AR_ConsecratingAura, TheUnitHasA5PlusInvulnerableSave) {
    EXPECT_EQ(first_block(record_json("black_templars/consecrating_aura")).at("modify").at("set"), 5);
}

TEST(AR_IncendiaryAnimus, MeleeAttacksHavePlusOneS) {
    EXPECT_EQ(first_block(record_json("black_templars/incendiary_animus")).at("modify").at("value"), "S");
}

TEST(AR_ZealousVanguard, TheUnitHasScouts6) {
    EXPECT_EQ(first_block(record_json("black_templars/zealous_vanguard")).at("grant").at("core_ability"), "Scouts 6\"");
}

TEST(AR_AngelsDefiant, AttacksWithSGreaterThanTAtTheCrusadersHaveMinusOneToWound) {
    const Json m = first_block(record_json("black_templars/angels_defiant")).at("modify");
    EXPECT_EQ(m.at("subtract"), 1);
    EXPECT_TRUE(m.at("attacks").at("s_greater_than_t").get<bool>());
}

TEST(AR_AvowedDestruction, LethalHitsOrSustainedHits1) {
    EXPECT_EQ(first_block(record_json("black_templars/avowed_destruction")).at("choose").size(), 2u);
}

TEST(AR_DoctrinalFlexibility, ACrusaderSquadMakesADoctrineActive) {
    EXPECT_TRUE(first_block(record_json("black_templars/doctrinal_flexibility")).contains("doctrine"));
}

TEST(AR_BladeOfDetestation, AfterAChargeAD6PerModelEngagedAtMostSixMortalWounds) {
    const Json p = record_json("black_templars/blade_of_detestation").at("effects").at(0).at("do").at(1).at("pool");
    EXPECT_EQ(p.at("on"), 4);
    EXPECT_EQ(p.at("max_mortal_wounds"), 6);
}

TEST(AR_SlayersOfAbominations, MeleeAttacksAtMonstersAndVehiclesHavePlusTwoS) {
    EXPECT_EQ(first_block(record_json("black_templars/slayers_of_abominations")).at("modify").at("add"), 2);
}

TEST(AR_UnsparingExecution, AFallingBackEnemyNearSwordBrethrenTakesHarderDesperateEscapes) {
    const RuleRecord r = parsed("black_templars/unsparing_execution");
    ASSERT_TRUE(r.stratagem.has_value());
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 2);
}

TEST(AR_DreadCrusaders, AnEnemyChargingTakesABattleShockTestAtMinusOne) {
    const RuleRecord r = parsed("black_templars/dread_crusaders");
    EXPECT_TRUE(r.stratagem->target.charge_target);
}

TEST(AR_ForTheEmperorsHonour, MeleeWeaponsHavePrecision) {
    EXPECT_EQ(first_block(record_json("black_templars/for_the_emperors_honour")).at("grant").at("weapon_ability"), "Precision");
}

TEST(AR_HeresyBegetsRetribution, AnInfantryUnitWithin8SurgesD6) {
    EXPECT_EQ(parsed("black_templars/heresy_begets_retribution").stratagem->target.near_trigger_unit, 8);
}

TEST(AR_PiousEnmity, HitRollsOfOneReRolledOrAgainstMonstersAndVehiclesWoundRollsToo) {
    EXPECT_EQ(first_block(record_json("black_templars/pious_enmity")).at("choose").at(1).size(), 2u);
}

TEST(AR_SpoorOfTheUnholy, TheUnitIgnoresModifiersToBsWsAndHitRolls) {
    const Json d = record_json("black_templars/spoor_of_the_unholy").at("effects").at(0).at("do");
    EXPECT_EQ(d.size(), 2u);
    EXPECT_TRUE(d.at(0).contains("ignore_modifiers"));
}

// ==== Blood Angels ====

TEST(AR_LegacyOfTheAngel, BloodAngelsCharactersReRollHitAndWoundRollsOfOne) {
    GameState gs = chapter_battle(kBA, "Angelic Inheritors", {ba_captain(), chaplain()});
    EXPECT_TRUE(rerolls(gs, unit_with(gs, Side::A, "Blood Angels Captain"), RecordRoll::Hit));
    EXPECT_TRUE(rerolls(gs, unit_with(gs, Side::A, "Blood Angels Captain"), RecordRoll::Wound));
    // The generic Chaplain has no BLOOD ANGELS keyword (D-192: "Blood Angels CHARACTER units" read literally).
    EXPECT_FALSE(rerolls(gs, unit_with(gs, Side::A, "Chaplain"), RecordRoll::Hit));
}

TEST(AR_WrathOfAngels, TheTacticalDoctrineIsAlwaysActiveForSanguinaryGuard) {
    EXPECT_EQ(first_block(record_json("blood_angels/wrath_of_angels")).at("doctrine_active"), Json::array({"tactical"}));
}

TEST(AR_SanguiniusFury, TheAssaultDoctrineIsActiveForDeathCompanyInEveryPhaseAndNoOther) {
    const Json j = record_json("blood_angels/sanguinius_fury");
    EXPECT_EQ(first_block(j).at("doctrine").at("doctrines"), Json::array({"assault"}));
    EXPECT_EQ(first_block(j, 1).at("doctrine_never").size(), 2u);
}

TEST(AR_BlazingIcon, NoFireOverwatchAtTheUnit) {
    EXPECT_TRUE(first_block(record_json("blood_angels/blazing_icon")).at("overwatch").at("forbidden").get<bool>());
}

// F4: a model set back up with N wounds remaining.
TEST(AR_OrdainedSacrifice, OnceABattleTheBearerIsSetBackUpOnA2PlusWithThreeWounds) {
    const RuleRecord r = parsed("blood_angels/ordained_sacrifice");
    EXPECT_EQ(r.effects.front().limit, RuleLimit::OncePerBattle);
    const RecordSetBackUp& s = std::get<RecordSetBackUp>(r.effects.front().blocks.front());
    EXPECT_EQ(s.on, 2);
    EXPECT_EQ(s.wounds, 3);
}

TEST(AR_PrescientFlash, TheUnitHasScouts6) {
    EXPECT_EQ(first_block(record_json("blood_angels/prescient_flash")).at("grant").at("core_ability"), "Scouts 6\"");
}

TEST(AR_UntoDeath, OnceABattleTheUnitReRollsAdvanceAndChargeRollsThisTurn) {
    const RuleRecord r = parsed("blood_angels/unto_death");
    EXPECT_EQ(r.effects.front().limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(r.effects.front().blocks.size(), 2u);
}

TEST(AR_AngelicExecutioner, WhenSelectedToFightLethalHitsOrSustainedHits1) {
    EXPECT_EQ(first_block(record_json("blood_angels/angelic_executioner")).at("choose").size(), 2u);
}

TEST(AR_ShadowOfAbomination, OnceABattleTheBearersMeleeAttacksHavePlusOneDamage) {
    const RuleRecord r = parsed("blood_angels/shadow_of_abomination");
    EXPECT_TRUE(r.effects.front().optional);
    EXPECT_EQ(r.effects.front().limit, RuleLimit::OncePerBattle);
}

TEST(AR_InstinctiveInterception, HeroicInterventionCostsOneLess) {
    EXPECT_EQ(first_block(record_json("blood_angels/instinctive_interception")).at("cp").at("stratagems"),
              Json::array({"HeroicIntervention"}));
}

TEST(AR_OnTheArchtraitorsBridge, TheBearersMeleeAttacksHavePlusTwoA) {
    EXPECT_EQ(first_block(record_json("blood_angels/on_the_archtraitors_bridge")).at("modify").at("add"), 2);
}

TEST(AR_FocusedFury, LethalHitsOrLethalHitsAndLanceForCharacters) {
    EXPECT_EQ(first_block(record_json("blood_angels/focused_fury")).at("choose").at(1).size(), 2u);
}

TEST(AR_InTheShadowOfGreatWings, ACharacterTargetedHasStealthAndMinusThreeDetection) {
    EXPECT_EQ(record_json("blood_angels/in_the_shadow_of_great_wings").at("effects"),
              record_json("blood_angels/blinding_blurs_of_vengeance").at("effects"));
}

TEST(AR_BlindingBlursOfVengeance, SanguinaryGuardTargetedHaveStealthAndMinusThreeDetection) {
    EXPECT_TRUE(parsed("blood_angels/blinding_blurs_of_vengeance").stratagem->target.targeted);
}

TEST(AR_InstantOfGrace, AnInfantryUnitIsACharacterUntilYourNextCommandPhase) {
    EXPECT_EQ(first_block(record_json("blood_angels/instant_of_grace")).at("grant").at("keyword"), "CHARACTER");
}

TEST(AR_MeasuredStrategist, ACharacterUnitMakesADoctrineActive) {
    EXPECT_TRUE(first_block(record_json("blood_angels/measured_strategist")).contains("doctrine"));
}

TEST(AR_StrikeNowForGlory, RangedWeaponsHaveSustainedHits1) {
    EXPECT_EQ(first_block(record_json("blood_angels/strike_now_for_glory")).at("grant").at("weapon_ability"), "Sustained Hits 1");
}

TEST(AR_UntoTheBurningSkies, TheSanguinorOrAnUnengagedJumpPackUnitIntoStrategicReserves) {
    EXPECT_EQ(parsed("blood_angels/unto_the_burning_skies").stratagem->target.units.any_of.size(), 2u);
}

// F6: a TARGET its falling-back enemy unit was engaged with.
TEST(AR_InexorableValour, SanguinaryGuardLeftByAFallingBackEnemyMovesD3Plus3) {
    const RuleRecord r = parsed("blood_angels/inexorable_valour");
    EXPECT_TRUE(r.stratagem->target.fell_back_from);
    EXPECT_TRUE(r.stratagem->target.unengaged);
}

TEST(AR_JudgementOfTheGoldenHost, AfterAChargeAD6PerModelEngagedMortalWoundOnA3Plus) {
    EXPECT_EQ(record_json("blood_angels/judgement_of_the_golden_host").at("effects").at(0).at("do").at(1).at("pool").at("on"), 3);
}

TEST(AR_DeathBegetsVengeance, TheDestroyerIsHatedForTheBattle) {
    // M181b (D-199, F6): "TARGET: That enemy unit": the enemy unit that destroyed it is the stratagem's TARGET, its
    // effect for the battle (D-192's reading, a selection of the destroyer, replaced).
    const Json r = record_json("blood_angels/death_begets_vengeance");
    EXPECT_TRUE(r.at("target").at("destroyer").get<bool>());
    EXPECT_EQ(r.at("target").at("units").at("side"), "enemy");
    EXPECT_EQ(r.at("effects").at(0).at("for"), "battle");
    EXPECT_EQ(first_block(r).at("modify").at("attacks").at("attacker").at("keywords"), Json::array({"DEATH COMPANY"}));
}

TEST(AR_NoBarrierToRetribution, DeathCompanyDreadnoughtsGainMobile) {
    EXPECT_EQ(first_block(record_json("blood_angels/no_barrier_to_retribution")).at("grant").at("keyword"), "MOBILE");
    // "selected to make a normal/advance/charge move": the WHEN's moves are its selected_to_move moment's, so a charge
    // declaration (which has no move type) is its moment too, and a Fall Back move is not.
    const Json dread = chapter_unit("imperium_blood_angels/death_company_dreadnought",
                                    {{"Death Company Dreadnought", 1, {"Twin Icarus ironhail heavy stubber", "Twin Heavy Bolter"}}},
                                    10.0f);
    GameState gs = at(chapter_battle(kBA, "Wrath of the Doomed", {dread}), Stage::Charge, Side::A);
    const UnitId d = id_of(gs, Side::A, "Death Company Dreadnought");
    EXPECT_EQ(use_problem(gs, Side::A, "NO BARRIER TO RETRIBUTION", moment(WindowTiming::AfterChargeDeclared, d), d), "");
    gs.flow.stage = Stage::MoveUnits;
    StratagemMoment m = moment(WindowTiming::AfterSelectedToMove, d);
    m.move = MoveType::Advance;
    EXPECT_EQ(use_problem(gs, Side::A, "NO BARRIER TO RETRIBUTION", m, d), "");
    m.move = MoveType::FallBack;
    EXPECT_NE(use_problem(gs, Side::A, "NO BARRIER TO RETRIBUTION", m, d), "");
}

// F1: a has_shot TARGET the attacks targeted.
TEST(AR_RageFuelledResponse, AnUnengagedDeathCompanyUnitTheEnemyShotAtSurgesD6) {
    const RuleRecord r = parsed("blood_angels/rage_fuelled_response");
    EXPECT_EQ(r.stratagem->when.on, std::vector<RecordTrigger>{RecordTrigger::HasShot});
    EXPECT_TRUE(r.stratagem->target.targeted);
}

// ==== Dark Angels ====

// F2/F3: the army's choice of an objective marker, read for each enemy unit (D192_ArmyChoice below).
TEST(AR_VowedTarget, DeathwingInfantryHavePlusOneToWoundAtUnitsOnTheVowedObjective) {
    const RuleRecord r = parsed("dark_angels/vowed_target");
    EXPECT_EQ(r.effects.at(0).who, RecordWho::Army);
    const RecordChoose& c = std::get<RecordChoose>(r.effects.at(0).steps.front());
    EXPECT_EQ(c.options, 0u);
    EXPECT_TRUE(c.objectives);
}

TEST(AR_DutifulTenacity, AttacksWithSGreaterThanTAtInfantryOrMountedHaveMinusOneToWound) {
    GameState gs = chapter_battle(kDA, "Wrath of the Rock", {deathwing()}, {carnifex()});
    Unit& d = unit_with(gs, Side::A, "Deathwing Sergeant");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    EXPECT_EQ(attack_profile(gs, c.models.front(), "Carnifex scything talons", d, kFighting).wound_modifier, -1);
}

TEST(AR_BlackWingedVigilance, RavenwingFlyIgnoresCoverAndOutridersAreBattleline) {
    const RuleRecord r = parsed("dark_angels/black_winged_vigilance");
    ASSERT_EQ(r.muster->keywords.size(), 1u);
    EXPECT_EQ(first_block(record_json("dark_angels/black_winged_vigilance")).at("grant").at("weapon_ability"), "Ignores Cover");
}

TEST(AR_ChampionOfTheDeathwing, SustainedHitsAtUnitsOnTheVowedObjective) {
    EXPECT_EQ(first_block(record_json("dark_angels/champion_of_the_deathwing")).at("grant").at("attacks").at("target"),
              Json({{"objective", {{"chosen", "vowed objective"}}}}));
}

TEST(AR_NightforgedBattery, AttacksAndHazardRollsReRolled) {
    EXPECT_EQ(record_json("dark_angels/nightforged_battery").at("effects").at(0).at("do").size(), 2u);
}

TEST(AR_ThundercowlTurbines, TheUnitCanArriveFromTheFirstBattleRound) {
    EXPECT_EQ(record_json("dark_angels/thundercowl_turbines").at("effects"), record_json("dark_angels/deathwing_assault").at("effects"));
}

TEST(AR_DeathwingAssault, TheUnitCanArriveFromTheFirstBattleRound) {
    EXPECT_EQ(first_block(record_json("dark_angels/deathwing_assault")).at("set_up").at("from_round"), 1);
}

TEST(AR_AncientWeapons, TheBearersMeleeAttacksHavePlusTwoSAndApImproved) {
    EXPECT_EQ(record_json("dark_angels/ancient_weapons").at("effects").at(0).at("do").size(), 2u);
}

TEST(AR_LordOfTheRavenwing, TheUnitCanReRollChargeRolls) {
    EXPECT_EQ(first_block(record_json("dark_angels/lord_of_the_ravenwing")).at("reroll").at("roll"), "charge");
}

TEST(AR_TemperedInBattleWrathOfTheRock, AuraOneLeadershipDieReRolled) {
    EXPECT_EQ(record_json("dark_angels/tempered_in_battle_wrath_of_the_rock").at("effects").at(0).at("when").at("aura").at("range"), 6);
}

// F7: a fight on death's modifier read where its unit stands.
TEST(AR_DutyUntoDeath, AWorthyDeathPlusOneEngagedWithAnEnemyOnTheVowedObjective) {
    const Json j = record_json("dark_angels/duty_unto_death");
    EXPECT_EQ(Json(parse_rule_record(j, "t")), j);
    Json bad = j;
    bad["effects"][0]["do"][0]["fight_on_death"]["modifiers"][0]["if"] = Json{{"battle_shocked", true}};
    EXPECT_NE(record_refusal(bad), "accepted");
}

TEST(AR_RelicTeleportarium, ADeathwingUnitInReservesIsSetUpMoreThan6AwayAndCantCharge) {
    const RuleRecord r = parsed("dark_angels/relic_teleportarium");
    EXPECT_TRUE(r.stratagem->target.in_reserves);
    ASSERT_EQ(r.effects.front().blocks.size(), 2u);
    const RecordSetUpPermission& s = std::get<RecordSetUpPermission>(r.effects.front().blocks.at(0));
    EXPECT_TRUE(s.deep_strike);
    EXPECT_EQ(s.more_than_in, 6);
    EXPECT_TRUE(std::get<RecordIneligible>(r.effects.front().blocks.at(1)).charge);
}

TEST(AR_WrathOfTheLion, AfterAChargeAD6PerModelEngagedAtMostSixMortalWounds) {
    EXPECT_EQ(record_json("dark_angels/wrath_of_the_lion").at("effects").at(0).at("do").at(1).at("pool").at("max_mortal_wounds"), 6);
}

TEST(AR_InSacrificeVictory, ADestroyedUnitOnAnObjectiveSecuresIt) {
    const Json s = first_block(record_json("dark_angels/in_sacrifice_victory")).at("secure");
    EXPECT_TRUE(s.at("select").get<bool>());
    EXPECT_EQ(s.at("controlled"), "previous_phase");
}

// F11: "when a friendly DEATHWING unit within range of an objective is destroyed": the destroyed unit has no models, so
// the WHEN is measured from its last model as it was.
TEST(AR_InSacrificeVictory, TheDestroyedUnitIsMeasuredFromItsLastModel) {
    const Json knights = chapter_unit("imperium_dark_angels/deathwing_knights",
                                      {{"Deathwing Knight", 4, {"Mace of Absolution"}}, {"Knight Master", 1, {"Great Weapon of the Unforgiven"}}},
                                      10.0f);
    GameState gs = at(chapter_battle(kDA, "Wrath of the Rock", {knights}), Stage::Shoot, Side::B);
    const UnitId k = id_of(gs, Side::A, "Deathwing Knight");
    Model last = gs.find_unit(k)->models.front();
    Mission mission;
    mission.objectives.push_back(wh40k::test::objective_area("Rock", last.position, 3.0f));
    gs.mission = mission;
    gs.find_unit(k)->models.clear();  // just destroyed
    StratagemMoment m = moment(WindowTiming::AfterDestroyed, k);
    // Without its last model nothing of the unit is within range of an objective.
    EXPECT_NE(use_problem(gs, Side::A, "IN SACRIFICE, VICTORY", m, k).find("WHEN is not now"), std::string::npos);
    m.last_model = last;
    EXPECT_EQ(use_problem(gs, Side::A, "IN SACRIFICE, VICTORY", m, k).find("WHEN is not now"), std::string::npos);
    // Its last model away from the objective.
    last.position.x += 20.0f * MM_PER_INCH;
    m.last_model = last;
    EXPECT_NE(use_problem(gs, Side::A, "IN SACRIFICE, VICTORY", m, k).find("WHEN is not now"), std::string::npos);
}

TEST(AR_InescapableJustice, MeleeWeaponsHavePrecision) {
    EXPECT_EQ(record_json("dark_angels/inescapable_justice").at("effects"), record_json("black_templars/for_the_emperors_honour").at("effects"));
}

TEST(AR_KnightsOfIron, RavenwingGainMobile) {
    EXPECT_EQ(first_block(record_json("dark_angels/knights_of_iron")).at("grant").at("keyword"), "MOBILE");
}

TEST(AR_LionsWill, AUnitOnAnObjectiveHasPlusOneOcThisTurn) {
    EXPECT_EQ(parsed("dark_angels/lions_will").stratagem->target.units.objective, RecordObjectiveRange::Any);
}

TEST(AR_UnyieldingMight, IsLionsWillsText) {
    EXPECT_EQ(record_json("imperial_fists/unyielding_might").at("effects"), record_json("dark_angels/lions_will").at("effects"));
}

TEST(AR_RelicsOfTheDarkAge, RangedAttacksHavePlusTwoS) {
    EXPECT_EQ(first_block(record_json("dark_angels/relics_of_the_dark_age")).at("modify").at("add"), 2);
}

TEST(AR_TacticalMasteryWrathOfTheRock, ADeathwingOrRavenwingUnitMakesADoctrineActive) {
    EXPECT_TRUE(first_block(record_json("dark_angels/tactical_mastery_wrath_of_the_rock")).contains("doctrine"));
}

// F5: every unit of a filter selected.
TEST(AR_SkyborneSurveillance, EveryVisibleEnemyWithin6HasPlusThreeDetectionRange) {
    const RuleRecord r = parsed("dark_angels/skyborne_surveillance");
    const RecordSelect& s = std::get<RecordSelect>(r.effects.front().steps.front());
    EXPECT_TRUE(s.all);
}

TEST(AR_WeAreVengeance, AnUnengagedRavenwingFlyUnitTheEnemyShotAtMovesD3Plus3) {
    EXPECT_TRUE(parsed("dark_angels/we_are_vengeance").stratagem->target.targeted);
}

TEST(AR_WingsOfShadow, RavenwingTargetedHaveStealth) {
    EXPECT_EQ(first_block(record_json("dark_angels/wings_of_shadow")).at("grant").at("core_ability"), "Stealth");
}

// ==== Space Wolves ====

TEST(AR_LegendarySlayers, BloodClawsThunderwolvesAndWulfenHaveLethalHitsAtCharactersMonstersAndVehicles) {
    GameState gs = chapter_battle(kSW, "Saga of the Beastslayer", {blood_claws(), grey_hunters()}, {carnifex(), termagants(10)});
    Unit& b = unit_with(gs, Side::A, "Blood Claw Pack Leader");
    Unit& g = unit_with(gs, Side::A, "Grey Hunter Pack Leader");
    Unit& c = unit_with(gs, Side::B, "Carnifex");
    Unit& t = unit_with(gs, Side::B, "Termagants");
    EXPECT_TRUE(has_attack_ability<ability::LethalHits>(attack_profile(gs, b.models.front(), "Chainsword", c, kFighting)));
    EXPECT_FALSE(has_attack_ability<ability::LethalHits>(attack_profile(gs, b.models.front(), "Chainsword", t, kFighting)));
    EXPECT_FALSE(has_attack_ability<ability::LethalHits>(attack_profile(gs, g.models.front(), "Chainsword", c, kFighting)));
}

TEST(AR_TheGreatWolfWatches, OnceABattleRoundHeroicInterventionOneLessForACharacter) {
    const RuleRecord r = parsed("space_wolves/the_great_wolf_watches");
    EXPECT_EQ(r.effects.front().limit, RuleLimit::OncePerBattleRound);
}

TEST(AR_AGiantAmongstGiants, TheBearerHasPlusTwoWAndPlusOneMeleeS) {
    EXPECT_EQ(first_block(record_json("space_wolves/a_giant_amongst_giants")).at("modify").at("value"), "W");
}

TEST(AR_Preyslayer, TheUnitCanReRollChargeRolls) {
    EXPECT_EQ(record_json("space_wolves/preyslayer").at("effects"), record_json("dark_angels/lord_of_the_ravenwing").at("effects"));
}

TEST(AR_HuntersGuile, AfterDeploymentUpToThreeUnitsRedeployedIntoReservesToo) {
    EXPECT_EQ(first_block(record_json("space_wolves/hunters_guile")).at("redeploy").at("up_to"), 3);
}

TEST(AR_WolfTouched, TheUnitIsWulfenWithPlusTwoMove) {
    EXPECT_EQ(first_block(record_json("space_wolves/wolf_touched")).at("grant").at("keyword"), "WULFEN");
}

TEST(AR_ChariotsOfTheStorm, AfterDeploymentUpToThreeUnitsRedeployedIntoReservesToo) {
    EXPECT_TRUE(first_block(record_json("space_wolves/chariots_of_the_storm")).at("redeploy").at("reserves").get<bool>());
}

TEST(AR_GrimnarsMark, OnceABattleRoundRapidIngressOrHeroicInterventionOneLessRegardless) {
    const Json c = first_block(record_json("space_wolves/grimnars_mark")).at("cp");
    EXPECT_TRUE(c.at("regardless").get<bool>());
    EXPECT_EQ(c.at("stratagems").size(), 2u);
}

TEST(AR_Howlmaw, AnEnemyUnitWithin6TakesABattleShockTestAtMinusOne) {
    EXPECT_EQ(parsed("space_wolves/howlmaw").effects.front().limit, RuleLimit::OncePerTurn);
}

TEST(AR_SkjaldsForetelling, MeleeWeaponsHaveLance) {
    EXPECT_EQ(first_block(record_json("space_wolves/skjalds_foretelling")).at("grant").at("weapon_ability"), "Lance");
}

TEST(AR_BirthOfASaga, AUnitIsACharacterUntilYourNextCommandPhase) {
    EXPECT_EQ(first_block(record_json("space_wolves/birth_of_a_saga")).at("grant").at("keyword"), "CHARACTER");
}

TEST(AR_ChampionsGuidance, MeleeHitAndWoundRollsOfOneReRolled) {
    EXPECT_EQ(record_json("space_wolves/champions_guidance").at("effects").size(), 2u);
}

TEST(AR_HeroicResolve, AttacksAtTheCharacterHaveMinusOneDamage) {
    EXPECT_EQ(record_json("space_wolves/heroic_resolve").at("cp"), 2);
}

TEST(AR_CoOrdinatedStrike, AnUnengagedUnitWithin9OfAnEdgeIntoStrategicReserves) {
    EXPECT_EQ(parsed("space_wolves/co_ordinated_strike").stratagem->target.units.edge_in, 9);
}

TEST(AR_Impetuosity, AnUnengagedHunterTheEnemyShotAtSurgesD6) {
    EXPECT_TRUE(parsed("space_wolves/impetuosity").stratagem->target.targeted);
}

TEST(AR_UnbridledFerocity, MeleeWeaponsHaveLance) {
    EXPECT_EQ(first_block(record_json("space_wolves/unbridled_ferocity")).at("grant").at("weapon_ability"), "Lance");
    EXPECT_EQ(parsed("space_wolves/unbridled_ferocity").effects.front().lifetime, RuleLifetime::Phase);
}

TEST(AR_BattleInstincts, AnUnengagedInfantryOrMountedUnitTheEnemyShotAtMovesD3Plus3) {
    EXPECT_EQ(record_json("space_wolves/battle_instincts").at("effects"), record_json("dark_angels/we_are_vengeance").at("effects"));
}

TEST(AR_EyeOfThePack, WoundRollsOfOneAndTwoReRolled) {
    EXPECT_EQ(first_block(record_json("space_wolves/eye_of_the_pack")).at("reroll").at("dice"), "ones_and_twos");
}

TEST(AR_FangsOfThePack, MeleeWeaponsHavePrecision) {
    EXPECT_EQ(record_json("space_wolves/fangs_of_the_pack").at("effects"), record_json("black_templars/for_the_emperors_honour").at("effects"));
}

TEST(AR_FenrisianFerocity, MountedAndWalkersGainMobile) {
    EXPECT_EQ(first_block(record_json("space_wolves/fenrisian_ferocity")).at("grant").at("keyword"), "MOBILE");
}

TEST(AR_GrimnarsCommand, AUnitMakesADoctrineActive) {
    EXPECT_TRUE(first_block(record_json("space_wolves/grimnars_command")).contains("doctrine"));
}

TEST(AR_WolfTotems, AUnitSufferingMortalWoundsHasFeelNoPain5PlusAgainstThem) {
    EXPECT_EQ(first_block(record_json("space_wolves/wolf_totems")).at("grant").at("core_ability"),
              "Feel No Pain 5+ against mortal wounds");
}

// ==== D-192's forms, on test-only records (tests/data/rules/d192_*.json) ====

namespace {

// Legionaries (side A) and Termagants (side B) with army rules on, none of the stock lists' records and the test records
// named (as M174's tests).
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

Battle test_battle(const std::vector<std::string>& records) {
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
    Battle out{build(scenario), {}, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    Unit& l = unit_with(out.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), 12.0f);
    out.legion = l.id;
    out.gants = t.id;
    return out;
}

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return wh40k::test::neutral_action(gs);
}

template <typename Stop>
void drive(GameState& gs, Stop stop, int guard = 1500) {
    if (gs.flow.stage == Stage::NotStarted) start_game_paced(gs);
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

bool command_rules(const GameState& gs) {
    return window_pending(gs) && window_info(gs)->timing == WindowTiming::CommandAbilities && gs.pending->side == Side::A;
}

std::optional<action::UseRule> offered(const GameState& gs, const std::string& record) {
    const std::uint32_t r = record_index(gs, record);
    for (const GameAction& a : legal_actions(gs, decider(gs))) {
        if (const auto* u = std::get_if<action::UseRule>(&a); u != nullptr && u->record == r) return *u;
    }
    return std::nullopt;
}

void paced(GameState& gs, const GameAction& a) { (void)apply_action_paced(gs, gs.pending->side, a); }

}  // namespace

// F2 and F3: an army's choice, read for every unit: named options (start of battle round 1) and the objective markers
// alone (each Command phase; no choice without one).
TEST(D192_ArmyChoice, TheArmysChoicesHoldForEveryUnitAndAnObjectiveAloneIsChosen) {
    Battle b = test_battle({"d192_vowed"});
    Mission mission;
    mission.objectives.push_back(wh40k::test::objective_area("Gants", unit_with(b.gs, Side::B, "Termagants").models.front().position, 3.0f));
    b.gs.mission = mission;
    b.gs.result_rule = ResultRule::Mission;  // a mission block needs the mission's result (D-084) and points (D-076)
    for (Unit& u : b.gs.units) {
        u.points = u.side == Side::A ? 80 : 55;
        u.starting_wounds = 0;
        for (const Model& m : u.models) u.starting_wounds += m.characteristics.wounds;
    }
    // The start of battle round 1: the oath, the army's (no unit), its second option.
    drive(b.gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A); });
    EXPECT_EQ(std::get<decision::ChooseRuleOption>(b.gs.pending->kind).options, 2u);
    paced(b.gs, action::ChooseRuleOption{1});
    const std::uint32_t vowed = record_index(b.gs, "d192_vowed");
    const auto oath = std::find_if(b.gs.rule_effects.begin(), b.gs.rule_effects.end(),
                                   [vowed](const ActiveRuleEffect& x) { return x.record == vowed && x.name == "oath"; });
    ASSERT_NE(oath, b.gs.rule_effects.end());
    EXPECT_FALSE(oath->unit.has_value());
    Unit& l = unit_with(b.gs, Side::A, "Aspiring Champion");
    Unit& t = unit_with(b.gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(b.gs, l.models.front(), "Boltgun", t, kShooting).hit_modifier, 1);
    // The Command phase: one option per objective marker, none named.
    drive(b.gs, command_rules);
    ASSERT_TRUE(offered(b.gs, "d192_vowed"));
    paced(b.gs, *offered(b.gs, "d192_vowed"));
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(b.gs, Side::A));
    EXPECT_EQ(std::get<decision::ChooseRuleOption>(b.gs.pending->kind).options, 1u);
    const int before = attack_profile(b.gs, l.models.front(), "Boltgun", t, kShooting).wound_modifier;
    paced(b.gs, action::ChooseRuleOption{0});
    EXPECT_EQ(attack_profile(b.gs, unit_with(b.gs, Side::A, "Aspiring Champion").models.front(), "Boltgun",
                             unit_with(b.gs, Side::B, "Termagants"), kShooting)
                  .wound_modifier,
              before + 1);
    // Away from the vowed objective the attacks have no modifier.
    row_at(unit_with(b.gs, Side::B, "Termagants"), 50, 40, +1);
    EXPECT_EQ(attack_profile(b.gs, unit_with(b.gs, Side::A, "Aspiring Champion").models.front(), "Boltgun",
                             unit_with(b.gs, Side::B, "Termagants"), kShooting)
                  .wound_modifier,
              before);
    EXPECT_EQ(Json(b.gs).get<GameState>(), b.gs);
}

TEST(D192_ArmyChoice, WithNoObjectiveMarkerThereIsNothingToChoose) {
    Battle b = test_battle({"d192_vowed"});
    drive(b.gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A); });
    paced(b.gs, action::ChooseRuleOption{0});
    drive(b.gs, command_rules);
    paced(b.gs, *offered(b.gs, "d192_vowed"));
    EXPECT_FALSE(deciding<decision::ChooseRuleOption>(b.gs, Side::A));
    // A choice of named options still needs two.
    Json bad = test_record("d192_vowed").json;
    bad["effects"][1]["do"][0]["choose"]["options"] = Json::array({Json::array()});
    bad["effects"][1]["do"][0]["choose"]["names"] = Json::array({"First"});
    EXPECT_NE(record_refusal(bad), "accepted");
}

// F1: a has_shot TARGET the attacks targeted: the window keeps them (in unit order) only where a stratagem reads them.
TEST(D192_TargetedShot, AHasShotTargetIsOneOfTheUnitsTheAttacksTargeted) {
    Battle b = test_battle({"d192_targeted_shot"});
    GameState gs = at(b.gs, Stage::Shoot, Side::B);
    StratagemMoment m = moment(WindowTiming::AfterShooting, b.gants);
    EXPECT_TRUE(use_problem(gs, Side::A, "d192_targeted_shot", m, b.legion).find("a target of the attacking unit's attacks") !=
                std::string::npos);
    m.targets = {b.legion};
    EXPECT_EQ(use_problem(gs, Side::A, "d192_targeted_shot", m, b.legion), "");
    // The trigger's targets reach the window.
    detail::Trigger t;
    t.kind = RecordTrigger::HasShot;
    t.unit = b.gants;
    t.targets = {b.legion};
    detail::Events events;
    ASSERT_TRUE(detail::fire_trigger(gs, t, events));
    const auto w = std::find_if(gs.flow.rule_queue.begin(), gs.flow.rule_queue.end(),
                                [](const QueuedRule& q) { return q.offer && q.offer->sides == std::vector<Side>{Side::A}; });
    ASSERT_NE(w, gs.flow.rule_queue.end());
    EXPECT_EQ(w->offer->targets, std::vector<UnitId>{b.legion});
    // A has_shot WHEN is the second moment "targeted" reads; still not an ends_move one's.
    Json bad = test_record("d192_targeted_shot").json;
    bad["when"]["on"] = "ends_move";
    bad["when"]["phase"] = "movement";
    EXPECT_NE(record_refusal(bad), "accepted");
    // JSON: written only when set.
    StratagemWindow sw;
    EXPECT_FALSE(Json(sw).contains("targets"));
    sw.targets = {UnitId{3}};
    sw.left = {UnitId{4}};
    EXPECT_EQ(Json(sw).get<StratagemWindow>(), sw);
}

// F6: a TARGET the falling-back enemy unit was engaged with as its Fall Back move began.
TEST(D192_FellBack, ATargetIsAUnitTheFallingBackEnemyWasEngagedWith) {
    Battle b = test_battle({"d192_fell_back"});
    GameState gs = at(b.gs, Stage::MoveUnits, Side::B);
    StratagemMoment m = moment(WindowTiming::AfterMoveEnded, b.gants);
    m.move = MoveType::FallBack;
    EXPECT_NE(use_problem(gs, Side::A, "d192_fell_back", m, b.legion), "");
    m.left = {b.legion};
    EXPECT_EQ(use_problem(gs, Side::A, "d192_fell_back", m, b.legion), "");
    // A Fall Back move records, as it is started (before any Desperate Escape test), the units its unit is engaged
    // with: the Termagants begin within 2" of the Legionaries; its end copies them.
    Unit& t = *gs.find_unit(b.gants);
    Unit& l = *gs.find_unit(b.legion);
    row_below(t, l.models.front(), 0.5f);
    ScriptedDice dice{std::vector<int>{}};
    detail::Events events;
    detail::begin_move(gs, action::StartMove{b.gants, MoveType::FallBack, FallBackMode::OrderedRetreat, {}}, dice, events);
    ASSERT_TRUE(gs.flow.move.has_value());
    EXPECT_EQ(gs.flow.move->left, std::vector<UnitId>{b.legion});
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    const MoveInProgress mv = *gs.flow.move;
    detail::note_move_ended(gs, b.gants, MoveType::FallBack, &mv);
    ASSERT_TRUE(gs.flow.ended_move.has_value());
    EXPECT_EQ(gs.flow.ended_move->left, std::vector<UnitId>{b.legion});
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    // A normal move records none.
    detail::note_move_ended(gs, b.gants, MoveType::Normal, &mv);
    EXPECT_TRUE(gs.flow.ended_move->left.empty());
    // Only an ends_move WHEN of a Fall Back move.
    Json bad = test_record("d192_fell_back").json;
    bad["when"]["moves"] = Json::array({"normal"});
    EXPECT_NE(record_refusal(bad), "accepted");
}

// F5: every unit of a filter selected, without a decision.
TEST(D192_SelectAll, EveryEnemyUnitWithin6IsSelected) {
    Battle b = test_battle({"d192_survey_all"});
    GameState gs = at(b.gs, Stage::Shoot, Side::A);
    row_below(*gs.find_unit(b.gants), gs.find_unit(b.legion)->models.front(), 3.0f);
    ASSERT_TRUE(use(gs, "d192_survey_all", {b.legion}));
    settle(gs);
    const std::uint32_t rec = record_index(gs, "d192_survey_all");
    const auto e = std::find_if(gs.rule_effects.begin(), gs.rule_effects.end(),
                                [rec](const ActiveRuleEffect& x) { return x.record == rec; });
    ASSERT_NE(e, gs.rule_effects.end());
    EXPECT_EQ(e->selected, std::vector<UnitId>{b.gants});
    const Unit& t = *gs.find_unit(b.gants);
    EXPECT_EQ(record_characteristic_effects(gs, t, t.models.front(), ModifiedValue::DetectionRange).modifiers.size(), 1u);
    Json bad = test_record("d192_survey_all").json;
    bad["effects"][0]["do"][0]["select"]["up_to"] = true;
    EXPECT_NE(record_refusal(bad), "accepted");
}

// F4: a model set back up with N wounds remaining (never more than its W).
TEST(D192_SetBackUp, TheModelIsSetBackUpWithItsStatedWounds) {
    Battle b = test_battle({"d192_sacrifice"});
    GameState gs = at(b.gs, Stage::EndOfFightPhase, Side::B);
    Unit& l = *gs.find_unit(b.legion);
    const Unit before = l;
    const Model dead = l.models.front();
    l.models.erase(l.models.begin());
    detail::queue_set_back_up(gs, before, dead);
    ASSERT_EQ(gs.flow.set_back_ups.size(), 1u);
    EXPECT_EQ(gs.flow.set_back_ups.front().wounds, 1);
    EXPECT_EQ(Json(gs.flow.set_back_ups.front()).get<SetBackUpEntry>(), gs.flow.set_back_ups.front());
    ScriptedDice dice{{6}};
    detail::Events events;
    detail::make_set_back_up_roll(gs, dice, events);
    const Unit& after = *gs.find_unit(b.legion);
    ASSERT_EQ(after.models.size(), before.models.size());
    const auto back = std::find_if(after.models.begin(), after.models.end(), [&dead](const Model& m) { return m.id == dead.id; });
    ASSERT_NE(back, after.models.end());
    EXPECT_EQ(back->wounds_remaining, 1);
    SetBackUpEntry plain{0, b.legion, dead, 2};
    EXPECT_FALSE(Json(plain).contains("wounds"));
}

// F7: a fight on death's modifier read where its unit stands ("if your unit is engaged with an enemy unit ...").
TEST(D192_FightOnDeathNear, TheModifierHoldsWhileTheUnitIsEngaged) {
    Battle b = test_battle({"d192_last_stand"});
    const std::optional<RecordFightOnDeathInForce> apart = record_fight_on_death(b.gs, *b.gs.find_unit(b.legion));
    ASSERT_TRUE(apart.has_value());
    EXPECT_EQ(apart->on, 4);
    row_below(*b.gs.find_unit(b.gants), b.gs.find_unit(b.legion)->models.front(), 0.5f);
    const std::optional<RecordFightOnDeathInForce> engaged = record_fight_on_death(b.gs, *b.gs.find_unit(b.legion));
    ASSERT_TRUE(engaged.has_value());
    EXPECT_EQ(engaged->on, 3);
}

// ==== The Claude review's round 1 (Codex was out of usage): the records' effects in play ====

namespace {

Json intercessors(float x = 10.0f) {
    return chapter_unit("imperium_space_marines/intercessor_squad",
                        {{"Intercessor Sergeant", 1, {"Bolt pistol", "Bolt Rifle", "Knives and Fists"}},
                         {"Intercessor", 4, {"Knives and Fists", "Bolt pistol", "Bolt Rifle"}}},
                        x);
}

Json leading(Json unit, std::size_t bodyguard) {
    unit["attached_to"] = bodyguard;
    unit.erase("formation");
    return unit;
}

// The stratagem's choice made for `unit` (its option, 0-based) for the phase, as its EFFECT writes it.
void chose(GameState& gs, const std::string& record, UnitId unit, std::uint32_t option) {
    ActiveRuleEffect e;
    e.record = record_index(gs, record);
    e.effect = 0;
    e.side = Side::A;
    e.unit = unit;
    e.option = option;
    gs.rule_effects.push_back(e);
}

template <class T>
bool has(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

}  // namespace

// "Or: If your unit is a CHARACTER unit, have [LETHAL HITS], [LANCE]": a unit led by a CHARACTER is one (19.03), so
// its bodyguard models' melee attacks have [LANCE] too; a unit with no CHARACTER has only [LETHAL HITS].
TEST(AR_FocusedFury, ACharacterUnitsModelsAllHaveLanceWithTheSecondOption) {
    GameState gs = chapter_battle(kBA, "Angelic Inheritors", {leading(ba_captain(), 1), intercessors(10), intercessors(40)});
    gs.flow.stage = Stage::Fight;
    Unit* led = nullptr;
    Unit* alone = nullptr;
    const auto intercessor = [](const Model& m) { return m.type_name == "Intercessor"; };
    for (Unit& u : gs.units) {
        if (u.side != Side::A || std::none_of(u.models.begin(), u.models.end(), intercessor)) continue;
        (u.attached.empty() ? alone : led) = &u;
    }
    ASSERT_NE(led, nullptr);
    ASSERT_NE(alone, nullptr);
    // The led unit's bodyguard model (the leader's models follow the bodyguard's): no CHARACTER keyword of its own.
    const Model& bodyguard = *std::find_if(led->models.begin(), led->models.end(), intercessor);
    ASSERT_FALSE(model_has_keyword(*led, bodyguard, "CHARACTER"));
    chose(gs, "FOCUSED FURY", led->id, 1);
    chose(gs, "FOCUSED FURY", alone->id, 1);
    // [LANCE] is folded into the wound roll after a charge move (24.21), so the weapon's abilities are read.
    const auto has = [&gs](const Unit& u, const Model& m, auto tag) {
        return weapon_abilities(gs, u, m, weapon_of(m, "Knives and Fists")).template has<decltype(tag)>();
    };
    EXPECT_TRUE(has(*led, bodyguard, ability::LethalHits{}));
    EXPECT_TRUE(has(*led, bodyguard, ability::Lance{}));
    const Model& lone = *std::find_if(alone->models.begin(), alone->models.end(), intercessor);
    EXPECT_TRUE(has(*alone, lone, ability::LethalHits{}));
    EXPECT_FALSE(has(*alone, lone, ability::Lance{}));
    // The first option: [LETHAL HITS] alone, led or not.
    gs.rule_effects.clear();
    chose(gs, "FOCUSED FURY", led->id, 0);
    EXPECT_TRUE(has(*led, bodyguard, ability::LethalHits{}));
    EXPECT_FALSE(has(*led, bodyguard, ability::Lance{}));
}

// "WHEN: Your opponent's Charge phase, when an enemy unit selects charge targets": not in your own Charge phase (an
// enemy unit's Heroic Intervention selects charge targets there too).
TEST(AR_DreadCrusaders, OnlyInTheOpponentsChargePhaseAtAUnitTheEnemySelectedAsAChargeTarget) {
    GameState theirs = at(chapter_battle(kBT, "Vow-Sworn Crusaders", {sword_brethren()}), Stage::Charge, Side::B);
    const UnitId swords = id_of(theirs, Side::A, "Sword Brother");
    const UnitId gants = id_of(theirs, Side::B, "Termagants");
    MoveInProgress charge;
    charge.unit = gants;
    charge.type = MoveType::Charge;
    charge.targets = {swords};
    theirs.flow.move = charge;
    const StratagemMoment m = moment(WindowTiming::AfterChargeTargetsSelected, gants);
    EXPECT_EQ(use_problem(theirs, Side::A, "DREAD CRUSADERS", m, swords), "");
    GameState ours = theirs;
    ours.flow.turn_in_round = ours.flow.turn_in_round == 0 ? 1 : 0;  // Side A's own Charge phase
    EXPECT_NE(use_problem(ours, Side::A, "DREAD CRUSADERS", m, swords).find("WHEN"), std::string::npos);
    // Not a charge target: refused.
    theirs.flow.move->targets.clear();
    EXPECT_NE(use_problem(theirs, Side::A, "DREAD CRUSADERS", m, swords), "");
}

// F9: "when a friendly DEATH COMPANY unit is destroyed by an enemy unit": the window's destroyer, an enemy unit.
TEST(AR_DeathBegetsVengeance, OnlyWhenAnEnemyUnitDestroyedTheDeathCompanyUnit) {
    const Json dread = chapter_unit("imperium_blood_angels/death_company_dreadnought",
                                    {{"Death Company Dreadnought", 1, {"Twin Icarus ironhail heavy stubber", "Twin Heavy Bolter"}}},
                                    10.0f);
    GameState gs = at(chapter_battle(kBA, "Wrath of the Doomed", {dread}), Stage::Shoot, Side::B);
    const UnitId d = id_of(gs, Side::A, "Death Company Dreadnought");
    const UnitId gants = id_of(gs, Side::B, "Termagants");
    gs.find_unit(d)->models.clear();  // just destroyed
    StratagemMoment m = moment(WindowTiming::AfterDestroyed, d);
    // M181b (D-199, F6): its TARGET is that enemy unit.
    EXPECT_NE(use_problem(gs, Side::A, "DEATH BEGETS VENGEANCE", m, gants).find("destroyed by an enemy unit"), std::string::npos);
    m.hit = {gants};
    EXPECT_EQ(use_problem(gs, Side::A, "DEATH BEGETS VENGEANCE", m, gants), "");
    EXPECT_TRUE(parsed("blood_angels/death_begets_vengeance").stratagem->when.by_enemy);
    // Only a stratagem's destroyed WHEN.
    Json bad = record_json("blood_angels/death_begets_vengeance");
    bad["when"]["on"] = "destroys_unit";
    EXPECT_NE(record_refusal(bad).find("by_enemy"), std::string::npos);
}

// F10: "That use does not prevent any uses of that stratagem on other units this phase": the Mark's use is not counted
// against 15.01's once per phase; a use without it is.
TEST(AR_GrimnarsMark, ItsUseLeavesTheStratagemFreeForOtherUnitsThisPhase) {
    const RuleRecord r = parsed("space_wolves/grimnars_mark");
    EXPECT_TRUE(r.effects.front().cost_regardless);
    EXPECT_TRUE(r.effects.front().cost_uncounted);
    EXPECT_EQ(r.effects.front().limit_army, true);
    GameState gs = at(chapter_battle(kSW, "Saga of the Great Wolf", {bearing(chaplain(), "Grimnar's Mark", "Chaplain"), grey_hunters()},
                                     {termagants(20)}, "Grimnar's Mark"),
                      Stage::Charge, Side::B);
    const UnitId bearer = id_of(gs, Side::A, "Chaplain");
    const std::vector<RuleBlockRef> d = stratagem_discounts(gs, Side::A, 1, {bearer}, Stratagem::HeroicIntervention);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(discounted_cost(gs, 1, d[0]), 0);
    // The end of the opponent's Charge phase's window (15.11), which the use closes.
    gs.flow.window = StratagemWindow{WindowTiming::EndOfPhase, std::nullopt, std::nullopt, 0, {Side::A}, {}, {}};
    GameState marked = gs;
    action::UseStratagem with;
    with.stratagem = Stratagem::HeroicIntervention;
    with.unit = bearer;
    with.mode = StratagemMode::LeapToDefend;
    with.discount = d[0];
    ScriptedDice dice{std::vector<int>{}};
    detail::Events events;
    detail::apply_details(marked, Side::A, with, dice, events);
    EXPECT_FALSE(has(marked.stratagems[0].used_this_phase, Stratagem::HeroicIntervention));
    EXPECT_TRUE(has(marked.stratagems[0].targeted_this_phase, bearer));
    GameState plain = gs;
    action::UseStratagem without = with;
    without.discount.reset();
    detail::apply_details(plain, Side::A, without, dice, events);
    EXPECT_TRUE(has(plain.stratagems[0].used_this_phase, Stratagem::HeroicIntervention));
    // "uncounted" goes with "regardless".
    Json bad = record_json("space_wolves/grimnars_mark");
    bad["effects"][0]["do"][0]["cp"].erase("regardless");
    EXPECT_NE(record_refusal(bad).find("uncounted"), std::string::npos);
}

// F3: a choice of the objective markers alone has no named option to spend once each.
TEST(D192_ArmyChoice, AChoiceOfTheObjectiveMarkersAloneIsNotOnceEach) {
    Json bad = test_record("d192_vowed").json;
    for (Json& e : bad.at("effects")) {
        for (Json& st : e.at("do")) {
            if (st.contains("choose") && st.at("choose").is_object() && st.at("choose").value("objectives", false)) {
                st["choose"]["once_each"] = true;
            }
        }
    }
    EXPECT_NE(record_refusal(bad).find("once_each"), std::string::npos);
}

// The bearer's melee attacks: +2 S and AP improved by 1; its ranged attacks unchanged.
TEST(AR_AncientWeapons, InPlayTheBearersMeleeAttacksHavePlusTwoSAndApImproved) {
    GameState plain = chapter_battle(kDA, "Wrath of the Rock", {chaplain()});
    GameState borne =
        chapter_battle(kDA, "Wrath of the Rock", {bearing(chaplain(), "Ancient Weapons", "Chaplain")}, {termagants()}, "Ancient Weapons");
    const auto profile = [](GameState& gs, const std::string& weapon, const AttackContext& c) {
        return attack_profile(gs, unit_with(gs, Side::A, "Chaplain").models.front(), weapon, unit_with(gs, Side::B, "Termagants"), c);
    };
    const AttackProfile a = profile(plain, "Crozius arcanum", kFighting);
    const AttackProfile b = profile(borne, "Crozius arcanum", kFighting);
    EXPECT_EQ(b.strength, a.strength + 2);
    EXPECT_EQ(std::abs(b.armour_penetration), std::abs(a.armour_penetration) + 1);
    EXPECT_EQ(profile(borne, "Absolvor bolt pistol", kShooting).strength, profile(plain, "Absolvor bolt pistol", kShooting).strength);
}

// The bearer's unit: +2" M and the WULFEN keyword (for the records' filters).
TEST(AR_WolfTouched, InPlayTheUnitHasPlusTwoMove) {
    GameState plain = chapter_battle(kSW, "Saga of the Beastslayer", {chaplain()});
    GameState borne = chapter_battle(kSW, "Saga of the Beastslayer", {bearing(chaplain(), "Wolf-Touched", "Chaplain")},
                                           {termagants()}, "Wolf-Touched");
    const auto move = [](GameState& gs) {
        const Unit& u = unit_with(gs, Side::A, "Chaplain");
        return model_move(gs, u, u.models.front()).value_mm;
    };
    EXPECT_NEAR(move(borne), move(plain) + 2.0f * MM_PER_INCH, 0.01f);
}

// The window a destroyed unit's trigger queued for `side` (01.03.02: windows wait in the rule queue), if any.
std::optional<StratagemWindow> queued_window(const GameState& gs, Side side) {
    for (const QueuedRule& q : gs.flow.rule_queue) {
        if (q.offer && q.offer->timing == WindowTiming::AfterDestroyed && q.offer->sides == std::vector<Side>{side}) {
            return q.offer;
        }
    }
    return std::nullopt;
}

// F11 through the engine: the unit destroyed (detail::unit_destroyed, as every destroyed path calls it) opens the
// window with its last model kept, and the WHEN holds there; only a positional WHEN is read with it.
TEST(AR_InSacrificeVictory, TheWindowOfADestroyedUnitOnAnObjectiveOffersIt) {
    const Json knights = chapter_unit("imperium_dark_angels/deathwing_knights",
                                      {{"Deathwing Knight", 4, {"Mace of Absolution"}}, {"Knight Master", 1, {"Great Weapon of the Unforgiven"}}},
                                      10.0f);
    GameState gs = at(chapter_battle(kDA, "Wrath of the Rock", {knights}), Stage::Shoot, Side::B);
    const UnitId k = id_of(gs, Side::A, "Deathwing Knight");
    const UnitId gants = id_of(gs, Side::B, "Termagants");
    const Model last = gs.find_unit(k)->models.front();
    Mission mission;
    mission.objectives.push_back(wh40k::test::objective_area("Rock", last.position, 3.0f));
    gs.mission = mission;
    gs.find_unit(k)->models.clear();
    detail::Events events;
    detail::unit_destroyed(gs, k, gants, true, events, &last);
    const std::optional<StratagemWindow> w = queued_window(gs, Side::A);
    ASSERT_TRUE(w.has_value());
    ASSERT_TRUE(w->last_model.has_value());
    EXPECT_EQ(w->last_model->position, last.position);
    StratagemMoment m = moment(WindowTiming::AfterDestroyed, k);
    m.last_model = w->last_model;
    EXPECT_EQ(use_problem(gs, Side::A, "IN SACRIFICE, VICTORY", m, k).find("WHEN is not now"), std::string::npos);
    // Which WHENs are positional: the objective (also in a branch), not keywords alone.
    EXPECT_TRUE(positional_filter(*parsed("dark_angels/in_sacrifice_victory").stratagem->when.units));
    EXPECT_FALSE(positional_filter(*parsed("blood_angels/death_begets_vengeance").stratagem->when.units));
    RecordUnitFilter branch;
    branch.any_of.push_back(*parsed("dark_angels/in_sacrifice_victory").stratagem->when.units);
    EXPECT_TRUE(positional_filter(branch));
}

// F9 through the engine: the window's destroyer is the enemy unit that destroyed it, none for a friendly one.
TEST(AR_DeathBegetsVengeance, TheWindowKeepsOnlyAnEnemyDestroyer) {
    const Json dread = chapter_unit("imperium_blood_angels/death_company_dreadnought",
                                    {{"Death Company Dreadnought", 1, {"Twin Icarus ironhail heavy stubber", "Twin Heavy Bolter"}}},
                                    10.0f);
    GameState start = at(chapter_battle(kBA, "Wrath of the Doomed", {dread, intercessors(40.0f)}), Stage::Shoot, Side::B);
    const UnitId d = id_of(start, Side::A, "Death Company Dreadnought");
    const UnitId own = id_of(start, Side::A, "Intercessor");
    const UnitId gants = id_of(start, Side::B, "Termagants");
    const auto destroy = [&](std::optional<UnitId> by) {
        GameState gs = start;
        const Model last = gs.find_unit(d)->models.front();
        gs.find_unit(d)->models.clear();
        detail::Events events;
        detail::unit_destroyed(gs, d, by, true, events, &last);
        return gs;
    };
    const std::optional<StratagemWindow> by_enemy = queued_window(destroy(gants), Side::A);
    ASSERT_TRUE(by_enemy.has_value());
    EXPECT_EQ(by_enemy->hit, std::vector<UnitId>{gants});
    const std::optional<StratagemWindow> by_friend = queued_window(destroy(own), Side::A);
    EXPECT_TRUE(!by_friend || by_friend->hit.empty());
}
