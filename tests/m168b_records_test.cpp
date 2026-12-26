// M168b (D-175): the long tail of batch 4.2, part 2: the 32 heavy texts the coordinator's ruling of 2026-12-17 moved
// out of M168 (D-174 section 2): new units added to the army, Tunnel Markers, a charge or shooting out of phase, enemy
// units moved over, Split and a datasheet switched, models set back up, close quarters and Fortifications, Shadow Form,
// Soul Link, Mortal Thralls and the rest. Each record reads, is written back exactly and has the text's parts
// (AR_<Rule>); the coverage report lists nothing not applied in the two catalogues but the Crucible's two (D175_Survey);
// the new forms read and malformed ones are refused with their reason (D175_Reader).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/serialization/json.hpp"
#include "core/state/rule_record.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

const std::string kCsm = "chaos_chaos_space_marines";
const std::string kTyr = "tyranids";

struct File {
    std::string catalogue;
    std::string file;
};

const std::vector<File>& m168b_files() {
    static const std::vector<File> files{
        {kCsm, "chirurgeon"},        {kCsm, "delightful_agonies"}, {kCsm, "falsehood"},
        {kCsm, "flying_horror"},     {kCsm, "formless_horror"},    {kCsm, "fortification"},
        {kCsm, "guns_blazing"},      {kCsm, "horrors_are_pink"},   {kCsm, "malign_cover"},
        {kCsm, "merciless_pursuit"}, {kCsm, "mortal_thralls"},     {kCsm, "screaming_descent"},
        {kCsm, "shadow_form"},       {kCsm, "siege_shield"},       {kCsm, "slashing_dive"},
        {kCsm, "soul_link"},         {kCsm, "split_blue_horrors"}, {kCsm, "split_pink_horrors"},
        {kTyr, "aerial_seeding"},    {kTyr, "catalytic_biofortification"}, {kTyr, "floating_death"},
        {kTyr, "imperative_dominance"}, {kTyr, "parasitic_infection"}, {kTyr, "psychostatic_disruption"},
        {kTyr, "replenishing_swarms"}, {kTyr, "seed_mucolids"},     {kTyr, "seed_spore_mines"},
        {kTyr, "spore_mine_cysts"},  {kTyr, "surprise_assault_detachment"}, {kTyr, "synaptic_goading"},
        {kTyr, "tunnel_network"},    {kTyr, "unending_waves"}};
    return files;
}

Json record_json(const std::string& catalogue, const std::string& file) {
    return read_json_file(repo_root() / "data/rules" / catalogue / (file + ".json"));
}
RuleRecord csm_rule(const std::string& file) { return parse_rule_record(record_json(kCsm, file), file); }
RuleRecord tyr_rule(const std::string& file) { return parse_rule_record(record_json(kTyr, file), file); }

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
std::string hand_written(const RecordEffect& e) { return block<RecordHandWritten>(e).name; }

// The report's statuses by (hash, kind), in the two catalogue files.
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

// A minimal record of one effect with one step or block, for the reader's tests.
Json one(Json effect) {
    if (!effect.contains("when") && !effect.contains("limit")) effect["when"] = {{"on", "start_of_turn"}};
    if (!effect.contains("who")) effect["who"] = "unit";
    return Json{{"kind", "vibehammer-army-rule"},
                {"source", {{"kind", "datasheet_ability"}, {"datasheet", "x"}, {"name", "X"}, {"hash", "fnv1a64:0000000000000000"}}},
                {"effects", Json::array({effect})}};
}

}  // namespace

// ==== The survey: every rule of the two catalogues is applied, not in play, or the Crucible's ====

TEST(D175_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m168b_files().size(), 32u);
    for (const File& f : m168b_files()) {
        SCOPED_TRACE(f.file);
        const Json j = record_json(f.catalogue, f.file);
        EXPECT_EQ(Json(parse_rule_record(j, f.file)), j);
    }
}

