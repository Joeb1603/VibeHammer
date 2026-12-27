// M166 (D-172): the Tyranids' datasheet abilities and shared rules (batch 4.2): the army rules Bio-minefield, Chitinous
// Horrors, Feeder Tendrils, Sustained Hits and the Hyperadapted Raveners' Shadow in the Warp, the datasheets' abilities
// and the three hull datasheets' (the Harridan, the Hierophant and the Sporocyst), 62 records in data/rules/tyranids/;
// eight texts wait for M168 (Floating Death, Singular Purpose, Protean Purpose, Aerial Seeding, Neurocytes, Paroxysm,
// Swallow Whole, Terror from the Deep), with Seed Mucolids (case L1). The forms they needed (D-172): [HARPOONED] (a
// weapon ability: +2 to the charge roll and the charge must end engaged with the unit it hit), a rider on every use of a
// rule by the army (Psychic Terror), always within a rule's aura range (Neuroloids), an army rule's copy on wargear (the
// Hyperadapted Raveners' Shadow in the Warp), the Warlord rule the catalogue lists (Hunter Organism), the better of an
// invulnerable save set and the model's own (Warp Field), and a rule used when selected to fight or targeted in melee.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/decision.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::build;
using wh40k::test::later_rule_names;
using wh40k::test::without_records;
using wh40k::test::csm_strike_force;
using wh40k::test::in;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using wh40k::test::weapon_of;
using wh40k::test::with_stock_rules;
using Json = nlohmann::json;

namespace {

Json tyr(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json("tyranids/" + file + ".json", models, x);
}
Json lib(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json("library_tyranids/" + file + ".json", models, x);
}
Json one(const std::string& file, const std::string& type, const std::vector<std::string>& weapons, float x,
         bool library = false) {
    return library ? lib(file, {{type, 1, weapons}}, x) : tyr(file, {{type, 1, weapons}}, x);
}

Json termagants(float x = 20.0f) { return tyr("termagants", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x); }
Json haruspex(float x = 30.0f) { return one("haruspex", "Haruspex", {"Grasping tongue", "Shovelling claws", "Ravenous maw"}, x); }
Json norn_assimilator(float x = 30.0f) {
    return one("norn_assimilator", "Norn Assimilator", {"Monstrous scything talons", "Toxinjecter harpoon"}, x);
}
Json neurotyrant(float x = 30.0f) {
    return one("neurotyrant", "Neurotyrant", {"Neurotyrant claws and lashes", "Psychic scream"}, x);
}
Json zoanthropes(float x = 30.0f) {
    return tyr("zoanthropes", {{"Neurothrope", 1, {"Chitinous claws and teeth", "Warp blast"}},
                               {"Zoanthrope", 2, {"Chitinous claws and teeth", "Warp blast"}}},
               x);
}
Json hyperadapted_raveners(float x = 30.0f) {
    return lib("hyperadapted_raveners", {{"Ravener Prime", 1, {"Prime claws and talons"}},
                                         {"Ravener", 3, {"Ravener heavy claws and talons"}},
                                         {"Ravener w/ Venom bolt", 1, {"Venom bolt", "Ravener heavy claws and talons"}}},
               x);
}
Json tervigon(float x = 30.0f) { return one("tervigon", "Tervigon", {"Stinger salvoes", "Massive scything talons"}, x); }
Json swarmlord(float x = 30.0f) { return one("the_swarmlord", "The Swarmlord", {"Bone Sabres", "Synaptic Pulse"}, x); }
Json maleceptor(float x = 30.0f) { return one("maleceptor", "Maleceptor", {"Massive scything talons", "Psychic overload"}, x); }
Json venomthropes(float x = 30.0f) { return tyr("venomthropes", {{"Venomthrope", 3, {"Toxic lashes"}}}, x); }
Json hive_guard(float x = 30.0f) {
    return tyr("hive_guard", {{"Hive Guard w/ impaler cannon", 3, {"Impaler cannon", "Chitinous claws and teeth"}}}, x);
}
Json harridan(float x = 30.0f) { return one("harridan", "Harridan", {"Dire bio-cannon", "Gargantuan scything talons"}, x); }
Json hierophant(float x = 30.0f) {
    return one("hierophant", "Hierophant", {"Bio-plasma torrent", "Dire bio-cannon", "Lashwhip pods", "Titanic scything talons"}, x);
}
Json sporocyst(float x = 30.0f) { return one("sporocyst", "Sporocyst", {"Flensing whips", "Sporocyst bio-weapon"}, x); }
Json psychophage(float x = 30.0f) {
    return one("psychophage", "Psychophage", {"Talons and betentacled maw", "Psychoclastic torrent"}, x);
}
Json neurolictor(float x = 30.0f) { return one("neurolictor", "Neurolictor", {"Piercing claws and talons"}, x, true); }
Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json helbrute(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/helbrute.json", {{"Helbrute", 1, {"Close combat weapon", "Missile launcher", "Multi-melta"}}}, x);
}

// The stock Tyranid list with `units` added, so its inventory lists their datasheets' abilities (each record attaches
// to the scenario's units of its datasheet).
ArmyList tyranids_with(const std::vector<Json>& units) {
    ArmyList list = tyranids_strike_force();
    for (const Json& u : units) {
        ArmyUnit au;
        au.unit_file = u.at("unit_file").get<std::string>();
        for (const Json& m : u.at("models")) {
            au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                               m.at("weapons").get<std::vector<std::string>>()});
        }
        list.units.push_back(au);
    }
    return list;
}

// Side A the Tyranids (the stock list and `a`), side B the stock Chaos Space Marines.
Json battle_json(const std::vector<Json>& a, const std::vector<Json>& b = {legionaries()}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    return with_stock_rules(std::move(scenario), tyranids_with(a), csm_strike_force());
}

GameState battle(const std::vector<Json>& a, const std::vector<Json>& b = {legionaries()}) { return build(battle_json(a, b)); }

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
// The record attached to a unit of side A with a model of `type` (a datasheet ability of that datasheet).
std::uint32_t attached_record(const GameState& gs, const std::string& name, const std::string& type) {
    const Unit& u = unit_with(const_cast<GameState&>(gs), Side::A, type);
    for (const RecordAttachment& a : gs.army_rules->attachments) {
        if (a.unit == u.id && (gs.army_rules->records.at(a.record).key.name == name || record_name(gs, a.record) == name)) {
            return a.record;
        }
    }
    throw std::logic_error("no " + name + " on the " + type);
}

UnitId id_of(GameState& gs, Side side, const std::string& type) { return unit_with(gs, side, type).id; }

ActiveRuleEffect& in_force(GameState& gs, std::uint32_t record, std::optional<UnitId> unit, std::uint32_t effect = 0,
                           Side side = Side::A) {
    ActiveRuleEffect x;
    x.record = record;
    x.effect = effect;
    x.side = side;
    x.unit = unit;
    gs.rule_effects.push_back(x);
    return gs.rule_effects.back();
}

