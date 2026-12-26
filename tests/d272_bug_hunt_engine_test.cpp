// The bug hunt of 2026-12-26 (D-270 to D-279): engine bugs found by bot games with army rules on, each from the state a
// game stopped at.

#include <gtest/gtest.h>

#include <filesystem>
#include <optional>
#include <variant>

#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/engine/casualties.hpp"
#include "core/engine/engine.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using Json = nlohmann::json;

namespace {

GameState state_file(const char* name) {
    return read_json_file(wh40k::test::repo_root() / "tests/data/states" / name).get<GameState>();
}

}  // namespace

TEST(D272_DeadlyDemiseWaitingForRules, ARulesMortalWoundsAreAllocatedByTheRule) {
    // A Space Marines' rule's mortal wounds on the Haruspex (unit 15) while the Hive Crone's (unit 16) deadly demise,
    // offered, waits for the rules its moment triggered (M168, D-174). The casualty order is the rule's: before D-272 the
    // engine gave it to the deadly demise, which threw ("no deadly demise mortal wounds are owed by unit 15").
    GameState gs = state_file("d272_rule_wounds_beside_a_deadly_demise.json");
    ASSERT_TRUE(gs.pending.has_value());
    ASSERT_EQ(gs.pending->kind, DecisionKind(decision::OrderCasualties{UnitId{15}}));
    ASSERT_FALSE(gs.flow.deadly_demises.empty());
    // The casualty preview (the client's picks, the bot's defence) is the rule's mortal wounds too, not the deadly
    // demise's (none owed by unit 15).
    const std::optional<CasualtyPreview> pv = preview_casualties(gs, {});
    ASSERT_TRUE(pv.has_value());
    EXPECT_GT(pv->damage_left, 0);
    const action::OrderCasualties order{UnitId{15}, {ModelId{53}}};
    ASSERT_TRUE(validate_action(gs, Side::B, order).ok());
    EXPECT_NO_THROW((void)apply_action_paced(gs, Side::B, order));
    // The deadly demise is still owed (its D6 once the rules are resolved).
    EXPECT_FALSE(gs.flow.deadly_demises.empty());
}
