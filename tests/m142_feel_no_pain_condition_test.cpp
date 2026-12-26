// M142 follow-up (D-144 follow-up): 24.12 Feel No Pain with a condition, "Feel No Pain X+ against mortal wounds",
// "... against psychic attacks" or both: the name the fetch tool gives BSData's "Feel No Pain 5+*" from the datasheet's
// own text (the Custodes' Aegis of the Emperor), read by core, and applied only to a wound of that origin; and
// army_problems reporting every list build_game_state would refuse (its unreadable core abilities), checked on every
// catalogue's datasheets. The engine tests use the V1 scenario's Side B Shoot step (the Termagants' Fleshborers at the
// Intercessors) with stand-in abilities, as M104's do.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/serialization/json.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::model_ids;
using wh40k::test::repo_root;
using wh40k::test::shoot_step_state;
using Json = nlohmann::json;
namespace ua = wh40k::core::unit_ability;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
constexpr std::size_t kFleshborer = 0;
constexpr WoundOrigin kNormal{};
constexpr WoundOrigin kMortal{true, false};
constexpr WoundOrigin kPsychic{false, true};

UnitAbility parsed(std::string_view name) { return parse_unit_ability(name).value(); }

UnitAbility fnp(int x, bool mortal = false, bool psychic = false) { return ua::FeelNoPain{x, mortal, psychic}; }

std::vector<AbilityText> abilities(std::initializer_list<const char*> names) {
    std::vector<AbilityText> out;
    for (const char* n : names) out.push_back(make_ability_text(n, "stand-in"));
    return out;
}

Unit marines_with(std::initializer_list<const char*> names) {
    Unit u = wh40k::test::load_v1_scenario().units[kMarines];
    for (const AbilityText& a : abilities(names)) u.abilities.push_back(a);
    return u;
}

// Side B's Shoot step on the V1 scenario with the Fleshborers (A 1, BS 4+, S 5 against T 5: wounds on 4+) at this D and
// with these weapon abilities, and these abilities on the Intercessors (Sv 3+, W 2).
GameState gants_shoot(std::initializer_list<const char*> marine_abilities, int damage = 1,
                      std::vector<WeaponAbility> weapon_abilities = {}) {
    GameState gs = shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) {
        WeaponProfile& p = m.weapons[kFleshborer].profiles[0];
        p.damage = DiceExpr::fixed(damage);
        for (const WeaponAbility& a : weapon_abilities) p.abilities.push_back(a);
    }
    for (const AbilityText& a : abilities(marine_abilities)) gs.units[kMarines].abilities.push_back(a);
    return gs;
}

action::Shoot fleshborers(const GameState& gs, std::size_t n) {
    action::Shoot a{gs.units[kGants].id, ShootingType::Normal, {}};
    for (std::size_t i = 0; i < n; ++i) {
        a.shots.push_back(ShotDeclaration{gs.units[kGants].models[i].id, kFleshborer, 0, gs.units[kMarines].id});
    }
    return a;
}

action::OrderCasualties in_unit_order(const GameState& gs) {
    const UnitId target = std::get<decision::OrderCasualties>(gs.pending->kind).target;
    return action::OrderCasualties{target, model_ids(*gs.find_unit(target))};
}

bool roll_pending_of(const GameState& gs, RollKind roll) {
    const auto* r = gs.pending ? std::get_if<decision::RollDice>(&gs.pending->kind) : nullptr;
    return r != nullptr && r->roll == roll;
}

std::vector<GameEvent> roll(GameState& gs, std::initializer_list<int> faces) {
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice(faces);
    auto events = apply_action_paced(gs, decider(gs), action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    while (window_pending(gs)) apply_action_paced(gs, decider(gs), action::DeclineStratagems{});
    return events;
}

const ModelChooser kFirst = [](const Unit&, std::span<const ModelId> options) { return options.front(); };

FeelNoPainRoller counting(int& calls, int face) {
    return [&calls, face](const Unit&, ModelId, int wounds) {
        ++calls;
        return std::vector<int>(static_cast<std::size_t>(wounds), face);
    };
}

}  // namespace

// ==== The ability's form ====

