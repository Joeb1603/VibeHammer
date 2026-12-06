// D-004 property tests over random play: every fully specified legal action validates; template fills
// get a deterministic, rule-cited result; the other side can never act; `pending` always equals the
// recomputed decision.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/attack_flow.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/distance.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/fight.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/rules/shooting.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/deployment.hpp"
#include "core/state/queries.hpp"
#include "support/army_fixtures.hpp"
#include "support/engine_helpers.hpp"
#include "support/monster_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::fill_template;
using wh40k::test::is_rule_cited;
using wh40k::test::select;
using wh40k::test::shoot_step_state;
using wh40k::test::TestRng;

namespace {

struct PlayStats {
    int actions = 0;
    int template_fills = 0;
    int path_fills = 0;  // ProposeModelMove templates only (D-004)
    int rejected_fills = 0;
};

void check_rejection(const ValidationResult& r) {
    ASSERT_FALSE(r.ok());
    for (const auto& reason : r.reasons) {
        EXPECT_TRUE(is_rule_cited(reason)) << reason;
    }
}

// Called with each action random play is about to apply (M59: checks which weapons get used).
using ActionHook = std::function<void(const GameState&, const GameAction&)>;

// Random play until GameOver or `max_actions`, checking the D-004 properties at every decision. `events`, if given,
// gets every event of the actions applied (M60).
PlayStats play_and_check(GameState& gs, TestRng& rng, int max_actions, const ActionHook& before_apply = {},
                         std::vector<GameEvent>* events = nullptr) {
    PlayStats stats;
    while (gs.pending && stats.actions < max_actions) {
        const Side side = decider(gs);
        const Side other = opponent(side);
        EXPECT_TRUE(legal_actions(gs, other).empty());
        const auto legal = legal_actions(gs, side);
        EXPECT_FALSE(legal.empty()) << describe(*gs.pending);

        for (const GameAction& a : legal) {
            check_rejection(validate_action(gs, other, a));  // never the other side's turn to act
            if (!is_template(a)) {
                const auto r = validate_action(gs, side, a);
                EXPECT_TRUE(r.ok()) << action_name(a) << ": " << (r.ok() ? "" : r.reasons[0]);
                continue;
            }
            check_rejection(validate_action(gs, side, a));  // an unfilled template is never valid
            for (int k = 0; k < 4; ++k) {
                const bool corrupt = rng.below(2) == 0;
                const GameAction filled = fill_template(gs, a, rng, corrupt);
                const auto first = validate_action(gs, side, filled);
                const auto second = validate_action(gs, side, filled);
                EXPECT_EQ(first, second);  // deterministic
                ++stats.template_fills;
                if (std::holds_alternative<action::ProposeModelMove>(a)) ++stats.path_fills;
                if (corrupt) {
                    check_rejection(first);
                    ++stats.rejected_fills;
                } else if (wh40k::test::clean_fill_always_valid(a)) {
                    EXPECT_TRUE(first.ok()) << (first.ok() ? "" : first.reasons[0]);
                } else if (!first.ok()) {
                    check_rejection(first);  // e.g. a random path through an enemy model: still rule-cited
                }
            }
        }

        const GameAction pick = wh40k::test::random_action(gs, rng);
        if (before_apply) before_apply(gs, pick);
        const std::vector<GameEvent> happened = apply_action(gs, side, pick);
        if (events != nullptr) events->insert(events->end(), happened.begin(), happened.end());
        ++stats.actions;
        EXPECT_EQ(gs.pending, compute_decision(gs));
    }
    return stats;
}

}  // namespace

TEST(D004_LegalActions, RandomPlayFromTheScenarioStart) {
    int moves_proposed = 0;
    for (std::uint64_t seed = 1; seed <= 50; ++seed) {
        GameState gs = wh40k::test::load_v1_scenario();
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        const PlayStats stats = play_and_check(gs, rng, 200);
        EXPECT_TRUE(gs.flow.stage == Stage::GameOver || stats.actions == 200) << "seed " << seed;
        moves_proposed += stats.path_fills;
    }
    EXPECT_GT(moves_proposed, 0);  // path templates (D-004) were filled and checked
}

TEST(D004_LegalActions, RandomPlayFromTheScenarioStartMovesModels) {
    // Separate assertion so a regression is easy to read: random play does use the path templates.
    GameState gs = wh40k::test::load_v1_scenario();
    start_game(gs);
    TestRng rng(99);
    const PlayStats stats = play_and_check(gs, rng, 200);
    EXPECT_GT(stats.path_fills, 0);  // the move path templates, not just any template
}

TEST(D004_LegalActions, RandomPlayThroughAttackFlows) {
    int fills = 0;
    int rejected = 0;
    for (std::uint64_t seed = 1; seed <= 50; ++seed) {
        GameState gs = shoot_step_state(Side::A, seed);
        const UnitId gants = gs.units[1].id;
        std::vector<WeaponSelection> sel;
        for (std::size_t i = 0; i < 5; ++i) {
            const std::size_t profile = i % 2;  // mix Focused Fire (0) and Saturation (1): two batches
            sel.push_back(select(gs, 0, i, 0, profile, gants));
        }
        begin_attacks(gs, gs.units[0].id, AttackContext{AttackType::Shooting, true}, sel);
        EXPECT_EQ(gs.pending, compute_decision(gs));
        TestRng rng(seed * 7919);
        const PlayStats stats = play_and_check(gs, rng, 200);
        EXPECT_FALSE(gs.pending.has_value()) << "seed " << seed;  // ran to GameOver
        fills += stats.template_fills;
        rejected += stats.rejected_fills;
    }
    EXPECT_GT(fills, 0);  // the casualty-order template was exercised
    EXPECT_GT(rejected, 0);
}

