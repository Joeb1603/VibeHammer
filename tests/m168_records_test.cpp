// M168 (D-174): the long tail of batch 4.2, closed by the coordinator's ruling of 2026-12-17 with the texts the earlier
// milestones left waiting for M168 (D-168 to D-173) that the record format could take, the survey's own M168 rows that
// fitted (Preservation Imperative, Tally of Pestilence), the four rules of the Muster Armies step (Vanguard Prime,
// Leader-beasts, Keywords, Masters of Misdirection) and the re-read of Head Taker and Terrifying Assault (D-173 section
// 12); the heavy rest (new units, Tunnel Markers, moves over enemy units, set back up, shooting and charging out of
// phase, swaps and Split) is M168b's. The forms they needed (D-174): Feel No Pain from records in every state form, a
// [BLAST] count, another rule's selection taken more than once, a Deadly Demise stratagem, a retaliation's dice
// (attacks allocated, models destroyed, models the unit destroys), a unit wounded by the attacks as a TARGET, a surge
// move as a stratagem's step, a model of the unit destroyed by its player's pick, a tally of models destroyed, an option
// roll of several dice with a Warlord's re-roll, a heal by those dice, choices of an objective, a rule that replaces
// another, and the muster parts: keywords, the Warlord and the selections a detachment rule gives.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/engine.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::army_resolver;
using wh40k::test::build;
using wh40k::test::csm;
using wh40k::test::csm_strike_force;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::tyranids;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::with_stock_rules;
using Json = nlohmann::json;

namespace {

const std::string kCsm = "chaos_chaos_space_marines";
const std::string kTyr = "tyranids";

struct File {
    std::string catalogue;
    std::string file;
};

// The milestone's records: new, and the four it corrected (Head Taker, Terrifying Assault, Unrestrained Terror's
// second effect is new with it; Feed the Swarm's selection is "named").
const std::vector<File>& m168_files() {
    static const std::vector<File> files{
        {kCsm, "brutal_attrition"},       {kCsm, "brutal_example"},          {kCsm, "creations_of_bile"},
        {kCsm, "crown_of_worms"},         {kCsm, "detonator"},               {kCsm, "executioner"},
        {kCsm, "exploding_horrors"},      {kCsm, "eye_of_the_gods"},         {kCsm, "glut_of_souls"},
        {kCsm, "horrible_fascination"},   {kCsm, "malign_sacrifice"},        {kCsm, "masters_of_misdirection"},
        {kCsm, "mutated_bodyguard"},      {kCsm, "raiders_due"},             {kCsm, "selfless_demise"},
        {kCsm, "specimens_for_the_spider"}, {kCsm, "tally_of_pestilence"},   {kCsm, "to_the_favoured_the_spoils"},
        {kCsm, "unrestrained_terror"},    {kTyr, "ablative_carapace"},       {kTyr, "biophagic_flow"},
        {kTyr, "broodguard_impulse"},     {kTyr, "corrosive_viscera"},       {kTyr, "hunting_grounds"},
        {kTyr, "irresistible_will"},      {kTyr, "keywords_subterranean_assault"}, {kTyr, "leader_beasts"},
        {kTyr, "neurocytes"},             {kTyr, "null_nodules"},            {kTyr, "paroxysm"},
        {kTyr, "preservation_imperative"}, {kTyr, "protean_purpose"},        {kTyr, "protean_purpose_talons"},
        {kTyr, "reclaim_biomass"},        {kTyr, "regenerating_monstrosity"}, {kTyr, "singular_purpose"},
        {kTyr, "swallow_whole"},          {kTyr, "swarming_assault"},        {kTyr, "terror_from_the_deep"},
        {kTyr, "vanguard_prime"},         {kCsm, "head_taker"},              {kCsm, "terrifying_assault"},
        {kTyr, "feed_the_swarm"}};
    return files;
}

// The texts the coordinator's ruling (2026-12-17) moves to M168b, and the two that stay out (D-163 section 4: the
// Crucible; Alpha Warrior, D-172).
const std::set<std::string>& m168b_names() {
    static const std::set<std::string> names{
        "Fortification", "Chirurgeon", "Delightful Agonies", "Flying Horror", "Formless Horror", "Guns Blazing",
        "Horrors are Pink. Horrors are Blue. Where once there was one, now there are two.", "Malign Cover",
        "Shadow Form", "Siege Shield", "Slashing Dive", "Split", "Falsehood", "Soul Link", "MERCILESS PURSUIT",
        "MORTAL THRALLS", "SCREAMING DESCENT", "Floating Death", "Aerial Seeding", "Parasitic Infection",
        "Seed Mucolids", "Seed Spore Mines", "Spore Mine Cysts", "Surprise Assault", "Psychostatic Disruption (Aura)",
        "CATALYTIC BIOFORTIFICATION", "IMPERATIVE DOMINANCE", "REPLENISHING SWARMS", "SYNAPTIC GOADING",
        "TUNNEL NETWORK", "UNENDING WAVES"};
    return names;
}

Json record_json(const std::string& catalogue, const std::string& file) {
    return read_json_file(repo_root() / "data/rules" / catalogue / (file + ".json"));
}
RuleRecord parsed(const std::string& catalogue, const std::string& file) {
    return parse_rule_record(record_json(catalogue, file), file);
}
RuleRecord csm_rule(const std::string& file) { return parsed(kCsm, file); }
RuleRecord tyr_rule(const std::string& file) { return parsed(kTyr, file); }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

template <class T>
const T& step(const RecordEffect& e, std::size_t i) {
    return std::get<T>(e.steps.at(i));
}
template <class T>
const T& block(const RecordEffect& e, std::size_t i = 0) {
    return std::get<T>(e.blocks.at(i));
}
RecordTrigger trigger_of(const RecordEffect& e) { return e.trigger->on.front(); }

// The report's statuses by (hash, kind), for one catalogue file or both.
std::map<std::pair<std::string, std::string>, std::vector<std::string>> report_statuses() {
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> out;
    for (const Json& entry : report.at("catalogues")) {
        const std::string c = entry.at("catalogue").get<std::string>();
        if (!has(c, "/chaos_chaos_space_marines.json") && !has(c, "/tyranids.json")) continue;
        for (const Json& r : entry.at("rules")) {
            out[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
        }
    }
    return out;
}

ArmyUnit army_unit(const std::string& file) {
    const std::optional<ArmyUnit> u = default_unit(army_resolver()(file), file);
    if (!u) throw std::logic_error("no default unit for " + file);
    return *u;
}

std::vector<const Datasheet*> sheets_of(const ArmyList& list, std::vector<Datasheet>& keep) {
    keep.clear();
    keep.reserve(list.units.size());
    for (const ArmyUnit& u : list.units) keep.push_back(army_resolver()(u.unit_file));
    std::vector<const Datasheet*> out;
    for (const Datasheet& d : keep) out.push_back(&d);
    return out;
}

std::vector<std::string> with_text(const std::vector<ArmyProblem>& problems, const std::string& part) {
    std::vector<std::string> out;
    for (const ArmyProblem& p : problems) {
        if (has(p.reason, part)) out.push_back(p.reason);
    }
    return out;
}

const std::string kWarriorsFile = "data/units/tyranids/tyranid_warriors_with_ranged_bio_weapons.json";
const std::string kTrygonFile = "data/units/library_tyranids/trygon.json";
const std::string kDeathleaperFile = "data/units/library_tyranids/deathleaper.json";
const std::string kLegionariesFile = "data/units/chaos_chaos_space_marines/legionaries.json";

}  // namespace

// ==== The survey: the milestone's records are applied; only M168b's texts are not ====

TEST(D174_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m168_files().size(), 43u);
    for (const File& f : m168_files()) {
        SCOPED_TRACE(f.file);
        const Json j = record_json(f.catalogue, f.file);
        EXPECT_EQ(Json(parse_rule_record(j, f.file)), j);
    }
}

