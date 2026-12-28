// M211 (D-241): the bot for the Astra Militarum: the Deathstrike's target marker and its missile (target_marker), the
// attack facts of M203 in its odds (attack_facts), CALLOUS SACRIFICE weighed with the shot it unlocks (unlock_targets), and
// the fallbacks M209 and M210 saw: a unit whose Move is rolled as it is selected, several rules used one after the other,
// and [TWIN-LINKED] after a die is already re-rolled.

#include "support/m210_fixtures.hpp"

#include <algorithm>
#include <variant>

#include "analysis/odds.hpp"
#include "bot.hpp"
#include "bot_configs.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attacks.hpp"
#include "core/state/queries.hpp"
#include "normal/defaults.hpp"
#include "normal/movement.hpp"
#include "normal/rule_chooser.hpp"
#include "normal/shooting.hpp"
#include "normal/target_marker.hpp"
#include "normal/value.hpp"

using namespace astra;
namespace ai = wh40k::ai;
namespace normal = wh40k::ai::normal;
using ai::analysis::OddsCache;

namespace {

OddsCache cache_for(const GameState& gs, bool facts = true, bool warheads = true) {
    OddsCache c;
    c.set_records(ai::analysis::records_view(gs, 1.0));
    c.set_reads({facts, warheads});
    return c;
}

ai::BotChoice decide(const GameState& gs, ai::BotConfig config = {}) {
    ai::Bot bot(config);
    const ai::BotChoice c = bot.decide(gs, gs.pending->side);
    EXPECT_FALSE(c.stopped) << c.reason;
    EXPECT_EQ(bot.fallbacks(), 0u) << c.reason;
    EXPECT_EQ(refusal(gs, gs.pending->side, c.action), std::string()) << c.reason;
    return c;
}

// `l` with side B's units out of the Heavy bolter's 36" and side A's Shock Troops beside the Deathstrike, so nothing of
// side A has a shot.
Launch far_off() {
    Launch l = launch(false);
    place(l.gs, "Deathstrike", 4, 4);
    row_at(unit_at(l.gs, l.troops), 8, 5);
    row_at(unit_at(l.gs, l.near), 40, 38);
    row_at(unit_at(l.gs, l.other), 24, 42);
    place(l.gs, "Carnifex", 44, 41, Side::B);
    return l;
}

bool holds(const GameState& gs, const Position& marker, UnitId unit) { return within_plasma_warhead(marker, unit_at(gs, unit)); }

}  // namespace

// ==== the target marker ====

TEST(D241_TargetMarker, ItGoesWhereNextTurnsMissileIsWorthTheMostNotFarFromTheEnemy) {
    Launch l = launch(false);
    paced(l.gs, fire(l.gs, l.strike, "Heavy bolter", l.near));
    ASSERT_TRUE(offered(l.gs, kMissile).has_value());
    const ai::BotChoice use = decide(l.gs);
    ASSERT_TRUE(std::holds_alternative<action::UseRule>(use.action)) << use.reason;
    paced(l.gs, use.action);
    ASSERT_TRUE(deciding<decision::PlaceMarker>(l.gs, Side::A));
    const ai::BotChoice placed = decide(l.gs);
    ASSERT_TRUE(std::holds_alternative<action::PlaceMarker>(placed.action)) << placed.reason;
    const Position spot = std::get<action::PlaceMarker>(placed.action).position;
    EXPECT_TRUE(holds(l.gs, spot, l.near) || holds(l.gs, spot, l.fex) || holds(l.gs, spot, l.other)) << placed.reason;
    EXPECT_NE(placed.reason.find("D-241"), std::string::npos) << placed.reason;
    // No candidate the planner lists is worth more.
    OddsCache cache = cache_for(l.gs);
    const normal::WarheadValues values(cache, l.gs, l.strike);
    ASSERT_FALSE(values.spots().empty());
    EXPECT_EQ(values.spots().front().position, spot);
    for (const normal::WarheadValues::Spot& s : values.spots()) EXPECT_LE(s.value, values.next(spot));
    // The bot before M211 put it as any marker: far from the enemy.
    const ai::BotChoice before = decide(l.gs, wh40k::test::without_m211());
    const Position old_spot = std::get<action::PlaceMarker>(before.action).position;
    EXPECT_FALSE(holds(l.gs, old_spot, l.near) || holds(l.gs, old_spot, l.fex) || holds(l.gs, old_spot, l.other));
}