TEST(R24_12_FeelNoPain, ItsConditionIsReadFromItsName) {
    EXPECT_EQ(parsed("Feel No Pain 5+ against mortal wounds"), fnp(5, true, false));
    EXPECT_EQ(parsed("Feel No Pain 3+ against Psychic Attacks"), fnp(3, false, true));
    EXPECT_EQ(parsed("Feel No Pain 4+ against mortal wounds and psychic attacks"),
              fnp(4, true, true));
    EXPECT_EQ(parsed("Feel No Pain 4+ against psychic attacks and mortal wounds"),
              fnp(4, true, true));
    // Written back in one order (the name the fetch tool writes).
    EXPECT_EQ(to_string(parsed("Feel No Pain 4+ against psychic attacks and mortal wounds")),
              "Feel No Pain 4+ against mortal wounds and psychic attacks");
    EXPECT_EQ(to_string(parsed("Feel No Pain 5+ against mortal wounds")), "Feel No Pain 5+ against mortal wounds");
    EXPECT_EQ(to_string(parsed("Feel No Pain 5+")), "Feel No Pain 5+");
    EXPECT_EQ(rule_number(parsed("Feel No Pain 5+ against mortal wounds")), "24.12");
    EXPECT_TRUE(same_ability(parsed("Feel No Pain 5+ against mortal wounds"), parsed("Feel No Pain 6+")));  // 24.02
    // Anything else after the X stays unreadable (refused, never ignored).
    for (const char* name : {"Feel No Pain 5+*", "Feel No Pain 5+ against psychic powers", "Feel No Pain 5+ vs mortal wounds",
                             "Feel No Pain 5+ against mortal wounds while leading", "Feel No Pain against mortal wounds",
                             "Feel No Pain 5+ against"}) {
        SCOPED_TRACE(name);
        const UnitAbility a = parsed(name);
        ASSERT_TRUE(std::holds_alternative<ua::Unknown>(a));
        EXPECT_EQ(std::get<ua::Unknown>(a).ability, "Feel No Pain");
    }
}

TEST(R24_12_FeelNoPain, AConditionedOneAppliesOnlyToItsWounds) {
    const ua::FeelNoPain mortal{5, true, false};
    EXPECT_TRUE(mortal.applies_to(kMortal));
    EXPECT_FALSE(mortal.applies_to(kNormal));
    EXPECT_FALSE(mortal.applies_to(kPsychic));
    EXPECT_TRUE(mortal.applies_to(WoundOrigin{true, true}));  // a [PSYCHIC] weapon's critical wound (24.10)
    const ua::FeelNoPain both{4, true, true};
    EXPECT_TRUE(both.applies_to(kMortal));
    EXPECT_TRUE(both.applies_to(kPsychic));
    EXPECT_FALSE(both.applies_to(kNormal));
    const ua::FeelNoPain plain{6};
    EXPECT_TRUE(plain.applies_to(kNormal));
    EXPECT_TRUE(plain.applies_to(kMortal));
    // 24.02 (D-105): the lowest X among the instances that apply to the wound.
    const auto list = abilities({"Feel No Pain 6+", "Feel No Pain 4+ against mortal wounds"});
    EXPECT_EQ(feel_no_pain(list, kNormal), 6);
    EXPECT_EQ(feel_no_pain(list, kMortal), 4);
    EXPECT_EQ(feel_no_pain(list, kPsychic), 6);
    EXPECT_FALSE(feel_no_pain(abilities({"Feel No Pain 5+ against mortal wounds"}), kNormal).has_value());
    // The unreadable checks count it whatever it applies to.
    EXPECT_TRUE(has_feel_no_pain(marines_with({"Feel No Pain 5+ against mortal wounds"})));
    EXPECT_FALSE(has_feel_no_pain(marines_with({"Feel No Pain 5+*"})));
}

// ==== The rules layer: a mortal wound against a normal one ====

