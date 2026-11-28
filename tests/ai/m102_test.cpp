// M102 (D-104): the bot and the weapon leftovers: a random [SUSTAINED HITS] and [RAPID FIRE] X in its odds (checked
// against the engine's own batches), its answer to 24.23's choice with [DEVASTATING WOUNDS], a melee weapon's random A
// rolled before the fight is declared, and whole games with stand-in abilities on the V1 weapons (no datasheet in
// data/units/ has them).

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <variant>
#include <vector>

#include "analysis/odds.hpp"
#include "arena.hpp"
#include "bot.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/shooting.hpp"
#include "normal/defaults.hpp"
#include "session.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::ai;
using namespace wh40k::ai::analysis;

namespace {

constexpr std::size_t kMarines = 0;
constexpr std::size_t kGants = 1;
const DiceExpr kD3{1, 3, 0};

void expect_matches_samples(const Volley& volley, const Unit& target, const std::string& label) {
    OddsCache cache;
    const TargetSnapshot snap = snapshot_of(target);
    const AttackOutcome exact = expected_outcome(cache, volley, snap);
    const SampledOutcome s = sample_outcome(volley, target, 99, 20000);
    EXPECT_NEAR(s.damage, exact.damage, 0.02 * snap.wounds_left()) << label;
    EXPECT_NEAR(s.models_destroyed, exact.models_destroyed, 0.02 * snap.models()) << label;
    ASSERT_EQ(s.models_destroyed_pmf.size(), exact.models_destroyed_pmf.size());
    for (std::size_t k = 0; k < exact.models_destroyed_pmf.size(); ++k) {
        EXPECT_NEAR(s.models_destroyed_pmf[k], exact.models_destroyed_pmf[k], 0.015) << label << " k=" << k;
    }
}

AttackProfile bolt(std::vector<WeaponAbility> abilities, int ap = -1) {
    AttackProfile p;
    p.skill = 3;
    p.strength = 4;
    p.armour_penetration = ap;
    p.damage = DiceExpr::fixed(1);
    p.attack_time_abilities = std::move(abilities);
    return p;
}

GameRecord play(const GameState& scenario, std::uint64_t seed, wh40k::client::GameSession* out = nullptr) {
    const BotConfig bot{};
    wh40k::client::GameSession session = wh40k::client::GameSession::new_game(
        scenario, seed, {true, true}, {!bot.plays_stratagems(), !bot.plays_stratagems()});
    const GameRecord record = play_bot_session(session, bot, bot);
    if (out != nullptr) *out = session;
    return record;
}

}  // namespace

TEST(M102_Odds, ARandomSustainedHitsXAgreesWithTwentyThousandEngineBatches) {
    const GameState gs = wh40k::test::load_v1_scenario();
    const Unit& marines = gs.units[kMarines];
    const Unit& gants = gs.units[kGants];
    OddsCache cache;
    const HitWoundOdds odds = cache.hit_wound(bolt({ability::SustainedHits{0, {}, kD3}}), 5);
    EXPECT_EQ(odds.sustained, 0);
    EXPECT_EQ(odds.sustained_random, kD3);
    expect_matches_samples(Volley{VolleyBatch{bolt({ability::SustainedHits{0, {}, kD3}}), 12, {}}}, marines,
                           "sustained D3 vs Intercessors");
    expect_matches_samples(Volley{VolleyBatch{bolt({ability::SustainedHits{0, {}, kD3}}), 8, {}}}, gants,
                           "sustained D3 vs Termagants");
    expect_matches_samples(Volley{VolleyBatch{bolt({ability::SustainedHits{0, {}, kD3}, ability::LethalHits{}}), 10, {}}},
                           marines, "sustained D3 and lethal vs Intercessors");
    // [SUSTAINED HITS D3] scores as many hits on average as [SUSTAINED HITS 2] (a D3's mean is 2), more than 1.
    const TargetSnapshot snap = snapshot_of(marines);
    const auto hits = [&](std::vector<WeaponAbility> a) {
        const VolleyBatch v[] = {VolleyBatch{bolt(std::move(a)), 12, {}}};
        return expected_outcome(cache, v, snap).hits;
    };
    EXPECT_NEAR(hits({ability::SustainedHits{0, {}, kD3}}), hits({ability::SustainedHits{2}}), 1e-9);
    EXPECT_LT(hits({ability::SustainedHits{1}}), hits({ability::SustainedHits{0, {}, kD3}}));
}