GameState at(GameState gs, Stage stage, Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json record_json(const std::string& file) { return read_json_file(repo_root() / "data/rules/tyranids" / (file + ".json")); }
RuleRecord parsed(const std::string& file) { return parse_rule_record(record_json(file), file); }

// The modifier of `v` the record `record` gives an attack (the stock lists' other records left out).
int attack_shift(const RecordAttackEffects& fx, ModifiedValue v, std::uint32_t record) {
    int out = 0;
    for (const auto& [value, m] : fx.modifiers) {
        if (value != v || m.source.record != record) continue;
        if (m.op == ModifierOp::Add) out += m.amount.fixed_value();
        if (m.op == ModifierOp::Subtract) out -= m.amount.fixed_value();
    }
    return out;
}
RecordAttackEffects attack_fx(const GameState& gs, const Unit& attacker, const std::string& weapon, const Unit& target) {
    const Model& m = attacker.models.front();
    return record_attack_effects(gs, attacker, m, weapon_of(m, weapon), target);
}
int value_shift(const GameState& gs, const Unit& unit, const Model& m, ModifiedValue v, std::uint32_t record) {
    int out = 0;
    for (const Modifier& x : record_characteristic_effects(gs, unit, m, v).modifiers) {
        if (x.source.record != record) continue;
        if (x.op == ModifierOp::Add) out += x.amount.fixed_value();
        if (x.op == ModifierOp::Subtract) out -= x.amount.fixed_value();
    }
    return out;
}

template <class T>
const T& step(const RecordEffect& e, std::size_t i) {
    return std::get<T>(e.steps.at(i));
}
template <class T>
const T& block(const RecordEffect& e, std::size_t i = 0) {
    return std::get<T>(e.blocks.at(i));
}
RecordTrigger trigger_of(const RecordEffect& e) { return e.trigger->on.front(); }

std::vector<TriggeredRule> fired(const GameState& gs, detail::Trigger t, std::uint32_t record) {
    std::vector<TriggeredRule> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.push_back(r);
    }
    return out;
}

const std::vector<std::string>& m166_files() {
    static const std::vector<std::string> files{
        "adaptable_predators", "adaptive_instincts", "aggressive_leader_beast", "airborne_predator", "alpha_invader",
        "alpha_leader", "alpha_warrior_tyranid_prime_with_lash_whip", "alpha_warrior_winged_tyranid_prime",
        "apex_beast", "bio_minefield", "bio_stimulus", "blistering_assault", "bounding_leap", "brood_progenitor",
        "burning_spray", "chitinous_horrors", "damaged_1_10_wounds_remaining_harridan",
        "damaged_1_10_wounds_remaining_hierophant", "damaged_1_4_wounds_remaining", "damaged_1_5_wounds_remaining",
        "death_blow", "death_from_below", "defensive_stance", "disruption_bombardment",
        "domination_of_the_hive_mind", "encephalic_diffusion", "fear_of_the_unseen", "feeder_tendrils",
        "feeder_tendrils_neurolictor", "feeding_frenzy", "foul_spores", "frenzied_metabolism", "grasping_tendrils",
        "grisly_spectacle", "harpoon_barbs", "hive_commander", "hive_defences", "hunter_organism",
        "hypersensory_array", "hypertoxic_miasma", "hypnotic_gaze", "it_itches", "malign_presence",
        "neural_disruption", "neuroloids", "node_lash", "pheromone_trail", "pouncing_leap", "psychic_terror",
        "psychological_saboteur", "shadow_in_the_warp_hyperadapted_raveners", "spawn_termagants", "spirit_leech",
        "stalking_forward", "subterranean_hunter", "subterranean_tunnels", "sustained_hits", "symbiotic_targeting",
        "unstoppable_monster", "vicious_insight", "warp_field", "winged_swarm"};
    return files;
}

}  // namespace

// ==== The survey: every M166 row is applied but the eight that wait ====

TEST(D172_Survey, EveryM166RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch42_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    // (hash, kind) -> each key's status, and whether that key is a Crucible datasheet's (answer 5: out).
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue").get<std::string>().find("/tyranids.json") == std::string::npos) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
        }
    }
    // M168 (D-174) applied six of the eight that waited; M168b (D-175) Floating Death and Aerial Seeding.
    const std::set<std::string> waiting{};
    int rows = 0;
    int applied = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M166") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const std::pair<std::string, std::string> key{row.at("hash").get<std::string>(), row.at("kind").get<std::string>()};
        ASSERT_EQ(status.count(key), 1u);
        const std::vector<std::string>& s = status.at(key);
        if (waiting.count(name) != 0) {
            EXPECT_TRUE(std::all_of(s.begin(), s.end(), [](const std::string& x) { return x == "not_applied"; }));
            continue;
        }
        ++applied;
        // Each key by its record (or hand-written), but a Crucible datasheet's (Alpha Warrior's Node Organism: out).
        const auto by_record = [](const std::string& x) { return x == "record" || x == "hand_written"; };
        EXPECT_GE(std::count_if(s.begin(), s.end(), by_record), static_cast<std::ptrdiff_t>(s.size()) - 1);
        EXPECT_TRUE(std::any_of(s.begin(), s.end(), by_record));
    }
    EXPECT_EQ(rows, 70);
    EXPECT_EQ(applied, 70);
}

TEST(D172_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m166_files().size(), 62u);
    for (const std::string& file : m166_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    }
}

// ==== The record format (D-172) ====

TEST(D172_Reader, TheNewFormsRead) {
    const RuleRecord terror = parsed("psychic_terror");
    EXPECT_TRUE(block<RecordRider>(terror.effects.front()).army);
    EXPECT_EQ(block<RecordRider>(terror.effects.front()).rule, "Shadow in the Warp");
    EXPECT_EQ(block<RecordRider>(terror.effects.front()).test_add, -1);
    const RuleRecord neuroloids = parsed("neuroloids");
    EXPECT_EQ(block<RecordAlwaysInAura>(neuroloids.effects.front()).rule, "Synapse");
    EXPECT_EQ(block<RecordHandWritten>(parsed("shadow_in_the_warp_hyperadapted_raveners").effects.front()).name, kArmyRuleCopy);
    EXPECT_EQ(block<RecordHandWritten>(parsed("hunter_organism").effects.front()).name, kWarlordListed);
    const RuleRecord instincts = parsed("adaptive_instincts");
    EXPECT_EQ(instincts.effects.front().trigger->on,
              (std::vector<RecordTrigger>{RecordTrigger::SelectedToFight, RecordTrigger::Targeted}));
}

TEST(D172_Reader, MalformedFormsAreRefusedWithTheirReason) {
    const auto refused = [](const Json& j, const std::string& needle) {
        const std::string why = record_refusal(j);
        EXPECT_TRUE(has(why, needle)) << j.dump() << "\n" << why;
    };
    Json j = record_json("psychic_terror");
    j["effects"][0]["do"][0]["rider"]["army"] = false;
    refused(j, "D-172: 'army' is true or omitted");
    j = record_json("neuroloids");
    j["effects"][0]["do"][1]["always_in_aura"] = Json::object();
    refused(j, "always_in_aura");
    j = record_json("hunter_organism");
    j["effects"][0]["do"][0]["hand_written"] = "warlord_listing";
    refused(j, "hand_written");
    j = record_json("adaptive_instincts");
    j["effects"][0]["when"]["on"] = Json::array({"selected_to_shoot", "targeted"});
    refused(j, "a list of triggers");
}

// ==== [HARPOONED] (D-172) ====

