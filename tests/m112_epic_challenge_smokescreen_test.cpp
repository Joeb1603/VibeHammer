// M112 (D-114): the last core stratagems. 15.03 Epic Challenge, in a window just after a friendly CHARACTER unit is
// selected to fight (a CHARACTER model selected with it: its melee weapons have [PRECISION], 24.28, until the end of the
// phase), and 15.10 Smokescreen, in a window at the start of the opponent's Shooting phase (the benefit of cover, 13.08,
// against attacks at the SMOKE unit or at a unit not fully visible because of its models). Format-7 replays (older files
// decline both windows). No datasheet in data/units/ has the SMOKE keyword, so the fixture
// (tests/data/scenarios/m112_stratagems_44x30.json) uses a test-only stand-in (tests/data/units/m112_stand_in_smoke.json):
// Side A's Legionaries led by a Chaos Lord (unit 1) and the stand-in SMOKE vehicle (unit 2); Side B's Tyrant Guard led by
// a Hive Tyrant (unit 3) and Termagants (unit 4).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/stratagem_targets.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/queries.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::at;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::is_rule_cited;
using wh40k::test::neutral_action;
using wh40k::test::rejection;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

constexpr const char* kFixture = "tests/data/scenarios/m112_stratagems_44x30.json";
constexpr UnitId kLegion{1};   // Legionaries led by a Chaos Lord (Side A)
constexpr UnitId kSmoke{2};    // the stand-in SMOKE vehicle (Side A)
constexpr UnitId kGuard{3};    // Tyrant Guard led by a Hive Tyrant (Side B)
constexpr UnitId kGants{4};    // Termagants (Side B)

GameState fixture() { return load_scenario(repo_root() / kFixture, repo_root()); }

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

ModelId character_of(const GameState& gs, UnitId unit) {
    const Unit& u = *gs.find_unit(unit);
    for (const Model& m : u.models) {
        if (is_character(u, m)) return m.id;
    }
    ADD_FAILURE() << "no CHARACTER model in unit " << unit.v;
    return ModelId{};
}

ModelId first_non_character(const GameState& gs, UnitId unit) {
    const Unit& u = *gs.find_unit(unit);
    for (const Model& m : u.models) {
        if (!is_character(u, m)) return m.id;
    }
    return ModelId{};
}

void shift(GameState& gs, UnitId unit, float dx_mm, float dy_mm) {
    for (Model& m : gs.find_unit(unit)->models) {
        m.position.x += dx_mm;
        m.position.y += dy_mm;
    }
}

PendingDecision window(Side side, WindowTiming timing, std::optional<UnitId> unit = std::nullopt) {
    return PendingDecision{side, decision::UseStratagems{timing, unit}};
}

action::UseStratagem epic(UnitId unit, ModelId model) {
    return action::UseStratagem{Stratagem::EpicChallenge, unit, std::nullopt, std::nullopt, model};
}
action::UseStratagem smokescreen(UnitId unit) { return action::UseStratagem{Stratagem::Smokescreen, unit, std::nullopt}; }

std::vector<GameEvent> paced(GameState& gs, const GameAction& a, DiceSource& dice) {
    return apply_action_paced(gs, gs.pending->side, a, dice);
}
std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    return paced(gs, a, none);
}

