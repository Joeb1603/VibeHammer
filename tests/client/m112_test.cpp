// M112 (D-114): the client's side of 15.03 Epic Challenge and 15.10 Smokescreen: the log lines of their events, the
// action labels, the window's headline, hint and buttons (one per CHARACTER model for Epic Challenge), the help (the
// stratagems and the CHARACTER and SMOKE keywords), and saves: format 7 written, a format-6 save loaded with the new
// windows declined.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "stratagem_picks.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

Replay m112_replay() { return load_replay(wh40k::test::repo_root() / "tests/replays/m112_epic_challenge_smokescreen.json"); }

// A session on the M112 replay's initial state with its steps submitted until `done` (before that step).
template <typename Done>
GameSession replayed_until(Done done) {
    const Replay r = m112_replay();
    GameSession s = GameSession::new_game(*r.initial.state, std::nullopt, {false, false}, {false, false});
    for (const ReplayStep& step : r.steps) {
        if (done(s.state())) break;
        EXPECT_TRUE(s.submit(step.action).ok());
    }
    return s;
}

bool offers(const GameState& gs, Stratagem st) {
    const std::optional<WindowInfo> info = window_info(gs);
    if (!info) return false;
    for (const StratagemOption& o : info->options) {
        if (o.stratagem == st) return true;
    }
    return false;
}

}  // namespace

TEST(M112_EventText, TheLogLines) {
    EXPECT_TRUE(contains(format_event(GameEvent{event::EpicChallengeAccepted{UnitId{1}, ModelId{11}}}),
                         "Epic Challenge: model 11"));
    EXPECT_TRUE(contains(format_event(GameEvent{event::EpicChallengeAccepted{UnitId{1}, ModelId{11}}}),
                         "[PRECISION] on its melee weapons this phase"));
    EXPECT_TRUE(contains(format_event(GameEvent{event::SmokescreenDeployed{UnitId{2}}}), "Smokescreen: "));
    EXPECT_TRUE(contains(format_event(GameEvent{event::SmokescreenDeployed{UnitId{2}}}), "benefit of cover"));
}

TEST(M112_Window, EpicChallengeOffersOneButtonPerCharacterModel) {
    const GameSession s = replayed_until([](const GameState& gs) { return offers(gs, Stratagem::EpicChallenge); });
    ASSERT_TRUE(offers(s.state(), Stratagem::EpicChallenge));
    const StratagemPicks picks(s.state());
    EXPECT_TRUE(picks.reaction_window());
    EXPECT_EQ(picks.headline(), "Epic Challenge? (15.03)");
    EXPECT_TRUE(contains(picks.hint(), "[PRECISION] on its melee weapons"));
    EXPECT_EQ(picks.decline_label(), "No stratagem");
    const std::vector<ReactionChoice> choices = picks.reactions(s.state());
    ASSERT_EQ(choices.size(), 1u);  // the Chaos Lord, the unit's one CHARACTER model
    const auto& use = std::get<action::UseStratagem>(choices[0].action);
    EXPECT_EQ(use.stratagem, Stratagem::EpicChallenge);
    ASSERT_TRUE(use.model.has_value());
    EXPECT_TRUE(contains(choices[0].label, "Epic Challenge (1 CP): "));
    EXPECT_TRUE(contains(choices[0].label, ", model " + std::to_string(use.model->v)));
    EXPECT_TRUE(validate_action(s.state(), s.state().pending->side, choices[0].action).ok());
    EXPECT_TRUE(contains(action_label(s.state(), choices[0].action), "gains [PRECISION] in melee"));
}

TEST(M112_Window, SmokescreenIsOfferedWithItsText) {
    const GameSession s = replayed_until([](const GameState& gs) { return offers(gs, Stratagem::Smokescreen); });
    ASSERT_TRUE(offers(s.state(), Stratagem::Smokescreen));
    const StratagemPicks picks(s.state());
    EXPECT_EQ(picks.headline(), "Smokescreen? (15.10)");
    EXPECT_TRUE(contains(picks.hint(), "Smokescreen: until the end of the phase"));
    const std::vector<ReactionChoice> choices = picks.reactions(s.state());
    ASSERT_EQ(choices.size(), 1u);
    EXPECT_EQ(choices[0].unit, UnitId{2});
    EXPECT_TRUE(contains(choices[0].label, "Smokescreen (1 CP): "));
    EXPECT_TRUE(contains(action_label(s.state(), choices[0].action), " lays smoke"));
}

TEST(M112_Help, TheStratagemsAndTheirKeywords) {
    EXPECT_EQ(epic_challenge_help().rule, "15.03");
    EXPECT_TRUE(epic_challenge_help().in_this_game);
    EXPECT_TRUE(contains(epic_challenge_help().summary, "[PRECISION]"));
    EXPECT_EQ(smokescreen_help().rule, "15.10");
    EXPECT_TRUE(contains(smokescreen_help().summary, "not against [IGNORES COVER]"));
    const HelpEntry smoke = keyword_help("Smoke");
    EXPECT_EQ(smoke.rule, "15.10");
    EXPECT_TRUE(smoke.in_this_game);
    const HelpEntry character = keyword_help("Character");
    EXPECT_EQ(character.rule, "15.03");
    EXPECT_TRUE(contains(character.summary, "Epic Challenge"));
}

TEST(M112_Session, SavesAreFormat7AndAFormat6SaveLoadsWithTheNewWindowsDeclined) {
    // Played up to the Epic Challenge window and declined there.
    GameSession s = replayed_until([](const GameState& gs) { return offers(gs, Stratagem::EpicChallenge); });
    ASSERT_TRUE(s.submit(action::DeclineStratagems{}).ok());
    const nlohmann::json saved = s.to_save_json();
    EXPECT_EQ(saved.at("format").get<int>(), 9);  // M126 (D-128): format 8 since; M181b (D-199): 9
    EXPECT_EQ(GameSession::from_save_json(saved).state(), s.state());
    // The same save as an M111 binary wrote it: format 6, without the step that declined the new window.
    nlohmann::json old = saved;
    old["format"] = 6;
    old["steps"].erase(old["steps"].size() - 1);  // the decline just made
    const GameSession loaded = GameSession::from_save_json(old);
    EXPECT_EQ(loaded.state(), s.state());
    EXPECT_EQ(loaded.history().size(), s.history().size());
}