TEST(D172_Harpooned, TheWeaponAbilityReadsAndIsActiveAgainstMonstersAndVehicles) {
    GameState gs = battle({norn_assimilator()}, {legionaries(), helbrute(45.0f)});
    const Unit& norn = unit_with(gs, Side::A, "Norn Assimilator");
    const Model& m = norn.models.front();
    const std::vector<WeaponProfile>& profiles = m.weapons.at(wh40k::test::weapon_index(m, "Toxinjecter harpoon")).profiles;
    ASSERT_EQ(profiles.size(), 2u);  // melee, then ranged
    const WeaponProfile& harpoon = profiles.at(1);
    EXPECT_EQ(harpoon.kind, WeaponKind::Ranged);
    EXPECT_TRUE(std::any_of(harpoon.abilities.begin(), harpoon.abilities.end(),
                            [](const WeaponAbility& a) { return std::holds_alternative<ability::Harpooned>(a); }));
    EXPECT_EQ(Json(WeaponAbility{ability::Harpooned{}}), (Json{{"kind", "Harpooned"}}));
    EXPECT_EQ((Json{{"kind", "Harpooned"}}).get<WeaponAbility>(), WeaponAbility{ability::Harpooned{}});
}

TEST(D172_Harpooned, AUnitItHitWithin12InchesIsOfferedAsItDeclaresACharge) {
    GameState gs = at(battle({norn_assimilator()}, {legionaries(), helbrute(45.0f)}), Stage::Charge, Side::A);
    Unit& norn = unit_with(gs, Side::A, "Norn Assimilator");
    Unit& brute = unit_with(gs, Side::B, "Helbrute");
    Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(norn, 30, 20);
    row_at(brute, 30, 28);
    EXPECT_TRUE(harpoon_targets(gs, norn).empty());  // not hit this turn
    EXPECT_TRUE(has(harpoon_problem(gs, norn, brute.id).value_or(""), "D-172"));
    norn.turn_flags.harpooned.push_back(brute.id);
    EXPECT_EQ(harpoon_targets(gs, norn), std::vector<UnitId>{brute.id});
    EXPECT_FALSE(harpoon_problem(gs, norn, brute.id).has_value());
    EXPECT_TRUE(has(harpoon_problem(gs, norn, legion.id).value_or(""), "D-172"));  // not hit (nor a MONSTER/VEHICLE)
    // More than 12" away: not offered.
    row_at(brute, 30, 40);
    EXPECT_TRUE(harpoon_targets(gs, norn).empty());
    EXPECT_TRUE(has(harpoon_problem(gs, norn, brute.id).value_or(""), "12\""));
}

TEST(D172_Harpooned, TheNewFieldsRoundTrip) {
    const action::DeclareCharge plain{UnitId{4}};
    const action::DeclareCharge harpooned{UnitId{4}, UnitId{9}};
    EXPECT_FALSE(Json(GameAction{plain}).dump().find("harpooned") != std::string::npos);
    EXPECT_EQ(Json(GameAction{harpooned}).get<GameAction>(), GameAction{harpooned});
    EXPECT_EQ(Json(GameAction{plain}).get<GameAction>(), GameAction{plain});
    ChargeInProgress c{UnitId{4}, std::nullopt};
    EXPECT_FALSE(Json(c).contains("harpooned"));
    c.harpooned = UnitId{9};
    EXPECT_EQ(Json(c).get<ChargeInProgress>(), c);
    UnitTurnFlags f;
    EXPECT_FALSE(Json(f).contains("harpooned"));
    f.harpooned = {UnitId{9}, UnitId{11}};
    EXPECT_EQ(Json(f).get<UnitTurnFlags>(), f);
    GameState gs = battle({norn_assimilator()}, {helbrute(30.0f)});
    unit_with(gs, Side::A, "Norn Assimilator").turn_flags.harpooned = {id_of(gs, Side::B, "Helbrute")};
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

// ==== The engine forms (D-172) ====

TEST(D172_ArmyRider, PsychicTerrorSubtractsOneFromEachShadowInTheWarpTest) {
    GameState without = battle({termagants()});
    const std::uint32_t shadow = record_index(without, "Shadow in the Warp");
    EXPECT_TRUE(army_riders(without, Side::A, shadow).empty());
    GameState gs = battle({neurotyrant(30.0f), neurotyrant(40.0f)});
    const std::vector<RecordRider> riders = army_riders(gs, Side::A, record_index(gs, "Shadow in the Warp"));
    ASSERT_EQ(riders.size(), 1u);  // each record once, however many Neurotyrants
    EXPECT_EQ(riders.front().test_add, -1);
    // Not the opponent's, and not on the unit's own uses alone (record_riders skips an army rider).
    EXPECT_TRUE(army_riders(gs, Side::B, record_index(gs, "Shadow in the Warp")).empty());
    EXPECT_TRUE(record_riders(gs, unit_with(gs, Side::A, "Neurotyrant"), record_index(gs, "Shadow in the Warp")).empty());
}

TEST(D172_AlwaysInAura, NeuroloidsKeepsTheSelectedUnitsWithinSynapseRange) {
    GameState gs = battle({neurotyrant(10.0f), termagants(50.0f)});
    Unit& gants = unit_with(gs, Side::A, "Termagants");
    // Far from every SYNAPSE model of the stock list: move it to a corner.
    row_at(gants, 54, 2);
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.id != gants.id) row_at(u, 2, 10);
    }
    EXPECT_FALSE(in_rule_aura(gs, Side::A, "Synapse", gants));
    ActiveRuleEffect& x = in_force(gs, attached_record(gs, "Neuroloids", "Neurotyrant"), id_of(gs, Side::A, "Neurotyrant"));
    x.selected = {gants.id};
    x.until = RuleLifetime::UntilYourNextCommandPhase;
    EXPECT_TRUE(in_rule_aura(gs, Side::A, "Synapse", gants));
    // An enemy unit is never in a friendly aura by it.
    EXPECT_FALSE(in_rule_aura(gs, Side::A, "Synapse", unit_with(gs, Side::B, "Aspiring Champion")));
}

TEST(D172_ArmyRuleCopy, TheHyperadaptedRavenersHaveShadowInTheWarp) {
    GameState gs = battle({hyperadapted_raveners()});
    const Unit& raveners = unit_with(gs, Side::A, "Ravener Prime");
    const std::uint32_t shadow = record_index(gs, "Shadow in the Warp");
    // The army rule's record is attached to the unit (with the Ravener Prime, whose wargear it is).
    bool attached = false;
    for (const RecordAttachment& a : gs.army_rules->attachments) {
        if (a.record != shadow || a.unit != raveners.id) continue;
        attached = true;
        // 22.04: the bearer's only (it applies until the Ravener Prime is destroyed).
        ASSERT_EQ(a.models.size(), 1u);
        const auto prime = std::find_if(raveners.models.begin(), raveners.models.end(),
                                        [&a](const Model& m) { return m.id == a.models.front(); });
        ASSERT_NE(prime, raveners.models.end());
        EXPECT_EQ(prime->type_name, "Ravener Prime");
    }
    EXPECT_TRUE(attached);
    // One rule, the army's (its once-per-battle use shared): its Command phase offers it once, not once per copy.
    detail::Trigger t;
    t.kind = trigger_of(gs.army_rules->records.at(shadow).effects.front());
    const GameState theirs = at(gs, Stage::CommandAbilities, Side::B);
    std::size_t ours = 0;
    for (const TriggeredRule& r : fired(theirs, t, shadow)) ours += r.side == Side::A ? 1u : 0u;
    EXPECT_EQ(ours, 1u);
}

TEST(D172_ArmyRuleCopy, ACopyWithoutItsArmyRuleIsRefused) {
    Json scenario = with_stock_rules(small_battle({hyperadapted_raveners()}, {legionaries()}), tyranids_with({hyperadapted_raveners()}),
                                     csm_strike_force());
    Json& records = scenario["army_rules"]["records"];
    for (auto it = records.begin(); it != records.end(); ++it) {
        const RuleRecord r = parse_rule_record(*it, "x");
        if (r.key.kind == RuleKind::ArmyRule && r.key.name == "Shadow in the Warp") {
            records.erase(it);
            break;
        }
    }
    try {
        (void)build(scenario);
        ADD_FAILURE() << "built";
    } catch (const std::exception& e) {
        EXPECT_TRUE(has(e.what(), "Shadow in the Warp")) << e.what();
    }
}