// Paced neutral answers (rolls from `dice`, every window declined) until `done(gs)`.
template <typename Done>
void play_paced_until(GameState& gs, DiceSource& dice, Done done, int guard = 1000) {
    for (int i = 0; i < guard && gs.pending && !done(gs); ++i) {
        const GameAction a = window_pending(gs) ? GameAction{action::DeclineStratagems{}} : neutral_action(gs);
        apply_action_paced(gs, decider(gs), a, dice);
    }
    ASSERT_TRUE(done(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

// The two attached units moved together until their closest bases are within 1" (engaged, 03.04), the Tyrant Guard
// straight south, and each leader swapped with its bodyguard's model closest to the enemy (so it fights).
void bring_together(GameState& gs) {
    for (int i = 0; i < 1000; ++i) {
        const std::optional<float> d = unit_distance(*gs.find_unit(kLegion), *gs.find_unit(kGuard));
        if (d && *d <= in(1.0f)) break;
        shift(gs, kGuard, 0.0f, -1.0f);
    }
    for (const auto& [unit, enemy] : {std::pair{kLegion, kGuard}, std::pair{kGuard, kLegion}}) {
        Unit& u = *gs.find_unit(unit);
        const Unit& e = *gs.find_unit(enemy);
        Model* leader = nullptr;
        Model* front = nullptr;
        float best = 1e9f;
        for (Model& m : u.models) {
            if (is_character(u, m)) {
                leader = &m;
                continue;
            }
            const std::optional<float> d = model_distance_to_unit(pose_of(m), e);
            if (d && *d < best) {
                best = *d;
                front = &m;
            }
        }
        if (leader != nullptr && front != nullptr) std::swap(leader->position, front->position);
    }
}

// The fixture started paced, at Side A's Move Units step, with the attached units brought together.
GameState engaged() {
    GameState gs = fixture();
    start_game_paced(gs);
    bring_together(gs);
    gs.pending = compute_decision(gs);
    return gs;
}

// engaged(), played to the Fight step of Side A's turn (every window declined, no pile-in), with these CP.
GameState fight_step(int cp_a = 1, int cp_b = 1) {
    GameState gs = engaged();
    ScriptedDice dice(std::vector<int>(400, 4));
    play_paced_until(gs, dice, [](const GameState& g) {
        return g.flow.stage == Stage::Fight && g.pending && std::holds_alternative<decision::SelectUnitToFight>(g.pending->kind);
    });
    gs.command_points = {cp_a, cp_b};
    return gs;
}

// The fixture played to the start of Side B's Shooting phase: the window, if any (every earlier window declined).
GameState start_of_b_shooting(int cp_a = 1, std::optional<int> keep_b = std::nullopt) {
    GameState gs = fixture();
    start_game_paced(gs);
    ScriptedDice dice(std::vector<int>(2000, 4));
    play_paced_until(gs, dice, [](const GameState& g) {
        return g.flow.battle_round == 1 && g.flow.turn_in_round == 1 && g.flow.stage == Stage::MoveUnits;
    });
    gs.command_points[0] = cp_a;
    if (keep_b) gs.command_points[1] = *keep_b;
    // Side B's units remain stationary; the end of its Movement phase passes (Side A's windows declined).
    play_paced_until(gs, dice, [](const GameState& g) {
        return g.flow.stage == Stage::StartOfShootingPhase || g.flow.stage == Stage::Shoot;
    });
    return gs;
}

}  // namespace

// ==== The fixture ====

TEST(D114_Fixture, TheUnitsAreAsTheTestsName) {
    const GameState gs = fixture();
    ASSERT_EQ(gs.units.size(), 4u);
    EXPECT_EQ(gs.units[0].id, kLegion);
    EXPECT_EQ(gs.units[1].id, kSmoke);
    EXPECT_EQ(gs.units[2].id, kGuard);
    EXPECT_EQ(gs.units[3].id, kGants);
    EXPECT_FALSE(gs.find_unit(kLegion)->attached.empty());
    EXPECT_TRUE(is_smoke_unit(*gs.find_unit(kSmoke)));
    EXPECT_FALSE(is_smoke_unit(*gs.find_unit(kLegion)));
    // 02.05.01: a CHARACTER unit is one with a CHARACTER model (the leader's).
    EXPECT_EQ(epic_challenge_models(*gs.find_unit(kLegion)), std::vector<ModelId>{character_of(gs, kLegion)});
    EXPECT_TRUE(epic_challenge_models(*gs.find_unit(kGants)).empty());
}

// ==== 15.03 Epic Challenge ====

TEST(R15_03_EpicChallenge, TheWindowOpensJustAfterAFriendlyCharacterUnitIsSelectedToFight) {
    GameState gs = fight_step();
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::SelectUnitToFight{}}));
    const ModelId lord = character_of(gs, kLegion);
    paced(gs, action::SelectToFight{kLegion, FightType::Normal});
    ASSERT_EQ(gs.pending, window(Side::A, WindowTiming::AfterSelectedToFight, kLegion));
    EXPECT_EQ(decision_rule(gs, *gs.pending), "15.03");
    EXPECT_EQ(legal_actions(gs, Side::A), (std::vector<GameAction>{action::DeclineStratagems{}, epic(kLegion, lord)}));
    const WindowInfo info = window_info(gs).value();
    EXPECT_EQ(info.timing, WindowTiming::AfterSelectedToFight);
    EXPECT_EQ(info.unit, kLegion);
    EXPECT_EQ(info.roll, std::nullopt);
    ASSERT_EQ(info.options.size(), 1u);
    EXPECT_EQ(info.options[0].name, "Epic Challenge");
    EXPECT_EQ(info.options[0].rule, "15.03");
    EXPECT_EQ(info.options[0].cost, 1);
    EXPECT_EQ(info.options[0].targets, std::vector<UnitId>{kLegion});
    EXPECT_EQ(info.options[0].models, std::vector<ModelId>{lord});
    // Declined: the fight goes on as before (its melee attacks are declared next).
    paced(gs, action::DeclineStratagems{});
    EXPECT_EQ(gs.pending, (PendingDecision{Side::A, decision::DeclareMeleeAttacks{kLegion}}));
    EXPECT_FALSE(gs.find_unit(kLegion)->phase_flags.epic_challenge.has_value());
}

