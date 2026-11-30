// M117 (D-119): the client's side of the app's 24.39 Damaged, applied since M117: its help is in the game, and the hit
// roll's notes name it (the dice card and the target menu read hit_modifier_lines).

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

#include "core/model/unit_ability.hpp"
#include "rules_help.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

TEST(M117_Help, DamagedIsInTheGame) {
    const std::optional<UnitAbility> a = parse_unit_ability("Damaged 4");
    ASSERT_TRUE(a.has_value());
    const HelpEntry h = unit_ability_help(*a);
    EXPECT_EQ(h.title, "Damaged 4");
    EXPECT_EQ(h.rule, "24.39");
    EXPECT_TRUE(h.in_this_game);
    EXPECT_NE(h.summary.find("4 or fewer wounds left, its attacks have -1 to hit"), std::string::npos) << h.summary;
    EXPECT_EQ(h.summary.find("Not applied in this game yet."), std::string::npos) << h.summary;
}

TEST(M117_Help, TheHitRollNotesNameADamagedAttacker) {
    WeaponSelection damaged;
    damaged.hit_modifier = -1;
    damaged.hit_modifier_rules = {HitModifierRule::Damaged};
    const auto lines = hit_modifier_lines(std::vector<WeaponSelection>{damaged, WeaponSelection{}}, -1);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].text, "Damaged attacker: -1 to hit (24.39) (1 of 2 models)");
    EXPECT_EQ(lines[0].kind, EffectKind::Active);
    // With an engaged MONSTER/VEHICLE target too: both lines and the cap (D-011).
    damaged.hit_modifier = -2;
    damaged.hit_modifier_rules = {HitModifierRule::EngagedMonsterTarget, HitModifierRule::Damaged};
    const auto both = hit_modifier_lines(std::vector<WeaponSelection>{damaged}, -2);
    ASSERT_EQ(both.size(), 3u);
    EXPECT_EQ(both[1].text, "Damaged attacker: -1 to hit (24.39)");
    EXPECT_EQ(both[2].text, "Net -2 to hit, capped at -1 (D-011)");
}
