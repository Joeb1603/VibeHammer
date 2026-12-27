// M181d (D-203): the records of the wargear abilities D-203's non-weapon wargear form makes visible in the twelve Space
// Marines catalogues (the allied Agents of the Imperium datasheets' included): shields, medi-kits, banners, a
// psyber-eagle. Each is parsed and its blocks checked; a few are built into a battle to check they attach to the
// models that carry the wargear (`EntryAbility::carried`) or took it as an option (`WargearOption::wargear`), and to no
// other model.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/army_rules.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::build;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using Json = nlohmann::json;

namespace {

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

const std::string kSM = "imperium_space_marines";

const Catalogue& catalogue(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f->loaded.data;
}

// A record of the milestone: data/rules/imperium_<folder>/<file>.json.
RuleRecord parsed(const std::string& folder, const std::string& file) {
    return parse_rule_record(
        read_json_file(repo_root() / "data/rules" / ("imperium_" + folder) / (file + ".json")), "test");
}

template <class T>
const T& block(const RecordEffect& e, std::size_t i = 0) {
    return std::get<T>(e.blocks.at(i));
}
template <class T>
const T& step(const RecordEffect& e, std::size_t i) {
    return std::get<T>(e.steps.at(i));
}

struct Group {
    std::string type;
    int count = 1;
    std::vector<std::string> weapons;
};

Json unit(const std::string& file, const std::vector<Group>& groups, float x) {
    Json models = Json::array();
    for (const Group& g : groups) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    return {{"unit_file", "data/units/" + file + ".json"},
            {"models", models},
            {"formation", {{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}

// A Strike Force roster of Gladius Task Force with a Chaplain (the Warlord) and the scenario's units, as
// m181d_records_test.cpp builds it.
ArmyList list_with(const std::vector<Json>& units) {
    const Catalogue& c = catalogue(kSM);
    const CatalogueDatasheet* d = find_offered(c, "Chaplain");
    if (d == nullptr || !d->path) throw DataError("no Chaplain");
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(*d->path), *d->path);
    if (!chaplain) throw DataError("no default Chaplain");
    ArmyList l{"M181d", kSM, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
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

GameState battle(const std::vector<Json>& a) {
    Json scenario = small_battle(a, {termagants()});
    scenario["points_limit"] = 2000;
    add_army_rules(scenario, list_with(a), tyranids_strike_force(), factions().all, factions().resolve);
    return build(scenario);
}

std::optional<std::uint32_t> find_record(const GameState& gs, const std::string& name, const std::string& entry) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        const RuleKey& k = gs.army_rules->records[i].key;
        if (k.name == name && k.entry == entry) return i;
    }
    return std::nullopt;
}

// The model types of the models the record is attached to, sorted.
std::vector<std::string> bearer_types(const GameState& gs, const std::string& name, const std::string& entry) {
    std::vector<std::string> out;
    const auto r = find_record(gs, name, entry);
    if (!r) return out;
    for (const RecordAttachment& a : gs.army_rules->attachments) {
        if (a.record != *r || !a.unit) continue;
        for (const Unit& u : gs.units) {
            if (u.id != *a.unit) continue;
            for (const Model& m : u.models) {
                if (std::find(a.models.begin(), a.models.end(), m.id) != a.models.end()) out.push_back(m.type_name);
            }
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

// Each model type's W in the battle's side A units (the first model of each type).
std::optional<int> wounds_of(const GameState& gs, const std::string& type) {
    for (const Unit& u : gs.units) {
        if (u.side != Side::A) continue;
        for (const Model& m : u.models) {
            if (m.type_name == type) return m.characteristics.wounds;
        }
    }
    return std::nullopt;
}

const std::string kAssault = "imperium_space_marines/terminator_assault_squad";
const std::string kShieldTerminator = "Assault Terminator w/ Thunder Hammer & Storm Shield";
const std::string kClawTerminator = "Assault Terminator w/ Twin Lightning Claws";
const std::string kSergeant = "Assault Terminator Sergeant";

}  // namespace

// ---- +1 W, or a Wounds characteristic the profile already has ----

TEST(AR_RelicShield, OneRecordForBothDatasheetsAddsOneWoundToTheBearer) {
    const RuleRecord r = parsed("space_marines", "relic_shield");
    EXPECT_EQ(r.key.kind, RuleKind::WargearAbility);
    EXPECT_EQ(r.key.entry, "Relic Shield");
    ASSERT_EQ(r.effects.size(), 1u);
    const RecordEffect& e = r.effects.front();
    EXPECT_EQ(e.who, RecordWho::Models);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::Wounds);
    EXPECT_EQ(block<RecordModify>(e).modifier.op, ModifierOp::Add);
    EXPECT_EQ(block<RecordModify>(e).modifier.amount, DiceExpr::fixed(1));
}

TEST(AR_RelicShield, ACaptainWithTheThunderHammerAndRelicShieldHasSixWounds) {
    const GameState shield =
        battle({unit("imperium_space_marines/captain_with_jump_pack", {{"Captain with Jump Pack", 1, {"Thunder Hammer"}}}, 30)});
    EXPECT_EQ(bearer_types(shield, "Relic Shield", "Relic Shield"), std::vector<std::string>{"Captain with Jump Pack"});
    EXPECT_EQ(wounds_of(shield, "Captain with Jump Pack"), std::optional<int>(6));
    const GameState sword = battle({unit("imperium_space_marines/captain_with_jump_pack",
                                         {{"Captain with Jump Pack", 1, {"Heavy Bolt Pistol", "Astartes Chainsword"}}}, 30)});
    EXPECT_TRUE(bearer_types(sword, "Relic Shield", "Relic Shield").empty());
    EXPECT_EQ(wounds_of(sword, "Captain with Jump Pack"), std::optional<int>(5));
}

TEST(AR_StormShield, AssaultTerminatorsAWoundForTheSergeantAloneTheShieldModelsHaveFourAlready) {
    const RuleRecord r = parsed("space_marines", "storm_shield_assault_terminators");
    ASSERT_EQ(r.effects.size(), 1u);
    const RecordEffect& e = r.effects.front();
    EXPECT_EQ(e.who, RecordWho::Models);
    ASSERT_TRUE(e.models.has_value());
    EXPECT_EQ(e.models->types, std::vector<std::string>{kSergeant});
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::Wounds);
}

TEST(AR_StormShield, AssaultTerminatorsAttachedToTheShieldModelsAndTheSergeantWhoTookItNotTheClaws) {
    const GameState gs = battle({unit(kAssault,
                                      {{kSergeant, 1, {"Thunder Hammer"}},
                                       {kShieldTerminator, 2, {"Thunder Hammer"}},
                                       {kClawTerminator, 2, {"Twin Lightning Claws"}}},
                                      30)});
    EXPECT_EQ(bearer_types(gs, "Storm Shield", "Storm Shield"), (std::vector<std::string>{kSergeant, kShieldTerminator}));
    // "The bearer has a Wounds characteristic of 4": the Sergeant gains 1, the shield models keep their profile's 4.
    EXPECT_EQ(wounds_of(gs, kSergeant), std::optional<int>(4));
    EXPECT_EQ(wounds_of(gs, kShieldTerminator), std::optional<int>(4));
    EXPECT_EQ(wounds_of(gs, kClawTerminator), std::optional<int>(3));

    const GameState claws = battle({unit(kAssault,
                                         {{kSergeant, 1, {"Twin Lightning Claws"}}, {kClawTerminator, 4, {"Twin Lightning Claws"}}},
                                         30)});
    EXPECT_TRUE(bearer_types(claws, "Storm Shield", "Storm Shield").empty());
    EXPECT_EQ(wounds_of(claws, kSergeant), std::optional<int>(3));
}

TEST(AR_StormShield, WolfGuardTerminatorsAWoundForThePackLeaderAlone) {
    const RuleRecord r = parsed("space_wolves", "storm_shield_wolf_guard_terminators");
    const RecordEffect& e = r.effects.at(0);
    ASSERT_TRUE(e.models.has_value());
    EXPECT_EQ(e.models->types, std::vector<std::string>{"Wolf Guard Terminator Pack Leader"});
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::Wounds);
    const RuleRecord leader = parsed("space_wolves", "storm_shield_wolf_guard_battle_leader");
    EXPECT_FALSE(leader.effects.at(0).models.has_value());
    EXPECT_EQ(block<RecordModify>(leader.effects.at(0)).value, ModifiedValue::Wounds);
}

// ---- invulnerable saves ----

TEST(AR_StormShield, EachShieldsInvulnerableSaveIsSetForItsBearers) {
    const std::vector<std::pair<std::string, std::string>> fours{
        {"space_marines", "storm_shield_deathwatch_veterans"},
        {"agents_of_the_imperium", "storm_shield_deathwatch_kill_team"},
        {"agents_of_the_imperium", "endurant_shield"},
        {"space_wolves", "blizzard_shield"},
        {"space_wolves", "storm_shield_thunderwolf_cavalry"},
        {"space_wolves", "storm_shield_wolf_guard_headtakers"},
        {"space_wolves", "storm_shield_wulfen"}};
    for (const auto& [folder, file] : fours) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(folder, file);
        ASSERT_EQ(r.effects.size(), 1u);
        const RecordEffect& e = r.effects.front();
        EXPECT_EQ(e.who, RecordWho::Models);
        EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::InvulnSave);
        EXPECT_EQ(block<RecordModify>(e).modifier.op, ModifierOp::Set);
        EXPECT_EQ(block<RecordModify>(e).modifier.amount, DiceExpr::fixed(4));
    }
    const RuleRecord combat = parsed("space_marines", "combat_shield");
    EXPECT_EQ(block<RecordModify>(combat.effects.at(0)).modifier.amount, DiceExpr::fixed(5));
}

TEST(AR_StormShield, DeathwatchVeteransEveryModelTypeThatCarriesTheShieldIsABearer) {
    const std::string sgt = "Sgt w/ Storm shield and combi-weapon";
    const std::string vet = "Veteran w/ Storm shield and power weapon";
    const GameState gs = battle({unit("imperium_space_marines/deathwatch_veterans",
                                      {{sgt, 1, {"Combi-weapon"}},
                                       {vet, 2, {"Power weapon"}},
                                       {"Veteran w/ boltgun and power weapon", 2, {"Boltgun", "Power weapon"}}},
                                      30)});
    EXPECT_EQ(bearer_types(gs, "Storm shield", "Storm shield"), (std::vector<std::string>{sgt, vet}));
}

// ---- M181d part 2: the wargear abilities the newly built datasheets bring (D-203 section 6) ----

TEST(AR_RelicShield, TheCaptainsShieldIsTheSameRecordAndOnlyTheShieldOptionCarriesIt) {
    const RuleRecord r = parsed("space_marines", "relic_shield");
    EXPECT_NE(std::find(r.also_ids.begin(), r.also_ids.end(), "6c10-5b51-5bc0-8d2c"), r.also_ids.end());
    const GameState shield =
        battle({unit("imperium_space_marines/captain", {{"Captain", 1, {"Master-crafted power weapon", "Heavy Bolt Pistol"}}}, 30)});
    EXPECT_EQ(bearer_types(shield, "Relic Shield", "Relic Shield"), std::vector<std::string>{"Captain"});
    EXPECT_EQ(wounds_of(shield, "Captain"), std::optional<int>(6));
    const GameState fist = battle(
        {unit("imperium_space_marines/captain", {{"Captain", 1, {"Heavy Bolt Pistol", "Master-crafted bolter", "Power fist"}}}, 30)});
    EXPECT_TRUE(bearer_types(fist, "Relic Shield", "Relic Shield").empty());
    EXPECT_EQ(wounds_of(fist, "Captain"), std::optional<int>(5));
}

TEST(AR_StormShield, DeathwatchTerminatorsTheHammerAndShieldModelsHaveFourWounds) {
    const RuleRecord r = parsed("space_marines", "storm_shield_deathwatch_terminator_squad");
    ASSERT_EQ(r.effects.size(), 1u);
    EXPECT_EQ(r.key.entry, "Storm Shield");
    EXPECT_EQ(block<RecordModify>(r.effects.front()).value, ModifiedValue::Wounds);
    EXPECT_EQ(block<RecordModify>(r.effects.front()).modifier.amount, DiceExpr::fixed(1));
    const GameState gs = battle({unit("imperium_space_marines/deathwatch_terminator_squad",
                                      {{"Deathwatch Terminator Sergeant", 1, {"Power fist", "Storm bolter"}},
                                       {"Deathwatch Terminator", 2, {"Thunder Hammer"}},
                                       {"Deathwatch Terminator", 2, {"Power fist", "Storm bolter"}}},
                                      30)});
    EXPECT_EQ(bearer_types(gs, "Storm Shield", "Storm Shield"), std::vector<std::string>{"Deathwatch Terminator"});
    int four = 0;
    int three = 0;
    for (const Unit& u : gs.units) {
        if (u.side != Side::A) continue;
        for (const Model& m : u.models) {
            if (m.type_name == "Deathwatch Terminator") (m.characteristics.wounds == 4 ? four : three) += 1;
        }
    }
    EXPECT_EQ(four, 2);
    EXPECT_EQ(three, 2);
}

TEST(AR_StormShield, TheKillTeamsShieldsSetAFourPlusInvulnerableSave) {
    for (const auto& [folder, file] : std::vector<std::pair<std::string, std::string>>{
             {"space_marines", "astartes_shield_decimus_kill_team"}, {"agents_of_the_imperium", "storm_shield_aquila_kill_team"}}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parsed(folder, file);
        EXPECT_EQ(r.key.kind, RuleKind::WargearAbility);
        ASSERT_EQ(r.effects.size(), 1u);
        EXPECT_EQ(r.effects.front().who, RecordWho::Models);
        EXPECT_EQ(block<RecordModify>(r.effects.front()).value, ModifiedValue::InvulnSave);
        EXPECT_EQ(block<RecordModify>(r.effects.front()).modifier.op, ModifierOp::Set);
        EXPECT_EQ(block<RecordModify>(r.effects.front()).modifier.amount, DiceExpr::fixed(4));
    }
}

TEST(AR_HaywireMine, TheWolfScoutsMineIsTheDatasheetAbilitysTwoEffectsAsWargear) {
    const RuleRecord mine = parsed("space_wolves", "haywire_mine_wolf_scouts");
    const RuleRecord ability = parsed("space_marines", "haywire_mine");
    EXPECT_EQ(mine.key.kind, RuleKind::WargearAbility);
    EXPECT_EQ(mine.key.entry, "Haywire Mine");
    ASSERT_EQ(mine.effects.size(), ability.effects.size());
    // "within 6\" of this unit": a wargear ability is its bearer's alone, so its selections are measured "from": "unit"
    // (the datasheet ability is every model's already). Nothing else differs.
    Json effects = read_json_file(repo_root() / "data/rules/imperium_space_wolves/haywire_mine_wolf_scouts.json").at("effects");
    for (std::size_t i = 0; i < effects.size(); ++i) {
        EXPECT_EQ(std::get<RecordSelect>(mine.effects[i].steps.at(0)).from, RecordFrom::Unit);
        EXPECT_EQ(effects[i]["do"][0]["select"].erase("from"), 1u);
    }
    EXPECT_EQ(effects, read_json_file(repo_root() / "data/rules/imperium_space_marines/haywire_mine.json").at("effects"));
}

TEST(AR_BlessedWardings, ASixPlusInvulnerableSaveForTheUnitWhileLeading) {
    const RuleRecord r = parsed("agents_of_the_imperium", "blessed_wardings");
    const RecordEffect& e = r.effects.at(0);
    EXPECT_EQ(e.when, RecordWhen::Led);
    EXPECT_EQ(e.who, RecordWho::Unit);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::InvulnSave);
    EXPECT_EQ(block<RecordModify>(e).modifier.amount, DiceExpr::fixed(6));
}