TEST(R15_03_EpicChallenge, UsedTheModelsMeleeWeaponsHavePrecisionAndItsAttacksCanPickTheCharacterOut) {
    GameState gs = fight_step();
    const ModelId lord = character_of(gs, kLegion);
    const ModelId tyrant = character_of(gs, kGuard);
    paced(gs, action::SelectToFight{kLegion, FightType::Normal});
    const std::vector<GameEvent> events = paced(gs, epic(kLegion, lord));
    ASSERT_EQ(events_of<event::StratagemUsed>(events).size(), 1u);
    const event::StratagemUsed used = events_of<event::StratagemUsed>(events).front();
    EXPECT_EQ(used.stratagem, Stratagem::EpicChallenge);
    EXPECT_EQ(used.unit, kLegion);
    EXPECT_EQ(used.cost, 1);
    EXPECT_EQ(used.cp_left, 0);
    EXPECT_EQ(events_of<event::EpicChallengeAccepted>(events),
              (std::vector<event::EpicChallengeAccepted>{{kLegion, lord}}));
    EXPECT_EQ(event_rule(GameEvent{event::EpicChallengeAccepted{kLegion, lord}}), "15.03");
    EXPECT_EQ(gs.find_unit(kLegion)->phase_flags.epic_challenge, lord);
    EXPECT_EQ(gs.command_points[0], 0);
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::DeclareMeleeAttacks{kLegion}}));
    // Every model's first melee option at the Tyrant Guard: only the Chaos Lord's selections have [PRECISION].
    const action::Fight fight = wh40k::test::first_melee_options(gs, kLegion);
    for (const WeaponSelection& s : make_melee_selections(gs, fight.declarations)) {
        EXPECT_EQ(s.precision, s.attacker == lord) << "model " << s.attacker.v;
    }
    paced(gs, fight);
    // Its batch is its own (D-006: [PRECISION] is part of the profile); at the start of its Allocation Order step the
    // attacker selects a visible CHARACTER's group (24.28).
    ScriptedDice sixes(std::vector<int>(400, 6));
    bool asked = false;
    for (int guard = 0; guard < 200 && gs.flow.fight && !asked; ++guard) {
        if (std::holds_alternative<decision::SelectPrecisionGroup>(gs.pending->kind)) {
            asked = true;
            EXPECT_EQ(gs.pending->side, Side::A);
            const AttackFlow& f = *gs.flow.attack;
            const AttackBatch& batch = f.batches.at(f.current.value().batch);
            ASSERT_FALSE(batch.selections.empty());
            EXPECT_EQ(f.selections.at(batch.selections.front()).attacker, lord);
            const std::vector<GameAction> legal = legal_actions(gs, Side::A);
            EXPECT_NE(std::find(legal.begin(), legal.end(), GameAction{action::SelectPrecisionGroup{tyrant}}), legal.end());
            break;
        }
        if (roll_pending(gs)) {
            const auto& d = std::get<decision::RollDice>(gs.pending->kind);
            paced(gs, action::RollDice{d.roll, d.unit}, sixes);
        } else if (window_pending(gs)) {
            paced(gs, action::DeclineStratagems{});
        } else {
            paced(gs, neutral_action(gs), sixes);
        }
    }
    EXPECT_TRUE(asked);
}