TEST(D241_TargetMarker, WithNoShotToMakeTheUnitIsSelectedToShootForItsMarkerAlone) {
    Launch l = far_off();
    const ai::BotChoice c = decide(l.gs);
    ASSERT_TRUE(std::holds_alternative<action::Shoot>(c.action)) << c.reason;
    EXPECT_EQ(std::get<action::Shoot>(c.action).unit, l.strike);
    EXPECT_TRUE(std::get<action::Shoot>(c.action).shots.empty()) << c.reason;
    paced(l.gs, c.action);
    ASSERT_TRUE(offered(l.gs, kMissile).has_value());
    paced(l.gs, decide(l.gs).action);
    ASSERT_TRUE(deciding<decision::PlaceMarker>(l.gs, Side::A));
    paced(l.gs, decide(l.gs).action);
    ASSERT_NE(marker_of(l.gs, l.strike), nullptr);
    // Between the two Termagants units, which it covers both: worth more than one of them and the Carnifex.
    EXPECT_TRUE(holds(l.gs, marker_of(l.gs, l.strike)->position, l.near));
    EXPECT_TRUE(holds(l.gs, marker_of(l.gs, l.strike)->position, l.other));
    // The bot before M211 ends its shooting.
    const Launch again = far_off();
    EXPECT_TRUE(std::holds_alternative<action::EndShootStep>(decide(again.gs, wh40k::test::without_m211()).action));
}

TEST(D241_TargetMarker, AMarkerAlreadyOnTheBestSpotIsLeftThere) {
    Launch l = far_off();
    OddsCache cache = cache_for(l.gs);
    const Position best = normal::WarheadValues(cache, l.gs, l.strike).spots().front().position;
    l.gs.markers.push_back(RuleMarker{Side::A, "Deathstrike Target marker", best, 40.0f, l.strike});
    EXPECT_LE(normal::WarheadValues(cache, l.gs, l.strike).gain(), normal::kMarkerMinGain);
    // Its missile is worth firing there: it is fired rather than its marker moved.
    const ai::BotChoice c = decide(l.gs);
    ASSERT_TRUE(std::holds_alternative<action::Shoot>(c.action)) << c.reason;
    ASSERT_FALSE(std::get<action::Shoot>(c.action).shots.empty()) << c.reason;
    EXPECT_NE(c.reason.find("at its marker"), std::string::npos) << c.reason;
}

TEST(D241_TargetMarker, InTheLastBattleRoundNoSpotIsWorthAnything) {
    Launch l = far_off();
    l.gs.flow.battle_round = l.gs.battle_rounds;
    OddsCache cache = cache_for(l.gs);
    EXPECT_TRUE(normal::WarheadValues(cache, l.gs, l.strike).spots().empty());
    EXPECT_TRUE(std::holds_alternative<action::EndShootStep>(decide(l.gs).action));
}

// ==== the missile ====

