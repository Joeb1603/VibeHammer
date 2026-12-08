// M145 (D-147): the modifier pipeline, app 02.02.01 Modifiers and app 02.02.02 Ignore Modifiers.

#include <gtest/gtest.h>

#include <stdexcept>
#include <vector>

#include "core/geometry/units.hpp"
#include "core/rules/modifier_pipeline.hpp"

using namespace wh40k::core;

namespace {

ModifierSource test_source() { return ModifierSource{CoreSource::TestOnly, std::nullopt}; }

Modifier op(ModifierOp o, int amount) { return core_modifier(o, amount, CoreSource::TestOnly); }

}  // namespace

TEST(R02_02_01_Modifiers, NoModifierLeavesTheCharacteristicAsPrinted) {
    const Modified m = apply_modifiers(ModifiedValue::Toughness, 4, {});
    EXPECT_EQ(m.value, 4);
    EXPECT_TRUE(m.applied.empty());
    EXPECT_FALSE(m.limited);
    // D-147: the limits bind a modified value only (a printed Ld 9+ is read as it is).
    EXPECT_EQ(apply_modifiers(ModifiedValue::Leadership, 9, {}).value, 9);
}

TEST(R02_02_01_Modifiers, AppliesSetMultiplyAddDivideSubtractInOrder) {
    // Listed out of order: subtract 1, divide by 2, add 3, multiply by 2, set to 5 -> ((5*2)+3)/2-1 = 5.5 -> 6.
    const std::vector<Modifier> mods = {op(ModifierOp::Subtract, 1), op(ModifierOp::Divide, 2),
                                        op(ModifierOp::Add, 3), op(ModifierOp::Multiply, 2),
                                        op(ModifierOp::Set, 5)};
    const Modified m = apply_modifiers(ModifiedValue::Strength, 4, mods);
    EXPECT_EQ(m.value, 6);  // step 6: fractions rounded up
    ASSERT_EQ(m.applied.size(), 5u);
    EXPECT_EQ(m.applied[0].op, ModifierOp::Set);
    EXPECT_EQ(m.applied[1].op, ModifierOp::Multiply);
    EXPECT_EQ(m.applied[2].op, ModifierOp::Add);
    EXPECT_EQ(m.applied[3].op, ModifierOp::Divide);
    EXPECT_EQ(m.applied[4].op, ModifierOp::Subtract);
}

TEST(R02_02_01_Modifiers, HalvingRoundsUp) {
    EXPECT_EQ(apply_modifiers(ModifiedValue::Attacks, 5, std::vector{op(ModifierOp::Divide, 2)}).value, 3);
}

TEST(R02_02_01_Modifiers, SetToZeroIsFinal) {
    const std::vector<Modifier> mods = {op(ModifierOp::Set, 0), op(ModifierOp::Add, 2)};
    const Modified m = apply_modifiers(ModifiedValue::ObjectiveControl, 2, mods);
    EXPECT_EQ(m.value, 0);
    ASSERT_EQ(m.applied.size(), 1u);
    ASSERT_EQ(m.ignored.size(), 1u);
    EXPECT_EQ(m.ignored[0].op, ModifierOp::Add);
}

TEST(R02_02_01_Modifiers, ImprovingSkillSaveAndLeadershipLowersTheNumber) {
    EXPECT_EQ(apply_modifiers(ModifiedValue::Skill, 4, std::vector{improve(ModifiedValue::Skill, 1, test_source())})
                  .value,
              3);
    EXPECT_EQ(apply_modifiers(ModifiedValue::Save, 4, std::vector{worsen(ModifiedValue::Save, 1, test_source())})
                  .value,
              5);
    EXPECT_EQ(apply_modifiers(ModifiedValue::Leadership, 7,
                              std::vector{improve(ModifiedValue::Leadership, 1, test_source())})
                  .value,
              6);
    EXPECT_EQ(apply_modifiers(ModifiedValue::Strength, 4,
                              std::vector{improve(ModifiedValue::Strength, 1, test_source())})
                  .value,
              5);
}

TEST(R02_02_01_Modifiers, ArmourPenetrationImprovesDownAndCannotBeWorseThanZero) {
    EXPECT_EQ(apply_modifiers(ModifiedValue::ArmourPenetration, -1,
                              std::vector{improve(ModifiedValue::ArmourPenetration, 1, test_source())})
                  .value,
              -2);
    const Modified m = apply_modifiers(ModifiedValue::ArmourPenetration, -1,
                                       std::vector{worsen(ModifiedValue::ArmourPenetration, 2, test_source())});
    EXPECT_EQ(m.value, 0);
    EXPECT_TRUE(m.limited);
}