TEST(D172_Invulnerable, WarpFieldsSixPlusNeverWorsensABetterSave) {
    GameState gs = battle({zoanthropes(30.0f), termagants(36.0f)});
    const Unit& zoan = unit_with(gs, Side::A, "Neurothrope");
    const Unit& gants = unit_with(gs, Side::A, "Termagants");
    EXPECT_EQ(model_invuln_save(gs, gants, gants.models.front()).value, 6);  // none of their own: 6+ in the aura
    const int own = zoan.models.front().characteristics.invuln_save.value_or(0);
    ASSERT_NE(own, 0);
    EXPECT_EQ(model_invuln_save(gs, zoan, zoan.models.front()).value, std::min(own, 6));  // its own 4+ kept
}

TEST(D172_Invulnerable, WarpFieldNeverWorsensAnInvulnerableSaveAnotherRuleGives) {
    // Codex on PR 123: a Norn Assimilator (no invulnerable save of its own) with Synaptoprescience's 4+ inside Warp
    // Field's aura keeps the 4+, whichever rule the roster lists first.
    for (const bool norn_first : {true, false}) {
        SCOPED_TRACE(norn_first);
        Json norn = norn_assimilator(38.0f);
        norn["enhancement"] = Json{{"name", "Synaptoprescience"}, {"model", "Norn Assimilator"}};
        const std::vector<Json> a = norn_first ? std::vector<Json>{norn, zoanthropes(30.0f)}
                                               : std::vector<Json>{zoanthropes(30.0f), norn};
        ArmyList list = tyranids_with(a);
        list.roster->detachments = {"Talons of the Norn Queen"};
        bool taken = false;
        for (ArmyUnit& u : list.units) {
            if (u.unit_file == "data/units/tyranids/norn_assimilator.json") {
                u.enhancement = ArmyEnhancement{"Synaptoprescience", "Talons of the Norn Queen", std::string("Norn Assimilator")};
                taken = true;
            }
        }
        ASSERT_TRUE(taken);
        Json scenario = small_battle(a, {legionaries()});
        scenario["points_limit"] = 2000;
        GameState gs = build(with_stock_rules(std::move(scenario), list, csm_strike_force()));
        const Unit& n = unit_with(gs, Side::A, "Norn Assimilator");
        ASSERT_FALSE(n.models.front().characteristics.invuln_save.has_value());
        EXPECT_EQ(model_invuln_save(gs, n, n.models.front()).value, 4);
        const Unit& zoan = unit_with(gs, Side::A, "Neurothrope");
        ASSERT_LE(unit_distance(zoan, n).value(), in(6.0f));  // in the aura
    }
}

// ==== The army rules ====

TEST(AR_BioMinefield, EnemyUnitsWithin6InchesCannotAdvance) {
    GameState gs = battle({one("mucolid_spores", "Mucolid Spore", {}, 30.0f)});
    Unit& gants = unit_with(gs, Side::A, "Mucolid Spore");
    Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(gants, 20, 20);
    row_at(legion, 20, 30);
    EXPECT_FALSE(record_advance_forbidden(gs, legion).has_value());
    row_at(legion, 20, 25);
    EXPECT_EQ(record_advance_forbidden(gs, legion), record_index(gs, "Bio-minefield"));
}

TEST(AR_ChitinousHorrors, EnemyUnitsWithin2InchesHaveTheirOCHalved) {
    GameState gs = battle({one("ripper_swarms", "Ripper Swarm", {"Chitinous claws and teeth"}, 30.0f, true)});
    Unit& gants = unit_with(gs, Side::A, "Ripper Swarm");
    Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(gants, 20, 20);
    row_at(legion, 20, 30);
    const Model& m = legion.models.front();
    const int oc = model_objective_control(gs, legion, m).value;
    row_at(legion, 20, 22.5f);
    EXPECT_EQ(model_objective_control(gs, legion, m).value, (oc + 1) / 2);
}

TEST(AR_FeederTendrils, OneCPWhenItDestroysACharacterModel) {
    const RecordEffect e = parsed("feeder_tendrils").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::DestroysModel);
    EXPECT_EQ(e.trigger->victim->keywords, std::vector<std::string>{"CHARACTER"});
    EXPECT_EQ(step<RecordCp>(e, 0).amount, 1);
    EXPECT_EQ(record_json("feeder_tendrils_neurolictor").at("effects"), record_json("feeder_tendrils").at("effects"));
}

TEST(AR_SustainedHits, TheCoreDefinitionIsTheEnginesOwn) {
    EXPECT_EQ(block<RecordHandWritten>(parsed("sustained_hits").effects.front()).name, kCoreDefinition);
}

TEST(AR_ShadowInTheWarp, TheHyperadaptedRavenersWargearIsTheArmyRule) {
    EXPECT_EQ(parsed("shadow_in_the_warp_hyperadapted_raveners").key.kind, RuleKind::WargearAbility);
}

// ==== The datasheets' abilities ====

TEST(AR_AdaptablePredators, ShootAndChargeAfterFallingBack) {
    const RecordEligible e = block<RecordEligible>(parsed("adaptable_predators").effects.front());
    EXPECT_TRUE(e.shoot_after_fall_back);
    EXPECT_TRUE(e.charge_after_fall_back);
    EXPECT_FALSE(e.charge_after_advance);
}

TEST(AR_AdaptiveInstincts, PlusOneMeleeSOrPlusOneTWhenSelectedToFightOrTargeted) {
    const RecordEffect e = parsed("adaptive_instincts").effects.front();
    EXPECT_TRUE(e.optional);
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    EXPECT_EQ(e.trigger->phase, RecordPhase::Fight);
    EXPECT_EQ(step<RecordChoose>(e, 0).options, 2u);
}

TEST(AR_AggressiveLeaderBeast, ASurgeOfD6WhenAModelIsDestroyed) {
    const RecordSurge s = block<RecordSurge>(parsed("aggressive_leader_beast").effects.front());
    EXPECT_EQ(s.distance, (DiceExpr{1, 6, 0}));
    EXPECT_EQ(s.condition, SurgeCondition::ModelDestroyed);
}

TEST(AR_AirbornePredator, PlusOneHitWithRangedAttacksAtFlyUnits) {
    const RecordModify m = block<RecordModify>(parsed("airborne_predator").effects.front());
    EXPECT_EQ(m.value, ModifiedValue::HitRoll);
    EXPECT_EQ(m.attacks.type, WeaponKind::Ranged);
    EXPECT_EQ(m.attacks.target.keywords, std::vector<std::string>{"FLY"});
}

TEST(AR_AlphaInvader, SustainedHits1ForTheUnit) {
    GameState gs = battle({hyperadapted_raveners()});
    const Unit& r = unit_with(gs, Side::A, "Ravener Prime");
    const RecordAttackEffects fx = attack_fx(gs, r, "Prime claws and talons", unit_with(gs, Side::B, "Aspiring Champion"));
    EXPECT_TRUE(fx.grants<ability::SustainedHits>());
}

TEST(AR_AlphaLeader, HitReRollsWhileLeading) {
    const RecordEffect e = parsed("alpha_leader").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Led);
    EXPECT_EQ(block<RecordReroll>(e).dice, RecordDice::Any);
}