TEST(D241_Missile, ItsValueIsEveryUnitItHitsLessOurOwn) {
    const Launch l = launch(true);  // its marker 6" from `near`, the Carnifex and side A's own Shock Troops
    OddsCache cache = cache_for(l.gs);
    const normal::WarheadValues values(cache, l.gs, l.strike);
    const double near = values.share(unit_at(l.gs, l.near));
    const double fex = values.share(unit_at(l.gs, l.fex));
    const double troops = values.share(unit_at(l.gs, l.troops));
    EXPECT_GT(near, 0.0);
    EXPECT_GT(fex, 0.0);
    EXPECT_GT(troops, 0.0);
    EXPECT_NEAR(values.now(), near + fex - troops, 1e-9);
    EXPECT_NEAR(values.now(l.troops), near + fex, 1e-9);
    // The odds of its declaration read every unit it hits (core::resolved_shots); without `target_marker` only the one named.
    const action::Shoot shot = fire(l.gs, l.strike, kMissile, l.near);
    const auto targets = [&](bool warheads) {
        OddsCache c = cache_for(l.gs, true, warheads);
        std::vector<UnitId> ids;
        for (const auto& o : ai::analysis::evaluate_shots(c, l.gs, shot.unit, shot.type, shot.shots)) ids.push_back(o.target);
        std::sort(ids.begin(), ids.end());
        return ids;
    };
    std::vector<UnitId> all{l.near, l.fex, l.troops};
    std::sort(all.begin(), all.end());
    EXPECT_EQ(targets(true), all);
    EXPECT_EQ(targets(false), std::vector<UnitId>{l.near});
}

TEST(D241_Missile, ItIsHeldWhenItWouldCostUsMoreOrASpotNextTurnIsWorthMore) {
    // Its marker on side A's own Shock Troops, one Termagant in reach: nothing worth firing at.
    Launch l = launch(true);
    row_at(unit_at(l.gs, l.near), 18, 35);
    place(l.gs, "Carnifex", 40, 36, Side::B);
    l.gs.markers.front().position = at(18, 29);
    ASSERT_TRUE(holds(l.gs, at(18, 29), l.troops));
    ASSERT_TRUE(holds(l.gs, at(18, 29), l.near));
    OddsCache cache = cache_for(l.gs);
    ASSERT_LT(normal::WarheadValues(cache, l.gs, l.strike).now(), normal::WarheadValues(cache, l.gs, l.strike).held());
    const auto plan = normal::plan_shooting(cache, l.gs, l.strike, ShootingType::Normal);
    ASSERT_TRUE(plan.has_value());  // the Heavy bolter still shoots
    const std::size_t missile = weapon_index(unit_at(l.gs, l.strike).models.front(), kMissile);
    for (const ShotDeclaration& d : plan->shots) EXPECT_NE(d.weapon_index, missile);
    // In the last battle round it is now or never: fired where it gains anything.
    Launch last = launch(true);
    row_at(unit_at(last.gs, last.troops), 40, 10);
    last.gs.flow.battle_round = last.gs.battle_rounds;
    OddsCache c2 = cache_for(last.gs);
    const auto now = normal::plan_shooting(c2, last.gs, last.strike, ShootingType::Normal);
    ASSERT_TRUE(now.has_value());
    EXPECT_TRUE(std::any_of(now->shots.begin(), now->shots.end(), [&](const ShotDeclaration& d) { return d.weapon_index == missile; }));
}

TEST(D241_Missile, StayingStillIsWorthItsMissileAndNotShootingCostsItsMarker) {
    Launch l = launch(true);
    row_at(unit_at(l.gs, l.troops), 40, 10);  // out of reach
    OddsCache cache = cache_for(l.gs);
    const normal::WarheadMoveTerms t = normal::warhead_move_terms(cache, l.gs, l.strike);
    const normal::WarheadValues values(cache, l.gs, l.strike);
    EXPECT_NEAR(t.stationary, std::max(0.0, values.now() - values.held()), 1e-9);
    EXPECT_GT(t.stationary, 0.0);
    // Without a marker nothing is fired this turn, but the unit must be able to shoot to place it.
    Launch none = launch(false);
    OddsCache c2 = cache_for(none.gs);
    const normal::WarheadMoveTerms u = normal::warhead_move_terms(c2, none.gs, none.strike);
    EXPECT_EQ(u.stationary, 0.0);
    EXPECT_LT(u.cannot_shoot, 0.0);
    // A unit with no such weapon has no terms.
    EXPECT_EQ(normal::warhead_move_terms(c2, none.gs, none.troops).stationary, 0.0);
    EXPECT_EQ(normal::warhead_move_terms(c2, none.gs, none.troops).cannot_shoot, 0.0);
}