TEST(R15_03_EpicChallenge, ItLastsUntilTheEndOfThePhase) {
    GameState gs = fight_step();
    const ModelId lord = character_of(gs, kLegion);
    paced(gs, action::SelectToFight{kLegion, FightType::Normal});
    paced(gs, epic(kLegion, lord));
    // Still set when Side B selects its next unit to fight (every attack misses), gone once the phase has ended.
    ScriptedDice dice(std::vector<int>(2000, 1));
    play_paced_until(gs, dice, [](const GameState& g) {
        return g.pending && g.pending->side == Side::B && std::holds_alternative<decision::SelectUnitToFight>(g.pending->kind);
    });
    EXPECT_EQ(gs.find_unit(kLegion)->phase_flags.epic_challenge, lord);
    play_paced_until(gs, dice, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Fight; });
    EXPECT_FALSE(gs.find_unit(kLegion)->phase_flags.epic_challenge.has_value());
}

TEST(R15_03_EpicChallenge, TheRefusals) {
    GameState gs = fight_step(2, 1);
    const ModelId lord = character_of(gs, kLegion);
    // Outside the window: its WHEN.
    {
        const auto reasons = rejection(gs, Side::A, epic(kLegion, lord));
        ASSERT_FALSE(reasons.empty());
        EXPECT_TRUE(has(reasons.front(), "is not possible now")) << reasons.front();
        // Its WHEN, as a window's refusal would read were one opened now (D-100's forecast).
        EXPECT_TRUE(has(forecast_stratagem_problem(gs, Side::A, Stratagem::EpicChallenge, WindowTiming::EndOfPhase,
                                                   std::nullopt, kLegion, std::nullopt)
                            .value(),
                        "15.03: Epic Challenge is used in the Fight phase, just after a friendly CHARACTER unit is "
                        "selected to fight"));
    }
    paced(gs, action::SelectToFight{kLegion, FightType::Normal});
    ASSERT_TRUE(window_pending(gs));
    // No model; a model that is not a CHARACTER; another unit as the target; a model with another stratagem.
    EXPECT_TRUE(has(rejection(gs, Side::A, action::UseStratagem{Stratagem::EpicChallenge, kLegion, std::nullopt}).front(),
                    "15.03: select the CHARACTER model"));
    EXPECT_TRUE(has(rejection(gs, Side::A, epic(kLegion, first_non_character(gs, kLegion))).front(),
                    "is not a CHARACTER model of unit 1"));
    EXPECT_TRUE(has(rejection(gs, Side::A, epic(kSmoke, lord)).front(),
                    "15.03: Epic Challenge targets the unit that has just been selected to fight"));
    EXPECT_TRUE(has(rejection(gs, Side::A, action::UseStratagem{Stratagem::FireOverwatch, kLegion, std::nullopt,
                                                                std::nullopt, lord})
                        .front(),
                    "selects no model"));
    // The other side can't use it on its unit's selection (a friendly CHARACTER unit), nor out of turn.
    EXPECT_FALSE(validate_action(gs, Side::B, epic(kLegion, lord)).ok());
    // 01.07: a battle-shocked unit can't be targeted.
    {
        GameState shocked = gs;
        shocked.find_unit(kLegion)->battle_shocked = true;
        EXPECT_TRUE(has(rejection(shocked, Side::A, epic(kLegion, lord)).front(), "01.07"));
    }
    // 15.01: CP.
    {
        GameState poor = gs;
        poor.command_points[0] = 0;
        EXPECT_TRUE(has(rejection(poor, Side::A, epic(kLegion, lord)).front(), "15.01: Side A has 0 CP"));
    }
}

TEST(R15_03_EpicChallenge, NoWindowWithoutCpOrAnEnemyCharacterWithin5Inches) {
    {
        SCOPED_TRACE("0 CP");
        GameState gs = fight_step(0, 0);
        paced(gs, action::SelectToFight{kLegion, FightType::Normal});
        EXPECT_FALSE(window_pending(gs));
        EXPECT_EQ(gs.pending, (PendingDecision{Side::A, decision::DeclareMeleeAttacks{kLegion}}));
    }
    {
        SCOPED_TRACE("the only enemy CHARACTER more than 5\" away");
        GameState far = fight_step(1, 1);
        for (Model& m : far.find_unit(kGuard)->models) m.position.y += in(20.0f);
        EXPECT_TRUE(has(epic_challenge_problem(far, *far.find_unit(kLegion)).value(), "no enemy unit with a CHARACTER"));
    }
    {
        SCOPED_TRACE("not a CHARACTER unit");
        const GameState gs = fight_step();
        EXPECT_TRUE(has(epic_challenge_problem(gs, *gs.find_unit(kGants)).value(),
                        "15.03: Epic Challenge targets a CHARACTER unit (unit 4 is not)"));
    }
}

