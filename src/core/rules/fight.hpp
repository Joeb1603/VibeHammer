#pragma once

// 12 Fight phase rules as pure queries over GameState: pile-in moves (12.03), eligibility to fight and
// fight types (12.04-12.06), passing (Appendix: Eligible to Fight, but Unable to Fight), consolidation
// modes (12.08) and melee weapon selection (04.01, 04.02 While Fighting, D-021). The engine runs the
// phase in engine/fight.cpp and the moves through engine/movement.cpp.

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/geometry/pose.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/fight_types.hpp"
#include "core/state/game_state.hpp"
#include "core/state/mission.hpp"

namespace wh40k::core {

inline constexpr float kPileInDistanceInches = 3.0f;         // 12.03 Maximum Distance
inline constexpr float kPileInTargetRangeInches = 5.0f;      // 12.03 Before Moving
inline constexpr float kConsolidationDistanceInches = 3.0f;  // 12.08 Maximum Distance
inline constexpr float kEngagingRangeInches = 3.0f;          // 12.08 Engaging Consolidation
inline constexpr float kObjectiveConsolidationRangeInches = 3.0f;  // 12.08 Objective Consolidation (M90, D-091)
inline constexpr float kPassRangeInches = 5.0f;              // Appendix: Eligible to Fight, but Unable

// ---- model-level engagement (03.04) ----

// The enemy units (of `unit`'s opponent) that `model` of `unit`, at `pos` with its current facing, is engaged with.
[[nodiscard]] std::vector<UnitId> enemy_units_engaged_with_model(const GameState& state, const Unit& unit,
                                                                 const Model& model, const Position& pos);
// D-074: the same for a model of `unit` at `pose` (position, base and facing).
[[nodiscard]] std::vector<UnitId> enemy_units_engaged_with_model(const GameState& state, const Unit& unit,
                                                                 const BasePose& pose);

// D-022: is `model` of `unit`, at `pos` with its current facing, in base contact with one or more enemy models?
[[nodiscard]] bool in_base_contact_with_enemy(const GameState& state, const Unit& unit, const Model& model,
                                              const Position& pos);
// D-074: the same for a model of `unit` at `pose`.
[[nodiscard]] bool in_base_contact_with_enemy(const GameState& state, const Unit& unit, const BasePose& pose);

// ---- 12.03 Pile-in move ----

// 12.03 / 12.08 Before Moving, "If your unit is engaged": M114 (D-116): 23.02: unless the unit can FLY, AIRCRAFT units
// are ignored for selecting enemy units, so a unit engaged with AIRCRAFT units alone selects as if it were unengaged
// (own decision). Without AIRCRAFT units it is is_engaged.
[[nodiscard]] bool engaged_for_selection(const GameState& state, const Unit& unit);

// 12.03 Eligible If (it is the Fight phase): engaged, made a charge move this turn, or selected to make
// an overrun fight this phase. M114 (D-116): never an AIRCRAFT unit (23.02).
[[nodiscard]] bool eligible_to_pile_in(const GameState& state, const Unit& unit);

// 12.03 Before Moving: the enemy units that can be pile-in targets. If the unit is engaged, exactly the
// units it is engaged with (all of them must be selected); otherwise those within 5".
[[nodiscard]] std::vector<UnitId> pile_in_target_options(const GameState& state, const Unit& unit);

// 12.03 Before Moving: why `targets` is not a valid pile-in target selection, or nullopt.
[[nodiscard]] std::optional<std::string> pile_in_targets_problem(const GameState& state, const Unit& unit,
                                                                 std::span<const UnitId> targets);

// ---- 12.04-12.06 Fight ----

// 12.04: not already selected to fight this phase, and engaged, engaged at the start of the Fight step,
// made a charge move this turn, or became eligible through an Engaging Consolidation (12.08).
[[nodiscard]] bool eligible_to_fight(const GameState& state, const Unit& unit);

// 12.05 / 12.06 Eligible If, and the Appendix FAQ (an overrun fight needs the unit to be eligible to
// fight). Rule-cited problem, or nullopt.
[[nodiscard]] std::optional<std::string> fight_type_problem(const GameState& state, const Unit& unit,
                                                            FightType type);

// Appendix: `side` may pass if it has units eligible to fight and all of them are more than 5" from
// every enemy unit.
[[nodiscard]] bool may_pass_fight(const GameState& state, Side side);

// ---- 12.08 Consolidation move ----

// 12.08 Before Moving: the first mode that applies (Ongoing if engaged, Engaging if within 3" of an
// enemy unit, Objective if within 3" of one or more of the mission's objectives, M90, D-091), or nullopt if none does
// (09 sidebar: it cannot make the move). Without a mission there is no Objective mode (D-022).
[[nodiscard]] std::optional<ConsolidationMode> consolidation_mode(const GameState& state, const Unit& unit);

// The enemy units the mode selects from: Ongoing, every engaged unit (all must be selected); Engaging,
// those within 3" (one or more); Objective, none.
[[nodiscard]] std::vector<UnitId> consolidation_target_options(const GameState& state, const Unit& unit);
// M90 (D-091): the objectives Objective Consolidation selects one from (indices into the mission's objectives, those
// within 3" of the unit, 14.01 measuring to the closest part of the area); empty in the other modes.
// M174b (D-189, MV4): and, by a rule, those of a unit whose mode is Ongoing or Engaging (objective_mode_regardless).
[[nodiscard]] std::vector<std::size_t> consolidation_objective_options(const GameState& state, const Unit& unit);
// M174b (D-189, MV4): `unit` meets another mode's conditions and a record lets it select the objective consolidation
// mode regardless of its Before Moving restrictions (Establish Supremacy).
[[nodiscard]] bool objective_mode_regardless(const GameState& state, const Unit& unit);

// 12.08 Eligible If (was eligible to fight this phase), not consolidated this step, and a mode applies.
[[nodiscard]] bool eligible_to_consolidate(const GameState& state, const Unit& unit);

// 12.08 Before Moving: the selected enemy units and objective must fit the mode (rule-cited problem, or nullopt).
// Ongoing and Engaging select enemy units and no objective; Objective (M90, D-091) selects one objective within 3" and
// no enemy unit.
[[nodiscard]] std::optional<std::string> consolidation_choice_problem(const GameState& state, const Unit& unit,
                                                                      std::span<const UnitId> targets,
                                                                      std::optional<std::size_t> objective);

// 12.08 Objective Consolidation While Moving (M90, D-091): a moved model must end within range of the selected
// objective, or closer to it than at its start (edge to edge to the area's closest part, 14.01). As
// ends_closer_to_unit (D-074 part 2), a turn does not count as moving closer.
// TODO(if-possible): 12.08 "within range of the selected objective if possible, or closer to it if not": the player
// may take closer when within range was possible.
[[nodiscard]] bool ends_within_or_closer_to_objective(const BasePose& start, const BasePose& end,
                                                      const ObjectiveArea& area);

// ---- shared While / After Moving checks (12.03, 12.08; D-022) ----

// Each model that is moved must end its move closer to the closest of `targets` (measured from its
// start position, edge to edge; any unit tied for closest counts, D-010). The model keeps its current facing.
[[nodiscard]] bool ends_closer_to_closest_target(const GameState& state, const Model& model, const Position& start,
                                                 const Position& end, std::span<const UnitId> targets);
// D-074 part 2 (M65): the same for a base that may turn, from the `start` pose to the `end` pose. The closest target is
// judged from the start pose (D-022); a rotation does not count as moving closer (agreed): the end must be closer than
// the start measured both at the start facing and at the end facing (ends_closer_to_unit, charge.hpp).
[[nodiscard]] bool ends_closer_to_closest_target(const GameState& state, const BasePose& start, const BasePose& end,
                                                 std::span<const UnitId> targets);

// 12.03 / 12.08 Ongoing After Moving: each model that started the move engaged with an enemy unit is
// still engaged with that unit. `starts` are the models' start positions and facings. Rule-cited problems.
[[nodiscard]] std::vector<std::string> still_engaged_problems(const GameState& state, const Unit& unit,
                                                              std::span<const ModelStart> starts,
                                                              std::string_view rule);

// ---- 04.01 / 04.02 While Fighting (D-021), 24.11 [EXTRA ATTACKS] (D-071) ----

// Every rule problem with `declarations` for `unit`. Rule-cited; empty means valid. Each engaged model that
// can make melee attacks declares one melee weapon (04.01), or, if it has [EXTRA ATTACKS] weapons, each of
// those plus at most one other melee weapon (24.11; the other is optional, 24.11.01, D-093; weapons refused under
// D-069 / D-026 / D-071 count as absent). A weapon is declared once; to attack several units it splits its attacks (04.02).
[[nodiscard]] std::vector<std::string> melee_problems(const GameState& state, const Unit& unit,
                                                      std::span<const MeleeDeclaration> declarations);

// Can any model of `unit` make a melee attack now (has a melee weapon and an enemy unit engaged with it)?
[[nodiscard]] bool can_make_melee_attacks(const GameState& state, const Unit& unit);

// Every single-target declaration a model may make (each melee weapon, profile and engaged enemy unit,
// with all of the weapon's attacks), in model order. For clients and random play. A model offered an
// [EXTRA ATTACKS] weapon (is_extra_attacks_weapon, attacks.hpp) must declare one option of each of those
// weapons, plus one option of one other weapon if it is offered one (24.11).
[[nodiscard]] std::vector<MeleeDeclaration> melee_options(const GameState& state, const Unit& unit);

// M102 (D-104): 04.01 Select Weapons for melee weapons with a random A, whose A is rolled before Select Targets (04.02):
// every (model, weapon, profile) of an engaged model of `unit` with a usable melee profile with a random A, in model
// order; the template the engine offers (each model's [EXTRA ATTACKS] ones and its first other one, one profile per
// weapon); and why `weapons` is not a valid selection (rule-cited), or nullopt. Once the unit fighting has selected and
// rolled them (FightInProgress::random_attacks), melee_options offers each with its rolled A and keeps a model that
// selected one other than an [EXTRA ATTACKS] weapon to it.
[[nodiscard]] std::vector<MeleeWeaponChoice> random_attack_weapon_options(const GameState& state, const Unit& unit);
[[nodiscard]] std::vector<MeleeWeaponChoice> default_random_attack_weapons(const GameState& state, const Unit& unit);
[[nodiscard]] std::optional<std::string> random_attack_weapons_problem(const GameState& state, const Unit& unit,
                                                                       std::span<const MeleeWeaponChoice> weapons);

// M203 (D-233, ST3): why `model` of `unit`, making melee attacks with `profile`, can't target `target` under its unit's
// "only_target" block of melee attacks (ENGINE OF WRATH: only the units it lists; with "if_eligible", only while one of
// them is an eligible target for that profile), or nullopt. Read at the declaration and for 04.03.03's new targets.
[[nodiscard]] std::optional<std::string> melee_only_target_reason(const GameState& state, const Unit& unit,
                                                                  const Model& model, const WeaponProfile& profile,
                                                                  UnitId target);

// 04.02 Select Targets: the WeaponSelections for valid declarations (one per target; split attacks
// recorded as declared_attacks). Precondition: melee_problems is empty.
[[nodiscard]] std::vector<WeaponSelection> make_melee_selections(const GameState& state,
                                                                 std::span<const MeleeDeclaration> declarations);

}  // namespace wh40k::core