TEST(D241_Missile, AMissionsActionIsStartedInsteadOfFiringIt) {
    const normal::WarheadMoveTerms t{0.4, -0.1};
    EXPECT_DOUBLE_EQ(normal::warhead_move_term(t, MoveType::RemainStationary, 0.0), 0.4);
    EXPECT_DOUBLE_EQ(normal::warhead_move_term(t, MoveType::Normal, 0.0), 0.0);
    EXPECT_DOUBLE_EQ(normal::warhead_move_term(t, MoveType::Advance, 0.0), -0.1);
    // The score counts an action that bars shooting: one or the other, never both.
    EXPECT_DOUBLE_EQ(normal::warhead_move_term(t, MoveType::RemainStationary, 0.3), 0.4 - 0.3);  // fires instead
    EXPECT_DOUBLE_EQ(normal::warhead_move_term(t, MoveType::RemainStationary, 0.9), -0.1);       // acts, no marker
    EXPECT_DOUBLE_EQ(normal::warhead_move_term(t, MoveType::Normal, 0.9), -0.1);
}

TEST(D241_Missile, StayingStillAsTheLastUnitToMoveCountsItsMissileOnce) {
    // The Deathstrike is the last unit to move, so its simulated stay runs on into the Shoot step, where the missile can be
    // fired: its worth is warhead_move_terms' alone, not the best shot's of the move score as well.
    Launch l = launch(true);
    row_at(unit_at(l.gs, l.troops), 40, 10);  // out of reach
    l.gs.flow.stage = Stage::MoveUnits;
    l.gs.pending = PendingDecision{Side::A, decision::MoveUnits{}};
    Unit& strike = unit_at(l.gs, l.strike);
    strike.phase_flags.selected_to_move = false;
    strike.turn_flags.remained_stationary = false;
    unit_at(l.gs, l.troops).phase_flags.selected_to_move = true;
    const auto stay = [&](const GameState& gs) {
        OddsCache cache = cache_for(gs);
        normal::MoveTypeValues values;
        EXPECT_TRUE(normal::decide_move_units(cache, gs, Side::A, legal_actions(gs, Side::A), 7, &values).has_value());
        EXPECT_TRUE(values.remain_stationary.has_value());
        return values.remain_stationary.value_or(0.0);
    };
    GameState spent = l.gs;
    Model& m = unit_at(spent, l.strike).models.front();
    m.weapons.at(weapon_index(m, kMissile)).one_shot_spent = true;
    EXPECT_NEAR(stay(l.gs), stay(spent), 1e-9);
}

TEST(D241_Missile, UnitsKeepOutOfAMarkersReach) {
    Launch l = launch(true);
    OddsCache cache = cache_for(l.gs);
    const Unit& near = unit_at(l.gs, l.near);
    // Side B, whose turn follows, moves away from side A's marker ...
    const std::vector<normal::WarheadThreat> threats = normal::warhead_threats(cache, l.gs, near);
    ASSERT_EQ(threats.size(), 1u);
    EXPECT_EQ(threats.front().marker, l.gs.markers.front().position);
    EXPECT_NEAR(threats.front().cost, normal::kEnemyFires * normal::WarheadValues(cache, l.gs, l.strike).share(near), 1e-9);
    // ... and a spent missile threatens nobody, nor does a marker its own unit asks about.
    EXPECT_TRUE(normal::warhead_threats(cache, l.gs, unit_at(l.gs, l.strike)).empty());
    GameState spent = l.gs;
    Model& m = unit_at(spent, l.strike).models.front();
    m.weapons.at(weapon_index(m, kMissile)).one_shot_spent = true;
    OddsCache c2 = cache_for(spent);
    EXPECT_TRUE(normal::warhead_threats(c2, spent, unit_at(spent, l.near)).empty());
}