TEST(D174_Survey, EveryRuleOfTheMilestoneIsAppliedInTheReport) {
    const auto statuses = report_statuses();
    for (const File& f : m168_files()) {
        SCOPED_TRACE(f.file);
        const Json j = record_json(f.catalogue, f.file);
        const std::string kind = j.at("source").at("kind").get<std::string>();
        const auto it = statuses.find({j.at("source").at("hash").get<std::string>(), kind});
        ASSERT_NE(it, statuses.end());
        for (const std::string& s : it->second) EXPECT_TRUE(s == "record" || s == "hand_written") << s;
    }
}

TEST(D174_Survey, OnlyTheTextsOfM168bAndTheTwoOutOfBatch42AreNotApplied) {
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::set<std::string> not_applied;
    for (const Json& entry : report.at("catalogues")) {
        const std::string c = entry.at("catalogue").get<std::string>();
        if (!has(c, "/chaos_chaos_space_marines.json") && !has(c, "/tyranids.json")) continue;
        for (const Json& r : entry.at("rules")) {
            if (r.at("status") == "not_applied") not_applied.insert(r.at("key").at("name").get<std::string>());
        }
    }
    std::set<std::string> expected = m168b_names();
    expected.insert("Crucible");
    expected.insert("Alpha Warrior");
    EXPECT_EQ(not_applied, expected);
}

// ==== The record format (D-174) ====

TEST(D174_Reader, TheMusterPartsRead) {
    const RuleRecord prime = tyr_rule("vanguard_prime");
    ASSERT_TRUE(prime.muster.has_value());
    ASSERT_TRUE(prime.muster->warlord.has_value());
    EXPECT_EQ(prime.muster->warlord->keywords, std::vector<std::string>{"DEATHLEAPER"});
    const RuleRecord beasts = tyr_rule("leader_beasts");
    ASSERT_EQ(beasts.muster->keywords.size(), 1u);
    EXPECT_EQ(beasts.muster->keywords.front().keywords, (std::vector<std::string>{"TYRANID WARRIORS", "BATTLELINE"}));
    const RuleRecord keywords = tyr_rule("keywords_subterranean_assault");
    EXPECT_TRUE(keywords.effects.empty());
    EXPECT_EQ(keywords.muster->rule, "Keywords");
    ASSERT_EQ(keywords.muster->select.size(), 1u);
    EXPECT_TRUE(keywords.muster->select.front().models);
    EXPECT_EQ(keywords.muster->select.front().up_to_strike_force, 2);
    const RuleRecord masters = csm_rule("masters_of_misdirection");
    ASSERT_EQ(masters.muster->select.size(), 2u);
    for (const RecordMusterSelect& s : masters.muster->select) {
        EXPECT_EQ(s.up_to_incursion, 2);
        EXPECT_EQ(s.up_to_strike_force, 3);
        EXPECT_EQ(s.up_to_onslaught, 4);
        EXPECT_EQ(s.abilities, std::vector<std::string>{"Infiltrators"});
        EXPECT_TRUE(s.attached);
    }
}