TEST(D004_LegalActions, RandomPlayShootsWithFilledTemplates) {
    // D-016: random play fills Shoot templates; every clean fill is valid and resolves.
    int shots = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        GameState gs = wh40k::test::load_v1_scenario();
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        for (int i = 0; i < 200 && gs.pending; ++i) {
            const GameAction a = wh40k::test::random_action(gs, rng);
            if (std::holds_alternative<action::Shoot>(a)) ++shots;
            apply_action(gs, decider(gs), a);
        }
    }
    EXPECT_GT(shots, 0);
}

TEST(D004_LegalActions, RandomPlayDeclaresChargesAndStartsChargeMoves) {
    // M9: random play reaches the charge decisions; charge paths come from the path template.
    int declared = 0;
    int moves = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        GameState gs = wh40k::test::load_v1_scenario();
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        for (int i = 0; i < 300 && gs.pending; ++i) {
            const GameAction a = wh40k::test::random_action(gs, rng);
            if (std::holds_alternative<action::DeclareCharge>(a)) ++declared;
            if (std::holds_alternative<action::StartChargeMove>(a)) ++moves;
            apply_action(gs, decider(gs), a);
            EXPECT_EQ(gs.pending, compute_decision(gs));
        }
    }
    EXPECT_GT(declared, 0);
    EXPECT_GT(moves, 0);
}

TEST(D004_LegalActions, RandomPlayThroughTheFightPhase) {
    // M10: from a successful charge, random play runs the Fight phase (pile-in and consolidation path
    // templates, Fight declaration templates, fight sequence, passes) and the rest of the game.
    int fights = 0;
    for (std::uint64_t seed = 1; seed <= 30; ++seed) {
        GameState gs = wh40k::test::after_successful_charge();
        gs.dice.seed = seed;
        apply_action(gs, Side::A, action::EndChargeStep{});
        TestRng rng(seed * 104729);
        const PlayStats stats = play_and_check(gs, rng, 120);
        fights += stats.template_fills;
    }
    EXPECT_GT(fights, 0);
}

TEST(D004_LegalActions, RandomPlayFromTheStrikeScenario) {
    // M53 / D-064: the same D-004 properties with seven units on the 60"x44" field. A few seeds keep the
    // Debug run short; every game reaches GameOver (about 280-400 random actions).
    int moves_proposed = 0;
    for (std::uint64_t seed = 1; seed <= 5; ++seed) {
        GameState gs = load_scenario(wh40k::test::repo_root() / "data/scenarios/strike_44x60.json",
                                     wh40k::test::repo_root());
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        const PlayStats stats = play_and_check(gs, rng, 1000);
        EXPECT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed << " after " << stats.actions << " actions";
        EXPECT_EQ(Json(gs).get<GameState>(), gs) << "seed " << seed;  // state round-trips
        moves_proposed += stats.path_fills;
    }
    EXPECT_GT(moves_proposed, 0);
}

// ---- M59 / D-070: the roster fixture (tests/data/scenarios) ----

namespace {

// D-026 / D-071: a profile the engine can resolve today: no [DEVASTATING WOUNDS], and no ability the engine doesn't
// recognise (M60; [HAZARDOUS], [SUSTAINED HITS] and [EXTRA ATTACKS] are implemented, and [TWIN-LINKED] since M61,
// D-072). M62 (D-069): a random A or D is rolled, except a random A on a melee weapon, which is still refused.
bool resolvable(const WeaponProfile& p) {
    return !unimplemented_ability_problem(p) && !p.has<ability::Unknown>() &&
           !(p.kind == WeaponKind::Melee && !p.attacks.is_fixed());
}

struct WeaponUse {
    std::set<std::string> used;  // profile names fired or fought with
    int shoots = 0;
    int fights = 0;
};

// Records every Shoot / Fight random play applies, and checks each selected profile is one the engine
// can resolve (so the D-026 exception backup in apply_action is never needed).
ActionHook record_weapons(WeaponUse& use) {
    return [&use](const GameState& gs, const GameAction& a) {
        auto profile_of = [&](ModelId id, std::size_t w, std::size_t p) -> const WeaponProfile& {
            return find_model(gs, id)->weapons.at(w).profiles.at(p);
        };
        if (const auto* sh = std::get_if<action::Shoot>(&a)) {
            ++use.shoots;
            for (const ShotDeclaration& d : sh->shots) {
                const WeaponProfile& p = profile_of(d.model, d.weapon_index, d.profile_index);
                EXPECT_TRUE(resolvable(p)) << p.name;
                use.used.insert(p.name);
            }
        } else if (const auto* fi = std::get_if<action::Fight>(&a)) {
            ++use.fights;
            for (const MeleeDeclaration& d : fi->declarations) {
                const WeaponProfile& p = profile_of(d.model, d.weapon_index, d.profile_index);
                EXPECT_TRUE(resolvable(p)) << p.name;
                use.used.insert(p.name);
            }
        }
    };
}

}  // namespace