TEST(D241_Missile, InTheEnemysTurnItsMarkerThreatensAndOursDoesNot) {
    Launch l = launch(true);
    row_at(unit_at(l.gs, l.other), 24, 34);  // worth firing at, whoever of side A stands there too
    l.gs.flow.battle_round = l.gs.battle_rounds;
    l.gs.flow.stage = Stage::MoveUnits;
    const auto threats = [&](UnitId unit) {
        OddsCache cache = cache_for(l.gs);
        return normal::warhead_threats(cache, l.gs, unit_at(l.gs, unit)).size();
    };
    // Side A's turn, the last battle round's: its missile is fired this turn, also at a unit of side B that moves in it.
    l.gs.first_turn = Side::B;
    l.gs.flow.turn_in_round = 1;
    EXPECT_EQ(threats(l.troops), 1u);
    EXPECT_EQ(threats(l.near), 1u);
    // Side B's turn, the battle's last: side A's missile isn't fired again.
    l.gs.first_turn = Side::A;
    EXPECT_EQ(threats(l.troops), 0u);
    EXPECT_EQ(threats(l.near), 0u);
}

// ==== the attack facts ====

TEST(D241_AttackFacts, TheOddsReadHalfRangeAndTheRestAsTheEngineDoes) {
    // FURIOUS FUSILLADE: +1 A for ranged attacks within half range.
    Combat c = combat();
    row_at(unit_at(c.gs, c.fex), 40, 35);
    row_at(unit_at(c.gs, c.gants), 10, 30);  // within half range of the Shock Troops' lasguns
    const std::string fusillade = "FURIOUS FUSILLADE";
    ASSERT_TRUE(use_on(c.gs, fusillade, c.troops).has_value());
    const auto attacks = [&](const GameState& gs, bool facts, float gap_in) {
        OddsCache cache = cache_for(gs, facts);
        ai::analysis::ShotContext context;
        context.gap_mm = in(gap_in);
        double a = 0.0;
        for (const auto& b : ai::analysis::unit_ranged_volley(cache, unit_at(gs, c.troops), unit_at(gs, c.gants), context)) {
            a += static_cast<double>(b.attack_dice);
            for (const DiceExpr& e : b.random_attacks) a += ai::analysis::pmf_mean(cache.value_pmf(e));
        }
        return a;
    };
    const double plain = attacks(c.gs, true, 10.0f);
    const double far = attacks(c.gs, true, 20.0f);
    paced(c.gs, *use_on(c.gs, fusillade, c.troops));
    EXPECT_GT(attacks(c.gs, true, 10.0f), plain);      // within half range: one more each
    EXPECT_EQ(attacks(c.gs, true, 20.0f), far);        // beyond it: none
    EXPECT_EQ(attacks(c.gs, false, 10.0f), plain);     // the bot before M211 read no half range
}

// ==== CALLOUS SACRIFICE ====

TEST(D241_UnlockTargets, TheStratagemIsWeighedWithTheShotItUnlocksWhoeverFiresIt) {
    Combat c = combat();
    row_at(unit_at(c.gs, c.gants), 10, 22);  // engaged with the Shock Troops: no target of the tank's (04.02)
    place(c.gs, "Leman Russ Battle Tank", 4, 6);
    row_at(unit_at(c.gs, c.fex), 57, 42);  // out of its cannon's 48"
    const std::vector<GameAction> legal = legal_actions(c.gs, Side::A);
    const auto plan = [&](const GameState& after) -> std::optional<action::Shoot> {
        OddsCache a = cache_for(after);
        const auto s = normal::choose_shooting(a, after, legal_actions(after, Side::A));
        if (!s) return std::nullopt;
        return action::Shoot{s->unit, s->type, s->shots};
    };
    const normal::MoveWeights on;
    const std::vector<normal::RuleLine> lines = normal::unlocked_lines(c.gs, Side::A, legal, 7, on, plan);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(std::get<action::UseStratagem>(lines.front().answer).unit, std::optional<UnitId>(c.troops));
    const auto& shot = std::get<action::Shoot>(lines.front().follow.value());
    EXPECT_EQ(shot.unit, c.tank);
    EXPECT_NE(refusal(c.gs, Side::A, shot), std::string());  // a target only with the stratagem
    // The bot takes it, then shoots the unlocked target with the tank.
    const ai::BotChoice use = decide(c.gs);
    ASSERT_TRUE(std::holds_alternative<action::UseStratagem>(use.action)) << use.reason;
    EXPECT_EQ(std::get<action::UseStratagem>(use.action).unit, std::optional<UnitId>(c.troops));
    // Off: not weighed with it.
    EXPECT_TRUE(normal::unlocked_lines(c.gs, Side::A, legal, 7, wh40k::test::without_m211(on), plan).empty());
}

