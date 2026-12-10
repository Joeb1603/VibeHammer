// M153 (D-155): the read-only queries the client's army rules views read (D-024: the client works none of it out): an
// attack's values for one selection (selection_attack_values: exactly the batch's profile), the auras in play (22.01:
// sources, ranges, the units within), the records in effect on a unit, the records making a battle-shock test 3D6, and
// the charge roll's record modifiers with their sources. With army rules off each is empty (or the engine's values as
// before).

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/geometry/units.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/record_effects.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}

// The Termagants 2" from the Hive Tyrant (within Synapse range), the Legionaries engaged with the Termagants; a second
// Termagants unit far away (out of it). `rules` false: the same battle with army rules off.
GameState synapse_battle(bool rules) {
    const Json battle = small_battle({legionaries()}, {termagants(), hive_tyrant(), termagants(50.0f)});
    GameState gs = build(rules ? without_records(with_stock_rules(battle), m151_rule_names()) : battle);
    Unit& near = gs.units[1];
    Unit& far = gs.units[3];
    row_at(near, 20, 30, +1);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 20.0f, 34.0f, +1);
    row_at(far, 45, 40, +1);
    row_below(unit_with(gs, Side::A, "Aspiring Champion"), near.models.front(), 0.5f);
    return gs;
}

}  // namespace

TEST(D155_Queries, SelectionAttackValuesGiveExactlyTheBatchsProfileWithTheRecordsSources) {
    for (const bool rules : {false, true}) {
        GameState gs = synapse_battle(rules);
        const Unit& gants = gs.units[1];
        const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
        const Model& g = gants.models.front();
        const WeaponSelection sel =
            select_weapon_target(gs, g.id, weapon_index(g, "Chitinous claws and teeth"), 0, legion.id);
        const AttackContext context = fighting_context(gants);
        const AttackValues values = selection_attack_values(gs, sel, context);
        const std::vector<WeaponSelection> sels{sel};
        EXPECT_EQ(to_attack_profile(values), gather_attack_batches(gs, sels, context).at(0).profile);
        // Synapse's +1 S to melee weapons (22.01) is a record-sourced modifier only with army rules on.
        const auto record = std::find_if(values.strength.applied.begin(), values.strength.applied.end(),
                                         [](const Modifier& m) { return m.source.record.has_value(); });
        EXPECT_EQ(record != values.strength.applied.end(), rules);
        if (rules) EXPECT_EQ(record_name(gs, *record->source.record), "Synapse");
    }
}

TEST(D155_Queries, AurasInPlayNameEachSourceItsRangeAndTheUnitsWithinIt) {
    EXPECT_TRUE(auras_in_play(synapse_battle(false)).empty());
    const GameState gs = synapse_battle(true);
    const std::vector<AuraInPlay> auras = auras_in_play(gs);
    const auto synapse = std::find_if(auras.begin(), auras.end(), [&gs](const AuraInPlay& a) {
        return record_name(gs, a.record) == "Synapse" && a.side == Side::B;
    });
    ASSERT_NE(synapse, auras.end());
    // 22.01: its source models (the Hive Tyrant's SYNAPSE model) with the record's 6".
    ASSERT_EQ(synapse->sources.size(), 1u);
    EXPECT_EQ(synapse->sources.front().model, gs.units[2].models.front().id);
    EXPECT_NEAR(synapse->sources.front().range_mm, inches_to_mm(6.0f), 0.01f);
    // The near Termagants and the Hive Tyrant are within it; the far Termagants and the enemy are not.
    const auto has = [&](UnitId u) {
        return std::find(synapse->affected.begin(), synapse->affected.end(), u) != synapse->affected.end();
    };
    EXPECT_TRUE(has(gs.units[1].id));
    EXPECT_TRUE(has(gs.units[2].id));
    EXPECT_FALSE(has(gs.units[3].id));
    EXPECT_FALSE(has(gs.units[0].id));
    // Each matches the readers' own test of the aura.
    for (const Unit& u : gs.units) EXPECT_EQ(has(u.id), in_rule_aura(gs, Side::B, "Synapse", u)) << u.name;
}

TEST(D155_Queries, RecordsInEffectAndTheBattleShockTestsThirdDieNameTheirRecords) {
    const GameState off = synapse_battle(false);
    EXPECT_TRUE(records_in_effect(off, off.units[1], nullptr).empty());
    EXPECT_TRUE(battle_shock_dice_records(off, off.units[1]).empty());
    const GameState gs = synapse_battle(true);
    const std::vector<RecordInEffect> near = records_in_effect(gs, gs.units[1], nullptr);
    EXPECT_TRUE(std::any_of(near.begin(), near.end(),
                            [&gs](const RecordInEffect& x) { return record_name(gs, x.record) == "Synapse"; }));
    const std::vector<RecordInEffect> far = records_in_effect(gs, gs.units[3], nullptr);
    EXPECT_FALSE(std::any_of(far.begin(), far.end(),
                             [&gs](const RecordInEffect& x) { return record_name(gs, x.record) == "Synapse"; }));
    // 01.07 with Synapse: 3D6 (battle_shock_dice), and the record that makes it so.
    const std::vector<std::uint32_t> dice = battle_shock_dice_records(gs, gs.units[1]);
    ASSERT_EQ(dice.size(), 1u);
    EXPECT_EQ(record_name(gs, dice.front()), "Synapse");
    EXPECT_EQ(battle_shock_dice(gs, gs.units[1]), 3);
    EXPECT_TRUE(battle_shock_dice_records(gs, gs.units[3]).empty());
}

TEST(D155_Queries, TheChargeRollsRecordModifiersAreItsBonusBySource) {
    const ArmyList csm = taking(csm_strike_force(), 1, "Eager for Vengeance", "Chaos Lord");
    Json lord = unit_json("chaos_chaos_space_marines/chaos_lord.json",
                          {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}}, 45.0f);
    lord["enhancement"] = Json{{"name", "Eager for Vengeance"}};
    GameState gs = build(with_stock_rules(small_battle({lord}, {termagants()}), csm));
    const Unit& chaos_lord = unit_with(gs, Side::A, "Chaos Lord");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_TRUE(record_charge_modifiers(gs, chaos_lord, {gants.id}).empty());  // no focus of hatred yet
    ActiveRuleEffect focus;
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == "Focus of Hatred") focus.record = i;
    }
    focus.side = Side::A;
    focus.name = "focus";
    focus.selected = {gants.id};
    focus.until = RuleLifetime::UntilYourNextCommandPhase;
    gs.rule_effects.push_back(focus);
    const std::vector<Modifier> mods = record_charge_modifiers(gs, chaos_lord, {gants.id});
    ASSERT_EQ(mods.size(), 1u);
    EXPECT_EQ(record_name(gs, *mods.front().source.record), "Eager for Vengeance");
    EXPECT_EQ(record_charge_bonus(gs, chaos_lord, {gants.id}), 1);
    EXPECT_TRUE(record_charge_modifiers(gs, chaos_lord, {}).empty());
}