TEST(AR_AlphaWarrior, SustainedHits1TheLashWhipPrimesUnitAndTheWingedPrimesLedUnit) {
    EXPECT_EQ(parsed("alpha_warrior_tyranid_prime_with_lash_whip").effects.front().when, RecordWhen::Always);  // its own unit
    EXPECT_EQ(parsed("alpha_warrior_winged_tyranid_prime").effects.front().when, RecordWhen::Led);
}

TEST(AR_BioStimulus, MeleeAPAgainstTheUnitItHitForTheTurn) {
    const RuleRecord r = parsed("bio_stimulus");
    EXPECT_TRUE(step<RecordSelect>(r.effects.at(0), 0).hit);
    EXPECT_TRUE(step<RecordSelect>(r.effects.at(0), 0).once_each);
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::Turn);
    EXPECT_EQ(block<RecordModify>(r.effects.at(1)).attacks.target.selected, "bio_stimulus");
    EXPECT_EQ(block<RecordModify>(r.effects.at(1)).value, ModifiedValue::ArmourPenetration);
}

TEST(AR_BlisteringAssault, ASurgeOfD6Plus2WhenItLosesAWound) {
    const RecordSurge s = block<RecordSurge>(parsed("blistering_assault").effects.front());
    EXPECT_EQ(s.distance, (DiceExpr{1, 6, 2}));
    EXPECT_EQ(s.condition, SurgeCondition::LostWound);
}

TEST(AR_BoundingLeap, ChargeAfterAdvancing) {
    EXPECT_TRUE(block<RecordEligible>(parsed("bounding_leap").effects.front()).charge_after_advance);
}

TEST(AR_BroodProgenitor, TermagantsWithin6InchesHaveRangedLethalHits) {
    GameState gs = battle({tervigon(30.0f), termagants(40.0f)});
    Unit& gants = unit_with(gs, Side::A, "Termagants");
    Unit& terv = unit_with(gs, Side::A, "Tervigon");
    const Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(terv, 30, 10);
    row_at(gants, 50, 10);
    EXPECT_FALSE(attack_fx(gs, gants, "Fleshborer", legion).grants<ability::LethalHits>());
    row_at(gants, 30, 5);
    EXPECT_TRUE(attack_fx(gs, gants, "Fleshborer", legion).grants<ability::LethalHits>());
    EXPECT_FALSE(attack_fx(gs, gants, "Chitinous claws and teeth", legion).grants<ability::LethalHits>());
}

TEST(AR_BurningSpray, TheUnitItHitCannotHaveCover) {
    const RecordEffect e = parsed("burning_spray").effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_TRUE(step<RecordSelect>(e, 0).hit);
    EXPECT_TRUE(std::holds_alternative<RecordNoCover>(e.blocks.front()));
}

TEST(AR_Damaged, HitMinusOneAtFewWoundsRemaining) {
    // The Hive Crone and the Harpy (1-4) are AIRCRAFT, set up from reserves (23.01): their record is read below.
    GameState gs = battle({haruspex(30.0f), harridan(45.0f), hierophant(10.0f)});
    const Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    struct Case {
        const char* type;
        const char* weapon;
        const char* record;
        int at;
    };
    for (const Case c : {Case{"Haruspex", "Shovelling claws", "Damaged: 1-5 Wounds Remaining", 5},
                         Case{"Harridan", "Dire bio-cannon", "Damaged: 1-10 wounds remaining", 10},
                         Case{"Hierophant", "Dire bio-cannon", "Damaged: 1-10 wounds remaining", 10}}) {
        SCOPED_TRACE(c.type);
        Unit& u = unit_with(gs, Side::A, c.type);
        const std::uint32_t rec = attached_record(gs, c.record, c.type);
        EXPECT_EQ(attack_shift(attack_fx(gs, u, c.weapon, legion), ModifiedValue::HitRoll, rec), 0);
        u.models.front().wounds_remaining = c.at;
        EXPECT_EQ(attack_shift(attack_fx(gs, u, c.weapon, legion), ModifiedValue::HitRoll, rec), -1);
        u.models.front().wounds_remaining = c.at + 1;
        EXPECT_EQ(attack_shift(attack_fx(gs, u, c.weapon, legion), ModifiedValue::HitRoll, rec), 0);
    }
    // The Hierophant's OC is 6 less too.
    Unit& h = unit_with(gs, Side::A, "Hierophant");
    h.models.front().wounds_remaining = 10;
    EXPECT_EQ(value_shift(gs, h, h.models.front(), ModifiedValue::ObjectiveControl,
                          attached_record(gs, "Damaged: 1-10 wounds remaining", "Hierophant")),
              -6);
    const RecordEffect crone = parsed("damaged_1_4_wounds_remaining").effects.front();
    EXPECT_EQ(crone.when, RecordWhen::WoundsRemaining);
    EXPECT_EQ(block<RecordModify>(crone).value, ModifiedValue::HitRoll);
    EXPECT_EQ(block<RecordModify>(crone).modifier.op, ModifierOp::Subtract);
}

TEST(AR_DeathBlow, FightsOnDeathOn4PlusWhenDestroyedByAMeleeAttack) {
    const RecordFightOnDeath f = block<RecordFightOnDeath>(parsed("death_blow").effects.front());
    EXPECT_EQ(f.on, 4);
    EXPECT_TRUE(f.melee);
}

TEST(AR_DeathFromBelow, IntoReservesAtTheEndOfTheOpponentsTurnIfUnengaged) {
    const RecordEffect e = parsed("death_from_below").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndOfTurn);
    EXPECT_EQ(e.trigger->player, RecordPlayer::Opponent);
    EXPECT_TRUE(e.trigger->unengaged);
    EXPECT_TRUE(e.optional);
    EXPECT_TRUE(std::holds_alternative<RecordToReserves>(e.steps.front()));
}

TEST(AR_DefensiveStance, OverwatchHitsOn5PlusOr4PlusOnAControlledObjective) {
    const RuleRecord r = parsed("defensive_stance");
    EXPECT_EQ(block<RecordOverwatch>(r.effects.at(0)).hits_on, 5);
    EXPECT_EQ(block<RecordOverwatch>(r.effects.at(1)).hits_on, 4);
    GameState gs = battle({hive_guard()});
    const Unit& g = unit_with(gs, Side::A, "Hive Guard w/ impaler cannon");
    EXPECT_EQ(attack_fx(gs, g, "Impaler cannon", unit_with(gs, Side::B, "Aspiring Champion")).snap_hits_on, 5);
}

TEST(AR_DisruptionBombardment, AnInfantryUnitItHitHasMinus2MAdvanceAndCharge) {
    const RecordEffect e = parsed("disruption_bombardment").effects.front();
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilEndOfOpponentsNextTurn);
    EXPECT_EQ(step<RecordSelect>(e, 0).units.keywords, std::vector<std::string>{"INFANTRY"});
    EXPECT_EQ(e.blocks.size(), 3u);
    EXPECT_EQ(block<RecordModify>(e, 1).value, ModifiedValue::AdvanceRoll);
    EXPECT_EQ(block<RecordModify>(e, 2).value, ModifiedValue::ChargeRoll);
}

