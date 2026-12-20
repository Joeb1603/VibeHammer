#pragma once

// M169 (D-176): games stopped at the decisions M168b (D-175) added, for the client's and the bot's tests: a rule's
// shooting out of phase (Guns Blazing's RuleShoot), a unit a rule sets up (Seed Spore Mines' SetUpByRule), a marker a
// rule places (Surprise Assault's PlaceMarker) and a rule's surge move (a test-only Blood Surge's SurgeMove). Each is
// played with neutral answers (rolls made, windows declined, units remaining stationary) up to the decision.

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/deployment.hpp"
#include "core/state/game_state.hpp"
#include "core/state/stratagems.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

namespace wh40k::test::long_tail {

// The neutral answer, paced: a roll made, a window declined, a pre-battle ability skipped, a unit remaining
// stationary, every other decision engine_helpers' neutral_action.
inline core::GameAction neutral(const core::GameState& gs) {
    const core::DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<core::decision::RollDice>(&k)) return core::action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<core::decision::UseStratagems>(k)) return core::action::DeclineStratagems{};
    if (std::holds_alternative<core::decision::PreBattleAbilities>(k)) return core::unrecorded_pre_battle_answer(gs).value();
    if (std::holds_alternative<core::decision::MoveUnits>(k)) {
        for (const core::GameAction& a : core::legal_actions(gs, decider(gs))) {
            const auto* m = std::get_if<core::action::StartMove>(&a);
            if (m != nullptr && m->move_type == core::MoveType::RemainStationary) return a;
        }
    }
    return neutral_action(gs);
}

// Neutral answers until `stop`, each roll from `dice` when given (the game's own dice otherwise).
template <typename Stop>
void drive(core::GameState& gs, Stop stop, core::DiceSource* dice = nullptr, int guard = 4000) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        if (dice != nullptr) {
            (void)core::apply_action_paced(gs, decider(gs), neutral(gs), *dice);
        } else {
            (void)core::apply_action_paced(gs, decider(gs), neutral(gs));
        }
    }
    ASSERT_TRUE(stop(gs)) << (gs.pending ? core::describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename D>
bool deciding(const core::GameState& gs, core::Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

inline std::uint32_t record_index(const core::GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (core::record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

inline core::ArmyList with_units(core::ArmyList list, const std::vector<nlohmann::json>& units) {
    for (const nlohmann::json& u : units) {
        core::ArmyUnit au;
        au.unit_file = u.at("unit_file").get<std::string>();
        for (const nlohmann::json& m : u.at("models")) {
            au.models.push_back(core::ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                                     m.at("weapons").get<std::vector<std::string>>()});
        }
        list.units.push_back(au);
    }
    return list;
}

inline nlohmann::json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
inline nlohmann::json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}

// Every die rolls `face`.
class AlwaysRoll final : public core::DiceSource {
public:
    explicit AlwaysRoll(int face) : face_(face) {}
    [[nodiscard]] int roll_d6() override { return face_; }

private:
    int face_;
};

// Side B's Termagants have shot at the Legionaries; side A's Cypher, within 3" of them, has used Guns Blazing: its
// RuleShoot decision at the Termagants (as AR_GunsBlazing in tests/m168b_engine_test.cpp), with another Termagants unit
// (listed first, and closer to the Cypher) that the Shooting phase's plan would pick.
inline core::GameState guns_blazing_decision() {
    using namespace core;
    nlohmann::json cypher = unit_json("chaos_chaos_space_marines/cypher.json",
                                      {{"Cypher", 1, {"Cypher's bolt pistol", "Cypher's plasma pistol"}}}, 26.0f);
    nlohmann::json gants = termagants(20.0f);
    nlohmann::json other = termagants(40.0f);
    nlohmann::json legion = legionaries();
    nlohmann::json scenario = small_battle({legion, cypher}, {other, gants});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "B";
    GameState gs = build(with_stock_rules(std::move(scenario), with_units(csm_strike_force(), {legion, cypher}),
                                          with_units(tyranids_strike_force(), {other, gants})));
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(l, 20, 20);
    row_at(unit_with(gs, Side::A, "Cypher"), 20, 22.5f);
    // Side B's first Termagants unit (the lower id), closer to the Cypher than the second, which shoots: not the
    // rule's target.
    std::vector<Unit*> tyranids;
    for (Unit& u : gs.units) {
        if (u.side == Side::B) tyranids.push_back(&u);
    }
    EXPECT_EQ(tyranids.size(), 2u);
    row_at(*tyranids.front(), 28, 26.0f, +1);
    Unit& t = *tyranids.back();
    row_at(t, 18, 31.0f, +1);
    const UnitId legion_id = l.id;
    const UnitId gants_id = t.id;
    const std::uint32_t blazing = record_index(gs, "Guns Blazing");
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    action::Shoot volley{gants_id, ShootingType::Normal, {}};
    for (const Model& m : gs.find_unit(gants_id)->models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Fleshborer" && volley.shots.empty()) {
                volley.shots.push_back(ShotDeclaration{m.id, i, 0, legion_id});
            }
        }
    }
    (void)apply_action_paced(gs, Side::B, volley);
    std::optional<action::UseRule> use;
    for (int i = 0; i < 1500 && gs.pending && !use; ++i) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* u = std::get_if<action::UseRule>(&a);
            if (u != nullptr && u->record == blazing) use = *u;
        }
        if (!use) (void)apply_action_paced(gs, decider(gs), neutral(gs));
    }
    EXPECT_TRUE(use.has_value());
    if (use) (void)apply_action_paced(gs, Side::A, *use);
    drive(gs, [](const GameState& g) { return g.pending && std::holds_alternative<decision::RuleShoot>(g.pending->kind); });
    return gs;
}