TEST(R15_03_EpicChallenge, TheOpponentsCharacterUnitInTheSameFightPhase) {
    // Side B's attached unit is a CHARACTER unit too; once Side A's unit has fought, Side B selects it and is asked.
    GameState gs = fight_step(1, 1);
    paced(gs, action::SelectToFight{kLegion, FightType::Normal});
    paced(gs, action::DeclineStratagems{});
    ScriptedDice misses(std::vector<int>(400, 1));
    play_paced_until(gs, misses, [](const GameState& g) {
        return g.pending && g.pending->side == Side::B && std::holds_alternative<decision::SelectUnitToFight>(g.pending->kind);
    });
    paced(gs, action::SelectToFight{kGuard, FightType::Normal});
    ASSERT_EQ(gs.pending, window(Side::B, WindowTiming::AfterSelectedToFight, kGuard));
    const ModelId tyrant = character_of(gs, kGuard);
    EXPECT_EQ(legal_actions(gs, Side::B), (std::vector<GameAction>{action::DeclineStratagems{}, epic(kGuard, tyrant)}));
    paced(gs, epic(kGuard, tyrant));
    EXPECT_EQ(gs.find_unit(kGuard)->phase_flags.epic_challenge, tyrant);
}

// ==== 15.10 Smokescreen ====

TEST(R15_10_Smokescreen, TheWindowOpensAtTheStartOfTheOpponentsShootingPhase) {
    GameState gs = start_of_b_shooting(1);
    ASSERT_EQ(gs.pending, window(Side::A, WindowTiming::StartOfPhase));
    EXPECT_EQ(gs.flow.stage, Stage::StartOfShootingPhase);
    EXPECT_EQ(decision_rule(gs, *gs.pending), "15.10");
    EXPECT_EQ(legal_actions(gs, Side::A), (std::vector<GameAction>{action::DeclineStratagems{}, smokescreen(kSmoke)}));
    const WindowInfo info = window_info(gs).value();
    ASSERT_EQ(info.options.size(), 1u);
    EXPECT_EQ(info.options[0].name, "Smokescreen");
    EXPECT_EQ(info.options[0].cost, 1);
    EXPECT_EQ(info.options[0].targets, std::vector<UnitId>{kSmoke});
    EXPECT_TRUE(info.options[0].models.empty());
    // Declined: Side B's Shoot step follows, nothing changed.
    paced(gs, action::DeclineStratagems{});
    EXPECT_EQ(gs.pending, (PendingDecision{Side::B, decision::Shoot{}}));
    EXPECT_FALSE(gs.find_unit(kSmoke)->phase_flags.smokescreen);
}

TEST(R15_10_Smokescreen, NoWindowWithoutCpOrInYourOwnShootingPhase) {
    {
        SCOPED_TRACE("0 CP");
        GameState gs = start_of_b_shooting(0);
        EXPECT_EQ(gs.pending, (PendingDecision{Side::B, decision::Shoot{}}));
    }
    {
        SCOPED_TRACE("Side A's own Shooting phase");
        GameState gs = fixture();
        start_game_paced(gs);
        gs.command_points = {3, 3};
        ScriptedDice dice(std::vector<int>(400, 4));
        play_paced_until(gs, dice, [](const GameState& g) { return g.flow.stage == Stage::Shoot; });
        EXPECT_EQ(gs.pending, (PendingDecision{Side::A, decision::Shoot{}}));
    }
    {
        SCOPED_TRACE("no SMOKE unit");
        const GameState gs = fixture();
        EXPECT_TRUE(has(smokescreen_problem(gs, *gs.find_unit(kLegion)).value(),
                        "15.10: Smokescreen targets a SMOKE unit (unit 1 is not)"));
    }
}