TEST(D174_Reader, MalformedMusterPartsAreRefusedWithTheirReason) {
    Json j = record_json(kTyr, "keywords_subterranean_assault");
    j["muster"].erase("name");
    EXPECT_TRUE(has(record_refusal(j), "D-148: missing 'name'")) << record_refusal(j);
    j = record_json(kTyr, "keywords_subterranean_assault");
    j["muster"]["select"][0]["abilities"] = {"Gargantuan Leap"};
    EXPECT_TRUE(has(record_refusal(j), "is not a core ability")) << record_refusal(j);
    j = record_json(kTyr, "keywords_subterranean_assault");
    j["muster"]["select"][0]["up_to"] = 0;
    EXPECT_TRUE(has(record_refusal(j), "\"up_to\" is at least 1")) << record_refusal(j);
    j = record_json(kTyr, "keywords_subterranean_assault");
    j["muster"]["select"][0]["units"] = Json{{"side", "friendly"}, {"keywords", {"TRYGON"}}};
    EXPECT_TRUE(has(record_refusal(j), "a muster part's units are of keywords")) << record_refusal(j);
    j = record_json(kTyr, "vanguard_prime");
    j["muster"] = Json::object();
    EXPECT_TRUE(has(record_refusal(j), "\"muster\" names its part")) << record_refusal(j);
    j = record_json(kTyr, "vanguard_prime");
    j["source"]["kind"] = "army_rule";
    j["source"].erase("id");
    j["source"]["name"] = "Vanguard Prime";
    EXPECT_TRUE(has(record_refusal(j), "a detachment rule's")) << record_refusal(j);
    // A detachment rule without "muster" still needs effects.
    j = record_json(kCsm, "masters_of_misdirection");
    j.erase("muster");
    EXPECT_TRUE(has(record_refusal(j), "\"effects\" is a non-empty list")) << record_refusal(j);
}

TEST(D174_Reader, TheStepsAndBlocksOfTheLongTailRead) {
    const RuleRecord bile = csm_rule("creations_of_bile");
    const RecordEffect& e = bile.effects.front();
    const auto& roll = std::get<RecordRollStep>(e.steps.back());
    EXPECT_EQ(roll.option_dice, 2);
    EXPECT_EQ(roll.reroll_if_warlord, std::vector<std::string>{"FABIUS BILE"});
    EXPECT_TRUE(std::holds_alternative<RecordSurgeStep>(csm_rule("to_the_favoured_the_spoils").effects.front().steps.front()));
    const RuleRecord horrors = csm_rule("exploding_horrors");
    const auto& destroy = std::get<RecordDestroyModel>(horrors.effects.front().steps.back());
    EXPECT_EQ(destroy.up_to, 0);  // "all": one or more
    EXPECT_EQ(destroy.on, 4);
    EXPECT_EQ(destroy.mortal_wounds, 1);
    const RuleRecord tally = csm_rule("tally_of_pestilence");
    EXPECT_TRUE(std::holds_alternative<RecordTally>(tally.effects.at(0).blocks.front()));
    EXPECT_EQ(std::get<RecordTallyCp>(tally.effects.at(1).steps.front()).at_least, 7);
    const RuleRecord glut = csm_rule("glut_of_souls");
    EXPECT_EQ(block<RecordRetaliate>(glut.effects.at(0)).per, RetaliatePer::DestroysModel);
    EXPECT_EQ(step<RecordHeal>(glut.effects.at(1), 0).counted_on, 5);
    EXPECT_EQ(step<RecordHeal>(glut.effects.at(1), 0).max, 6);
    EXPECT_TRUE(csm_rule("to_the_favoured_the_spoils").stratagem->target.wounded);
}

TEST(D174_Reader, MalformedStepsAreRefusedWithTheirReason) {
    Json j = record_json(kCsm, "creations_of_bile");
    j["effects"][0]["do"].back()["roll"]["options"] = 4;
    EXPECT_TRUE(has(record_refusal(j), "D-174")) << record_refusal(j);
    j = record_json(kCsm, "specimens_for_the_spider");
    j["effects"].back()["retaliation"]["count"] = "elsewhere";
    EXPECT_TRUE(has(record_refusal(j), "a retaliation names a count of its record's")) << record_refusal(j);
    j = record_json(kCsm, "tally_of_pestilence");
    j["effects"][1]["do"][0]["tally_cp"] = Json{{"at_least", 7}, {"cp", 1}, {"reset", true}};
    EXPECT_NE(record_refusal(j), "accepted");
}

TEST(D174_Reader, AnEffectsChoiceAndSelectionKeepOneName) {
    // Codex on PR 125: the entry keeps one name (begin_effect), read by both.
    EXPECT_EQ(record_refusal(record_json(kTyr, "singular_purpose")), "accepted");
    Json j = record_json(kTyr, "singular_purpose");
    j["effects"][0]["do"][1]["select"]["as"] = "purpose";
    EXPECT_TRUE(has(record_refusal(j), "D-174: an effect's choice and selection keep one name")) << record_refusal(j);
}