TEST(R24_12_FeelNoPain, AgainstMortalWoundsANormalWoundIsLostWithoutARoll) {
    Unit u = marines_with({"Feel No Pain 5+ against mortal wounds"});
    int calls = 0;
    const DamageResult r = resolve_damage(u, u.models[0].id, 2, counting(calls, 6));  // a normal attack's D 2
    EXPECT_EQ(calls, 0);
    EXPECT_TRUE(r.feel_no_pain.empty());
    EXPECT_EQ(r.wounds_lost, 2);
    EXPECT_TRUE(r.destroyed);
    // With no roller at all it is not asked for (the condition is off, so nothing is ignored).
    Unit v = marines_with({"Feel No Pain 5+ against mortal wounds"});
    EXPECT_NO_THROW((void)resolve_damage(v, v.models[0].id, 1));
}

TEST(R24_12_FeelNoPain, AgainstMortalWoundsAMortalWoundIsRolledFor) {
    Unit u = marines_with({"Feel No Pain 5+ against mortal wounds"});
    int calls = 0;
    DamageResult r = resolve_damage(u, u.models[0].id, 2, counting(calls, 5), kMortal);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(r.feel_no_pain, (std::vector<int>{5, 5}));
    EXPECT_EQ(r.wounds_lost, 0);
    // 06.02 (inflict_mortal_wounds): each mortal wound its own D6, X+ not lost.
    std::vector<int> dice{4, 5};
    std::size_t next = 0;
    const FeelNoPainRoller roller = [&](const Unit&, ModelId, int w) {
        EXPECT_EQ(w, 1);
        return std::vector<int>{dice.at(next++)};
    };
    const MortalWoundsResult m = inflict_mortal_wounds(u, 2, kFirst, false, roller);
    ASSERT_EQ(m.steps.size(), 2u);
    EXPECT_EQ(m.steps[0].wounds_lost, 1);
    EXPECT_EQ(m.steps[1].wounds_lost, 0);
}

TEST(R24_12_FeelNoPain, ResolveAttackBatchRollsOnlyForTheWoundsItAppliesTo) {
    AttackProfile p;
    p.skill = 3;
    p.strength = 5;
    p.damage = DiceExpr::fixed(2);
    const AllocationOrderChooser order = [](const Unit&, std::span<const AllocationGroup>,
                                            std::span<const std::vector<std::size_t>> legal) { return legal.front(); };
    {
        // A normal attack: hit, wound, failed save, and no Feel No Pain dice.
        Unit u = marines_with({"Feel No Pain 5+ against mortal wounds"});
        const AttackBatch batch{u.id, p, {}, 1, {}};
        ScriptedDice dice{3, 4, 1};
        const BatchResult r = resolve_attack_batch(dice, u, batch, order, kFirst);
        EXPECT_EQ(dice.remaining(), 0u);
        EXPECT_TRUE(r.damage.steps.at(0).damage->feel_no_pain.empty());
        EXPECT_EQ(r.damage.steps[0].damage->wounds_lost, 2);
    }
    {
        // [DEVASTATING WOUNDS]: a critical wound's mortal wounds (24.10) are rolled for: 5 not lost, 2 lost.
        AttackProfile dev = p;
        dev.attack_time_abilities.push_back(ability::DevastatingWounds{});
        Unit u = marines_with({"Feel No Pain 5+ against mortal wounds"});
        const AttackBatch batch{u.id, dev, {}, 1, {}};
        ScriptedDice dice{3, 6, 5, 2};
        const BatchResult r = resolve_attack_batch(dice, u, batch, order, kFirst);
        EXPECT_EQ(dice.remaining(), 0u);
        ASSERT_EQ(r.devastating.steps.size(), 1u);
        EXPECT_EQ(r.devastating.steps[0].damage.feel_no_pain, (std::vector<int>{5, 2}));
        EXPECT_EQ(r.devastating.steps[0].damage.wounds_lost, 1);
    }
    {
        // Against psychic attacks: a [PSYCHIC] weapon's normal damage is rolled for (24.29), another's is not.
        AttackProfile psychic = p;
        psychic.attack_time_abilities.push_back(ability::Psychic{});
        EXPECT_EQ(attack_wound_origin(psychic, false), kPsychic);
        EXPECT_EQ(attack_wound_origin(psychic, true), (WoundOrigin{true, true}));
        EXPECT_EQ(attack_wound_origin(p, true), kMortal);
        Unit u = marines_with({"Feel No Pain 3+ against psychic attacks"});
        const AttackBatch batch{u.id, psychic, {}, 1, {}};
        ScriptedDice dice{3, 4, 1, 3, 3};
        const BatchResult r = resolve_attack_batch(dice, u, batch, order, kFirst);
        EXPECT_EQ(dice.remaining(), 0u);
        EXPECT_EQ(r.damage.steps.at(0).damage->wounds_lost, 0);
        Unit w = marines_with({"Feel No Pain 3+ against psychic attacks"});
        ScriptedDice plain_dice{3, 4, 1};
        const BatchResult q = resolve_attack_batch(plain_dice, w, AttackBatch{w.id, p, {}, 1, {}}, order, kFirst);
        EXPECT_EQ(plain_dice.remaining(), 0u);
        EXPECT_EQ(q.damage.steps.at(0).damage->wounds_lost, 2);
    }
}

