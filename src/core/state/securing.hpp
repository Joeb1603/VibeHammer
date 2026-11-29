#pragma once

// M109 (D-111): what secures an objective (14.03). "Some rules allow an objective to be secured by a player's army":
// a datasheet ability, a detachment rule or a stratagem. None of our datasheets has one, so a rule that secures is data
// (as M108 made actions data): its timing and the units it applies to, held in GameState::secure_rules (a scenario's
// "secure_rules" block; no shipped scenario has one). The form is the app's "At the end of your Movement phase, if this
// unit is controlling an objective, that objective is secured" (docs/wahapedia: Objective Secured-like datasheet
// abilities, "Uphold the Honour of the Emperor"; FAQ Q19). The queries that use it are in core/rules/securing.hpp, the
// engine's part in engine/objectives.cpp.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/state/flow.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// 14.03: one rule that secures an objective. Every field but `name` has a default, so a scenario names only what
// differs.
struct SecureRule {
    std::string name;  // e.g. "Test Hold" (the ability's name, for the log)
    // "At the end of your <phase> phase": the end of the named phase of the turn of the unit's player (Command to
    // Fight; never Phase::None). Default Movement, the app's usual timing (FAQ Q19).
    Phase at_end_of = Phase::Movement;
    // The units that have it: one or more of these keywords (app 02.05.01: a unit has a keyword while one of its models
    // has it; an attached unit through its leader, D-109); empty: every unit.
    std::vector<std::string> keywords;
    // An army's rule (a detachment rule): only that side's units have it; nullopt: both armies' units (a datasheet
    // ability, which either army's unit of that datasheet has).
    std::optional<Side> side;
    // Its text, shown by the client. What the engine applies is the form above: "if this unit is controlling an
    // objective, that objective is secured".
    std::string text;
    friend bool operator==(const SecureRule&, const SecureRule&) = default;
};

// "Movement" -> "your Movement phase" (the client's and the log's text).
[[nodiscard]] std::string secure_rule_timing_text(const SecureRule& rule);

}  // namespace wh40k::core