TEST(R15_10_Smokescreen, UsedTheSmokeUnitHasTheBenefitOfCoverAgainstEveryAttackUntilTheEndOfThePhase) {
    GameState gs = start_of_b_shooting(1);
    const std::vector<GameEvent> events = paced(gs, smokescreen(kSmoke));
    EXPECT_EQ(events_of<event::SmokescreenDeployed>(events), (std::vector<event::SmokescreenDeployed>{{kSmoke}}));
    EXPECT_EQ(event_rule(GameEvent{event::SmokescreenDeployed{kSmoke}}), "15.10");
    EXPECT_TRUE(gs.find_unit(kSmoke)->phase_flags.smokescreen);
    EXPECT_EQ(gs.command_points[0], 0);
    ASSERT_EQ(gs.pending, (PendingDecision{Side::B, decision::Shoot{}}));
    // Every Termagant's fleshborer at the SMOKE vehicle (14" away, no terrain): each has the benefit of cover.
    const Unit& gants = *gs.find_unit(kGants);
    std::vector<ShotDeclaration> shots;
    for (const Model& m : gants.models) shots.push_back(ShotDeclaration{m.id, 0, 0, kSmoke});
    const std::vector<WeaponSelection> with = make_weapon_selections(gs, gants, ShootingType::Normal, shots);
    ASSERT_FALSE(with.empty());
    for (const WeaponSelection& s : with) EXPECT_TRUE(s.benefit_of_cover);
    // 24.18: not against an [IGNORES COVER] weapon.
    {
        GameState ignores = gs;
        for (Model& m : ignores.find_unit(kGants)->models) {
            m.weapons[0].profiles[0].abilities.push_back(ability::IgnoresCover{});
        }
        for (const WeaponSelection& s :
             make_weapon_selections(ignores, *ignores.find_unit(kGants), ShootingType::Normal, shots)) {
            EXPECT_FALSE(s.benefit_of_cover);
        }
    }
    // Without the stratagem, no cover.
    {
        GameState plain = gs;
        plain.find_unit(kSmoke)->phase_flags.smokescreen = false;
        for (const WeaponSelection& s : make_weapon_selections(plain, *plain.find_unit(kGants), ShootingType::Normal, shots)) {
            EXPECT_FALSE(s.benefit_of_cover);
        }
    }
    // The phase ends: the effect with it.
    ScriptedDice dice(std::vector<int>(400, 4));
    play_paced_until(gs, dice, [](const GameState& g) { return g.flow.stage == Stage::StartOfChargePhase || g.flow.stage == Stage::Charge; });
    EXPECT_FALSE(gs.find_unit(kSmoke)->phase_flags.smokescreen);
}

TEST(R15_10_Smokescreen, AUnitNotFullyVisibleBecauseOfTheSmokeUnitsModelsHasCover) {
    GameState gs = start_of_b_shooting(1);
    paced(gs, smokescreen(kSmoke));
    // The Legionaries in a row along y = 4" (x = 27.5" to 40.5"), the SMOKE vehicle at (32", 8"), between them and a
    // Termagant at (32", 20"); another Termagant far to the west, at (5", 5").
    Unit& legion = *gs.find_unit(kLegion);
    for (std::size_t i = 0; i < legion.models.size(); ++i) {
        legion.models[i].position = at(27.5f + 1.3f * static_cast<float>(i), 4.0f);
    }
    gs.find_unit(kSmoke)->models.front().position = at(32.0f, 8.0f);
    Unit& gants = *gs.find_unit(kGants);
    gants.models[0].position = at(32.0f, 20.0f);
    gants.models[1].position = at(5.0f, 5.0f);
    // One model of the Legionaries not fully visible because of the vehicle: the whole unit has cover (06.01 Unit Fully
    // Visible: every model).
    EXPECT_TRUE(smokescreen_cover(gs, gants.models[0], legion));
    // From the west every Legionary is fully visible past the vehicle: no cover.
    EXPECT_FALSE(smokescreen_cover(gs, gants.models[1], legion));
    // A unit of the other side is never screened by it.
    EXPECT_FALSE(smokescreen_cover(gs, legion.models[0], gants));
    // And the selections record it per attacking model.
    const std::vector<ShotDeclaration> shots{ShotDeclaration{gants.models[0].id, 0, 0, kLegion},
                                             ShotDeclaration{gants.models[1].id, 0, 0, kLegion}};
    const std::vector<WeaponSelection> sels = make_weapon_selections(gs, gants, ShootingType::Normal, shots);
    ASSERT_EQ(sels.size(), 2u);
    EXPECT_TRUE(sels[0].benefit_of_cover);
    EXPECT_FALSE(sels[1].benefit_of_cover);
}

