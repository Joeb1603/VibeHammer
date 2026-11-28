// M105 (D-107): the client's side of 24.33 Stealth, 24.24 Lone Operative and 24.13 Fights First: their help says they are
// applied, the cover line names Stealth, and the shot editor's refusal for a Lone Operative beyond its X is the engine's.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/model/unit_ability.hpp"
#include "core/rules/shooting.hpp"
#include "rules_help.hpp"
#include "support/engine_helpers.hpp"
#include "terrain_view.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::at;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// Side A's Shoot step on V1: the Intercessors along y = 6", the Termagants along y = `gants_y` with these abilities.
GameState marines_shoot(std::vector<std::string> abilities, float gants_y) {
    GameState gs = wh40k::test::shoot_step_state(Side::A);
    for (std::size_t i = 0; i < gs.units[kMarines].models.size(); ++i) {
        gs.units[kMarines].models[i].position = at(10.0f + 1.5f * static_cast<float>(i), 6.0f);
    }
    for (std::size_t i = 0; i < gs.units[kGants].models.size(); ++i) {
        gs.units[kGants].models[i].position = at(4.0f + 1.3f * static_cast<float>(i), gants_y);
    }
    for (const std::string& a : abilities) gs.units[kGants].abilities.push_back(make_ability_text(a, "stand-in"));
    return gs;
}

}  // namespace

TEST(M105_UnitAbilityHelp, StealthLoneOperativeAndFightsFirstAreInTheGame) {
    for (const char* name : {"Stealth", "Lone Operative", "Lone Operative 18\"", "Fights First"}) {
        const HelpEntry h = unit_ability_help(*parse_unit_ability(name));
        EXPECT_TRUE(h.in_this_game) << name;
        EXPECT_FALSE(contains(h.summary, "Not applied")) << h.summary;
        EXPECT_EQ(h.rule, rule_number(*parse_unit_ability(name))) << name;
    }
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Stealth")).summary, "IGNORES COVER"));
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Fights First")).summary, "12.04"));
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Lone Operative 18\"")).summary, "more than 18\""));
    // App 02.02.01: no better than 9", no worse than 30".
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Lone Operative 6\"")).summary, "more than 9\""));
    EXPECT_TRUE(contains(unit_ability_help(*parse_unit_ability("Lone Operative 40\"")).summary, "more than 30\""));
    // Unreadable ones are not applied.
    for (const char* name : {"Stealth (Aura)", "Lone Operative 6", "Fights First (Aura)"}) {
        EXPECT_FALSE(unit_ability_help(*parse_unit_ability(name)).in_this_game) << name;
    }
}

TEST(M105_Shoot, TheCoverLineNamesStealth) {
    const GameState gs = marines_shoot({"Stealth"}, 17.0f);
    const Unit& gants = gs.units[kGants];
    std::vector<ShotDeclaration> shots{ShotDeclaration{gs.units[kMarines].models[0].id, 0, 0, gants.id}};
    const std::vector<WeaponSelection> sels = make_weapon_selections(gs, gs.units[kMarines], ShootingType::Normal, shots);
    ASSERT_EQ(sels.size(), 1u);
    ASSERT_TRUE(sels[0].benefit_of_cover);  // no terrain: Stealth's
    const std::vector<EffectLine> lines = cover_lines(sels, 3, &gants);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].text, "Benefit of cover (Stealth): BS 3+ worsened to 4+ (24.33, 13.08)");
    // Without the target (or for a target without Stealth) the line is 13.08's as before.
    EXPECT_EQ(cover_lines(sels, 3)[0].text, "Benefit of cover: BS 3+ worsened to 4+ (13.08)");
    const GameState plain = marines_shoot({}, 17.0f);
    EXPECT_EQ(cover_lines(sels, 3, &plain.units[kGants])[0].text, "Benefit of cover: BS 3+ worsened to 4+ (13.08)");
}

TEST(M105_Shoot, ALoneOperativeBeyondItsDistanceSaysWhyItCantBeSelected) {
    const GameState far = marines_shoot({"Lone Operative"}, 20.0f);  // 12.88" away
    const std::optional<std::string> why =
        target_refusal_text(far, far.units[kMarines].id, ShootingType::Normal, far.units[kGants].id);
    ASSERT_TRUE(why.has_value());
    EXPECT_EQ(why->rfind("24.24:", 0), 0u) << *why;
    EXPECT_TRUE(contains(*why, "Lone Operative")) << *why;
    // Within 12" it can be targeted: nothing to explain.
    const GameState near = marines_shoot({"Lone Operative"}, 17.0f);
    EXPECT_FALSE(target_refusal_text(near, near.units[kMarines].id, ShootingType::Normal, near.units[kGants].id).has_value());
}
