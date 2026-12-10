// M147 (D-149): the bot and the records' re-rolls: it declines every optional use (UseRule) until M154 (D-147), answering
// each window that offers one legally; a record's mandatory re-roll is a roll its session makes.

#include <gtest/gtest.h>

#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "bot_configs.hpp"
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

// Side A's Shoot step: the Havocs (with the test-only Sure Shot: set a hit roll's die to 6, once per turn) 12" from the
// Termagants, their four lascannons fired with `cp` CP, the hit roll made: the window just after it.
GameState sure_shot_window(int cp) {
    Json scenario = with_m147_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/havocs.json",
                   {{"Havoc Champion", 1, {"Plasma gun", "Astartes chainsword"}},
                    {"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    add_test_record(scenario, Side::A, "d149_sure_shot", {"Havocs"});
    GameState gs = build(scenario);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Havoc Champion"), gants.models.front(), 12.0f);
    start_game_paced(gs);
    for (int guard = 0; guard < 200 && !std::holds_alternative<decision::Shoot>(gs.pending->kind); ++guard) {
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    gs.command_points = {cp, 0};
    Unit& havoc = unit_with(gs, Side::A, "Havoc Champion");
    action::Shoot shoot{havoc.id, ShootingType::Normal, {}};
    for (const Model& m : havoc.models) {
        if (m.type_name == "Havoc w/ lascannon") {
            shoot.shots.push_back(ShotDeclaration{m.id, weapon_index(m, "Havoc lascannon"), 0, gants.id});
        }
    }
    ScriptedDice dice{2, 2, 3, 4};
    apply_action_paced(gs, Side::A, shoot, dice);
    apply_action_paced(gs, Side::A, action::RollDice{RollKind::Hit, havoc.id}, dice);
    EXPECT_TRUE(window_pending(gs));
    return gs;
}

}  // namespace

TEST(M147_Bot, ItDeclinesARecordsOptionalRollChange) {
    for (const int cp : {0, 1}) {
        SCOPED_TRACE(cp);
        const GameState gs = sure_shot_window(cp);
        ASSERT_FALSE(window_info(gs)->rule_options.empty());
        // M154 (D-156): the M147 bot (the army rules' keys off); with them on the chooser sets the missed hit to 6
        // (M154_Chooser.ItSetsAMissedHitToSix).
        wh40k::ai::Bot bot(wh40k::test::without_army_rule_play());
        const wh40k::ai::BotChoice c = bot.decide(gs, Side::A);
        ASSERT_FALSE(c.stopped);
        EXPECT_FALSE(std::holds_alternative<action::UseRule>(c.action)) << c.reason;
        EXPECT_TRUE(validate_action(gs, Side::A, c.action).ok()) << c.reason;
        if (cp == 0) EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(c.action)) << c.reason;
    }
}