TEST(R15_10_Smokescreen, TheRefusals) {
    GameState gs = start_of_b_shooting(1);
    ASSERT_TRUE(window_pending(gs));
    EXPECT_TRUE(has(rejection(gs, Side::A, smokescreen(kLegion)).front(), "15.10: Smokescreen targets a SMOKE unit"));
    EXPECT_TRUE(has(rejection(gs, Side::A, action::UseStratagem{Stratagem::Smokescreen, kSmoke, std::nullopt,
                                                                std::nullopt, ModelId{1}})
                        .front(),
                    "selects no model"));
    GameState shocked = gs;
    shocked.find_unit(kSmoke)->battle_shocked = true;
    EXPECT_TRUE(has(rejection(shocked, Side::A, smokescreen(kSmoke)).front(), "01.07"));
    // Once the window has closed: its WHEN.
    paced(gs, action::DeclineStratagems{});
    EXPECT_FALSE(rejection(gs, Side::A, smokescreen(kSmoke)).empty());  // it is Side B's Shoot decision
    EXPECT_TRUE(has(forecast_stratagem_problem(gs, Side::A, Stratagem::Smokescreen, WindowTiming::StartOfPhase,
                                               std::nullopt, kSmoke, std::nullopt)
                        .value(),
                    "15.10: Smokescreen is used at the start of your opponent's Shooting phase"));
}

// ==== Serialization ====

TEST(D114_Serialization, EachNewFieldRoundTripsAndIsOmittedOtherwise) {
    for (const Stratagem s : {Stratagem::EpicChallenge, Stratagem::Smokescreen}) {
        EXPECT_EQ(stratagem_from_key(stratagem_key(s)), s);
        EXPECT_EQ(Json(s).get<Stratagem>(), s);
    }
    EXPECT_EQ(stratagem_rule(Stratagem::EpicChallenge), "15.03");
    EXPECT_EQ(stratagem_rule(Stratagem::Smokescreen), "15.10");
    EXPECT_TRUE(selects_model(Stratagem::EpicChallenge));
    EXPECT_FALSE(selects_model(Stratagem::Smokescreen));
    for (const WindowTiming t : {WindowTiming::AfterSelectedToFight, WindowTiming::StartOfPhase}) {
        EXPECT_EQ(window_timing_from_name(window_timing_name(t)), t);
    }
    // The action's model.
    const GameAction a = epic(UnitId{1}, ModelId{12});
    EXPECT_EQ(Json(a).at("model"), 12);
    EXPECT_EQ(Json(a).get<GameAction>(), a);
    EXPECT_FALSE(Json(GameAction{smokescreen(UnitId{2})}).contains("model"));
    // The phase flags.
    UnitPhaseFlags flags;
    EXPECT_FALSE(Json(flags).contains("epic_challenge"));
    EXPECT_FALSE(Json(flags).contains("smokescreen"));
    flags.epic_challenge = ModelId{7};
    flags.smokescreen = true;
    EXPECT_EQ(Json(flags).get<UnitPhaseFlags>(), flags);
    // The selection's [PRECISION].
    WeaponSelection sel;
    EXPECT_FALSE(Json(sel).contains("precision"));
    sel.precision = true;
    EXPECT_EQ(Json(sel).get<WeaponSelection>(), sel);
    // The events.
    for (const GameEvent& e : {GameEvent{event::EpicChallengeAccepted{UnitId{1}, ModelId{3}}},
                               GameEvent{event::SmokescreenDeployed{UnitId{2}}}}) {
        EXPECT_EQ(Json(e).get<GameEvent>(), e);
    }
    // A whole state in the middle of each effect.
    GameState gs = fight_step();
    paced(gs, action::SelectToFight{kLegion, FightType::Normal});
    EXPECT_EQ(Json(gs).get<GameState>(), gs);  // the window open
    paced(gs, epic(kLegion, character_of(gs, kLegion)));
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

// ==== Saves and replays: format 7 ====

namespace {

// A Match from the engaged fixture with these answers: the windows of 15.03 and 15.10 used when offered, every other
// window declined, rolls made, and neutral answers otherwise, up to Side B's Shoot step in battle round 1.
Match m112_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    for (int guard = 0; guard < 3000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending) break;
        if (gs.flow.turn_in_round == 1 && std::holds_alternative<decision::Shoot>(gs.pending->kind)) break;
        GameAction a = neutral_action(gs);
        if (window_pending(gs)) {
            a = action::DeclineStratagems{};
            for (const GameAction& x : legal_actions(gs, gs.pending->side)) {
                if (const auto* u = std::get_if<action::UseStratagem>(&x);
                    u != nullptr && (u->stratagem == Stratagem::EpicChallenge || u->stratagem == Stratagem::Smokescreen)) {
                    a = x;
                    break;
                }
            }
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        }
        const ValidationResult v = match.submit(gs.pending->side, a);
        if (!v.ok()) {
            ADD_FAILURE() << v.reasons.front();
            break;
        }
    }
    return match;
}