// ==== In the engine ====

TEST(R24_12_FeelNoPain, AgainstMortalWoundsANormalAttackResolvesWithoutARollStep) {
    GameState gs = gants_shoot({"Feel No Pain 5+ against mortal wounds"});
    ScriptedDice dice{4, 4, 1};  // a hit, a wound, a failed save
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::OrderCasualties>(gs.pending->kind));
    const auto events = apply_action_paced(gs, Side::A, in_unit_order(gs));
    // A fixed D with no Feel No Pain that applies: resolved at once, as without the ability (D-106).
    EXPECT_FALSE(roll_pending_of(gs, RollKind::FeelNoPain));
    EXPECT_TRUE(events_of<event::FeelNoPainRolled>(events).empty());
    ASSERT_EQ(events_of<event::SavesResolved>(events).size(), 1u);
    EXPECT_EQ(gs.units[kMarines].models[0].wounds_remaining, 1);
    EXPECT_TRUE(events_of<event::UnreadableAbility>(events).empty());
}

TEST(R24_12_FeelNoPain, AgainstMortalWoundsACriticalWoundsMortalWoundsWaitForTheRoll) {
    GameState gs = gants_shoot({"Feel No Pain 5+ against mortal wounds"}, 2, {ability::DevastatingWounds{}});
    ScriptedDice dice{4, 6};  // a hit, a critical wound: 24.10's mortal wounds
    apply_action(gs, Side::B, fleshborers(gs, 1), dice);
    apply_action_paced(gs, Side::A, in_unit_order(gs));
    ASSERT_TRUE(roll_pending_of(gs, RollKind::FeelNoPain));
    EXPECT_EQ(gs.pending->side, Side::A);
    EXPECT_EQ(roll_dice_info(gs)->dice, 2);
    EXPECT_EQ(roll_dice_info(gs)->need, 5);
    const auto events = roll(gs, {6, 2});
    const auto rolled = events_of<event::FeelNoPainRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled[0].x, 5);
    EXPECT_EQ(gs.units[kMarines].models[0].wounds_remaining, 1);
}

TEST(R24_12_FeelNoPain, ASetOfMortalWoundsReadsTheInstanceAgainstMortalWounds) {
    // [HAZARDOUS] Fleshborers: the hazard roll's mortal wounds (06.02) on Termagants with a plain 6+ and a 4+ against
    // mortal wounds: the 4+ applies (24.02's lowest X among those that apply).
    GameState gs = shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) {
        m.weapons[kFleshborer].profiles[0].abilities.push_back(WeaponAbility{ability::Hazardous{}});
    }
    for (const AbilityText& a : abilities({"Feel No Pain 6+", "Feel No Pain 4+ against mortal wounds"})) {
        gs.units[kGants].abilities.push_back(a);
    }
    ScriptedDice dice{1, 1, 1, 2};
    apply_action(gs, Side::B, fleshborers(gs, 2), dice);
    apply_action_paced(gs, Side::B, in_unit_order(gs));
    ASSERT_TRUE(roll_pending_of(gs, RollKind::FeelNoPain));
    EXPECT_EQ(roll_dice_info(gs)->need, 4);
    const std::size_t before = gs.units[kGants].models.size();
    const auto events = roll(gs, {4, 3});
    ASSERT_EQ(events_of<event::FeelNoPainRolled>(events).size(), 1u);
    EXPECT_EQ(events_of<event::FeelNoPainRolled>(events)[0].x, 4);
    EXPECT_EQ(gs.units[kGants].models.size(), before - 1);  // the 4 is not lost, the 3 is
}