// ---- healing and returning models ----

TEST(AR_HelixGauntlet, InTheCommandPhaseTheUnitHealsD3Wounds) {
    const RuleRecord r = parsed("space_marines", "helix_gauntlet");
    const RecordEffect& e = r.effects.at(0);
    ASSERT_TRUE(e.trigger.has_value());
    EXPECT_EQ(e.trigger->on, std::vector<RecordTrigger>{RecordTrigger::CommandPhase});
    EXPECT_FALSE(e.optional);
    EXPECT_EQ(step<RecordHeal>(e, 0).amount, parse_dice_expr("D3"));
    EXPECT_FALSE(step<RecordHeal>(e, 0).return_models);
}

TEST(AR_HealingSerum, AtTheStartOfTheCommandPhaseUpToD3ModelsReturnNoCharacters) {
    for (const std::string file : {"healing_serum", "salvationist_medikit"}) {
        SCOPED_TRACE(file);
        const RuleRecord e_record = parsed("agents_of_the_imperium", file);
        const RecordEffect& e = e_record.effects.at(0);
        ASSERT_TRUE(e.trigger.has_value());
        EXPECT_TRUE(e.optional);
        const RecordHeal& h = step<RecordHeal>(e, 0);
        EXPECT_TRUE(h.return_models);
        EXPECT_EQ(h.amount, parse_dice_expr("D3"));
        ASSERT_TRUE(h.models.has_value());
        EXPECT_EQ(h.models->not_keywords, std::vector<std::string>{"CHARACTER"});
    }
    const RuleRecord serum_record = parsed("agents_of_the_imperium", "healing_serum");
    const RecordEffect& serum = serum_record.effects.at(0);
    EXPECT_EQ(serum.trigger->on, std::vector<RecordTrigger>{RecordTrigger::StartOfPhase});
}