TEST(M102_Odds, ARandomRapidFireXIsOneMoreRandomExpression) {
    GameState gs = wh40k::test::shoot_step_state(Side::A);
    for (Model& m : gs.units[kMarines].models) {
        for (WeaponAbility& a : m.weapons[0].profiles[1].abilities) {
            if (std::holds_alternative<ability::RapidFire>(a)) a = ability::RapidFire{0, kD3};
        }
    }
    std::vector<WeaponSelection> selections;
    for (std::size_t i = 0; i < 2; ++i) {
        selections.push_back(
            select_weapon_target(gs, gs.units[kMarines].models[i].id, 0, 1, gs.units[kGants].id));
    }
    const auto batches = gather_attack_batches(gs, selections, shooting_context(gs, gs.units[kMarines], ShootingType::Normal));
    ASSERT_EQ(batches.size(), 1u);
    const VolleyBatch v = volley_batch(batches[0]);
    EXPECT_EQ(v.attack_dice, 4);  // the two fixed A 2
    EXPECT_EQ(v.random_attacks, (std::vector<DiceExpr>{kD3, kD3}));
    expect_matches_samples(Volley{v}, gs.units[kGants], "rapid fire D3 vs Termagants");
}

TEST(M102_Odds, LethalHitsWithDevastatingWoundsFollowTheBotsChoice) {
    const GameState gs = wh40k::test::load_v1_scenario();
    const Unit& marines = gs.units[kMarines];  // Sv 3+
    const Unit& gants = gs.units[kGants];      // Sv 5+
    OddsCache cache;
    // AP 0 against the 3+ save: a wound gets past it 1/3 of the time; rolling (S 4 against T 5: 5+) gives a critical
    // wound 1/6 and a normal wound 1/6 past the save 1/3 of the time: 1/6 + 1/18 = 2/9 < 1/3: automatic.
    const AttackProfile both = bolt({ability::LethalHits{}, ability::DevastatingWounds{}}, 0);
    EXPECT_TRUE(lethal_automatic_better(cache, both, marines));
    // With [ANTI] critical wounds on 4+ (24.03), rolling gives a critical wound half the time: better than 1/3.
    AttackProfile anti = both;
    anti.critical_wound_on = 4;
    EXPECT_FALSE(lethal_automatic_better(cache, anti, marines));
    expect_matches_samples(Volley{VolleyBatch{both, 12, {}}}, marines, "lethal and devastating vs Intercessors");
    expect_matches_samples(Volley{VolleyBatch{both, 10, {}}}, gants, "lethal and devastating vs Termagants");
    expect_matches_samples(Volley{VolleyBatch{anti, 12, {}}}, marines, "lethal and devastating, rolled");
}

TEST(M102_Bot, AnswersTheChoiceOfAutomaticWounds) {
    GameState gs = wh40k::test::shoot_step_state(Side::B);
    for (Model& m : gs.units[kGants].models) {
        WeaponProfile& p = m.weapons[0].profiles[0];
        p.abilities.push_back(ability::LethalHits{});
        p.abilities.push_back(ability::DevastatingWounds{});
    }
    ScriptedDice dice{6, 6};
    apply_action(gs, Side::B,
                 action::Shoot{gs.units[kGants].id, ShootingType::Normal,
                               {ShotDeclaration{gs.units[kGants].models[0].id, 0, 0, gs.units[kMarines].id},
                                ShotDeclaration{gs.units[kGants].models[1].id, 0, 0, gs.units[kMarines].id}}},
                 dice);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::ChooseAutomaticWounds>(gs.pending->kind));
    const auto answer = normal::choose_automatic_wounds(gs);
    ASSERT_TRUE(answer.has_value());
    // The Fleshborer (S 5, AP 0) against the Intercessors' 3+ save: automatic (see LethalHitsWithDevastatingWounds...).
    EXPECT_EQ(answer->action, (GameAction{action::ChooseAutomaticWounds{gs.units[kGants].id, 2}}));
    Bot bot(BotConfig{});
    const BotChoice choice = bot.decide(gs, Side::B);
    EXPECT_FALSE(choice.stopped);
    EXPECT_EQ(choice.action, answer->action);
    EXPECT_TRUE(validate_action(gs, Side::B, choice.action).ok());
    GameState other = wh40k::test::shoot_step_state(Side::B);
    EXPECT_FALSE(normal::choose_automatic_wounds(other).has_value());
}