TEST(D175_Survey, EveryRuleOfTheMilestoneIsAppliedInTheReport) {
    const auto statuses = report_statuses();
    for (const File& f : m168b_files()) {
        SCOPED_TRACE(f.file);
        const Json j = record_json(f.catalogue, f.file);
        const std::string kind = j.at("source").at("kind").get<std::string>();
        std::vector<std::string> hashes{j.at("source").at("hash").get<std::string>()};
        for (const Json& h : j.at("source").value("also_hashes", Json::array())) hashes.push_back(h.get<std::string>());
        // The catalogue report lists an army rule once by name (its first text's hash): an "also_hashes" text (Floating
        // Death's Mucolid Spores wording) is applied where a side's inventory lists it, and checked only if listed.
        for (std::size_t k = 0; k < hashes.size(); ++k) {
            const auto it = statuses.find({hashes[k], kind});
            if (k > 0 && it == statuses.end()) continue;
            ASSERT_NE(it, statuses.end()) << hashes[k];
            for (const std::string& s : it->second) {
                EXPECT_TRUE(s == "record" || s == "hand_written") << hashes[k] << ": " << s;
            }
        }
    }
}

TEST(D175_Survey, NothingIsNotAppliedInTheTwoCataloguesButTheCrucibles) {
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::set<std::string> not_applied;
    std::set<std::string> crucible;
    for (const Json& entry : report.at("catalogues")) {
        const std::string c = entry.at("catalogue").get<std::string>();
        if (!has(c, "/chaos_chaos_space_marines.json") && !has(c, "/tyranids.json")) continue;
        for (const Json& r : entry.at("rules")) {
            if (r.at("status") == "not_applied") not_applied.insert(r.at("key").at("name").get<std::string>());
            // M171 (D-178): the Crucible's two are out by their records, with their reason.
            if (r.at("status") == "not_in_play" && r.at("reason") == "D-178: out: Crucible content (D-163 section 4)") {
                crucible.insert(r.at("key").at("name").get<std::string>());
            }
        }
    }
    EXPECT_EQ(not_applied, std::set<std::string>{});
    EXPECT_EQ(crucible, (std::set<std::string>{"Crucible", "Alpha Warrior"}));
}

// ==== The record format (D-175) ====

TEST(D175_Reader, TheNewFiltersAndTriggerPartsRead) {
    const RuleRecord flying = csm_rule("flying_horror");
    EXPECT_TRUE(step<RecordSelect>(flying.effects.at(0), 0).units.moved_over);
    const RuleRecord falsehood = csm_rule("falsehood");
    const RecordUnitFilter& f = step<RecordSelect>(falsehood.effects.at(0), 0).units;
    EXPECT_EQ(f.attached, std::optional<bool>(false));
    EXPECT_EQ(f.at_least_models, 2);
    const RuleRecord tunnel = tyr_rule("tunnel_network");
    EXPECT_EQ(tunnel.stratagem->target.units.near_marker, "Tunnel Marker");
    EXPECT_EQ(tunnel.stratagem->target.units.near_marker_in, 9);
    const RuleRecord descent = csm_rule("screaming_descent");
    EXPECT_EQ(descent.stratagem->when.from_round, 2);
    const RuleRecord disruption = tyr_rule("psychostatic_disruption");
    EXPECT_EQ(disruption.effects.at(1).trigger->to_round, 2);
    const RuleRecord shadow = csm_rule("shadow_form");
    EXPECT_TRUE(block<RecordBattleShockStep>(shadow.effects.at(2)).wounded_single);
}