// The use of Seed Spore Mines in its window, a rule's use only (no stratagem): the window's answer (nullopt: none).
inline std::optional<core::GameAction> seed_spore_mines_use(const core::GameState& g) {
    if (!core::window_pending(g) || g.pending->side != core::Side::A) return std::nullopt;
    for (const core::GameAction& a : core::legal_actions(g, core::Side::A)) {
        if (std::holds_alternative<core::action::UseRule>(a)) return a;
    }
    return std::nullopt;
}

// Side A's Biovores have fired their Spore Mine Launchers at the Legionaries: Seed Spore Mines' window (as M168b_Editor
// in tests/client/m168b_test.cpp).
inline core::GameState seed_spore_mines_window() {
    using namespace core;
    nlohmann::json biovores =
        unit_json("tyranids/biovores.json", {{"Biovore", 3, {"Spore mine launcher", "Chitin-barbed limbs"}}}, 30.0f);
    nlohmann::json gants = termagants();
    nlohmann::json legion = legionaries();
    nlohmann::json scenario = small_battle({biovores, gants}, {legion});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), with_units(tyranids_strike_force(), {biovores, gants}),
                                          with_units(csm_strike_force(), {legion})));
    Unit& b = unit_with(gs, Side::A, "Biovore");
    row_at(b, 20, 6);
    row_at(unit_with(gs, Side::A, "Termagants"), 50, 4);
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(l, 20, 36, +1);
    const UnitId bio = b.id;
    const UnitId target = l.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    action::Shoot fire{bio, ShootingType::Normal, {}};
    for (const Model& m : gs.find_unit(bio)->models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Spore mine launcher") fire.shots.push_back(ShotDeclaration{m.id, i, 0, target});
        }
    }
    (void)apply_action_paced(gs, Side::A, fire);
    drive(gs, [](const GameState& g) { return seed_spore_mines_use(g).has_value(); });
    return gs;
}

// Then the rule is used: its new Spore Mines unit waits for its set-up (SetUpByRule).
inline core::GameState seed_spore_mines_set_up() {
    using namespace core;
    GameState gs = seed_spore_mines_window();
    if (const std::optional<GameAction> use = seed_spore_mines_use(gs)) (void)apply_action_paced(gs, Side::A, *use);
    drive(gs, [](const GameState& g) { return deciding<decision::SetUpByRule>(g, Side::A); });
    return gs;
}

// Side A's BURROWER Termagants have arrived from Strategic Reserves in battle round 2 with Subterranean Assault: their
// Tunnel Marker waits to be placed (PlaceMarker; as M168b_Editor in tests/client/m168b_test.cpp).
inline core::GameState tunnel_marker_decision() {
    using namespace core;
    nlohmann::json gants = termagants();
    gants.erase("formation");
    gants["reserves"] = true;
    gants["points"] = 100;
    gants["gains"] = nlohmann::json{{"rules", {"Keywords"}}, {"keywords", {"BURROWER"}}};
    nlohmann::json more = termagants();
    nlohmann::json legion = legionaries();
    ArmyList a = with_units(tyranids_strike_force(), {more, gants});
    a.roster->detachments = {"Subterranean Assault"};
    nlohmann::json scenario = small_battle({more, gants}, {legion});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), a, with_units(csm_strike_force(), {legion})));
    EXPECT_EQ(gs.reserves.size(), 1u);
    const UnitId arriving = gs.reserves.front().id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return g.flow.battle_round == 2 && deciding<decision::MoveUnits>(g, Side::A); });
    const std::optional<action::DeployUnit> arrival = propose_set_up(gs, arriving);
    EXPECT_TRUE(arrival.has_value());
    if (arrival) (void)apply_action_paced(gs, Side::A, *arrival);
    drive(gs, [](const GameState& g) { return deciding<decision::PlaceMarker>(g, Side::A); });
    return gs;
}