TEST(R02_02_01_Modifiers, Limits) {
    auto worse = [](ModifiedValue v, int base, int by) {
        return apply_modifiers(v, base, std::vector{worsen(v, by, ModifierSource{CoreSource::TestOnly, {}})}).value;
    };
    auto better = [](ModifiedValue v, int base, int by) {
        return apply_modifiers(v, base, std::vector{improve(v, by, ModifierSource{CoreSource::TestOnly, {}})}).value;
    };
    EXPECT_EQ(worse(ModifiedValue::Toughness, 2, 3), 1);
    EXPECT_EQ(better(ModifiedValue::Save, 2, 1), 2);        // never 1+
    EXPECT_EQ(better(ModifiedValue::InvulnSave, 2, 1), 2);
    EXPECT_EQ(better(ModifiedValue::Leadership, 6, 3), 5);  // never 4+
    EXPECT_EQ(worse(ModifiedValue::Leadership, 7, 3), 8);   // never 9+
    EXPECT_EQ(worse(ModifiedValue::ObjectiveControl, 1, 2), 0);
    EXPECT_EQ(worse(ModifiedValue::Attacks, 1, 1), 1);
    EXPECT_EQ(better(ModifiedValue::Skill, 2, 1), 2);       // never 1+
    EXPECT_EQ(worse(ModifiedValue::Skill, 6, 1), 6);        // never 7+
    EXPECT_EQ(worse(ModifiedValue::Strength, 1, 1), 1);
    EXPECT_EQ(worse(ModifiedValue::Damage, 1, 1), 1);
    EXPECT_EQ(apply_modifiers(ModifiedValue::DetectionRange, 40, {}).value, 30);  // bounded always (D-107)
    EXPECT_EQ(apply_modifiers(ModifiedValue::LoneOperative, 6, {}).value, 9);
}

TEST(R02_02_01_Modifiers, StratagemCostRisesByOneAtMostAndNeverBelowZero) {
    EXPECT_EQ(apply_modifiers(ModifiedValue::StratagemCost, 1, std::vector{op(ModifierOp::Add, 2)}).value, 2);
    EXPECT_EQ(apply_modifiers(ModifiedValue::StratagemCost, 1, std::vector{op(ModifierOp::Subtract, 2)}).value, 0);
}

TEST(R02_02_01_Modifiers, AModifiersOwnBound) {
    Modifier m = improve(ModifiedValue::Save, 2, test_source());
    m.bound = 3;  // "to a maximum of 3+"
    const Modified out = apply_modifiers(ModifiedValue::Save, 4, std::vector{m});
    EXPECT_EQ(out.value, 3);
    EXPECT_TRUE(out.limited);
    // Already better than the bound: the modifier doesn't make it worse.
    EXPECT_EQ(apply_modifiers(ModifiedValue::Save, 2, std::vector{m}).value, 2);
}

TEST(R02_02_01_Modifiers, NotCumulativeKeepsTheBestOfAGroup) {
    Modifier a = improve(ModifiedValue::Attacks, 1, test_source());
    Modifier b = improve(ModifiedValue::Attacks, 2, test_source());
    a.not_cumulative = b.not_cumulative = 1;
    const Modified m = apply_modifiers(ModifiedValue::Attacks, 2, std::vector{a, b});
    EXPECT_EQ(m.value, 4);
    ASSERT_EQ(m.ignored.size(), 1u);
    EXPECT_EQ(m.ignored[0], a);
}

TEST(R02_02_01_Modifiers, InsteadOfReplacesASourcesModifiers) {
    const Modifier heavy = core_modifier(ModifierOp::Add, 1, CoreSource::Heavy);
    Modifier other = op(ModifierOp::Add, 2);
    other.instead_of = CoreSource::Heavy;
    const Modified m = apply_modifiers(ModifiedValue::Strength, 4, std::vector{heavy, other});
    EXPECT_EQ(m.value, 6);
    ASSERT_EQ(m.ignored.size(), 1u);
    EXPECT_EQ(m.ignored[0], heavy);
}

TEST(R02_02_01_Modifiers, ARandomAmountOnAWholeNumberIsAProgrammerError) {
    Modifier m = op(ModifierOp::Add, 0);
    m.amount = DiceExpr{1, 3, 0};
    EXPECT_THROW((void)apply_modifiers(ModifiedValue::Attacks, 2, std::vector{m}), std::logic_error);
}

TEST(R02_02_01_Modifiers, UnmodifiableHasNoNumber) {
    const Modified m = unmodifiable(ModifiedValue::ObjectiveControl);
    EXPECT_TRUE(m.none);
    EXPECT_FALSE(m.number().has_value());
}

TEST(R02_02_01_Modifiers, DistanceWithoutModifiersIsBitForBit) {
    const float base = 6.0f * MM_PER_INCH;
    const ModifiedDistance d = apply_distance_modifiers(ModifiedValue::Move, base, {});
    EXPECT_EQ(d.value_mm, base);
}