TEST(D175_Reader, MalformedPartsAreRefusedWithTheirReason) {
    // Each malformed step or block, and the part of the reason it is refused with.
    const auto step_of = [](const char* text) { return Json{{"do", Json::array({Json::parse(text)})}}; };
    const std::vector<std::pair<Json, std::string>> cases{
        // A place_unit places one thing; a unit placed in Strategic Reserves has no set-up area; "attach" goes with
        // "at_destroyed"; "again" is the rule's own unit's.
        {step_of(R"({"place_unit": {"subject": true, "copy": "trigger"}})"),
         "places a \"datasheet\", a \"copy\" or its \"subject\""},
        {step_of(R"({"place_unit": {"copy": "trigger", "reserves": true, "more_than_in": 6}})"), "no set-up area"},
        {step_of(R"({"place_unit": {"subject": true, "attach": true}})"), "\"attach\" goes with \"at_destroyed\""},
        {step_of(R"({"place_unit": {"datasheet": "data/units/x.json", "again": true}})"),
         "\"again\" sets the rule's own unit up again"},
        // A detonation's rows are a D6's faces, each in one row.
        {step_of(R"({"detonate": {"within_in": 3, "table": [{"from": 2, "to": 5, "mortal_wounds": 1},
                                                             {"from": 5, "to": 6, "mortal_wounds": 2}]}})"),
         "a face is in one row"},
        // Split's rows name a destroyed model's type; the D6 is 2-6.
        {step_of(R"({"add_models": {"on": 4, "rows": []}})"), "has rows"},
        {step_of(R"({"add_models": {"on": 7, "rows": [{"type": "A", "add": "B", "count": 1}]}})"), "2-6"},
        // "shoot" and "drop_attacks" are the trigger's unit's; "charge" the selection's.
        {step_of(R"({"shoot": "selected"})"), "\"shoot\" is \"trigger\""},
        {step_of(R"({"charge": "trigger"})"), "\"charge\" is \"selected\""},
        {step_of(R"({"drop_attacks": true})"), "\"drop_attacks\" is \"trigger\""},
        {step_of(R"({"deny_arrival": {"on": 1}})"), "2 to 6"},
        // A marker set-up has no other part; "near_marker" names its markers.
        {step_of(R"({"set_up": {"marker": {"name": "M", "wholly_within_in": 9, "more_than_in": 6}, "from_round": 1}})"),
         "no other part"},
        {step_of(R"({"select": {"units": {"side": "enemy", "near_marker": {"name": "", "wholly_within_in": 9}},
                                "count": 1}})"),
         "must be a non-empty string"},
        // "w_at_most" goes with "return_models"; "use_datasheet" names a file and the model types it waits for.
        {step_of(R"({"heal": {"dice": "D3", "w_at_most": 1}})"), "\"w_at_most\" goes with \"return_models\""},
        {step_of(R"({"use_datasheet": {"datasheet": "data/units/x.json"}})"), "model types"},
    };
    for (const auto& [effect, reason] : cases) {
        const std::string refusal = record_refusal(one(effect));
        EXPECT_TRUE(has(refusal, reason)) << effect.dump() << ": " << refusal;
    }
    // A set_back_up block's limit is a mandatory once per battle.
    Json limited = step_of(R"({"set_back_up": {"on": 2}})");
    limited["limit"] = "once_per_turn";
    EXPECT_TRUE(has(record_refusal(one(limited)), "mandatory \"once_per_battle\"")) << record_refusal(one(limited));
    // "also_hashes" are fnv1a64 hashes.
    Json bad = one(step_of(R"({"deny_set_up": {"within_in": 12}})"));
    bad["source"]["also_hashes"] = Json::array({"abc"});
    EXPECT_TRUE(has(record_refusal(bad), "is not an fnv1a64 hash")) << record_refusal(bad);
}

// ==== AR_<Rule>: each record ====

TEST(AR_Chirurgeon, FabiusBileSetBackUpOn2PlusTheFirstTime) {
    const RecordEffect e = csm_rule("chirurgeon").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(block<RecordSetBackUp>(e).on, 2);
    ASSERT_TRUE(e.models.has_value());
    EXPECT_EQ(e.models->types, std::vector<std::string>{"Fabius Bile"});
}

TEST(AR_DelightfulAgonies, SetBackUpOn2PlusTheFirstTime) {
    const RecordEffect e = csm_rule("delightful_agonies").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(block<RecordSetBackUp>(e).on, 2);
}

TEST(AR_Falsehood, ALegionaryReplacedByTheBearerAsItsLeader) {
    const RecordEffect e = csm_rule("falsehood").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::ReinforcementsStep);
    EXPECT_TRUE(e.optional);
    EXPECT_TRUE(step<RecordDestroyModel>(e, 1).silent);
    const RecordPlaceUnit& p = step<RecordPlaceUnit>(e, 2);
    EXPECT_EQ(p.what, PlaceWhat::Subject);
    EXPECT_TRUE(p.at_destroyed);
    EXPECT_TRUE(p.attach);
}

TEST(AR_FlyingHorror, AnEnemyUnitMovedOverTakesABattleShockTest) {
    const RecordEffect e = csm_rule("flying_horror").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndsMove);
    EXPECT_TRUE(e.trigger->self);
    EXPECT_EQ(e.trigger->moves.size(), 2u);
    EXPECT_TRUE(step<RecordTest>(e, 1).battle_shock);
}