TEST(D174_Reader, AListedPhaseHasItsOwnPlayer) {
    // Codex on PR 125: Corrosive Viscera: "Your opponent's Shooting phase or the Fight phase".
    const RuleRecord r = tyr_rule("corrosive_viscera");
    const RecordOn& o = r.stratagem->when;
    ASSERT_EQ(o.phases.size(), 2u);
    ASSERT_EQ(o.phase_players.size(), 2u);
    EXPECT_EQ(o.phases[0], RecordPhase::Shooting);
    EXPECT_EQ(o.phase_players[0], RecordPlayer::Opponent);
    EXPECT_EQ(o.phase_players[1], RecordPlayer::Any);
    Json j = record_json(kTyr, "corrosive_viscera");
    j["when"]["phase"][0]["player"] = "any";
    EXPECT_TRUE(has(record_refusal(j), "D-174: a listed phase's player")) << record_refusal(j);
    j = record_json(kTyr, "corrosive_viscera");
    j["when"]["player"] = "self";
    EXPECT_TRUE(has(record_refusal(j), "D-174: a listed phase's player or the WHEN's")) << record_refusal(j);
    j = record_json(kTyr, "corrosive_viscera");
    j["when"]["phase"][0]["turn"] = "opponent";
    EXPECT_NE(record_refusal(j), "accepted");
}

TEST(D174_Reader, ATargetModelIsOfModelKeywordsOfOneUnit) {
    // Codex on PR 125: Eye of the Gods: "One HERETIC ASTARTES CHARACTER model in that unit".
    const RuleRecord r = csm_rule("eye_of_the_gods");
    ASSERT_TRUE(r.stratagem->target.model.has_value());
    EXPECT_EQ(r.stratagem->target.model->keywords, (std::vector<std::string>{"HERETIC ASTARTES", "CHARACTER"}));
    Json j = record_json(kCsm, "eye_of_the_gods");
    j["target"]["model"] = Json{{"side", "friendly"}};
    EXPECT_NE(record_refusal(j), "accepted");
    j = record_json(kCsm, "eye_of_the_gods");
    j["target"]["model"]["strength"] = "below_half";
    EXPECT_NE(record_refusal(j), "accepted");
    j = record_json(kCsm, "eye_of_the_gods");
    j["target"]["count"] = Json{{"up_to", 2}};
    j["target"].erase("the_trigger_unit");
    EXPECT_TRUE(has(record_refusal(j), "D-174: a TARGET's \"model\" is a model of one unit")) << record_refusal(j);
}

// ==== D174_Muster: the muster parts in the muster checks and in the game ====

TEST(D174_Muster, LeaderBeastsMakeTheWarriorsBattlelineSoSixCanBeTaken) {
    ArmyList list = tyranids_strike_force();
    for (int i = 0; i < 6; ++i) list.units.push_back(army_unit(kWarriorsFile));
    const std::string limit = "'Tyranid Warriors with Ranged Bio-Weapons' units";
    // Without the detachment: BSData's limit of 3 (25.03).
    EXPECT_EQ(with_text(army_problems(list, tyranids(), army_resolver()), limit).size(), 3u);
    list.roster->detachments = {"Warrior Bioform Onslaught"};
    const std::vector<ArmyProblem> p = army_problems(list, tyranids(), army_resolver());
    EXPECT_TRUE(with_text(p, limit).empty()) << with_text(p, limit).front();
    list.units.push_back(army_unit(kWarriorsFile));
    EXPECT_EQ(with_text(army_problems(list, tyranids(), army_resolver()), limit).size(), 1u);
}

TEST(D174_Muster, LeaderBeastsGivesTheKeywordsAndAnInvulnerableSave) {
    ArmyList list = tyranids_strike_force();
    list.roster->detachments = {"Warrior Bioform Onslaught"};
    list.units.push_back(army_unit(kWarriorsFile));
    std::vector<Datasheet> keep;
    const std::vector<const Datasheet*> sheets = sheets_of(list, keep);
    const std::vector<const RecordMuster*> muster = roster_muster(tyranids(), list);
    ASSERT_EQ(muster.size(), 1u);
    const MusterGains g = muster_gains(muster, list, list.units.size() - 1, sheets);
    // The datasheet's own keyword is its name's (TYRANID WARRIORS WITH RANGED BIO-WEAPONS), so it gains both.
    EXPECT_EQ(g.keywords, (std::vector<std::string>{"TYRANID WARRIORS", "BATTLELINE"}));
    EXPECT_EQ(g.rules, std::vector<std::string>{"Leader-beasts"});
    EXPECT_TRUE(muster_gains(muster, list, 0, sheets).empty());  // Termagants
    // In play: "TYRANID WARRIORS ... models from your army have 5+ InSv" (the record's effect).
    Json warriors = unit_json("tyranids/tyranid_warriors_with_ranged_bio_weapons.json",
                              {{"Tyranid Prime", 1, {"Tyranid Warrior claws and talons", "Devourer"}},
                               {"Tyranid Warrior", 2, {"Tyranid Warrior claws and talons", "Devourer"}}},
                              30.0f);
    // The list's custom battle writes the muster's gains into the unit (army_list.cpp); this hand scenario names them.
    warriors["gains"] = Json{{"rules", {"Leader-beasts"}}, {"keywords", {"TYRANID WARRIORS", "BATTLELINE"}}};
    Json scenario = small_battle({unit_json("chaos_chaos_space_marines/legionaries.json",
                                            {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                                             {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                                            30.0f)},
                                 {warriors});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), csm_strike_force(), list));
    Unit& u = unit_with(gs, Side::B, "Tyranid Warrior");
    EXPECT_EQ(model_invuln_save(gs, u, u.models.front()).value, 5);
}

