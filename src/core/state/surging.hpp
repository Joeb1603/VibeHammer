#pragma once

// M113 (D-115): what allows a surge move (21.01, 21.02). "Some rules allow a unit to make a surge move": a datasheet or
// enhancement ability, a detachment rule or a stratagem. None of our datasheets has one, so a rule that allows a surge
// move is data (as M108 made actions and M109 the rules that secure objectives): its trigger, its distance and the
// units it applies to, held in GameState::surge_rules (a scenario's "surge_rules" block; no shipped scenario has one).
// The form is the app's datasheet ability (docs/wahapedia): "In your opponent's Shooting phase, when an enemy unit has
// shot, if <condition> as a result of those attacks, this unit can make a surge move of up to <distance>". The queries
// that use it are in core/rules/surging.hpp, the engine's part in engine/surging.cpp.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/model/dice_expr.hpp"
#include "core/state/rule_uses.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// What among "those attacks" (the attacks of the enemy unit that has shot) triggers the rule.
enum class SurgeCondition : std::uint8_t {
    ModelDestroyed,  // "if a model in this unit was destroyed" (21.01's example)
    LostWound,       // "if this unit lost a wound" / "if a model in this unit lost a wound"
    Hit,             // "if this unit was hit by those attacks"
};

[[nodiscard]] std::string_view surge_condition_name(SurgeCondition c);  // "model_destroyed"; also the JSON name
[[nodiscard]] std::optional<SurgeCondition> surge_condition_from_name(std::string_view name);

// 21.01: one rule that allows a surge move. Every field but `name` has a default, so a scenario names only what
// differs.
struct SurgeRule {
    std::string name;  // e.g. "Test Surge" (the ability's name, for the log)
    SurgeCondition condition = SurgeCondition::ModelDestroyed;
    // 21.02 MAXIMUM DISTANCE: "As stated in the rule allowing this move type": "a surge move of up to D6"", in inches
    // ("D6", "D6+1", "D6+2", "D3" or a number). A random distance is rolled after the surge target is selected.
    DiceExpr distance{1, 6, 0};
    // The units that have it: one or more of these keywords (app 02.05.01: a unit has a keyword while one of its models
    // has it; an attached unit through any part, D-109); empty: every unit.
    std::vector<std::string> keywords;
    // An army's rule (a detachment rule): only that side's units have it; nullopt: both armies' units (a datasheet
    // ability, which either army's unit of that datasheet has).
    std::optional<Side> side;
    // Its text, shown by the client. What the engine applies is the form above.
    std::string text;
    friend bool operator==(const SurgeRule&, const SurgeRule&) = default;
};

// "a model in this unit was destroyed" ... for the client and the log ("In your opponent's Shooting phase, when an enemy
// unit has shot, if a model in this unit was destroyed as a result of those attacks, this unit can make a surge move of
// up to D6\"").
[[nodiscard]] std::string surge_rule_text(const SurgeRule& rule);

// M113 (D-115): what one unit's shooting did to an enemy unit with a surge rule (AttackFlow::surge_watch): its models
// and its remaining wounds when the attacks started, and whether a batch at it scored a hit.
struct SurgeWatch {
    UnitId unit;
    int models = 0;
    int wounds = 0;
    bool hit = false;
    friend bool operator==(const SurgeWatch&, const SurgeWatch&) = default;
};

// M113 (D-115): a surge move offered to `unit` by GameState::surge_rules[rule], once the attacking unit's attacks are
// resolved (FlowState::surges, the first is the one being resolved). `target` is the surge target once selected (21.02
// BEFORE MOVING: StartSurgeMove), until the move ends or is reverted; `distance_in` the move's maximum distance once
// rolled (or at once for a fixed one), which stands for the offer (D-005: a reverted move started again rolls nothing).
// M160 (D-166, M3): `record` is a record's "surge" block that allows it instead (`rule` then 0); JSON omitted when absent.
struct SurgeOffer {
    UnitId unit;
    std::size_t rule = 0;
    std::optional<int> distance_in{};
    std::optional<UnitId> target{};
    std::optional<RuleBlockRef> record{};
    // M168 (D-174): `record`'s `block` is a step of its effect (a stratagem's "surge_move"), not a block.
    bool step = false;
    // M168b (D-175): the stratagems of a makes_surge_move moment have been offered (only with one in play); the
    // objective marker the move ends closer to instead of the surge target (a surge_options block's, chosen at
    // StartSurgeMove). JSON "offered" / "objective", omitted when false or absent.
    bool offered = false;
    std::optional<std::size_t> objective{};
    // M174b (D-189, MV1): the objective was selected instead of a surge target (a surge_options block's "objective":
    // "instead"): the move has none. JSON "instead", omitted when false.
    bool instead = false;
    friend bool operator==(const SurgeOffer&, const SurgeOffer&) = default;
};

}  // namespace wh40k::core