TEST(AR_FormlessHorror, ATestBeforeTargetingItAndItsAttacksDroppedOnAFailure) {
    const RecordEffect e = csm_rule("formless_horror").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::Targeted);
    EXPECT_EQ(step<RecordTest>(e, 0).units, RecordUnits::Trigger);
    EXPECT_TRUE(std::holds_alternative<RecordDropAttacks>(e.steps.at(1)));
}

TEST(AR_Fortification, HandWritten) {
    const RuleRecord r = csm_rule("fortification");
    EXPECT_TRUE(r.any_army_faction);
    EXPECT_EQ(hand_written(r.effects.front()), "fortification");
}

TEST(AR_GunsBlazing, OncePerTurnTheCypherShootsTheEnemyUnitThatShot) {
    const RecordEffect e = csm_rule("guns_blazing").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::HasShot);
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    ASSERT_TRUE(e.trigger->targets.has_value());
    EXPECT_EQ(e.trigger->targets->within_in, 3);
    EXPECT_TRUE(std::holds_alternative<RecordShootStep>(e.steps.at(0)));
}

TEST(AR_HorrorsArePink, NoPinkHorrorLeftUsesTheBlueHorrorsDatasheet) {
    const RecordUseDatasheet u = block<RecordUseDatasheet>(csm_rule("horrors_are_pink").effects.front());
    EXPECT_EQ(u.datasheet, "data/units/chaos_chaos_daemons_library/blue_horrors.json");
    EXPECT_EQ(u.unless_types, std::vector<std::string>{"Pink Horror"});
}

TEST(AR_MalignCover, HandWritten) {
    EXPECT_EQ(hand_written(csm_rule("malign_cover").effects.front()), "malign_cover");
}

TEST(AR_MercilessPursuit, AChargeAtAUnitThatFellBack) {
    const RuleRecord r = csm_rule("merciless_pursuit");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::EndOfPhase);
    EXPECT_TRUE(r.stratagem->target.unengaged);
    EXPECT_TRUE(std::holds_alternative<RecordChargeStep>(r.effects.front().steps.at(1)));
}

TEST(AR_MortalThralls, TheDamnedUnitTakesTheDamageAsMortalWounds) {
    const RuleRecord r = csm_rule("mortal_thralls");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::TargetsSelected);
    EXPECT_EQ(step<RecordSelect>(r.effects.at(0), 0).as, "thralls");
    EXPECT_EQ(hand_written(r.effects.at(0)), "mortal_thralls");
    EXPECT_TRUE(r.effects.at(1).retaliation);
    EXPECT_EQ(r.effects.at(1).retaliation_count, "mortal_thralls");
    EXPECT_TRUE(step<RecordMortalWounds>(r.effects.at(1), 0).counted);
}

TEST(AR_ScreamingDescent, SetUpFromReservesThenNoChargeAndATest) {
    const RuleRecord r = csm_rule("screaming_descent");
    EXPECT_TRUE(r.stratagem->target.in_reserves);
    EXPECT_EQ(step<RecordPlaceUnit>(r.effects.at(0), 0).more_than_in, 6);
    EXPECT_TRUE(step<RecordTest>(r.effects.at(0), 2).battle_shock);
    EXPECT_TRUE(block<RecordIneligible>(r.effects.at(1)).charge);
    EXPECT_EQ(r.effects.at(1).lifetime, RuleLifetime::Turn);
}

TEST(AR_ShadowForm, ThreeAbilitiesOneEachBattleRound) {
    const RuleRecord r = csm_rule("shadow_form");
    ASSERT_EQ(r.effects.size(), 5u);
    EXPECT_EQ(step<RecordChoose>(r.effects.at(0), 0).options, 3u);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::BattleRound);
    EXPECT_EQ(block<RecordTargetableWithin>(r.effects.at(1)).in, 18);
    EXPECT_EQ(trigger_of(r.effects.at(3)), RecordTrigger::TestTaken);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(4)).dice, RecordDice::Ones);
}