TEST(D174_Muster, VanguardPrimeLetsTheDeathleaperBeTheWarlord) {
    ArmyList list = tyranids_strike_force();
    list.units.push_back(army_unit(kDeathleaperFile));
    list.roster->warlord = ArmyWarlord{list.units.size() - 1, "Deathleaper"};
    EXPECT_EQ(with_text(army_problems(list, tyranids(), army_resolver()), "Deathleaper cannot be your WARLORD").size(), 1u);
    list.roster->detachments = {"Vanguard Onslaught"};
    EXPECT_TRUE(with_text(army_problems(list, tyranids(), army_resolver()), "cannot be your WARLORD").empty());
    EXPECT_EQ(tyr_rule("vanguard_prime").effects.front().blocks.size(), 1u);
    EXPECT_EQ(block<RecordLoseRule>(tyr_rule("vanguard_prime").effects.front()).rule, "Hunter Organism");
}

TEST(D174_Muster, KeywordsSelectsUpToTwoTrygonModelsWhichAreCharacters) {
    ArmyList list = tyranids_strike_force();
    list.roster->detachments = {"Subterranean Assault"};
    for (int i = 0; i < 3; ++i) list.units.push_back(army_unit(kTrygonFile));
    const std::size_t first = list.units.size() - 3;
    list.units[first].selected = {"Keywords"};
    list.units[first + 1].selected = {"Keywords"};
    std::vector<Datasheet> keep;
    const std::vector<const Datasheet*> sheets = sheets_of(list, keep);
    const std::vector<const RecordMuster*> muster = roster_muster(tyranids(), list);
    EXPECT_TRUE(selection_problems(list, muster, sheets).empty());
    const MusterGains g = muster_gains(muster, list, first, sheets);
    EXPECT_EQ(g.keywords, (std::vector<std::string>{"BURROWER", "CHARACTER"}));
    EXPECT_EQ(muster_gains(muster, list, first + 2, sheets).keywords, std::vector<std::string>{"BURROWER"});
    EXPECT_EQ(muster_gains(muster, list, first, sheets).rules, std::vector<std::string>{"Keywords"});
    // A selected Trygon can be the Warlord (25.04: a CHARACTER unit); an unselected one cannot.
    list.roster->warlord = ArmyWarlord{first, "Trygon"};
    EXPECT_TRUE(with_text(army_problems(list, tyranids(), army_resolver()), "must be a CHARACTER unit").empty());
    list.roster->warlord = ArmyWarlord{first + 2, "Trygon"};
    EXPECT_EQ(with_text(army_problems(list, tyranids(), army_resolver()), "must be a CHARACTER unit").size(), 1u);
    // A third model is one too many.
    list.units[first + 2].selected = {"Keywords"};
    const std::vector<ArmyProblem> over = selection_problems(list, muster, sheets);
    ASSERT_EQ(over.size(), 1u);
    EXPECT_TRUE(has(over.front().reason, "Keywords selects up to 2 models")) << over.front().reason;
    // Selected by a rule the roster's detachments don't have, or a unit it can't select.
    list.roster->detachments = {"Invasion Fleet"};
    EXPECT_TRUE(has(selection_problems(list, roster_muster(tyranids(), list), sheets).front().reason,
                    "which no detachment of the roster has"));
    list.roster->detachments = {"Subterranean Assault"};
    list.units[0].selected = {"Keywords"};
    EXPECT_FALSE(with_text(selection_problems(list, muster, sheets), "is not a unit 'Keywords' can select").empty());
}

TEST(D174_Muster, MastersOfMisdirectionGivesInfiltratorsToTheSelectedUnitsAndTheirCharacters) {
    ArmyList list = csm_strike_force();
    list.roster->detachments = {"Deceptors"};
    // The stock list's Legionaries are units 0, 4, 9, 10 and 11; its Chaos Lords 1 and 5.
    for (const std::size_t i : {0u, 4u, 9u}) list.units[i].selected = {"Masters of Misdirection"};
    list.units[1].attached_to = 0;
    std::vector<Datasheet> keep;
    const std::vector<const Datasheet*> sheets = sheets_of(list, keep);
    const std::vector<const RecordMuster*> muster = roster_muster(csm(), list);
    ASSERT_EQ(muster.size(), 1u);
    EXPECT_TRUE(selection_problems(list, muster, sheets).empty());
    EXPECT_EQ(muster_gains(muster, list, 0, sheets).abilities, std::vector<std::string>{"Infiltrators"});
    EXPECT_EQ(muster_gains(muster, list, 1, sheets).abilities, std::vector<std::string>{"Infiltrators"});  // attached
    EXPECT_TRUE(muster_gains(muster, list, 5, sheets).empty());   // a Chaos Lord leading no selected unit
    EXPECT_TRUE(muster_gains(muster, list, 10, sheets).empty());  // not selected
    // Strike Force: up to 3 Legionaries.
    list.units[10].selected = {"Masters of Misdirection"};
    const std::vector<ArmyProblem> over = selection_problems(list, muster, sheets);
    ASSERT_EQ(over.size(), 1u);
    EXPECT_TRUE(has(over.front().reason, "selects up to 3 units")) << over.front().reason;
}