TEST(AR_DominationOfTheHiveMind, TheSwarmlordsSynapseRangeIs9Inches) {
    const RecordModify m = block<RecordModify>(parsed("domination_of_the_hive_mind").effects.front());
    EXPECT_EQ(m.value, ModifiedValue::AuraRange);
    EXPECT_EQ(m.rule, "Synapse");
    GameState gs = battle({swarmlord(10.0f), termagants(40.0f)});
    Unit& gants = unit_with(gs, Side::A, "Termagants");
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.id != gants.id && !has_keyword(u, "SYNAPSE")) row_at(u, 2, 2);
        if (u.side == Side::A && u.id != gants.id && has_keyword(u, "SYNAPSE") && u.name != "The Swarmlord") row_at(u, 55, 2);
    }
    Unit& lord = unit_with(gs, Side::A, "The Swarmlord");
    row_at(lord, 20, 20);
    row_at(gants, 20 + 3.0f + 7.5f, 20);  // more than 6" and within 9" of its base
    EXPECT_TRUE(in_rule_aura(gs, Side::A, "Synapse", gants));
}

TEST(AR_EncephalicDiffusion, EnemyUnitsWithin6InchesHitMinusOneAndWoundMinusOneBelowHalf) {
    GameState gs = battle({maleceptor(30.0f)});
    Unit& mal = unit_with(gs, Side::A, "Maleceptor");
    Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(mal, 20, 20);
    row_at(legion, 20, 25);
    const std::uint32_t rec = attached_record(gs, "Encephalic Diffusion (Aura, Psychic)", "Maleceptor");
    EXPECT_EQ(attack_shift(attack_fx(gs, legion, "Boltgun", mal), ModifiedValue::HitRoll, rec), -1);
    EXPECT_EQ(attack_shift(attack_fx(gs, legion, "Boltgun", mal), ModifiedValue::WoundRoll, rec), 0);
    legion.models.erase(legion.models.begin() + 2, legion.models.end());  // below half (destroyed models are removed)
    EXPECT_EQ(attack_shift(attack_fx(gs, legion, "Boltgun", mal), ModifiedValue::WoundRoll, rec), -1);
    row_at(legion, 20, 35);
    EXPECT_EQ(attack_shift(attack_fx(gs, legion, "Boltgun", mal), ModifiedValue::HitRoll, rec), 0);
}

TEST(AR_FearOfTheUnseen, WorseLeadershipAndBattleShockTestsBelowStartingStrength) {
    const RuleRecord r = parsed("fear_of_the_unseen");
    EXPECT_EQ(r.effects.at(0).when, RecordWhen::Aura);
    EXPECT_EQ(block<RecordModify>(r.effects.at(0)).value, ModifiedValue::Leadership);
    EXPECT_TRUE(std::holds_alternative<RecordBattleShockStep>(r.effects.at(1).blocks.front()));
}

TEST(AR_FeedingFrenzy, MeleeHitPlusOneBelowStartingStrengthAndWoundPlusOneBelowHalf) {
    GameState gs = battle({psychophage(30.0f)});
    const Unit& p = unit_with(gs, Side::A, "Psychophage");
    Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    const std::uint32_t rec = attached_record(gs, "Feeding Frenzy", "Psychophage");
    const auto fx = [&] { return attack_fx(gs, p, "Talons and betentacled maw", legion); };
    EXPECT_EQ(attack_shift(fx(), ModifiedValue::HitRoll, rec), 0);
    legion.models.pop_back();
    EXPECT_EQ(attack_shift(fx(), ModifiedValue::HitRoll, rec), 1);
    EXPECT_EQ(attack_shift(fx(), ModifiedValue::WoundRoll, rec), 0);
    legion.models.erase(legion.models.begin() + 2, legion.models.end());
    EXPECT_EQ(attack_shift(fx(), ModifiedValue::WoundRoll, rec), 1);
}

TEST(AR_FoulSpores, TyranidsUnitsWithin6InchesHaveTheBenefitOfCover) {
    GameState gs = battle({venomthropes(30.0f), termagants(40.0f)});
    Unit& v = unit_with(gs, Side::A, "Venomthrope");
    Unit& gants = unit_with(gs, Side::A, "Termagants");
    row_at(v, 20, 20);
    row_at(gants, 50, 20);
    EXPECT_FALSE(record_cover(gs, gants));
    row_at(gants, 20, 14);
    EXPECT_TRUE(record_cover(gs, gants));
    EXPECT_FALSE(record_cover(gs, unit_with(gs, Side::B, "Aspiring Champion")));
}

TEST(AR_FrenziedMetabolism, PlusOneWoundThenD3MortalWoundsOnA2Plus) {
    const RuleRecord r = parsed("frenzied_metabolism");
    EXPECT_TRUE(r.effects.at(0).optional);
    EXPECT_EQ(trigger_of(r.effects.at(0)), RecordTrigger::SelectedToShoot);
    EXPECT_EQ(trigger_of(r.effects.at(1)), RecordTrigger::HasShot);
    EXPECT_EQ(step<RecordRollStep>(r.effects.at(1), 0).on, 2);
}

TEST(AR_GraspingTendrils, AnEngagedEnemyFallingBackRemainsStationaryOnA3Plus) {
    const RecordEffect e = parsed("grasping_tendrils").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::SelectedToMove);
    EXPECT_EQ(e.trigger->moves, std::vector<MoveType>{MoveType::FallBack});
    EXPECT_EQ(step<RecordRollStep>(e, 0).on, 3);
    EXPECT_TRUE(step<RecordRollStep>(e, 0).success_stationary);
}

TEST(AR_GrislySpectacle, EnemyUnitsWithin6InchesTakeABattleShockTestOnceItDestroysAUnit) {
    const RecordEffect e = parsed("grisly_spectacle").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::HasFought);
    EXPECT_TRUE(e.trigger->destroyed_units.has_value());
    EXPECT_TRUE(step<RecordTest>(e, 0).battle_shock);
    EXPECT_EQ(step<RecordTest>(e, 0).units, RecordUnits::Filter);
}

TEST(AR_HarpoonBarbs, D6MortalWoundsOnA2PlusOnAnEnemyFallingBack) {
    const RecordEffect e = parsed("harpoon_barbs").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
    EXPECT_EQ(step<RecordRollStep>(e, 0).on, 2);
    EXPECT_EQ(step<RecordRollStep>(e, 0).success->units, RecordUnits::Trigger);
}

TEST(AR_HiveCommander, OneCPAtTheStartOfYourCommandPhase) {
    GameState gs = at(battle({swarmlord()}), Stage::StartOfCommandPhase, Side::A);
    detail::Trigger t;
    t.kind = RecordTrigger::StartOfPhase;
    const std::uint32_t rec = attached_record(gs, "Hive Commander", "The Swarmlord");
    EXPECT_EQ(fired(gs, t, rec).size(), 1u);
    EXPECT_TRUE(fired(at(gs, Stage::StartOfCommandPhase, Side::B), t, rec).empty());
}

TEST(AR_HiveDefences, FireOverwatchFor0CPOncePerTurn) {
    const RecordEffect e = parsed("hive_defences").effects.front();
    EXPECT_TRUE(e.cost_free);
    EXPECT_TRUE(e.cost_regardless);
    EXPECT_EQ(e.limit, RuleLimit::OncePerTurn);
}

TEST(AR_HunterOrganism, TheWarlordRuleIsTheCatalogues) {
    EXPECT_EQ(block<RecordHandWritten>(parsed("hunter_organism").effects.front()).name, kWarlordListed);
}

TEST(AR_HypersensoryArray, RapidIngressAndHeroicInterventionOneCPCheaperOncePerRound) {
    const RecordEffect e = parsed("hypersensory_array").effects.front();
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(-1));
    EXPECT_EQ(e.cost_stratagems.size(), 2u);
}