TEST(AR_SiegeShield, TheDemolisherCannonAtEngagedUnits) {
    const RecordCloseQuarters c = block<RecordCloseQuarters>(csm_rule("siege_shield").effects.front());
    EXPECT_EQ(c.weapons, std::vector<std::string>{"Demolisher cannon"});
    EXPECT_TRUE(c.no_hit_penalty);
}

TEST(AR_SlashingDive, MortalWoundsOnAUnitMovedOver) {
    const RecordEffect e = csm_rule("slashing_dive").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_TRUE(step<RecordSelect>(e, 0).units.moved_over);
    EXPECT_EQ(step<RecordPool>(e, 1).on, 4);
}

TEST(AR_SoulLink, PsykerAndAnotherCharactersAbilities) {
    const RecordEffect e = csm_rule("soul_link").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextCommandPhase);
    EXPECT_TRUE(std::holds_alternative<RecordCopyAbilities>(e.steps.at(1)));
    EXPECT_EQ(block<RecordGrant>(e).keyword, "PSYKER");
}

TEST(AR_Split, BlueHorrorsSplitIntoBrimstoneHorrors) {
    const RecordAddModels a = step<RecordAddModels>(csm_rule("split_blue_horrors").effects.front(), 0);
    ASSERT_EQ(a.rows.size(), 1u);
    EXPECT_EQ(a.rows.front().add, "Brimstone Horror");
}

TEST(AR_Split, PinkHorrorsSplitIntoTwoBlueHorrors) {
    const RecordEffect e = csm_rule("split_pink_horrors").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::ModelDestroyed);
    const RecordAddModels& a = step<RecordAddModels>(e, 0);
    EXPECT_EQ(a.on, 4);
    ASSERT_EQ(a.rows.size(), 2u);
    EXPECT_EQ(a.rows.at(0).count, 2);
    EXPECT_EQ(a.rows.at(0).add, "Blue Horror");
}

TEST(AR_AerialSeeding, StartsInReservesUncountedAndItsPassengersDisembark) {
    const RuleRecord r = tyr_rule("aerial_seeding");
    EXPECT_TRUE(block<RecordStartInReserves>(r.effects.at(0)).uncounted);
    EXPECT_EQ(block<RecordArrivalDisembark>(r.effects.at(2)).more_than_in, 8);
    EXPECT_TRUE(block<RecordArrivalDisembark>(r.effects.at(2)).no_embark);
}

TEST(AR_CatalyticBiofortification, FeelNoPain4PlusAgainstMortalWounds) {
    const RuleRecord r = tyr_rule("catalytic_biofortification");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::SuffersMortalWounds);
    EXPECT_TRUE(block<RecordGrant>(r.effects.front()).core_ability.has_value());
}

TEST(AR_FloatingDeath, BothWordingsOneRecord) {
    const RuleRecord r = tyr_rule("floating_death");
    EXPECT_EQ(r.also_hashes.size(), 1u);
    ASSERT_EQ(r.effects.size(), 2u);
    EXPECT_EQ(trigger_of(r.effects.at(0)), RecordTrigger::EndsAnyMove);
    EXPECT_EQ(step<RecordDetonate>(r.effects.at(0), 0).table.size(), 2u);
    EXPECT_EQ(step<RecordDetonate>(r.effects.at(1), 0).within_in, 3);
}

TEST(AR_ImperativeDominance, AnImperativeForOneUnitInsteadOfTheArmys) {
    const RuleRecord r = tyr_rule("imperative_dominance");
    EXPECT_EQ(r.effects.front().overrides, "Synaptic Imperitives");
    // D-270: each imperative holds "while this unit is within Synapse Range of your army".
    ASSERT_TRUE(r.effects.front().while_unit.has_value());
    EXPECT_EQ(r.effects.front().while_unit->in_aura, "Synapse");
    EXPECT_EQ(step<RecordChoose>(r.effects.front(), 0).options, 3u);
}

TEST(AR_ParasiticInfection, RipperSwarmsWithinEngagementRangeOfTheVictimsUnit) {
    const RecordEffect e = tyr_rule("parasitic_infection").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::DestroysModel);
    const RecordPlaceUnit& p = step<RecordPlaceUnit>(e, 0);
    EXPECT_EQ(p.what, PlaceWhat::Datasheet);
    EXPECT_TRUE(p.engage_trigger);
    EXPECT_EQ(p.within_in, 3);
}