TEST(AR_ArbitesMediKit, ReturnsUpToD3ExactionVigilantsOnly) {
    const RuleRecord e_record = parsed("agents_of_the_imperium", "arbites_medi_kit");
    const RecordEffect& e = e_record.effects.at(0);
    const RecordHeal& h = step<RecordHeal>(e, 0);
    EXPECT_TRUE(h.return_models);
    ASSERT_TRUE(h.models.has_value());
    EXPECT_EQ(h.models->types.size(), 8u);
    for (const std::string& t : h.models->types) EXPECT_EQ(t.rfind("Exaction Vigilant", 0), 0u) << t;
}

TEST(AR_Narthecium, GreyKnightsTerminatorsReturnOneModel) {
    const RuleRecord e_record = parsed("agents_of_the_imperium", "narthecium_grey_knights_terminators");
    const RecordEffect& e = e_record.effects.at(0);
    EXPECT_TRUE(e.optional);
    EXPECT_TRUE(step<RecordHeal>(e, 0).return_models);
    EXPECT_EQ(step<RecordHeal>(e, 0).amount, DiceExpr::fixed(1));
}

// ---- the unit's characteristics and weapons ----

TEST(AR_AncientsBanner, GreyKnightsTerminatorsPlusOneOC) {
    const RuleRecord e_record = parsed("agents_of_the_imperium", "ancients_banner_grey_knights_terminators");
    const RecordEffect& e = e_record.effects.at(0);
    EXPECT_EQ(e.who, RecordWho::Unit);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::ObjectiveControl);
    EXPECT_EQ(block<RecordModify>(e).modifier.amount, DiceExpr::fixed(1));
}