TEST(D004_LegalActions, RandomPlayFromTheRostersFixture) {
    // The D-004 properties with the two rosters (13 units, D-070) on the 44"x60" board. Every game ends,
    // the state round-trips, and no weapon the engine can't resolve yet is ever fired or fought with: such a weapon is
    // refused by validation, never by the engine throwing into the D-026 rollback.
    // (M61: the Hive Tyrant's [TWIN-LINKED] bonesword is resolved since D-072, so it may be used. M62: the Havoc
    // lascannons' random D and the bio-plasmic scream's random A are rolled since D-069, so they are used.)
    WeaponUse use;
    for (std::uint64_t seed = 1; seed <= 2; ++seed) {
        GameState gs = wh40k::test::load_rosters_fixture();
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        const PlayStats stats = play_and_check(gs, rng, 4000, record_weapons(use));
        EXPECT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed << " after " << stats.actions << " actions";
        EXPECT_EQ(Json(gs).get<GameState>(), gs) << "seed " << seed;  // state round-trips
    }
    // The armies 10" apart (the Tyranids moved 26" south), so random play shoots and charges, and 0.5"
    // apart (engaged from the start: everyone fights in the first Fight phase).
    for (std::uint64_t seed = 3; seed <= 4; ++seed) {
        GameState gs = wh40k::test::load_rosters_fixture_closer(seed == 3 ? 26.0f : 35.5f);
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        const PlayStats stats = play_and_check(gs, rng, 4000, record_weapons(use));
        EXPECT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed << " after " << stats.actions << " actions";
        EXPECT_EQ(Json(gs).get<GameState>(), gs) << "seed " << seed;  // state round-trips
    }
    EXPECT_GT(use.shoots, 0);
    EXPECT_GT(use.fights, 0);
    for (const char* random : {"Havoc lascannon", "Bio-plasmic scream"}) {  // D-069 (M62): no longer refused
        EXPECT_GT(use.used.count(random), 0u) << random;
    }
}

TEST(D004_LegalActions, RandomPlayOnTheMonsterFixture) {
    // M63 (D-073): the D-004 properties with the Hive Tyrant and a Screamer-killer next to CSM infantry, apart and
    // engaged, either side first: 17.01 paths through enemy infantry and 17.03 shots at the engaged Tyrant are offered
    // and validated like any other. Every game ends and round-trips.
    WeaponUse use;
    int shots_at_engaged_monsters = 0;
    const ActionHook record = record_weapons(use);
    const ActionHook hook = [&](const GameState& gs, const GameAction& a) {
        record(gs, a);
        if (const auto* sh = std::get_if<action::Shoot>(&a)) {
            for (const ShotDeclaration& d : sh->shots) {
                const Unit* t = gs.find_unit(d.target);
                if (t != nullptr && has_keyword(*t, "Monster") && is_engaged(gs, *t)) ++shots_at_engaged_monsters;
            }
        }
    };
    for (std::uint64_t seed = 1; seed <= 16; ++seed) {
        GameState gs = wh40k::test::monsters::fixture(seed % 2 == 0, seed % 4 < 2 ? Side::A : Side::B);
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        const PlayStats stats = play_and_check(gs, rng, 4000, hook);
        EXPECT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed << " after " << stats.actions << " actions";
        EXPECT_EQ(Json(gs).get<GameState>(), gs) << "seed " << seed;
    }
    EXPECT_GT(use.shoots, 0);
    EXPECT_GT(shots_at_engaged_monsters, 0) << use.shoots;
}

TEST(D004_LegalActions, RandomPlayOnTheTyrannofexFixture) {
    // M65 (D-074 part 2): the D-004 properties with the Tyrannofex's oval base in play. The random fills give it turns
    // (a facing at every vertex, a turn without moving, a last turn after the last line) and corrupt facings, which
    // validation refuses with rule-cited reasons. No engine path may reach the round-only geometry (base_radius throws
    // for an oval, which would end the test with the exception). The roster fixture with the Tyrannofex 36", 10" and
    // 0.5" from the Chaos Space Marines, and the hand-placed layout, apart and engaged, with either side first. Every
    // game ends and round-trips with its facings.
    WeaponUse use;
    int turns = 0;       // applied proposals that turn the Tyrannofex
    int turns_only = 0;  // ... without moving it
    int tyrannofex_shots = 0;
    int tyrannofex_fights = 0;
    bool faced_away = false;  // the Tyrannofex ended a game at a facing other than 0
    const ActionHook record = record_weapons(use);
    const ActionHook hook = [&](const GameState& gs, const GameAction& a) {
        record(gs, a);
        if (const auto* p = std::get_if<action::ProposeModelMove>(&a)) {
            const Model* m = find_model(gs, p->model);
            ASSERT_NE(m, nullptr);
            if (m->base.shape == BaseShape::Oval && !p->facings.empty()) {
                ++turns;
                const auto start = move_start_position(gs, p->model);
                if (start && std::all_of(p->path.begin(), p->path.end(), [&](const Position& q) { return q == *start; })) {
                    ++turns_only;
                }
            }
        } else if (const auto* sh = std::get_if<action::Shoot>(&a)) {
            const Unit* u = gs.find_unit(sh->unit);
            if (u != nullptr && u->name == "Tyrannofex") ++tyrannofex_shots;
        } else if (const auto* fi = std::get_if<action::Fight>(&a)) {
            const Unit* u = gs.find_unit(fi->unit);
            if (u != nullptr && u->name == "Tyrannofex") ++tyrannofex_fights;
        }
    };
    std::vector<GameState> setups{wh40k::test::load_tyrannofex_fixture(), wh40k::test::load_tyrannofex_fixture_closer(26.0f),
                                  wh40k::test::load_tyrannofex_fixture_closer(35.5f),
                                  wh40k::test::tyrannofex::fixture(Side::B), wh40k::test::tyrannofex::fixture(Side::A),
                                  wh40k::test::tyrannofex::fixture(Side::B, true), wh40k::test::tyrannofex::fixture(Side::A, true)};
    std::uint64_t seed = 0;
    for (const GameState& setup : setups) {
        for (int k = 0; k < 2; ++k) {
            ++seed;
            GameState gs = setup;
            gs.dice.seed = seed;
            start_game(gs);
            TestRng rng(seed);
            const PlayStats stats = play_and_check(gs, rng, 4000, hook);
            EXPECT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed << " after " << stats.actions << " actions";
            EXPECT_EQ(Json(gs).get<GameState>(), gs) << "seed " << seed;  // the state round-trips, facings and all
            for (const Unit& u : gs.units) {
                for (const Model& m : u.models) {
                    if (m.base.shape == BaseShape::Oval && m.facing_deg != 0.0f) faced_away = true;
                    if (m.base.shape == BaseShape::Round) EXPECT_EQ(m.facing_deg, 0.0f);  // a round base has none
                }
            }
        }
    }
    EXPECT_GT(turns, 0);
    EXPECT_GT(turns_only, 0);
    EXPECT_TRUE(faced_away);
    EXPECT_GT(tyrannofex_shots, 0);
    EXPECT_GT(tyrannofex_fights, 0);
}