TEST(R24_12_FeelNoPain, AgainstPsychicAttacksOnlyAPsychicWeaponsAttackIsRolledFor) {
    for (const bool psychic : {false, true}) {
        SCOPED_TRACE(psychic ? "[PSYCHIC]" : "not psychic");
        std::vector<WeaponAbility> weapon;
        if (psychic) weapon.push_back(ability::Psychic{});
        GameState gs = gants_shoot({"Feel No Pain 3+ against psychic attacks"}, 1, weapon);
        ScriptedDice dice{4, 4, 1};
        apply_action(gs, Side::B, fleshborers(gs, 1), dice);
        apply_action_paced(gs, Side::A, in_unit_order(gs));
        EXPECT_EQ(roll_pending_of(gs, RollKind::FeelNoPain), psychic);
        if (psychic) {
            EXPECT_EQ(roll_dice_info(gs)->need, 3);
            roll(gs, {3});
            EXPECT_EQ(gs.units[kMarines].models[0].wounds_remaining, 2);
        } else {
            EXPECT_EQ(gs.units[kMarines].models[0].wounds_remaining, 1);
        }
    }
}

TEST(R24_12_FeelNoPain, InlinePlayAppliesTheConditionAsPaced) {
    GameState inline_gs = gants_shoot({"Feel No Pain 5+ against mortal wounds"}, 2, {ability::DevastatingWounds{}});
    GameState paced = inline_gs;
    ScriptedDice dice{4, 4, 6, 4, 1};  // two hits; a critical wound and a normal one; its save fails
    apply_action(inline_gs, Side::B, fleshborers(inline_gs, 2), dice);
    ScriptedDice dice2{4, 4, 6, 4, 1};
    apply_action(paced, Side::B, fleshborers(paced, 2), dice2);
    // The normal damage first, at once (no Feel No Pain applies), then the critical wound's mortal wounds (24.10):
    // their casualty order (06.02) and two D6.
    apply_action(inline_gs, Side::A, in_unit_order(inline_gs));
    ScriptedDice fnp{6, 6};
    apply_action(inline_gs, Side::A, in_unit_order(inline_gs), fnp);
    EXPECT_EQ(fnp.remaining(), 0u);
    apply_action_paced(paced, Side::A, in_unit_order(paced));
    EXPECT_FALSE(roll_pending_of(paced, RollKind::FeelNoPain));
    apply_action_paced(paced, Side::A, in_unit_order(paced));
    ASSERT_TRUE(roll_pending_of(paced, RollKind::FeelNoPain));
    roll(paced, {6, 6});
    EXPECT_EQ(paced.units, inline_gs.units);
    EXPECT_EQ(paced.flow, inline_gs.flow);
}

// ==== The datasheets (D-144 follow-up) ====