TEST(D174_Muster, TheSelectionIsAFormat2Field) {
    ArmyList list = csm_strike_force();
    list.units.at(0).selected = {"Masters of Misdirection"};
    const Json j = list;
    EXPECT_EQ(j.at("units").at(0).at("selected"), Json::array({"Masters of Misdirection"}));
    EXPECT_FALSE(j.at("units").at(1).contains("selected"));
    EXPECT_EQ(j.get<ArmyList>(), list);
    Json bad = j;
    bad["units"][0]["selected"] = Json::array();
    EXPECT_THROW((void)bad.get<ArmyList>(), DataError);
    Json one = Json(wh40k::test::format_one(list));
    one["units"][0]["selected"] = {"Masters of Misdirection"};
    EXPECT_THROW((void)one.get<ArmyList>(), DataError);
}

TEST(D174_Muster, TheScenariosGainsAreTheUnitsKeywordsAndCoreAbilities) {
    Json trygon = unit_json("library_tyranids/trygon.json", {{"Trygon", 1, {"Trygon scything talons", "Bio-electric pulse"}}},
                            30.0f);
    trygon["gains"] = Json{{"rules", {"Keywords"}}, {"keywords", {"BURROWER", "CHARACTER"}}};
    Json legionaries = unit_json("chaos_chaos_space_marines/legionaries.json",
                                 {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                                  {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                                 30.0f);
    legionaries["gains"] = Json{{"rules", {"Masters of Misdirection"}}, {"abilities", {"Infiltrators"}}};
    GameState gs = build(small_battle({legionaries}, {trygon}));
    const Unit& t = unit_with(gs, Side::B, "Trygon");
    EXPECT_TRUE(has_keyword(t, "Character"));
    EXPECT_TRUE(has_keyword(t, "Burrower"));
    EXPECT_TRUE(has_infiltrators(unit_with(gs, Side::A, "Aspiring Champion")));
    // Malformed: no rules, a name no core ability has.
    Json bad = legionaries;
    bad["gains"].erase("rules");
    EXPECT_THROW((void)build(small_battle({bad}, {trygon})), DataError);
    bad = legionaries;
    bad["gains"]["abilities"] = {"Gargantuan Leap"};
    EXPECT_THROW((void)build(small_battle({bad}, {trygon})), DataError);
}

// ==== AR_<Rule>: each record ====

TEST(AR_BrutalAttrition, MeleeAttacksAllocatedGiveTheAttackersDice) {
    const RuleRecord r = csm_rule("brutal_attrition");
    EXPECT_EQ(block<RecordRetaliate>(r.effects.at(0)).per, RetaliatePer::AttackAllocated);
    EXPECT_EQ(block<RecordRetaliate>(r.effects.at(0)).max_dice, 6);
    EXPECT_TRUE(r.effects.at(1).retaliation);
    EXPECT_EQ(step<RecordPool>(r.effects.at(1), 0).per, RecordPoolPer::Counted);
}

TEST(AR_BrutalExample, FireOverwatchFor0CPThenABodyguardModelIsDestroyed) {
    const RecordEffect e = csm_rule("brutal_example").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::StratagemTargets);
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    EXPECT_TRUE(e.cost_free);
    EXPECT_TRUE(step<RecordDestroyModel>(e, 0).models.bodyguard);
}

TEST(AR_CreationsOfBile, SixAugmentationsOrTwoD6) {
    const RecordEffect e = csm_rule("creations_of_bile").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::StartOfBattleRound);
    EXPECT_EQ(e.lifetime, RuleLifetime::Battle);
    EXPECT_EQ(step<RecordChoose>(e, 0).options, 7u);  // six augmentations and "Roll two D6"
}

TEST(AR_CrownOfWorms, LoneOperativeNearVehiclesAndLongerRanges) {
    const RuleRecord r = csm_rule("crown_of_worms");
    EXPECT_TRUE(block<RecordGrant>(r.effects.at(0)).core_ability.has_value());
    EXPECT_EQ(r.effects.at(1).blocks.size(), 2u);
}

TEST(AR_Detonator, TheEnemyModelsDeadlyDemiseIsAutomatic) {
    const RuleRecord r = csm_rule("detonator");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::DeadlyDemise);
    EXPECT_EQ(r.stratagem->target.near_trigger_unit, 18);
    EXPECT_TRUE(std::holds_alternative<RecordDeadlyDemise>(r.effects.front().blocks.front()));
}

TEST(AR_Executioner, HitsBelowHalfAndBattleShockAroundTheVictim) {
    const RuleRecord r = csm_rule("executioner");
    EXPECT_EQ(block<RecordModify>(r.effects.at(0)).attacks.target.strength, RecordStrength::BelowHalf);
    EXPECT_EQ(trigger_of(r.effects.at(1)), RecordTrigger::DestroysUnit);
    EXPECT_EQ(step<RecordTest>(r.effects.at(1), 0).from, RecordFrom::Victim);
}

TEST(AR_ExplodingHorrors, BrimstoneHorrorsDestroyedOn4PlusForMortalWounds) {
    const RecordEffect e = csm_rule("exploding_horrors").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::SelectedToFight);
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(step<RecordDestroyModel>(e, 1).models.types, std::vector<std::string>{"Brimstone Horror"});
}

TEST(AR_EyeOfTheGods, ACharacterThatDestroysAUnitGainsCharacteristics) {
    const RuleRecord r = csm_rule("eye_of_the_gods");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::DestroysUnit);
    EXPECT_EQ(r.effects.front().lifetime, RuleLifetime::Battle);
    EXPECT_EQ(r.effects.front().blocks.size(), 6u);
}