TEST(D004_LegalActions, RandomPlayOnTheRostersScenario) {
    // M67 (D-076): the D-004 properties on the playable roster scenario (data/scenarios/rosters_44x60.json, every unit
    // with its points, decided on points destroyed after round 5), 36", 10" and 0.5" apart, Side A first. Every game
    // ends and round-trips; a game decided on points carries the totals of its final state and the side with more
    // wins (equal: a draw); any other end is a D-007 wipe-out.
    WeaponUse use;
    const ActionHook hook = record_weapons(use);
    int on_points = 0;
    int wiped_out = 0;
    auto check_end = [&](const GameState& gs, std::uint64_t seed) {
        ASSERT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed;
        ASSERT_TRUE(gs.result.has_value());
        EXPECT_EQ(Json(gs).get<GameState>(), gs) << "seed " << seed;  // the state round-trips, points and result too
        if (gs.result->points) {
            ++on_points;
            EXPECT_EQ(gs.flow.battle_round, gs.battle_rounds);
            PointsTally recount = points_destroyed(gs);
            EXPECT_EQ(*gs.result->points, recount) << "seed " << seed;
            const std::int64_t a = recount.destroyed[0];
            const std::int64_t b = recount.destroyed[1];
            EXPECT_EQ(gs.result->winner, a > b ? std::optional<Side>(Side::A)
                                         : b > a ? std::optional<Side>(Side::B)
                                                 : std::nullopt)
                << "seed " << seed;
            EXPECT_EQ(gs.result->reason.rfind("D-076: ", 0), 0u) << gs.result->reason;
        } else {
            ++wiped_out;
            EXPECT_EQ(gs.result->reason.rfind("D-007: ", 0), 0u) << gs.result->reason;
            ASSERT_TRUE(gs.result->winner.has_value());
            for (const Unit& u : gs.units) {
                if (u.side != *gs.result->winner) EXPECT_TRUE(u.models.empty()) << "unit " << u.id.v;
            }
        }
    };
    std::uint64_t seed = 670;
    for (const float closer : {0.0f, 26.0f, 35.5f}) {
        ++seed;
        GameState gs = wh40k::test::load_rosters_scenario_closer(closer);
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        const PlayStats stats = play_and_check(gs, rng, 4000, hook);
        EXPECT_GT(stats.template_fills, 0);
        check_end(gs, seed);
    }
    // Cheaper than the full check: more seeds of plain random play to the end.
    for (std::uint64_t s = 1; s <= 9; ++s) {
        GameState gs = wh40k::test::load_rosters_scenario_closer(s % 3 == 0 ? 0.0f : s % 3 == 1 ? 20.0f : 30.0f);
        gs.dice.seed = 680 + s;
        start_game(gs);
        TestRng rng(680 + s);
        for (int actions = 0; gs.pending && actions < 6000; ++actions) {
            const GameAction a = wh40k::test::random_action(gs, rng);
            hook(gs, a);
            apply_action(gs, decider(gs), a);
        }
        check_end(gs, 680 + s);
    }
    EXPECT_GT(on_points, 0);
    EXPECT_GT(use.shoots, 0);
    EXPECT_GT(use.fights, 0);
    std::printf("roster scenario random play: %d games decided on points, %d wipe-outs\n", on_points, wiped_out);
}

TEST(D004_LegalActions, RandomPlayRollsTheRostersRandomAttacksAndDamage) {
    // M62 (D-069): the D-004 properties with the rosters' random characteristics in play: the Screamer-killers'
    // bio-plasmic scream (A D6+3, [BLAST] dice added after the roll) and the Havocs' lascannons (D D6+1, rolled per
    // attack after its model is selected). Every game ends and round-trips; every roll is an event.
    WeaponUse use;
    std::vector<GameEvent> events;
    for (std::uint64_t seed = 41; seed <= 44; ++seed) {
        GameState gs = wh40k::test::load_rosters_fixture_closer(seed % 2 == 0 ? 26.0f : 20.0f);
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        const PlayStats stats = play_and_check(gs, rng, 4000, record_weapons(use), &events);
        EXPECT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed << " after " << stats.actions << " actions";
        EXPECT_EQ(Json(gs).get<GameState>(), gs) << "seed " << seed;
    }
    int attack_rolls = 0;
    int with_bonus = 0;
    int damage_rolls = 0;
    for (const GameEvent& e : events) {
        if (const auto* a = std::get_if<event::AttackDiceRolled>(&e)) {
            for (const AttackDiceRoll& r : a->rolls) {
                ++attack_rolls;
                with_bonus += r.bonus > 0 ? 1 : 0;
                EXPECT_GE(r.roll.value, r.attacks.min_value());
                EXPECT_LE(r.roll.value, r.attacks.max_value());
            }
        }
        if (const auto* s = std::get_if<event::SavesResolved>(&e)) {
            for (const SaveStep& step : s->result.steps) {
                if (!step.damage_roll) continue;
                ++damage_rolls;
                EXPECT_EQ(step.damage->damage, step.damage_roll->value);
            }
        }
    }
    EXPECT_GT(use.used.count("Bio-plasmic scream"), 0u);
    EXPECT_GT(use.used.count("Havoc lascannon"), 0u);
    EXPECT_GT(attack_rolls, 0);
    EXPECT_GT(with_bonus, 0);
    EXPECT_GT(damage_rolls, 0);
}