GameState m112_initial() {
    GameState gs = fixture();
    gs.dice.seed = 112;
    gs.command_points = {3, 2};
    bring_together(gs);  // the two attached units engaged (as engaged()), before the start
    return gs;
}

std::filesystem::path m112_path() { return repo_root() / "tests/replays/m112_epic_challenge_smokescreen.json"; }

}  // namespace

TEST(D114_Replay, AFormat6FileDeclinesTheNewWindowsAndPlaysTheSameGame) {
    // A game whose new windows are all declined, recorded as format 7, then with those declines taken out (what an M111
    // binary wrote): as format 6 it converts back to the same steps and plays to the same state.
    Match match(m112_initial(), RollMode::Paced);
    std::vector<ReplayStep> format6;
    std::size_t declined = 0;
    for (int guard = 0; guard < 3000; ++guard) {
        const GameState& gs = match.state();
        if (!gs.pending || (gs.flow.turn_in_round == 1 && std::holds_alternative<decision::Shoot>(gs.pending->kind))) break;
        GameAction a = neutral_action(gs);
        bool new_window = false;
        if (const auto* w = std::get_if<decision::UseStratagems>(&gs.pending->kind)) {
            a = action::DeclineStratagems{};
            new_window = w->timing == WindowTiming::AfterSelectedToFight || w->timing == WindowTiming::StartOfPhase;
        } else if (const auto* d = std::get_if<decision::RollDice>(&gs.pending->kind)) {
            a = action::RollDice{d->roll, d->unit};
        }
        const Side side = gs.pending->side;
        ASSERT_TRUE(match.submit(side, a).ok());
        if (new_window) {
            ++declined;
        } else {
            format6.push_back(ReplayStep{side, a});
        }
    }
    EXPECT_GE(declined, 3u);  // both CHARACTER units' selections and Side B's Shooting phase
    Replay old;
    old.format = kReplayFormatPreBattle;
    old.initial.state = m112_initial();
    old.steps = format6;
    const ReplayResult r = run_replay(old, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(r.final_state, match.state());
    const Replay converted = with_roll_steps(old, repo_root());
    EXPECT_EQ(converted.format, kReplayFormatCurrent);  // 7 in M112; 8 since M126 (D-128)
    EXPECT_EQ(converted.steps, match.steps());
    // And format 7 reads and writes (8 written since M126, D-128).
    EXPECT_EQ(kReplayFormatLastCoreStratagems, 7);
    EXPECT_EQ(Json(match.to_replay("x")).get<Replay>().format, kReplayFormatCurrent);
}

TEST(D114_Replay, TheM112ReplayUsesBothStratagemsAsSteps) {
    const Replay saved = load_replay(m112_path());
    EXPECT_EQ(saved.format, kReplayFormatLastCoreStratagems);
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_EQ(events_of<event::EpicChallengeAccepted>(r.events).size(), 2u);
    EXPECT_EQ(events_of<event::SmokescreenDeployed>(r.events).size(), 1u);
    // It is what the answers above play now.
    const Match match = m112_match(m112_initial());
    EXPECT_EQ(match.steps(), saved.steps);
}

// Writes tests/replays/m112_epic_challenge_smokescreen.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D114_Replay.DISABLED_RegenerateM112Replay
TEST(D114_Replay, DISABLED_RegenerateM112Replay) {
    const Match match = m112_match(m112_initial());
    const Replay replay = match.to_replay(
        "M112 (D-114): the fixture m112_stratagems_44x30.json with the two attached units moved into engagement, Side A "
        "3 CP and Side B 2 CP, seed 112. In Side A's Fight phase each CHARACTER unit, once selected to fight, uses 15.03 "
        "Epic Challenge on its CHARACTER model; at the start of Side B's Shooting phase Side A uses 15.10 Smokescreen on "
        "its stand-in SMOKE vehicle. Every other window declined; it stops at Side B's Shoot step.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    ASSERT_EQ(events_of<event::EpicChallengeAccepted>(r.events).size(), 2u);
    ASSERT_EQ(events_of<event::SmokescreenDeployed>(r.events).size(), 1u);
    save_replay(replay, m112_path());
}