TEST(D144_FeelNoPainCondition, TheFetchToolNamesItFromTheDatasheetsOwnText) {
    const auto fnp_of = [](const char* file) {
        const Datasheet ds = load_datasheet(repo_root() / file);
        std::vector<UnitAbility> out;
        for (const AbilityText& a : ds.abilities) {
            if (a.ability && ability_name(*a.ability) == "Feel No Pain") out.push_back(*a.ability);
        }
        return out;
    };
    // Aegis of the Emperor: "Friendly ADEPTUS CUSTODES units with this ability have Feel No Pain 5+ against mortal wounds."
    EXPECT_EQ(fnp_of("data/units/imperium_adeptus_custodes/shield_captain.json"),
              std::vector<UnitAbility>{fnp(5, true, false)});
    // Trajann Valoris has a plain Feel No Pain 5+ besides.
    EXPECT_EQ(fnp_of("data/units/imperium_adeptus_custodes/trajann_valoris.json"),
              (std::vector<UnitAbility>{fnp(5, true, false), fnp(5)}));
    // Daughters of the Abyss: "Friendly ANATHEMA PSYKANA units with this ability have Feel No Pain 3+ against psychic
    // attacks."
    EXPECT_EQ(fnp_of("data/units/imperium_adeptus_custodes/anathema_psykana_rhino.json"),
              std::vector<UnitAbility>{fnp(3, false, true)});
    // The Watchers: "This unit has Feel No Pain 4+ against psychic attacks and mortal wounds."
    EXPECT_EQ(fnp_of("data/units/imperium_dark_angels/lion_eljonson.json"),
              std::vector<UnitAbility>{fnp(4, true, true)});
    // A bare "Feel No Pain" named from "This model has a 5+ Feel No Pain".
    EXPECT_EQ(fnp_of("data/units/genestealer_cults/abominant.json"),
              (std::vector<UnitAbility>{ua::FeelNoPain{5}, fnp(5)}));
    // Left as BSData has them, and refused: no text gives the X (the Datasmith; Lemartes' is corrected to 6+ since M172,
    // D-179), or the statement is no plain restriction ("While this model is leading a unit, models in that unit have
    // ...", the Primaris Psyker).
    for (const char* file : {"data/units/imperium_adeptus_mechanicus/cybernetica_datasmith.json",
                             "data/units/imperium_astra_militarum_library/primaris_psyker.json"}) {
        SCOPED_TRACE(file);
        const Datasheet ds = load_datasheet(repo_root() / file);
        const auto refused = refused_ability_problem(ds.abilities, ds.name);
        ASSERT_TRUE(refused.has_value());
        EXPECT_EQ(refused->rfind("24.12: ", 0), 0u) << *refused;
        EXPECT_NE(refused->find("(D-106, D-144)"), std::string::npos) << *refused;
    }
}

namespace {

// A scenario with the one unit on side A and a unit of Termagants on side B, set up by hand (no formation to fit).
// Each unit with its points, as custom_battle_scenario writes it (D-076).
Json lone_unit_scenario(const ArmyUnit& unit, const ArmyUnit& enemy, const DatasheetResolver& resolve) {
    const auto side = [&resolve](const char* name, const char* edge, const ArmyUnit& u) {
        const int points = unit_points(resolve(u.unit_file), u, 0);
        return Json{{"name", name},
                    {"deployment_zone", {{"edge", edge}, {"depth_in", 12}}},
                    {"units", Json::array({Json{{"unit_file", u.unit_file}, {"points", points}, {"models", u.models}}})}};
    };
    return Json{{"name", "D-144 follow-up"},
                {"battlefield", {{"width_in", 44}, {"depth_in", 60}}},
                {"battle_rounds", 5},
                {"first_turn", "A"},
                {"result", "points_destroyed"},
                {"deployment", "alternating"},
                {"sides", {{"A", side("A", "south", unit)}, {"B", side("B", "north", enemy)}}}};
}

}  // namespace