// Side B's Termagants fell back this turn (the turn flag set, 5" from the Legionaries), and side A has Dread Talons and
// 3CP: the end of side B's Movement phase, Merciless Pursuit's window for side A (a charge at the Termagants by a
// rule, D-175). `use` is set to the stratagem's use on the Legionaries.
inline core::GameState merciless_pursuit_window(std::optional<core::GameAction>& use) {
    using namespace core;
    nlohmann::json legion = legionaries();
    nlohmann::json gants = termagants();
    ArmyList a = with_units(csm_strike_force(), {legion});
    a.roster->detachments = {"Dread Talons"};
    nlohmann::json scenario = small_battle({legion}, {gants});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "B";
    GameState gs = build(with_stock_rules(std::move(scenario), a, with_units(tyranids_strike_force(), {gants})));
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), 5.0f);
    const UnitId legion_id = l.id;
    const UnitId gants_id = t.id;
    const std::uint32_t pursuit = record_index(gs, "MERCILESS PURSUIT");
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return g.flow.battle_round == 1 && deciding<decision::MoveUnits>(g, Side::B); });
    gs.find_unit(gants_id)->turn_flags.fell_back = true;
    gs.command_points = {3, 3};
    for (int i = 0; i < 400 && gs.pending && !use; ++i) {
        if (gs.pending->side == Side::A && window_pending(gs)) {
            for (const GameAction& x : legal_actions(gs, Side::A)) {
                const auto* u = std::get_if<action::UseStratagem>(&x);
                if (u != nullptr && u->stratagem == record_stratagem(pursuit) && u->unit == legion_id) use = x;
            }
        }
        if (!use) (void)apply_action_paced(gs, decider(gs), neutral(gs));
    }
    EXPECT_TRUE(use.has_value());
    return gs;
}

// Side A's Legionaries (no records) have shot side B's Termagants, which hold a test-only Blood Surge (d166_blood_surge:
// a surge move of up to D6+2" when a model in it was destroyed by an enemy unit's shooting): side B's SurgeMove, offered
// by the record (as R21_02_SurgeMoves in tests/m160_moves_test.cpp).
inline core::GameState rule_surge_decision() {
    using namespace core;
    nlohmann::json scenario = small_battle({legionaries()}, {termagants()});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "A";
    add_army_rules(scenario, csm_strike_force(), tyranids_strike_force(), stock_factions(), stock_resolver());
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
    add_test_record(scenario, Side::B, "d166_blood_surge", {"Termagants"});
    GameState gs = build(scenario);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), 14.0f);  // beyond half range: one boltgun's shots leave Termagants standing
    const UnitId legion = l.id;
    const UnitId gants = t.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    action::Shoot fire{legion, ShootingType::Normal, {}};
    const Model& first = gs.find_unit(legion)->models.front();
    for (std::size_t i = 0; i < first.weapons.size(); ++i) {
        if (first.weapons[i].name == "Boltgun") fire.shots.push_back(ShotDeclaration{first.id, i, 0, gants});
    }
    (void)apply_action_paced(gs, Side::A, fire);
    // Hits and wounds on 6s, saves failed on 1s: Termagants destroyed.
    AlwaysRoll six(6);
    AlwaysRoll one(1);
    for (int i = 0; i < 400 && gs.pending && !deciding<decision::SurgeMove>(gs, Side::B); ++i) {
        const auto* r = std::get_if<decision::RollDice>(&gs.pending->kind);
        DiceSource& dice = r != nullptr && r->roll == RollKind::Save ? static_cast<DiceSource&>(one) : six;
        (void)apply_action_paced(gs, decider(gs), neutral(gs), dice);
    }
    EXPECT_TRUE(deciding<decision::SurgeMove>(gs, Side::B));
    return gs;
}

}  // namespace wh40k::test::long_tail