TEST(D004_LegalActions, RandomGamesFromTheRostersFixtureFinish) {
    // Cheaper than the full D-004 check: more seeds of plain random play to the end.
    WeaponUse use;
    const ActionHook hook = record_weapons(use);
    for (std::uint64_t seed = 5; seed <= 14; ++seed) {
        GameState gs = wh40k::test::load_rosters_fixture_closer(seed % 3 == 0 ? 26.0f : seed % 3 == 1 ? 20.0f : 35.5f);
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        int actions = 0;
        while (gs.pending && actions < 6000) {
            const GameAction a = wh40k::test::random_action(gs, rng);
            hook(gs, a);
            apply_action(gs, decider(gs), a);
            ++actions;
        }
        EXPECT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed << " after " << actions << " actions";
    }
    EXPECT_GT(use.shoots, 0);
    EXPECT_GT(use.fights, 0);
}

namespace {

// M60: the roster fixture with stand-ins so random play meets every new ability: the Havocs' lascannons and the
// Legionaries' boltguns are swapped for their datasheets' heavy bolters ([SUSTAINED HITS 1]; the rosters equip none),
// and the Hive Tyrant's bonesword loses [TWIN-LINKED] (then refused), so the Tyrant has an [EXTRA ATTACKS] weapon and
// another one. The plasma guns and pistols keep their [HAZARDOUS] supercharge profiles. (M61 implements
// [TWIN-LINKED]; the stand-in bonesword is kept so these games stay as they were, and M61's own random play uses the
// real one.)
GameState rosters_with_new_abilities(float closer_in) {
    GameState gs = wh40k::test::load_rosters_fixture_closer(closer_in);
    const Datasheet havocs =
        load_datasheet(wh40k::test::repo_root() / "data/units/chaos_chaos_space_marines/havocs.json");
    const Datasheet legionaries =
        load_datasheet(wh40k::test::repo_root() / "data/units/chaos_chaos_space_marines/legionaries.json");
    const Weapon* havoc_bolter = havocs.find_weapon("Havoc heavy bolter");
    const Weapon* heavy_bolter = legionaries.find_weapon("Heavy bolter");
    EXPECT_TRUE(havoc_bolter != nullptr && heavy_bolter != nullptr);
    for (Unit& u : gs.units) {
        for (Model& m : u.models) {
            for (Weapon& w : m.weapons) {
                if (w.name == "Havoc lascannon" && havoc_bolter != nullptr) w = *havoc_bolter;
                if (w.name == "Boltgun" && heavy_bolter != nullptr) w = *heavy_bolter;
                if (w.name == "Monstrous bonesword and lash whip") w.profiles[0].abilities.clear();
            }
        }
    }
    return gs;
}

}  // namespace

TEST(D004_LegalActions, RandomPlayExercisesHazardousSustainedHitsAndExtraAttacks) {
    // M60 (D-071): the D-004 properties with the new abilities in play. Hazard rolls follow [HAZARDOUS] attacks
    // (24.15), critical hits of [SUSTAINED HITS] weapons score extra hits (24.36) and the Tyrant declares its
    // talons with another melee weapon (24.11).
    WeaponUse use;
    std::vector<GameEvent> events;
    int extra_attacks_fights = 0;
    const ActionHook hook = [&](const GameState& gs, const GameAction& a) {
        record_weapons(use)(gs, a);
        if (const auto* fi = std::get_if<action::Fight>(&a)) {
            for (const MeleeDeclaration& d : fi->declarations) {
                if (is_extra_attacks_weapon(find_model(gs, d.model)->weapons.at(d.weapon_index))) {
                    ++extra_attacks_fights;
                    EXPECT_GE(std::count_if(fi->declarations.begin(), fi->declarations.end(),
                                            [&](const MeleeDeclaration& x) { return x.model == d.model; }),
                              2);  // with the (now usable) bonesword
                }
            }
        }
    };
    for (std::uint64_t seed = 21; seed <= 24; ++seed) {
        GameState gs = rosters_with_new_abilities(seed % 2 == 0 ? 26.0f : 35.5f);
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        const PlayStats stats = play_and_check(gs, rng, 4000, hook, &events);
        EXPECT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed << " after " << stats.actions << " actions";
        EXPECT_EQ(Json(gs).get<GameState>(), gs) << "seed " << seed;
    }
    int hazard_rolls = 0;
    int sustained = 0;
    for (const GameEvent& e : events) {
        if (std::holds_alternative<event::HazardRollsMade>(e)) ++hazard_rolls;
        if (const auto* h = std::get_if<event::HitRollsMade>(&e)) sustained += h->rolls.sustained_hits;
    }
    int criticals = 0;
    for (const GameEvent& e : events) {
        if (const auto* h = std::get_if<event::HitRollsMade>(&e)) criticals += h->rolls.critical_hits();
    }
    EXPECT_GT(hazard_rolls, 0);
    EXPECT_GT(sustained, 0);
    EXPECT_GT(extra_attacks_fights, 0);
    EXPECT_GT(use.used.count("Plasma gun - supercharge") + use.used.count("Plasma pistol - supercharge"), 0u);
    EXPECT_GT(use.used.count("Havoc heavy bolter") + use.used.count("Heavy bolter"), 0u);
}