TEST(AR_SimulacrumImperialis, SanctifiersLeadershipImprovedByOne) {
    const RuleRecord e_record = parsed("agents_of_the_imperium", "simulacrum_imperialis_sanctifiers");
    const RecordEffect& e = e_record.effects.at(0);
    EXPECT_EQ(e.who, RecordWho::Unit);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::Leadership);
}

TEST(AR_SoulguiltScanner, TheUnitsRangedWeaponsIgnoreCover) {
    const RuleRecord e_record = parsed("agents_of_the_imperium", "soulguilt_scanner");
    const RecordEffect& e = e_record.effects.at(0);
    EXPECT_EQ(e.who, RecordWho::Unit);
    const RecordGrant& g = block<RecordGrant>(e);
    ASSERT_TRUE(g.weapon_ability.has_value());
    EXPECT_EQ(g.weapons, std::optional<WeaponKind>(WeaponKind::Ranged));
}

TEST(AR_GlovodanPsyberEagle, AnEnemyUnitWithin18LosesCoverUntilTheNextCommandPhase) {
    const RuleRecord e_record = parsed("agents_of_the_imperium", "glovodan_psyber_eagle");
    const RecordEffect& e = e_record.effects.at(0);
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextCommandPhase);
    EXPECT_EQ(step<RecordSelect>(e, 0).count, 1);
    EXPECT_TRUE(std::holds_alternative<RecordNoCover>(e.blocks.at(0)));
}