// ==== the fallbacks ====

namespace {

// Side A: Legionaries whose Move is rolled as they are selected to move (Ram Jets' form); side B far north. At side A's
// first Move Units decision.
GameState rolled_move() {
    Json scenario = wh40k::test::small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {termagants(20.0f)});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "A";
    add_army_rules(scenario, wh40k::test::csm_strike_force(), wh40k::test::tyranids_strike_force(),
                                wh40k::test::stock_factions(), wh40k::test::stock_resolver());
    ArmyRulesState rules = scenario.at("army_rules").get<ArmyRulesState>();
    for (SideInventory& side : rules.sides) {
        for (InventoryRule& r : side.rules) {
            if (r.status != RuleStatus::Record && r.status != RuleStatus::HandWritten) continue;
            r.status = RuleStatus::NotApplied;
            r.reason = "D-147: no record yet";
        }
    }
    rules.records.clear();
    scenario["army_rules"] = rules;
    wh40k::test::add_test_record(scenario, Side::A, "d241_ram_jets", {"Legionaries"});
    GameState gs = build(scenario);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    return gs;
}

}  // namespace

TEST(D241_Fallbacks, AMoveWhoseSelectionRollsIsPlannedAgainWithTheMoveInPlay) {
    // Whatever the game's dice give (1", 2" or 3" more), the bot's move goes as far as it may, never by its own roll.
    for (const int face : {1, 3, 6}) {
        SCOPED_TRACE(face);
        GameState gs = rolled_move();
        const UnitId unit = gs.units.front().id;
        const Position start = unit_at(gs, unit).models.front().position;
        ai::Bot bot;
        bool moved = false;
        for (int i = 0; i < 40 && gs.pending && !moved; ++i) {
            if (roll_pending(gs)) {
                ScriptedDice d{std::vector<int>(static_cast<std::size_t>(roll_dice_info(gs)->dice), face)};
                apply_action_paced(gs, decider(gs), neutral(gs), d);
                continue;
            }
            if (gs.pending->side != Side::A) break;
            const ai::BotChoice c = bot.decide(gs, Side::A);
            ASSERT_FALSE(c.stopped) << c.reason;
            ASSERT_EQ(refusal(gs, Side::A, c.action), std::string()) << c.reason;
            moved = std::holds_alternative<action::CommitUnitMove>(c.action);
            paced(gs, c.action);
        }
        EXPECT_EQ(bot.fallbacks(), 0u);
        EXPECT_TRUE(moved);
        EXPECT_NE(unit_at(gs, unit).models.front().position, start);
    }
}

TEST(D241_Fallbacks, ADieARuleHasReRolledIsNotReRolledAgainByTwinLinked) {
    GameState gs = launch(false).gs;
    gs.flow.attack.emplace();
    PendingWoundRerolls w;
    for (const int face : {1, 2, 6, 1}) {
        WoundRoll r;
        r.unmodified = r.modified = face;
        r.outcome = face == 6 ? WoundOutcome::CriticalWound : WoundOutcome::Fail;
        w.rolls.rolls.push_back(r);
    }
    w.rerolled = {0};
    gs.flow.attack->wound_rerolls = w;
    gs.pending = PendingDecision{Side::A, decision::RerollWoundRolls{UnitId{1}}};
    const auto r = normal::reroll_failed_wound_rolls(gs);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(std::get<action::RerollWoundRolls>(r->action).indices, (std::vector<std::size_t>{1, 3}));
}
