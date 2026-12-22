#pragma once

// M145 (D-147): the pre-game notice, shown as a battle starts: with army rules off, that only the core rules are played;
// with them on, each side's count of rules applied and the rules not applied (the army's, then by unit), each with its
// reason (the rules inventory, GameState::army_rules).

#include <array>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"

namespace wh40k::client {

struct NoticeRule {
    std::string name;    // "Synapse", "Swarming Instincts (stratagem)"
    std::string reason;  // in words (rule_reason_words): "not in the game yet"
};

struct NoticeUnit {
    std::string name;  // the datasheet's
    std::vector<NoticeRule> rules;
};

struct NoticeSide {
    std::string title;             // "Side A: Chaos Space Marines"
    std::string applied;           // "12 rules applied"
    std::vector<NoticeRule> army;  // army rules, detachment rules, stratagems (and the army's enhancements)
    std::vector<NoticeUnit> units;
};

struct PregameNotice {
    bool army_rules = false;
    std::string summary;  // the one line with army rules off, or what the notice lists
    std::array<NoticeSide, 2> sides;  // empty with army rules off
};

[[nodiscard]] PregameNotice pregame_notice(const core::GameState& state);

// D-184: a rules inventory reason (core's, rule-cited: "D-147: no record yet") in a player's words ("not in the game
// yet"); a reason with no fixed wording loses its codes (plain_text_codes).
[[nodiscard]] std::string rule_reason_words(const std::string& reason);

}  // namespace wh40k::client