namespace {

// M61: the roster fixture with the Hive Tyrant's real [TWIN-LINKED] bonesword, and the Tyrannofex's fleshborer hive
// ([HEAVY], [SUSTAINED HITS 1], [TWIN-LINKED]; the Tyrannofex arrives in M65) as a stand-in for the Screamer-killers'
// bio-plasmic scream (random A, refused until M62).
GameState rosters_with_twin_linked(float closer_in) {
    GameState gs = wh40k::test::load_rosters_fixture_closer(closer_in);
    const Datasheet tyrannofex = load_datasheet(wh40k::test::repo_root() / "data/units/tyranids/tyrannofex.json");
    const Weapon* hive = tyrannofex.find_weapon("Fleshborer hive");
    EXPECT_TRUE(hive != nullptr);
    for (Unit& u : gs.units) {
        for (Model& m : u.models) {
            for (Weapon& w : m.weapons) {
                if (w.name == "Bio-plasmic scream" && hive != nullptr) w = *hive;
            }
        }
    }
    return gs;
}

}  // namespace

TEST(D004_LegalActions, RandomPlayExercisesTwinLinkedReRolls) {
    // M61 (D-072): the D-004 properties with [TWIN-LINKED] weapons in play. Random play answers the re-roll decision
    // with every failed roll, none, or any other subset; Sustained Hits' extra wound rolls are re-rolled too.
    WeaponUse use;
    std::vector<GameEvent> events;
    int all_failed = 0;
    int none = 0;
    int other = 0;
    const ActionHook hook = [&](const GameState& gs, const GameAction& a) {
        record_weapons(use)(gs, a);
        const auto* r = std::get_if<action::RerollWoundRolls>(&a);
        if (r == nullptr) return;
        EXPECT_TRUE(gs.flow.attack && gs.flow.attack->wound_rerolls);
        std::vector<std::size_t> picked = r->indices;
        std::sort(picked.begin(), picked.end());
        if (picked.empty()) {
            ++none;
        } else if (picked == failed_wound_rolls(gs.flow.attack->wound_rerolls->rolls)) {
            ++all_failed;
        } else {
            ++other;
        }
    };
    for (std::uint64_t seed = 31; seed <= 34; ++seed) {
        GameState gs = rosters_with_twin_linked(seed % 2 == 0 ? 26.0f : 35.5f);
        gs.dice.seed = seed;
        start_game(gs);
        TestRng rng(seed);
        const PlayStats stats = play_and_check(gs, rng, 4000, hook, &events);
        EXPECT_EQ(gs.flow.stage, Stage::GameOver) << "seed " << seed << " after " << stats.actions << " actions";
        EXPECT_EQ(Json(gs).get<GameState>(), gs) << "seed " << seed;
    }
    int rerolled = 0;
    int sustained_rerolled = 0;
    int sustained = 0;  // the sustained hits of the batch whose dice were rolled last
    for (const GameEvent& e : events) {
        if (const auto* h = std::get_if<event::HitRollsMade>(&e)) sustained = h->rolls.sustained_hits;
        if (const auto* w = std::get_if<event::WoundRollsRerolled>(&e)) {
            ++rerolled;
            if (sustained > 0 && !w->rerolls.empty()) ++sustained_rerolled;
        }
    }
    EXPECT_GT(all_failed, 0);
    EXPECT_GT(none, 0);
    EXPECT_GT(other, 0);
    EXPECT_EQ(rerolled, all_failed + none + other);  // one event per answer, "Keep" included
    EXPECT_GT(sustained_rerolled, 0);
    EXPECT_GT(use.used.count("Monstrous bonesword and lash whip"), 0u);
    EXPECT_GT(use.used.count("Fleshborer hive"), 0u);
}