TEST(R02_02_01_Modifiers, DistanceModifiersAreInInchesAndLimited) {
    const float base = 6.0f * MM_PER_INCH;
    EXPECT_FLOAT_EQ(apply_distance_modifiers(ModifiedValue::Move, base, std::vector{op(ModifierOp::Add, 2)}).value_mm,
                    8.0f * MM_PER_INCH);
    const ModifiedDistance low =
        apply_distance_modifiers(ModifiedValue::Move, base, std::vector{op(ModifierOp::Subtract, 9)});
    EXPECT_FLOAT_EQ(low.value_mm, 1.0f * MM_PER_INCH);
    EXPECT_TRUE(low.limited);
    // 21.03: the charge distance less 2", never below 0.
    EXPECT_FLOAT_EQ(apply_distance_modifiers(ModifiedValue::ChargeDistance, 1.0f * MM_PER_INCH,
                                             std::vector{core_modifier(ModifierOp::Subtract, 2,
                                                                       CoreSource::TakeToTheSkies)})
                        .value_mm,
                    0.0f);
}

TEST(R02_02_01_Modifiers, RandomCharacteristicKeepsItsDice) {
    const DiceExpr d6p1{1, 6, 1};
    Modifier plus_d3 = op(ModifierOp::Add, 0);
    plus_d3.amount = DiceExpr{1, 3, 0};
    const ModifiedDice m =
        apply_dice_modifiers(ModifiedValue::Attacks, d6p1, std::vector{op(ModifierOp::Add, 2), plus_d3});
    EXPECT_EQ(m.value, (DiceExpr{1, 6, 3}));
    ASSERT_EQ(m.extra_dice.size(), 1u);
    EXPECT_EQ(m.extra_dice[0], (DiceExpr{1, 3, 0}));
    EXPECT_EQ(limited_dice_result(ModifiedValue::Damage, 0, true), 1);
    EXPECT_EQ(limited_dice_result(ModifiedValue::Damage, 0, false), 0);
}

TEST(D011_ModifyingDiceRolls, HitAndWoundModifiersAreCappedAtOne) {
    const std::vector<Modifier> mods = {op(ModifierOp::Subtract, 1), op(ModifierOp::Subtract, 1)};
    const RollModifiers r = roll_modifiers(ModifiedValue::HitRoll, mods);
    EXPECT_EQ(r.net, -2);
    EXPECT_EQ(r.applied_net(ModifiedValue::HitRoll), -1);
    EXPECT_EQ(r.applied_net(ModifiedValue::SaveRoll), -2);
    EXPECT_EQ(modified_roll(ModifiedValue::HitRoll, 4, -2), 3);
    EXPECT_EQ(modified_roll(ModifiedValue::SaveRoll, 4, -2), 2);
}

TEST(D011_ModifyingDiceRolls, ResultIsAtLeastOneAndAChargeRollAtMostTwelve) {
    EXPECT_EQ(modified_roll(ModifiedValue::SaveRoll, 2, -3), 1);
    EXPECT_EQ(modified_roll(ModifiedValue::ChargeRoll, 11, 2), 12);
    EXPECT_EQ(modified_roll(ModifiedValue::BattleShockRoll, 11, 2), 13);
    EXPECT_EQ(modified_roll(ModifiedValue::ChargeRoll, 6, 1, 6), 6);  // 15.11 Into the Fray
}

TEST(R02_02_02_IgnoreModifiers, IgnoresDetrimentalAndKeepsBeneficial) {
    const std::vector<Modifier> mods = {worsen(ModifiedValue::Skill, 1, test_source()),
                                        improve(ModifiedValue::Skill, 1, test_source())};
    const Modified m = apply_modifiers(ModifiedValue::Skill, 4, mods, IgnoreModifiers{true});
    EXPECT_EQ(m.value, 3);
    ASSERT_EQ(m.ignored.size(), 1u);
    EXPECT_EQ(m.ignored[0], mods[0]);
    const RollModifiers r =
        roll_modifiers(ModifiedValue::HitRoll, std::vector{op(ModifierOp::Subtract, 1)}, IgnoreModifiers{true});
    EXPECT_EQ(r.net, 0);
    EXPECT_EQ(r.ignored.size(), 1u);
}

TEST(R02_02_02_IgnoreModifiers, ADetrimentalSetIsIgnoredToo) {
    const Modified m =
        apply_modifiers(ModifiedValue::Toughness, 5, std::vector{op(ModifierOp::Set, 3)}, IgnoreModifiers{true});
    EXPECT_EQ(m.value, 5);
    EXPECT_EQ(apply_modifiers(ModifiedValue::Toughness, 5, std::vector{op(ModifierOp::Set, 6)}, IgnoreModifiers{true})
                  .value,
              6);
}