TEST(AR_GlutOfSouls, ModelsDestroyedHealTheEngineAfterItsAttacks) {
    const RuleRecord r = csm_rule("glut_of_souls");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::SelectedToFight);
    EXPECT_TRUE(r.effects.at(1).retaliation);
}

TEST(AR_HorribleFascination, OnceForTheArmyAtTheStartOfTheOpponentsShootingPhase) {
    const RecordEffect e = csm_rule("horrible_fascination").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerPhase);
    EXPECT_EQ(step<RecordRollStep>(e, 1).table.size(), 3u);
}

TEST(AR_MalignSacrifice, ADarkDiscipleIsDestroyedForMortalWounds) {
    const RecordEffect e = csm_rule("malign_sacrifice").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::StartOfPhase);
    EXPECT_EQ(step<RecordDestroyModel>(e, 2).models.types, std::vector<std::string>{"Dark Disciple"});
}

TEST(AR_MastersOfMisdirection, ListBuildingAlone) {
    const RuleRecord r = csm_rule("masters_of_misdirection");
    EXPECT_TRUE(r.effects.empty());
    EXPECT_EQ(r.muster->rule, "Masters of Misdirection");
}

TEST(AR_MutatedBodyguard, CharactersLeadingOgrynsHaveFeelNoPain4Plus) {
    const RecordEffect e = csm_rule("mutated_bodyguard").effects.front();
    EXPECT_TRUE(block<RecordGrant>(e).core_ability.has_value());
    ASSERT_TRUE(e.models.has_value());
}

TEST(AR_RaidersDue, OneChargeDieReRolledTowardsAnObjective) {
    const RecordEffect e = csm_rule("raiders_due").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(block<RecordReroll>(e).roll, RecordRoll::Charge);
}

TEST(AR_SelflessDemise, EachDamnedModelDestroyedIsADieOn6) {
    const RuleRecord r = csm_rule("selfless_demise");
    EXPECT_EQ(block<RecordRetaliate>(r.effects.at(0)).per, RetaliatePer::ModelDestroyed);
    EXPECT_EQ(step<RecordPool>(r.effects.at(1), 0).on, 6);
}

TEST(AR_SpecimensForTheSpider, WoundReRollsAndTestsAfterCharactersFall) {
    const RuleRecord r = csm_rule("specimens_for_the_spider");
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).roll, RecordRoll::Wound);
    EXPECT_EQ(block<RecordRetaliate>(r.effects.at(1), 0).as, "character");
    EXPECT_EQ(block<RecordRetaliate>(r.effects.at(1), 1).as, "warlord");
    EXPECT_EQ(r.effects.at(2).retaliation_count, "character");
    EXPECT_EQ(r.effects.at(2).retaliation_unless, "warlord");
    EXPECT_EQ(r.effects.at(3).retaliation_count, "warlord");
}

TEST(AR_TallyOfPestilence, SevenEnemyModelsForOneCP) {
    const RuleRecord r = csm_rule("tally_of_pestilence");
    EXPECT_EQ(std::get<RecordTally>(r.effects.at(0).blocks.front()).destroyed_by.keywords,
              (std::vector<std::string>{"NURGLE", "LEGIONES DAEMONICA"}));
    EXPECT_EQ(std::get<RecordTallyCp>(r.effects.at(1).steps.front()).cp, 1);
}

TEST(AR_ToTheFavouredTheSpoils, ASurgeMoveAfterLosingWounds) {
    const RuleRecord r = csm_rule("to_the_favoured_the_spoils");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::HasShot);
    EXPECT_EQ(r.stratagem->when.player, RecordPlayer::Opponent);
}

TEST(AR_UnrestrainedTerror, OneTestPerEnemyUnitNearAWarDogInItsAura) {
    const RuleRecord r = csm_rule("unrestrained_terror");
    EXPECT_EQ(r.effects.at(0).when, RecordWhen::Aura);
    EXPECT_TRUE(r.effects.at(1).trigger->one_or_more);
    EXPECT_TRUE(step<RecordTest>(r.effects.at(1), 0).battle_shock);
}

TEST(AR_HeadTaker, MeasuredFromTheWholeAttachedUnit) {
    // D-173 section 12: "select one enemy unit within Engagement Range of this model's unit".
    EXPECT_EQ(step<RecordSelect>(csm_rule("head_taker").effects.front(), 0).from, RecordFrom::Unit);
}

TEST(AR_TerrifyingAssault, OneTestPerEnemyUnitNearOneOrMoreRaptors) {
    // D-173 section 12: "each enemy unit within Engagement Range of one or more units with this ability".
    const RecordEffect e = csm_rule("terrifying_assault").effects.front();
    EXPECT_TRUE(e.trigger->one_or_more);
    EXPECT_EQ(e.trigger->player, RecordPlayer::Any);
}

TEST(AR_AblativeCarapace, FeelNoPain5PlusOr4PlusOnAnObjective) {
    const RuleRecord r = tyr_rule("ablative_carapace");
    EXPECT_EQ(r.stratagem->cp, 2);
    EXPECT_EQ(r.effects.size(), 2u);
}

TEST(AR_BiophagicFlow, FeedTheSwarmsRangePlus3) {
    const RecordEffect e = tyr_rule("biophagic_flow").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Aura);
}

TEST(AR_BroodguardImpulse, TheDestroyersAreWoundedMoreEasily) {
    const RuleRecord r = tyr_rule("broodguard_impulse");
    EXPECT_TRUE(r.stratagem->target.just_destroyed);
    EXPECT_EQ(r.effects.front().lifetime, RuleLifetime::Battle);
}