TEST(D026_UnimplementedAbilities, RosterWeaponsTheEngineCantResolveAreRefusedWithARuleCitedReason) {
    // Side A's first Shooting phase on the roster fixture: lascannons the engine refuses are in range of the east
    // Termagants (48") but never offered, and declaring them is a rule-cited refusal. (Until M62 the real Havoc
    // lascannons, D6+1 damage, were refused under D-002; D-069 rolls them, so a stand-in with an ability the engine
    // doesn't know, D-071, takes their place. M99, D-101: that was [DEVASTATING WOUNDS] until 24.10 was implemented.)
    GameState gs = wh40k::test::load_rosters_fixture();
    for (Model& m : gs.find_unit(UnitId{5})->models) {
        for (Weapon& w : m.weapons) {
            if (w.name == "Havoc lascannon") w.profiles[0].abilities.push_back(ability::Unknown{"Conversion"});
        }
    }
    wh40k::test::start_game_skipping_scouts(gs);  // M106 (D-108): the Genestealers' Scouts 8"
    for (std::uint32_t id = 1; id <= 5; ++id) {
        apply_action(gs, Side::A, action::StartMove{UnitId{id}, MoveType::RemainStationary, std::nullopt});
    }
    ASSERT_EQ(*gs.pending, (PendingDecision{Side::A, decision::Shoot{}}));
    const Unit& havocs = *gs.find_unit(UnitId{5});
    const UnitId east_gants{8};
    for (const ShotDeclaration& d : shot_options(gs, havocs, ShootingType::Normal)) {
        EXPECT_NE(find_model(havocs, d.model)->weapons.at(d.weapon_index).name, "Havoc lascannon");
    }
    const Model& gunner = havocs.models.at(1);
    ASSERT_EQ(gunner.weapons.at(0).name, "Havoc lascannon");
    ASSERT_TRUE(target_within_range(gunner, gunner.weapons[0].profiles[0], *gs.find_unit(east_gants)));
    const action::Shoot lascannon{havocs.id, ShootingType::Normal, {ShotDeclaration{gunner.id, 0, 0, east_gants}}};
    const ValidationResult r = validate_action(gs, Side::A, lascannon);
    ASSERT_FALSE(r.ok());
    EXPECT_TRUE(std::any_of(r.reasons.begin(), r.reasons.end(),
                            [](const std::string& s) { return s.rfind("D-071: ", 0) == 0; }))
        << r.reasons.front();
    for (const auto& reason : r.reasons) EXPECT_TRUE(is_rule_cited(reason)) << reason;

    // Melee: the Hive Tyrant's bonesword was refused for [TWIN-LINKED] until M61 (D-026); it is resolved since D-072.
    // A stand-in with an ability the engine doesn't know (D-071; [DEVASTATING WOUNDS] until M99) takes its place here. (Its scything talons are an
    // [EXTRA ATTACKS] weapon since M60, D-071: with the bonesword refused, the talons alone are the legal selection.)
    GameState close = load_scenario(wh40k::test::repo_root() / wh40k::test::kHavocsVsTyrantFixture,
                                    wh40k::test::repo_root());
    Unit& tyrant = close.units[1];
    ASSERT_TRUE(tyrant.models[0].weapons[0].profiles[0].has<ability::TwinLinked>());
    EXPECT_FALSE(unimplemented_ability_problem(tyrant.models[0].weapons[0].profiles[0]).has_value());  // M61
    tyrant.models[0].weapons[0].profiles[0].abilities.push_back(ability::Unknown{"Conversion"});
    const Model& target = close.units[0].models[2];
    tyrant.models[0].position = Position{target.position.x,
                                         target.position.y + base_radius(target.base) + base_radius(tyrant.models[0].base),
                                         0.0f};  // base contact
    const std::vector<MeleeDeclaration> bonesword{
        MeleeDeclaration{tyrant.models[0].id, 0, 0, {MeleeTarget{close.units[0].id, 6}}}};
    const auto problems = melee_problems(close, tyrant, bonesword);
    ASSERT_FALSE(problems.empty());
    EXPECT_EQ(problems.front().rfind("D-071: ", 0), 0u) << problems.front();
    for (const MeleeDeclaration& d : melee_options(close, tyrant)) EXPECT_NE(d.weapon_index, 0u);  // never offered
}

// ---- M72 / D-079 part 2: custom battles on army lists ----

namespace {

// Every Tyranid (side B) model moved `closer_in` inches south, as load_rosters_scenario_closer.
GameState closer(GameState gs, float closer_in) {
    for (auto& u : gs.units) {
        if (u.side != Side::B) continue;
        for (auto& m : u.models) m.position.y -= wh40k::test::in(closer_in);
    }
    return gs;
}

}  // namespace

TEST(D004_LegalActions, RandomPlayOnRandomLegalArmies) {
    // The D-004 properties on custom battles (auto-placed, D-079 part 2): the two showcase armies, which carry the
    // loadouts no shipped scenario plays (Havoc autocannon, reaper chaincannon and missile launcher, Terminator power
    // fists and paired accursed weapons, Legionary specials, a Hive Tyrant with two scything talons, Termagant
    // specials, six Tyrant Guard, both Tyrannofex cannons), with the full check; then random legal armies (seeded as
    // the arena's --random-armies) with plain random play. Tyranids moved 26", 20" or 35.5" closer (10", 16" or 0.5"
    // between the zones) so the games reach shooting and fighting. Every game ends and round-trips.
    WeaponUse use;
    const ActionHook hook = record_weapons(use);
    int on_points = 0;
    const auto check_end = [&](const GameState& gs, const std::string& what) {
        EXPECT_EQ(gs.flow.stage, Stage::GameOver) << what;
        EXPECT_EQ(Json(gs).get<GameState>(), gs) << what;
        if (gs.result && gs.result->points) ++on_points;
    };
    const std::vector<float> distances{26.0f, 20.0f, 35.5f};
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        GameState gs = closer(wh40k::test::custom_battle(wh40k::test::showcase_csm(), wh40k::test::showcase_tyranids(),
                                                         seed == 2 ? Side::B : Side::A),
                              distances[seed - 1]);
        gs.dice.seed = 720 + seed;
        start_game(gs);
        TestRng rng(720 + seed);
        const PlayStats stats = play_and_check(gs, rng, 6000, hook);
        EXPECT_GT(stats.template_fills, 0);
        check_end(gs, "showcase seed " + std::to_string(seed));
    }
    std::set<std::string> loadouts;
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        GameState gs = closer(wh40k::test::random_armies_battle(seed), distances[seed % 3]);
        for (const Unit& u : gs.units) {
            for (const Model& m : u.models) {
                for (const Weapon& w : m.weapons) loadouts.insert(w.name);
            }
        }
        gs.dice.seed = 730 + seed;
        start_game(gs);
        TestRng rng(730 + seed);
        for (int actions = 0; gs.pending && actions < 10000; ++actions) {
            const GameAction a = wh40k::test::random_action(gs, rng);
            hook(gs, a);
            apply_action(gs, decider(gs), a);
        }
        check_end(gs, "random armies seed " + std::to_string(seed));
    }
    const auto used = [&](const std::string& prefix) {
        return std::any_of(use.used.begin(), use.used.end(), [&](const std::string& p) { return p.rfind(prefix, 0) == 0; });
    };
    for (const char* w : {"Havoc autocannon", "Havoc reaper chaincannon", "Havoc missile launcher", "Havoc heavy bolter",
                          "Power fist", "Paired accursed weapons", "Reaper chaincannon", "Missile launcher",
                          "Monstrous scything talons", "Shardlauncher", "Spike rifle", "Termagant spinefist",
                          "Termagant devourer", "Rupture cannon", "Acid spray", "Bone cleaver, lash whip and rending claws",
                          "Crushing claws and rending claws"}) {
        EXPECT_TRUE(used(w)) << w;
    }
    EXPECT_GT(on_points, 0);
    std::printf("random legal armies: %zu weapon profiles used, %zu weapons in the random armies, %d games on points\n",
                use.used.size(), loadouts.size(), on_points);
}

