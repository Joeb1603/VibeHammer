// M168b (D-175): the bot answers a rule's shooting out of phase (Guns Blazing's RuleShoot) with its own policy, never
// through the fallback: every weapon of the rule's unit that can at the rule's one target.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "core/engine/engine.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return neutral_action(gs);
}

template <typename Stop>
void drive(GameState& gs, Stop stop) {
    for (int i = 0; i < 1500 && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// Side B's Termagants have shot at the Legionaries; side A's Cypher, within 3" of them, has used Guns Blazing: its
// RuleShoot decision at the Termagants (as AR_GunsBlazing in tests/m168b_engine_test.cpp), with another Termagants unit
// (listed first, and closer to the Cypher) that the Shooting phase's plan would pick.
GameState guns_blazing_decision() {
    Json legion = unit_json("chaos_chaos_space_marines/legionaries.json",
                            {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                             {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                            30.0f);
    Json cypher = unit_json("chaos_chaos_space_marines/cypher.json",
                            {{"Cypher", 1, {"Cypher's bolt pistol", "Cypher's plasma pistol"}}}, 26.0f);
    Json gants = unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}},
                           20.0f);
    Json other = unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}},
                           40.0f);
    Json scenario = small_battle({legion, cypher}, {other, gants});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "B";
    ArmyList csm = csm_strike_force();
    ArmyList tyr = tyranids_strike_force();
    for (const auto& [list, units] : {std::pair<ArmyList*, std::vector<Json>>{&csm, {legion, cypher}},
                                      std::pair<ArmyList*, std::vector<Json>>{&tyr, {other, gants}}}) {
        for (const Json& u : units) {
            ArmyUnit au;
            au.unit_file = u.at("unit_file").get<std::string>();
            for (const Json& m : u.at("models")) {
                au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                                   m.at("weapons").get<std::vector<std::string>>()});
            }
            list->units.push_back(au);
        }
    }
    GameState gs = build(with_stock_rules(std::move(scenario), csm, tyr));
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
    drive(gs, [](const GameState& g) { return g.pending && std::holds_alternative<decision::Shoot>(g.pending->kind) &&
                                              g.pending->side == Side::B; });
    action::Shoot volley{gants_id, ShootingType::Normal, {}};
    for (const Model& m : gs.find_unit(gants_id)->models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Fleshborer" && volley.shots.empty()) {
                volley.shots.push_back(ShotDeclaration{m.id, i, 0, legion_id});
            }
        }
    }
    apply_action_paced(gs, Side::B, volley);
    std::optional<action::UseRule> use;
    for (int i = 0; i < 1500 && gs.pending && !use; ++i) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* u = std::get_if<action::UseRule>(&a);
            if (u != nullptr && u->record == blazing) use = *u;
        }
        if (!use) apply_action_paced(gs, decider(gs), neutral(gs));
    }
    EXPECT_TRUE(use.has_value());
    if (use) apply_action_paced(gs, Side::A, *use);
    drive(gs, [](const GameState& g) { return g.pending && std::holds_alternative<decision::RuleShoot>(g.pending->kind); });
    return gs;
}

}  // namespace

TEST(M168b_Bot, ItAnswersGunsBlazingsShootingWithEveryWeaponAtTheRulesTargetWithoutTheFallback) {
    const GameState gs = guns_blazing_decision();
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::RuleShoot>(gs.pending->kind));
    const auto& d = std::get<decision::RuleShoot>(gs.pending->kind);
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(gs, gs.pending->side);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_EQ(bot.fallbacks(), 0u) << c.reason;
    const auto* shoot = std::get_if<action::Shoot>(&c.action);
    ASSERT_NE(shoot, nullptr) << c.reason;
    EXPECT_TRUE(validate_action(gs, gs.pending->side, c.action).ok());
    EXPECT_EQ(shoot->unit, d.unit);
    EXPECT_FALSE(shoot->shots.empty());
    EXPECT_TRUE(std::all_of(shoot->shots.begin(), shoot->shots.end(),
                            [&d](const ShotDeclaration& s) { return s.target == d.target; }));
}