TEST(D144_FeelNoPainCondition, ArmyProblemsReportsEveryUnitBuildGameStateRefusesOnEveryCataloguesDatasheets) {
    // For every datasheet of every faction catalogue that loads and has list data: a unit made as default_unit makes it
    // (ignoring the abilities, so a refused datasheet gets one too), alone in a format-1 list of a faction of its own.
    // Whenever build_game_state refuses a scenario with that unit, army_problems reports a problem of the unit with the
    // same reason (or citing the same rule); and the refusal of an unreadable core ability is one of them.
    const auto root = repo_root();
    const DatasheetResolver resolve = caching_datasheet_resolver(root);
    const std::string gants_file = "data/units/tyranids/termagants.json";
    const ArmyUnit gants = default_unit(resolve(gants_file), gants_file).value();
    std::set<std::string> seen;
    const std::shared_ptr<const RuleRecords> records = shared_rule_records(root);  // read once (D-291)
    int checked = 0;
    int refused = 0;
    int refused_ability = 0;
    int over_points = 0;  // M144 (D-146)
    int too_big = 0;      // M172 (D-179)
    for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) {
        const Faction catalogue = catalogue_faction(root, e, records);
        if (catalogue.loaded.data == nullptr) continue;
        for (const CatalogueDatasheet& d : catalogue.loaded.data->datasheets) {
            if (!d.path || !seen.insert(*d.path).second) continue;
            Datasheet ds;
            try {
                ds = resolve(*d.path);
            } catch (const DataError&) {
                continue;  // army_problems reports a datasheet that doesn't load ("D-079: ...")
            }
            if (!ds.list_building) continue;
            Datasheet stripped = ds;
            stripped.abilities.clear();
            const std::optional<ArmyUnit> unit = default_unit(stripped, *d.path);
            if (!unit) continue;
            SCOPED_TRACE(*d.path);
            ++checked;
            Faction own;
            own.id = "d144_follow_up";
            own.name = "a faction of its own";
            own.faction_keyword = ds.faction_keywords.empty() ? std::string() : ds.faction_keywords.front();
            own.unit_files = {*d.path};
            ArmyList list;
            list.faction = own.id;
            list.battle_size = BattleSize::StrikeForce;
            list.units = {*unit};
            std::vector<std::string> own_problems;
            for (const ArmyProblem& p : army_problems(list, own, resolve)) {
                if (p.unit == std::size_t{0}) own_problems.push_back(p.reason);
            }
            std::optional<std::string> error;
            try {
                (void)build_game_state(lone_unit_scenario(*unit, gants, resolve), resolve);
            } catch (const DataError& x) {
                error = x.what();
            }
            const std::optional<std::string> ability = refused_ability_problem(ds.abilities, ds.name);
            if (ability) {
                ++refused_ability;
                EXPECT_TRUE(error.has_value());
                EXPECT_NE(std::find(own_problems.begin(), own_problems.end(), *ability), own_problems.end());
            }
            if (!error) continue;
            // M144 (D-146): a unit over every battle size's points (the Reaver, Warbringer and Warlord Titans) can't be
            // in a legal army: army_problems reports the army's points (25.03, D-079), whatever else this scenario's 12"
            // zone refuses.
            if (unit_points(stripped, *unit, 0) > battle_size_points(BattleSize::StrikeForce)) {
                bool points = false;
                for (const ArmyProblem& p : army_problems(list, own, resolve)) {
                    points = points || (!p.unit && p.reason.find("the army costs") != std::string::npos);
                }
                EXPECT_TRUE(points) << *error;
                ++over_points;
                continue;
            }
            // M172 (D-179): a model wider than this scenario's 12" zone is deep (the Thunderhawk Gunship's 480 x 440 mm
            // hull) can't be set up in it alone, which is this scenario's limit, not the army's (D-081).
            float widest_mm = 0.0f;
            for (const ModelTypeSheet& mt : ds.model_types) {
                widest_mm = std::max({widest_mm, mt.base.diameter_mm, mt.base.length_mm});
            }
            if (widest_mm > 12.0f * MM_PER_INCH && error->find("even alone") != std::string::npos) {
                ++too_big;
                continue;
            }
            ++refused;
            bool reported = false;
            for (const std::string& p : own_problems) {
                // The same reason, or the same rule cited (its words may differ: "18.01 (D-113): ..."; the citation is
                // the text before the first ": ").
                const std::string cited = p.substr(0, p.find(": ") + 2);
                reported = reported || error->find(p) != std::string::npos || error->find(": " + cited) != std::string::npos;
            }
            std::string listed;
            for (const std::string& p : own_problems) listed += "\n  " + p;
            EXPECT_TRUE(reported) << "build_game_state: " << *error << "\narmy_problems:" << listed;
        }
    }
    EXPECT_GT(checked, 400);
    EXPECT_GT(refused_ability, 0);  // the three Feel No Pain datasheets and the other unreadable ones
    EXPECT_GE(refused, refused_ability);
    EXPECT_EQ(over_points, 3);  // the Reaver, Warbringer Nemesis and Warlord Titans (D-146 and its follow-up)
    EXPECT_EQ(too_big, 1);      // the Thunderhawk Gunship (D-179)
}