TEST(AR_HypertoxicMiasma, EachEnemyUnitWithin6InchesRollsOnTheTable) {
    const RecordEffect e = parsed("hypertoxic_miasma").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndOfPhase);
    const RecordRollStep& roll = step<RecordRollStep>(e, 0);
    EXPECT_EQ(roll.units, RecordUnits::Filter);
    EXPECT_EQ(roll.table.size(), 4u);
}

TEST(AR_HypnoticGaze, AnEngagedEnemyUnitHitMinusOneForThePhase) {
    const RecordEffect e = parsed("hypnotic_gaze").effects.front();
    EXPECT_EQ(e.who, RecordWho::Selected);
    EXPECT_EQ(e.lifetime, RuleLifetime::Phase);
    EXPECT_EQ(block<RecordModify>(e).value, ModifiedValue::HitRoll);
}

TEST(AR_ItItches, AnEngagedEnemyUnitTakesABattleShockTest) {
    const RecordEffect e = parsed("it_itches").effects.front();
    EXPECT_TRUE(step<RecordTest>(e, 1).battle_shock);
    EXPECT_EQ(step<RecordTest>(e, 1).units, RecordUnits::Selected);
}

TEST(AR_MalignPresence, AnEnemyStratagemOnAUnitWithin12InchesCostsOneMore) {
    GameState gs = at(battle({swarmlord(30.0f)}), Stage::Shoot, Side::B);
    Unit& lord = unit_with(gs, Side::A, "The Swarmlord");
    Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(lord, 20, 20);
    row_at(legion, 20, 40);
    EXPECT_TRUE(stratagem_increases(gs, Side::B, {legion.id}).empty());
    row_at(legion, 20, 28);
    EXPECT_EQ(stratagem_increases(gs, Side::B, {legion.id}).size(), 1u);
    // D-190 part 28: the CP the use takes, as the stratagem drawer and the buttons say it.
    const Stratagem s = Stratagem::Explosives;
    const int stated = stratagem_base_cost(gs, s, std::nullopt);
    EXPECT_EQ(stratagem_use_total(gs, Side::B, s, std::nullopt, {legion.id}, std::nullopt), stated + 1);
    row_at(legion, 20, 40);
    EXPECT_EQ(stratagem_use_total(gs, Side::B, s, std::nullopt, {legion.id}, std::nullopt), stated);
}

TEST(AR_NeuralDisruption, AnEnemyUnitWithin12InchesTakesABattleShockTest) {
    const RecordEffect e = parsed("neural_disruption").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::CommandPhase);
    EXPECT_EQ(step<RecordSelect>(e, 0).units.within_in, 12);
    EXPECT_TRUE(step<RecordTest>(e, 1).battle_shock);
}

TEST(AR_Neuroloids, UpToTwoTyranidsUnitsWithin18Inches) {
    const RecordEffect e = parsed("neuroloids").effects.front();
    EXPECT_EQ(step<RecordSelect>(e, 0).count, 2);
    EXPECT_TRUE(step<RecordSelect>(e, 0).up_to);
    EXPECT_EQ(e.lifetime, RuleLifetime::UntilYourNextCommandPhase);
}

TEST(AR_NodeLash, WhileLeadingPlusOneHitAndPlusOneWoundAgainstBattleShockedUnits) {
    const RecordEffect e = parsed("node_lash").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Led);
    EXPECT_EQ(block<RecordModify>(e, 1).attacks.target.battle_shocked, std::optional<bool>(true));
}

TEST(AR_PheromoneTrail, RapidIngressFor0CPOncePerRound) {
    const RecordEffect e = parsed("pheromone_trail").effects.front();
    EXPECT_TRUE(e.cost_free);
    EXPECT_EQ(e.limit, RuleLimit::OncePerBattleRound);
}

TEST(AR_PouncingLeap, HeroicInterventionOneCPCheaper) {
    const RecordEffect e = parsed("pouncing_leap").effects.front();
    EXPECT_EQ(e.stratagem_cost, std::optional<int>(-1));
    EXPECT_TRUE(e.cost_regardless);
}

TEST(AR_PsychicTerror, ARiderOnTheArmysShadowInTheWarp) {
    EXPECT_TRUE(block<RecordRider>(parsed("psychic_terror").effects.front()).army);
}

TEST(AR_PsychologicalSaboteur, BattleShockedEnemiesWithin12InchesHitMinusOneAndAreWoundedMoreEasily) {
    GameState gs = battle({neurolictor(30.0f)});
    Unit& n = unit_with(gs, Side::A, "Neurolictor");
    Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(n, 20, 20);
    row_at(legion, 20, 26);
    const std::uint32_t rec = attached_record(gs, "Psychological Saboteur (Aura)", "Neurolictor");
    EXPECT_EQ(attack_shift(attack_fx(gs, legion, "Boltgun", n), ModifiedValue::HitRoll, rec), 0);
    legion.battle_shocked = true;
    EXPECT_EQ(attack_shift(attack_fx(gs, legion, "Boltgun", n), ModifiedValue::HitRoll, rec), -1);
    EXPECT_EQ(attack_shift(attack_fx(gs, n, "Piercing claws and talons", legion), ModifiedValue::WoundRoll, rec), 1);
}

TEST(AR_SpawnTermagants, ATermagantsUnitWithin6InchesRegainsD3Plus3Models) {
    const RecordEffect e = parsed("spawn_termagants").effects.front();
    EXPECT_TRUE(step<RecordSelect>(e, 0).once_each);
    EXPECT_EQ(step<RecordHeal>(e, 1).amount, (DiceExpr{1, 3, 3}));
    EXPECT_TRUE(step<RecordHeal>(e, 1).return_models);
}

TEST(AR_SpiritLeech, AFailedBattleShockTestWithin6InchesD3PsychicMortalWoundsWithANeurothrope) {
    const RecordEffect e = parsed("spirit_leech").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::TestTaken);
    ASSERT_TRUE(e.trigger->unit_if.has_value());
    EXPECT_TRUE(step<RecordMortalWounds>(e, 0).psychic);
    EXPECT_TRUE(step<RecordHeal>(e, 1).one_model);
}

TEST(AR_StalkingForward, MovesThroughModelsButTitanicAndTerrainUpTo4Inches) {
    const RecordMoveThrough m = block<RecordMoveThrough>(parsed("stalking_forward").effects.front());
    EXPECT_EQ(m.height_at_most, 4);
    EXPECT_EQ(m.moves.size(), 3u);
    GameState gs = battle({hierophant(30.0f)});
    const Unit& h = unit_with(gs, Side::A, "Hierophant");
    EXPECT_TRUE(record_move_pass(gs, h, h.models.front(), MoveType::Normal).any());
    EXPECT_FALSE(record_move_pass(gs, h, h.models.front(), MoveType::Charge).any());
}

TEST(AR_SubterraneanHunter, IntoReservesAtTheEndOfTheFightPhaseIfUnengaged) {
    const RecordEffect e = parsed("subterranean_hunter").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::EndOfPhase);
    EXPECT_EQ(e.trigger->phase, RecordPhase::Fight);
    EXPECT_TRUE(std::holds_alternative<RecordToReserves>(e.steps.front()));
}