TEST(AR_BannerOfMacragge, SecuresAtTheEndOfMovementAndOncePerBattleAttacksAndStrength) {
    const RuleRecord r = parsed("ultramarines", "banner_of_macragge");
    ASSERT_EQ(r.effects.size(), 2u);
    const RecordEffect& secure = r.effects[0];
    ASSERT_TRUE(secure.trigger.has_value());
    EXPECT_EQ(secure.trigger->on, std::vector<RecordTrigger>{RecordTrigger::EndOfPhase});
    EXPECT_TRUE(std::holds_alternative<RecordSecure>(secure.steps.at(0)));
    const RecordEffect& fight = r.effects[1];
    EXPECT_TRUE(fight.optional);
    EXPECT_EQ(fight.limit, RuleLimit::OncePerBattle);
    EXPECT_TRUE(fight.limit_army);
    EXPECT_EQ(block<RecordModify>(fight, 0).value, ModifiedValue::Attacks);
    EXPECT_EQ(block<RecordModify>(fight, 1).value, ModifiedValue::Strength);
}

// ---- the Chaos Space Marines catalogue's wargear (its own datasheets and the allied Chaos Daemons') ----

namespace {
RuleRecord chaos(const std::string& file) {
    return parse_rule_record(
        read_json_file(repo_root() / "data/rules/chaos_chaos_space_marines" / (file + ".json")), "test");
}
}  // namespace