// M74 (D-081, D-004): random play through a deployment by hand. DeployUnit templates are filled (the engine's proposal
// moved at random, ovals turned, or corrupted), proposals and CannotSetUp are listed only when legal, the other side can
// never act, and `pending` always equals the recomputed decision; then the battle goes on. The fixtures cover the stock
// and random armies, zones 1" apart (proposals pushed back by engagement) and zones too small for every unit (units not
// set up, a side wiped out at the start of battle round 1).
TEST(D004_LegalActions, RandomPlayWithHandDeployment) {
    const auto by_hand = [](const nlohmann::json& s) {
        return build_game_state(s, [](const std::string& unit_file) {
            return load_datasheet(wh40k::test::repo_root() / unit_file);
        });
    };
    const auto fixture = [](float width, float depth, float zone_a, float zone_b, int a_units, int b_units) {
        nlohmann::json intercessors{{"unit_file", "data/units/imperium_space_marines/intercessor_squad.json"},
                                    {"models",
                                     {{{"type", "Intercessor Sergeant"}, {"count", 1},
                                       {"weapons", {"Bolt Rifle", "Bolt pistol", "Knives and Fists"}}},
                                      {{"type", "Intercessor"}, {"count", 4},
                                       {"weapons", {"Bolt Rifle", "Bolt pistol", "Knives and Fists"}}}}}};
        nlohmann::json termagants{{"unit_file", "data/units/tyranids/termagants.json"},
                                  {"models", {{{"type", "Termagants"}, {"count", 10},
                                               {"weapons", {"Fleshborer", "Chitinous claws and teeth"}}}}}};
        nlohmann::json a = nlohmann::json::array();
        nlohmann::json b = nlohmann::json::array();
        for (int i = 0; i < a_units; ++i) a.push_back(i % 2 == 0 ? termagants : intercessors);
        for (int i = 0; i < b_units; ++i) b.push_back(i % 2 == 0 ? intercessors : termagants);
        return nlohmann::json{
            {"name", "M74 random play"},
            {"battlefield", {{"width_in", width}, {"depth_in", depth}}},
            {"battle_rounds", 5},
            {"first_turn", "A"},
            {"deployment", "alternating"},
            {"sides",
             {{"A", {{"name", "South"}, {"deployment_zone", {{"edge", "south"}, {"depth_in", zone_a}}}, {"units", a}}},
              {"B", {{"name", "North"}, {"deployment_zone", {{"edge", "north"}, {"depth_in", zone_b}}}, {"units", b}}}}}};
    };
    std::vector<GameState> battles;
    battles.push_back(wh40k::test::custom_battle(wh40k::test::stock_army(wh40k::test::csm()),
                                                 wh40k::test::stock_army(wh40k::test::tyranids()), Side::A,
                                                 DeploymentMode::Hand));
    battles.push_back(wh40k::test::custom_battle(wh40k::test::showcase_csm(), wh40k::test::showcase_tyranids(), Side::B,
                                                 DeploymentMode::Hand));
    for (std::uint64_t seed = 1; seed <= 4; ++seed) {
        battles.push_back(wh40k::test::random_armies_battle(seed, DeploymentMode::Hand, seed % 2 == 0 ? Side::A : Side::B));
    }
    battles.push_back(by_hand(fixture(24.0f, 25.0f, 12.0f, 12.0f, 2, 2)));  // zones 1" apart
    battles.push_back(by_hand(fixture(12.0f, 24.0f, 2.5f, 3.0f, 3, 1)));    // a zone too small for its third unit
    battles.push_back(by_hand(fixture(12.0f, 6.0f, 2.0f, 4.0f, 1, 1)));     // touching zones: side A can't set up
    int deploy_fills = 0;
    int set_up_by_hand = 0;
    int not_set_up = 0;
    int deployments_done = 0;
    for (std::size_t i = 0; i < battles.size(); ++i) {
        GameState gs = battles[i];
        gs.dice.seed = 100 + i;
        start_game(gs);
        ASSERT_EQ(gs.flow.stage, Stage::Deploy) << "battle " << i;
        TestRng rng(7 + i);
        const ActionHook count = [&](const GameState& state, const GameAction& a) {
            if (const auto* d = std::get_if<action::DeployUnit>(&a)) {
                const std::optional<action::DeployUnit> p = propose_set_up(state, d->unit);
                if (!p || *p != *d) ++set_up_by_hand;
            }
            if (std::holds_alternative<action::CannotSetUp>(a)) ++not_set_up;
        };
        const PlayStats stats = play_and_check(gs, rng, 120, count);
        deploy_fills += stats.template_fills;
        EXPECT_NE(gs.flow.stage, Stage::Deploy) << "battle " << i << " is still deploying";
        if (gs.flow.stage != Stage::Deploy) ++deployments_done;
    }
    EXPECT_EQ(deployments_done, static_cast<int>(battles.size()));
    EXPECT_GT(deploy_fills, 100);
    EXPECT_GT(set_up_by_hand, 10);  // random template fills applied
    EXPECT_GT(not_set_up, 1);       // the small zones' units
}