TEST(AR_SubterraneanTunnels, DeepStrikeMoreThan6InchesAwayAndNoChargeNearAnEnemy) {
    const RuleRecord r = parsed("subterranean_tunnels");
    EXPECT_TRUE(block<RecordSetUpPermission>(r.effects.at(0)).deep_strike);
    EXPECT_EQ(block<RecordSetUpPermission>(r.effects.at(0)).more_than_in, 6);
    // "In your Movement phase" (D-172): the permission and the charge ban hold only in the player's own.
    EXPECT_TRUE(block<RecordSetUpPermission>(r.effects.at(0)).your_movement_phase);
    EXPECT_EQ(r.effects.at(1).trigger->phase, RecordPhase::Movement);
    EXPECT_EQ(r.effects.at(1).trigger->player, RecordPlayer::Self);
    EXPECT_TRUE(block<RecordIneligible>(r.effects.at(1)).charge);
    EXPECT_EQ(r.effects.at(1).lifetime, RuleLifetime::Turn);
}

TEST(AR_SymbioticTargeting, TyranidsReRollHitOnesAgainstTheUnitItHit) {
    const RuleRecord r = parsed("symbiotic_targeting");
    EXPECT_EQ(step<RecordSelect>(r.effects.at(0), 0).as, "symbiotic_targeting");
    EXPECT_EQ(block<RecordReroll>(r.effects.at(1)).attacks.target.selected, "symbiotic_targeting");
    EXPECT_EQ(r.effects.at(1).who, RecordWho::Army);
}

TEST(AR_UnstoppableMonster, OldOneEyeRegainsD3WoundsEachCommandPhase) {
    const RecordEffect e = parsed("unstoppable_monster").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::StartOfPhase);
    EXPECT_EQ(e.trigger->player, RecordPlayer::Any);
    EXPECT_EQ(step<RecordHeal>(e, 0).amount, (DiceExpr{1, 3, 0}));
}

TEST(AR_ViciousInsight, WhileLeadingDevastatingWounds) {
    const RecordEffect e = parsed("vicious_insight").effects.front();
    EXPECT_EQ(e.when, RecordWhen::Led);
    EXPECT_TRUE(std::holds_alternative<ability::DevastatingWounds>(*block<RecordGrant>(e).weapon_ability));
}

TEST(AR_WarpField, TyranidsUnitsWithin6InchesHaveA6PlusInvulnerableSave) {
    EXPECT_EQ(block<RecordModify>(parsed("warp_field").effects.front()).value, ModifiedValue::InvulnSave);
}

TEST(AR_WingedSwarm, ANormalMoveOfUpTo6InchesAfterShootingThenNoCharge) {
    const RecordEffect e = parsed("winged_swarm").effects.front();
    EXPECT_EQ(trigger_of(e), RecordTrigger::HasShot);
    EXPECT_EQ(step<RecordMoveStep>(e, 0).up_to, DiceExpr::fixed(6));
    EXPECT_TRUE(block<RecordIneligible>(e).charge);
}

TEST(AR_ApexBeast, PlusOneHitAgainstBattleShockedUnits) {
    GameState gs = battle({hierophant(30.0f)});
    const Unit& h = unit_with(gs, Side::A, "Hierophant");
    Unit& legion = unit_with(gs, Side::B, "Aspiring Champion");
    const std::uint32_t rec = attached_record(gs, "Apex-beast", "Hierophant");
    EXPECT_EQ(attack_shift(attack_fx(gs, h, "Dire bio-cannon", legion), ModifiedValue::HitRoll, rec), 0);
    legion.battle_shocked = true;
    EXPECT_EQ(attack_shift(attack_fx(gs, h, "Dire bio-cannon", legion), ModifiedValue::HitRoll, rec), 1);
}

TEST(AR_SporocystAndHarridan, TheHullsLoadOnTheirSourcedFootprints) {
    GameState gs = battle({sporocyst(20.0f), harridan(40.0f)});
    EXPECT_TRUE(unit_with(gs, Side::A, "Sporocyst").models.front().base.diameter_mm > 0.0f);
    EXPECT_TRUE(unit_with(gs, Side::A, "Harridan").models.front().base.length_mm > 0.0f);
}

// ==== D172_Replay: tests/replays/m166_harpooned.json (army rules on, [HARPOONED]) ====

namespace {

std::filesystem::path m166_path() { return repo_root() / "tests/replays/m166_harpooned.json"; }

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::PreBattleAbilities>(k)) return unrecorded_pre_battle_answer(gs).value();
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, wh40k::test::decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return wh40k::test::neutral_action(gs);
}

// The Norn Assimilator's ranged Toxinjecter harpoon profile at `target`.
action::Shoot harpoon_at(const GameState& gs, UnitId shooter, UnitId target) {
    const Unit& u = *gs.find_unit(shooter);
    const Model& m = u.models.front();
    const std::size_t w = wh40k::test::weapon_index(m, "Toxinjecter harpoon");
    return action::Shoot{shooter, ShootingType::Normal, {ShotDeclaration{m.id, w, 1, target}}};
}

// The Norn Assimilator 8" from a Helbrute, five Legionaries far off, seed 166.
GameState m166_initial() {
    // M168 (D-174, Codex on PR 125): without M168's records, as the file recorded the game.
    GameState gs = build(without_records(battle_json({norn_assimilator()}, {legionaries(10.0f), helbrute(30.0f)}),
                                         later_rule_names()));
    row_at(unit_with(gs, Side::A, "Norn Assimilator"), 30, 18);
    row_at(unit_with(gs, Side::B, "Helbrute"), 30, 30);
    row_at(unit_with(gs, Side::B, "Aspiring Champion"), 2, 42, -1);
    gs.dice.seed = 166;
    return gs;
}

// The Norn Assimilator shoots its Toxinjecter harpoon at the Helbrute, then declares a charge using [HARPOONED] on it
// (when the harpoon hit it) and makes its charge roll; every other answer neutral (every roll made, every other window
// declined, every unit stationary). It stops once the charge roll is made.
Match m166_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId norn = unit_with(copy, Side::A, "Norn Assimilator").id;
    const UnitId brute = unit_with(copy, Side::B, "Helbrute").id;
    bool shot = false;
    bool declared = false;
    for (int guard = 0; guard < 800 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (declared && gs.find_unit(norn)->phase_flags.charge_roll) break;
        GameAction a = neutral(gs);
        if (!shot && std::holds_alternative<decision::Shoot>(gs.pending->kind) && gs.pending->side == Side::A) {
            a = harpoon_at(gs, norn, brute);
            shot = true;
        } else if (!declared && std::holds_alternative<decision::Charge>(gs.pending->kind) && gs.pending->side == Side::A) {
            a = action::DeclareCharge{norn, brute};
            declared = true;
        }
        const ValidationResult v = match.submit(wh40k::test::decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(shot);
    EXPECT_TRUE(declared);
    return match;
}

}  // namespace

TEST(D172_Replay, TheM166ReplayPlaysHarpooned) {
    const Replay saved = load_replay(m166_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    ASSERT_TRUE(r.final_state.army_rules);
    ASSERT_TRUE(r.final_state.flow.charge.has_value());
    EXPECT_TRUE(r.final_state.flow.charge->harpooned.has_value());
    const Match match = m166_match(m166_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m166_harpooned.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D172_Replay.DISABLED_RegenerateM166Replay
TEST(D172_Replay, DISABLED_RegenerateM166Replay) {
    const Match match = m166_match(m166_initial());
    Replay replay = match.to_replay(
        "M166 (D-172): a battle with army rules on: a Norn Assimilator 8\" from a Helbrute, seed 166. The Norn "
        "Assimilator shoots its Toxinjecter harpoon at the Helbrute, then declares a charge using [HARPOONED] on it (+2 "
        "to its charge roll, and the charge must end engaged with it); every other answer neutral; it stops once the "
        "charge roll is made.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m166_path());
}