TEST(AR_CorrosiveViscera, AMonstersDeadlyDemiseIsAutomatic) {
    const RuleRecord r = tyr_rule("corrosive_viscera");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::DeadlyDemise);
    EXPECT_TRUE(std::holds_alternative<RecordDeadlyDemise>(r.effects.front().blocks.front()));
}

TEST(AR_HuntingGrounds, ArrivingEnemyUnitsTestOn2Plus) {
    const RecordEffect e = tyr_rule("hunting_grounds").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::SetUp);
    EXPECT_TRUE(step<RecordRollStep>(e, 0).success_select);
}

TEST(AR_IrresistibleWill, ReRollsOf1AgainstOneTargetInAnAura) {
    const RuleRecord r = tyr_rule("irresistible_will");
    EXPECT_EQ(r.effects.front().when, RecordWhen::Aura);
}

TEST(AR_Neurocytes, SynapseWhileInAnotherUnitsSynapseRange) {
    const RecordEffect e = tyr_rule("neurocytes").effects.front();
    ASSERT_TRUE(e.while_unit.has_value());
    EXPECT_EQ(e.while_unit->in_aura, "Synapse");
    // "excluding NEUROGAUNT units": the Neurogaunts datasheet's name as a keyword (app 02.01.01, D-174).
    EXPECT_EQ(e.while_unit->in_aura_not_from, std::vector<std::string>{"NEUROGAUNTS"});
}

TEST(AR_NullNodules, OncePerBattleFeelNoPainAgainstPsychicAttacks) {
    const RecordEffect e = tyr_rule("null_nodules").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::AttackAllocated);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
}

TEST(AR_Paroxysm, AttacksMinus1OrMortalWoundsOnThePsyker) {
    const RecordEffect e = tyr_rule("paroxysm").effects.front();
    EXPECT_EQ(step<RecordRollStep>(e, 1).table.size(), 2u);
}

TEST(AR_PreservationImperative, FewerThanFiveModelsForBlast) {
    EXPECT_TRUE(std::holds_alternative<RecordBlast>(tyr_rule("preservation_imperative").effects.front().blocks.front()));
}

TEST(AR_ProteanPurpose, TheArmyRuleIsItsDetachmentsAndReplacesSingularPurpose) {
    EXPECT_TRUE(std::holds_alternative<RecordHandWritten>(tyr_rule("protean_purpose").effects.front().blocks.front()));
    const RecordEffect e = tyr_rule("protean_purpose_talons").effects.front();
    EXPECT_EQ(e.replaces, "Singular Purpose");
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(step<RecordChoose>(e, 0).objectives);
}

TEST(AR_ReclaimBiomass, RegainWoundsOrReturnModels) {
    const RecordEffect e = tyr_rule("reclaim_biomass").effects.front();
    EXPECT_TRUE(step<RecordSelect>(e, 0).once_each_named);
    EXPECT_EQ(e.steps.size(), 5u);
}

TEST(AR_RegeneratingMonstrosity, RegeneratedTwicePerPhase) {
    const RuleRecord r = tyr_rule("regenerating_monstrosity");
    const RecordSelectedUpTo& s = block<RecordSelectedUpTo>(r.effects.front());
    EXPECT_EQ(s.as, "regenerated");
    EXPECT_EQ(s.times, 2);
}

TEST(AR_SingularPurpose, AnEnemyUnitOrAnObjective) {
    const RuleRecord r = tyr_rule("singular_purpose");
    EXPECT_TRUE(step<RecordChoose>(r.effects.at(0), 0).objectives);
    ASSERT_TRUE(r.effects.at(1).while_unit.has_value());
}

TEST(AR_SwallowWhole, CriticalWoundsOn2PlusAndHealingOnAKill) {
    const RuleRecord r = tyr_rule("swallow_whole");
    EXPECT_EQ(block<RecordCritical>(r.effects.at(0)).on, 2);
    EXPECT_EQ(r.effects.at(1).trigger->weapons, std::vector<std::string>{"Gaping maw"});
}

TEST(AR_SwarmingAssault, OneChargeDieReRolledInAnAura) {
    const RuleRecord r = tyr_rule("swarming_assault");
    EXPECT_EQ(r.effects.front().when, RecordWhen::Aura);
}

TEST(AR_TerrorFromTheDeep, ATableOfMortalWoundsAndTests) {
    const RecordEffect e = tyr_rule("terror_from_the_deep").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::SetUp);
    EXPECT_EQ(step<RecordRollStep>(e, 0).table.size(), 3u);
}

TEST(AR_VanguardPrime, TheDeathleaperLosesHunterOrganism) {
    const RuleRecord r = tyr_rule("vanguard_prime");
    EXPECT_EQ(block<RecordLoseRule>(r.effects.front()).rule, "Hunter Organism");
}

TEST(AR_FeedTheSwarm, TheRegeneratedSelectionIsNamed) {
    bool found = false;
    for (const RecordEffect& e : tyr_rule("feed_the_swarm").effects) {
        for (const RecordStep& s : e.steps) {
            if (const auto* x = std::get_if<RecordSelect>(&s); x != nullptr && x->as == "regenerated") {
                found = true;
                EXPECT_TRUE(x->once_each_named);
            }
        }
    }
    EXPECT_TRUE(found);
}