TEST(M102_Bot, RollsAMeleeWeaponsRandomABeforeDeclaringTheFight) {
    GameState gs = wh40k::test::after_successful_charge();
    for (Model& m : gs.units[kMarines].models) m.weapons[2].profiles[0].attacks = kD3;
    while (!(gs.pending && std::holds_alternative<decision::SelectUnitToFight>(gs.pending->kind))) {
        apply_action(gs, wh40k::test::decider(gs), legal_actions(gs, wh40k::test::decider(gs)).front());
    }
    apply_action(gs, Side::A, action::SelectToFight{gs.units[kMarines].id, FightType::Normal});
    Bot bot(BotConfig{});
    const BotChoice roll = bot.decide(gs, Side::A);
    ASSERT_TRUE(std::holds_alternative<action::SelectRandomAttackWeapons>(roll.action));
    EXPECT_TRUE(validate_action(gs, Side::A, roll.action).ok());
    ScriptedDice dice(std::vector<int>(10, 4));  // every D3 a 2
    apply_action(gs, Side::A, roll.action, dice);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::DeclareMeleeAttacks>(gs.pending->kind));
    const BotChoice fight = bot.decide(gs, Side::A);
    ASSERT_TRUE(std::holds_alternative<action::Fight>(fight.action));
    EXPECT_TRUE(validate_action(gs, Side::A, fight.action).ok());
    for (const MeleeDeclaration& d : std::get<action::Fight>(fight.action).declarations) {
        int total = 0;
        for (const MeleeTarget& t : d.targets) total += t.attacks;
        EXPECT_EQ(total, 2);
    }
    // The hypothetical melee volley counts the A as its expression.
    OddsCache cache;
    const Volley v = unit_melee_volley(cache, gs.units[kMarines], gs.units[kGants]);
    ASSERT_FALSE(v.empty());
    EXPECT_FALSE(v.front().random_attacks.empty());
    EXPECT_EQ(v.front().random_attacks.front(), kD3);
}

TEST(M102_Games, GamesWithTheLeftoverAbilitiesPlayClean) {
    // The Termagants-first bot scenario with [SUSTAINED HITS D3] and [RAPID FIRE D3] Bolt Rifles, [LETHAL HITS] and
    // [DEVASTATING WOUNDS] Fleshborers, and random-A Knives and Fists (D3): no rejected action, no reverted move, no
    // fallback, and the new rolls and the choice come up.
    GameState gs = load_scenario(wh40k::test::repo_root() / "data/scenarios/bot_termagants_first.json",
                                 wh40k::test::repo_root());
    ASSERT_EQ(gs.units.at(kMarines).side, Side::A);
    for (Model& m : gs.units[kMarines].models) {
        for (WeaponProfile& p : m.weapons[0].profiles) {
            for (WeaponAbility& a : p.abilities) {
                if (std::holds_alternative<ability::RapidFire>(a)) a = ability::RapidFire{0, kD3};
            }
            p.abilities.push_back(ability::SustainedHits{0, {}, kD3});
        }
        for (Weapon& w : m.weapons) {
            if (w.kind == WeaponKind::Melee) w.profiles[0].attacks = kD3;
        }
    }
    for (Model& m : gs.units[kGants].models) {
        m.weapons[0].profiles[0].abilities.push_back(ability::LethalHits{});
        m.weapons[0].profiles[0].abilities.push_back(ability::DevastatingWounds{});
    }
    int sustained = 0;
    int choices = 0;
    int melee_rolls = 0;
    for (std::uint64_t seed = 1; seed <= 6; ++seed) {
        wh40k::client::GameSession session(gs);
        const GameRecord record = play(gs, seed, &session);
        EXPECT_TRUE(record.finished) << "seed " << seed;
        EXPECT_EQ(record.rejected, 0u) << "seed " << seed;
        EXPECT_EQ(record.reverted, 0u) << "seed " << seed;
        EXPECT_EQ(record.fallbacks, 0u) << "seed " << seed;
        for (const auto& step : session.log()) {
            for (const GameEvent& e : step.events) {
                sustained += std::holds_alternative<event::SustainedHitsRolled>(e) ? 1 : 0;
                choices += std::holds_alternative<event::AutomaticWoundsChosen>(e) ? 1 : 0;
                melee_rolls += std::holds_alternative<event::MeleeAttacksRolled>(e) ? 1 : 0;
            }
        }
    }
    std::printf("%d sustained-hits rolls, %d 24.23 choices, %d melee random-A rolls\n", sustained, choices, melee_rolls);
    EXPECT_GT(sustained, 0);
    EXPECT_GT(choices, 0);
}