TEST(AR_PsychostaticDisruption, NoSetUpWithin12AndOnceADenial) {
    const RuleRecord r = tyr_rule("psychostatic_disruption");
    EXPECT_EQ(block<RecordDenySetUp>(r.effects.at(0)).within_in, 12);
    EXPECT_EQ(r.effects.at(1).limit, RuleLimit::OncePerBattle);
    EXPECT_EQ(std::get<RecordDenyArrival>(r.effects.at(1).steps.at(0)).on, 4);
}

TEST(AR_ReplenishingSwarms, WoundsOrModelsOfOneWound) {
    const RecordChoose c = step<RecordChoose>(tyr_rule("replenishing_swarms").effects.front(), 0);
    EXPECT_EQ(c.options, 2u);
}

TEST(AR_SeedMucolids, AMucolidSporesUnitInsteadOfShooting) {
    const RecordEffect e = tyr_rule("seed_mucolids").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    EXPECT_TRUE(std::holds_alternative<RecordCancelAttacks>(e.steps.at(0)));
    const RecordPlaceUnit& p = step<RecordPlaceUnit>(e, 1);
    EXPECT_TRUE(p.of_model);
    EXPECT_EQ(p.wholly_within_in, 18);
}

TEST(AR_SeedSporeMines, OneSporeMineForEachBiovore) {
    const RecordPlaceUnit p = step<RecordPlaceUnit>(tyr_rule("seed_spore_mines").effects.front(), 1);
    EXPECT_TRUE(p.per_model);
    EXPECT_EQ(p.wholly_within_in, 48);
    EXPECT_EQ(p.more_than_in, 8);
}

TEST(AR_SporeMineCysts, SixDiceOrNewSporeMines) {
    const RecordEffect e = tyr_rule("spore_mine_cysts").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndOfPhase);
    EXPECT_EQ(step<RecordPool>(e, 2).on, 3);
    EXPECT_EQ(step<RecordPlaceUnit>(e, 3).within_in, 6);
}

TEST(AR_SurpriseAssault, TunnelMarkersAndReRollsOf1) {
    const RuleRecord r = tyr_rule("surprise_assault_detachment");
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).dice, RecordDice::Ones);
    EXPECT_EQ(step<RecordPlaceMarker>(r.effects.at(1), 0).diameter_mm, 40.0f);
    // D-270: the Raveners' BURROWERS too, as Retreat Below (D-171).
    EXPECT_EQ(r.effects.at(1).trigger->units->any_keywords, (std::vector<std::string>{"BURROWER", "BURROWERS"}));
    EXPECT_EQ(block<RecordSetUpPermission>(r.effects.at(2)).marker, "Tunnel Marker");
    EXPECT_EQ(block<RecordMarkerRemoval>(r.effects.at(3)).within_in, 3);
}

TEST(AR_SynapticGoading, ASurgeMoveReRolledOrTowardsAnObjective) {
    const RuleRecord r = tyr_rule("synaptic_goading");
    EXPECT_EQ(r.stratagem->when.on.front(), RecordTrigger::MakesSurgeMove);
    EXPECT_EQ(block<RecordReroll>(r.effects.at(0)).roll, RecordRoll::Surge);
    EXPECT_TRUE(block<RecordSurgeOptions>(r.effects.at(1)).objective);
}

TEST(AR_TunnelNetwork, SetUpAgainNearAnotherMarker) {
    const RecordPlaceUnit p = step<RecordPlaceUnit>(tyr_rule("tunnel_network").effects.front(), 0);
    EXPECT_TRUE(p.again);
    EXPECT_TRUE(p.other_marker);
    EXPECT_EQ(p.marker_in, 9);
}

TEST(AR_UnendingWaves, ACopyInStrategicReservesOncePerBattle) {
    const RuleRecord r = tyr_rule("unending_waves");
    EXPECT_TRUE(r.stratagem->once_per_battle);
    EXPECT_EQ(r.stratagem->cp, 2);
    const RecordPlaceUnit& p = step<RecordPlaceUnit>(r.effects.front(), 0);
    EXPECT_EQ(p.what, PlaceWhat::Copy);
    EXPECT_TRUE(p.reserves);
}