TEST(AR_ChaosIcon, TheBearersUnitCanReRollItsDarkPactsTest) {
    const RuleRecord r = chaos("chaos_icon_dark_commune");
    EXPECT_EQ(r.key.kind, RuleKind::WargearAbility);
    const RecordRider& rider = block<RecordRider>(r.effects.at(0));
    EXPECT_EQ(rider.rule, "Dark Pacts");
    EXPECT_TRUE(rider.test_reroll);
}

TEST(AR_IconOfDespair, EnemyUnitsWithinSixInchesHaveTheirLeadershipWorsened) {
    const RuleRecord e_record = chaos("icon_of_despair");
    const RecordEffect& e = e_record.effects.at(0);
    EXPECT_EQ(e.when, RecordWhen::Aura);
    EXPECT_EQ(e.aura.range_in, 6);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::Leadership);
}

TEST(AR_VoiceEater, NoStratagemsOnEnemyUnitsEngagedWithTheBearersUnit) {
    const RuleRecord e_record = chaos("voice_eater");
    const RecordEffect& e = e_record.effects.at(0);
    EXPECT_EQ(e.when, RecordWhen::Aura);
    EXPECT_EQ(e.aura.range_in, 2);
    EXPECT_TRUE(e.aura.from_unit);
    EXPECT_TRUE(std::holds_alternative<RecordNoStratagems>(e.blocks.at(0)));
}

TEST(AR_CollarOfKhorne, FeelNoPainThreePlusAgainstPsychicAttacksForTheBearer) {
    const RuleRecord e_record = chaos("collar_of_khorne");
    const RecordEffect& e = e_record.effects.at(0);
    EXPECT_EQ(e.who, RecordWho::Models);
    ASSERT_TRUE(block<RecordGrant>(e).core_ability.has_value());
    EXPECT_EQ(block<RecordGrant>(e).core_ability->name, "Feel No Pain 3+ against psychic attacks");
    const RuleRecord brass_record = chaos("brass_collar_of_bloody_vengeance");
    const RecordEffect& brass = brass_record.effects.at(0);
    EXPECT_EQ(block<RecordGrant>(brass).core_ability->name, "Feel No Pain 3+ against mortal wounds and psychic attacks");
}

TEST(AR_FeelNoPain, TheCoreAbilitysDefinitionLinkedOnWargearIsInert) {
    for (const auto& [folder, file] : std::vector<std::pair<std::string, std::string>>{
             {"chaos_chaos_space_marines", "feel_no_pain_collar_of_khorne"},
             {"chaos_chaos_space_marines", "feel_no_pain_brass_collar"},
             {"imperium_agents_of_the_imperium", "feel_no_pain_arbites_medi_kit"}}) {
        SCOPED_TRACE(file);
        const RuleRecord r =
            parse_rule_record(read_json_file(repo_root() / "data/rules" / folder / (file + ".json")), "test");
        EXPECT_EQ(r.key.name, "Feel No Pain");
        EXPECT_EQ(std::get<RecordHandWritten>(r.effects.at(0).blocks.at(0)).name, std::string(kCoreDefinition));
    }
}

// D-203 section 3: the Canoptek Macrocytes' Accelerator Mandible, a Necrons wargear ability the form makes visible.
TEST(AR_AcceleratorMandible, AtTheStartOfEachFightPhaseACanoptekUnitWithinThreeInchesImprovesItsWeaponSkill) {
    const RuleRecord r = parse_rule_record(
        read_json_file(repo_root() / "data/rules/necrons/accelerator_mandible.json"), "test");
    EXPECT_EQ(r.key.entry, "Accelerator mandible");
    const RecordEffect& e = r.effects.at(0);
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_FALSE(e.optional);
    const RecordSelect& select = step<RecordSelect>(e, 0);
    EXPECT_EQ(select.from, RecordFrom::Unit);
    EXPECT_EQ(select.units.within_in, 3);
    EXPECT_EQ(select.units.keywords, std::vector<std::string>{"CANOPTEK"});
    const RecordModify& modify = block<RecordModify>(e);
    EXPECT_EQ(modify.value, ModifiedValue::Skill);
    EXPECT_EQ(modify.skill, WeaponKind::Melee);
}

// D-203 section 3: the Skitarii Vanguard's and Rangers' wargear, allied units an Imperial Knights army can take.
TEST(AR_Omnispex, TheBearersUnitsRangedWeaponsIgnoreCoverOnBothDatasheets) {
    const RuleRecord r = parse_rule_record(
        read_json_file(repo_root() / "data/rules/imperium_adeptus_mechanicus/omnispex.json"), "test");
    EXPECT_EQ(r.key.id, "de59-f65c-181a-8509");
    EXPECT_EQ(r.also_ids, std::vector<std::string>{"ba33-c21-bddc-ab0"});
    const RecordEffect& e = r.effects.at(0);
    EXPECT_EQ(e.who, RecordWho::Unit);
    EXPECT_TRUE(block<RecordGrant>(e).weapon_ability.has_value());
}

TEST(AR_EnhancedDataTether, AStratagemOnTheBearersUnitGainsOneCpOnAFivePlusARecordPerText) {
    for (const auto& [file, id] : std::vector<std::pair<std::string, std::string>>{
             {"enhanced_data_tether", "de59-f65c-181a-8509"},
             {"enhanced_data_tether_skitarii_rangers", "ba33-c21-bddc-ab0"}}) {
        SCOPED_TRACE(file);
        const RuleRecord r = parse_rule_record(
            read_json_file(repo_root() / "data/rules/imperium_adeptus_mechanicus" / (file + ".json")), "test");
        EXPECT_EQ(r.key.id, id);
        const RecordEffect& e = r.effects.at(0);
        ASSERT_TRUE(e.trigger.has_value());
        EXPECT_EQ(e.trigger->on, std::vector<RecordTrigger>{RecordTrigger::StratagemTargets});
        EXPECT_EQ(step<RecordRollStep>(e, 0).on, 5);
    }
}
