#pragma once

// 10 Shooting phase rules as pure queries over GameState: which units may shoot (10.02, 09.06,
// 09.07), which shooting types they may make (10.04-10.06), which weapons and targets each model
// may select (04.01, 04.02, 06.01, 24.04, 24.07, 24.27) and the attack facts for 24.16 [HEAVY].
// The engine's Shoot action (engine/shooting.cpp) validates with these and then resolves the attacks
// through engine/attack_flow.hpp.

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/rules/attack_types.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/state/game_state.hpp"
#include "core/rules/weapon_abilities.hpp"

namespace wh40k::core {

// 10.02: why `unit` cannot be selected to shoot now (on the battlefield, not already selected to
// shoot this phase, not fallen back this turn, 09.07), or nullopt if it can. Rule-cited.
[[nodiscard]] std::optional<std::string> unit_shoot_problem(const GameState& state, const Unit& unit);

// 10.04-10.06 Eligible If: why `unit` cannot make `type`, or nullopt if it can. Rule-cited.
[[nodiscard]] std::optional<std::string> shooting_type_problem(const GameState& state, const Unit& unit,
                                                               ShootingType type);

// The shooting types `unit` is eligible to make, in 10.02 order. Empty if the unit can't shoot.
[[nodiscard]] std::vector<ShootingType> eligible_shooting_types(const GameState& state, const Unit& unit);

// 06.01: is any model of `target` visible to `observer` (Unit Visible)? Models in the observer's unit
// and in `target` are ignored; every other model can block.
[[nodiscard]] bool unit_visible_to_model(const GameState& state, const Model& observer, const Unit& target);

// M101 (D-103): 06.01 Model Visible, for 24.28 [PRECISION]: `observer` can see the model `observed` of `observed_unit`
// (past the models of other units, and with terrain 13.07, 13.09-13.11), as unit_visible_to_model judges each model.
[[nodiscard]] bool model_visible_to_model(const GameState& state, const Model& observer, const Unit& observed_unit,
                                          const Model& observed);

// M101 (D-103): 24.19: does the unit have a ranged weapon profile with [INDIRECT FIRE] (10.07's ELIGIBLE IF)?
[[nodiscard]] bool has_indirect_fire_weapon(const Unit& unit);
// M161 (D-167, G2): with the [INDIRECT FIRE] a record grants now (Warp Rift Firepower).
[[nodiscard]] bool has_indirect_fire_weapon(const GameState& state, const Unit& unit);
// M161 (D-167, G2): whether 10.07's "remained stationary this turn" is recorded for the unit: it has an [INDIRECT FIRE]
// weapon, or a record of its side could grant one later in the turn (only then, so every other state is as before).
[[nodiscard]] bool may_shoot_indirect(const GameState& state, const Unit& unit);
// 10.07 "the target is visible to one or more friendly units": a model of any unit of `side` can see `target` (06.01
// with terrain, as shooting judges it).
[[nodiscard]] bool unit_visible_to_side(const GameState& state, Side side, const Unit& target);

// 04.02: is `target` within the profile's range of `model` (some model of the target within range,
// edge to edge, D-009)?
[[nodiscard]] bool target_within_range(const Model& model, const WeaponProfile& profile, const Unit& target);
// M174b (D-189, WA3): within a Range given in mm (record_weapon_range_mm's).
[[nodiscard]] bool target_within_range_mm(const Model& model, std::optional<float> range_mm, const Unit& target);

// Every rule problem with `shots` for `unit` shooting with `type` (04.01, 04.02, 06.01, 10.05, 10.06,
// 24.07, D-016; D-069: a random A or D is rolled). Rule-cited; empty means the declarations are valid. Does not check the unit or
// shooting type themselves (see unit_shoot_problem / shooting_type_problem).
[[nodiscard]] std::vector<std::string> shot_problems(const GameState& state, const Unit& unit, ShootingType type,
                                                     std::span<const ShotDeclaration> shots);

// Every single declaration that would be valid on its own for `unit` making `type` (one per model,
// weapon, profile and target), in model, weapon, profile, target order. For clients and random play:
// combining options can still break 24.07 or select one weapon twice.
[[nodiscard]] std::vector<ShotDeclaration> shot_options(const GameState& state, const Unit& unit,
                                                        ShootingType type);

// M54: !shot_options(state, unit, type).empty(), stopping at the first valid declaration (D-004 / D-016:
// legal_actions offers a Shoot template only for a unit and type with one).
[[nodiscard]] bool has_shot_option(const GameState& state, const Unit& unit, ShootingType type);

// 24.16 [HEAVY] and the other attack facts for `unit` shooting now.
[[nodiscard]] AttackContext shooting_context(const GameState& state, const Unit& unit,
                                             ShootingType type = ShootingType::Normal);

// M145 (D-147): the facts 10.06's and 17.03's -1 to hit read, and the rules that apply (in that order), shared by
// make_weapon_selections and the bot's hypothetical volleys. 24.29 [PSYCHIC] is the caller's (no rule for it).
struct HitRuleFacts {
    bool close_quarters_monster_vehicle_model = false;  // close-quarters shooting by a MONSTER/VEHICLE model
    bool target_engaged_monster_vehicle = false;        // the target is an engaged enemy MONSTER/VEHICLE unit
    bool close_quarters_at_engaged = false;             // a [CLOSE-QUARTERS] weapon at a unit its unit is engaged with
    // M168b (D-175): the target is within Engagement Range only of FORTIFICATIONs holding the hand-written rule (and
    // the weapon is no [PISTOL]): -1 to hit; a close_quarters block lifts 10.06's -1 (Siege Shield).
    bool fortification_target = false;
    bool no_close_quarters_penalty = false;
};
[[nodiscard]] std::vector<HitModifierRule> hit_modifier_rules_for(const HitRuleFacts& facts);

// M145 (D-147): whether the benefit of cover can apply against this weapon's attacks at all: not an [IGNORES COVER]
// weapon (24.18) and not one that ignores the worsened BS (24.29 [PSYCHIC]).
[[nodiscard]] bool cover_can_apply(const WeaponAbilities& weapon);

// M210 (D-240, LA4): "each unit within 6\" of the centre of its Deathstrike Target marker" (D-009: any part of any of its
// models' bases): the units a Plasma Warhead fired at a marker centred at `marker` makes attacks at. M211 (D-241): public
// for the client's preview and the bot.
inline constexpr float kPlasmaWarheadIn = 6.0f;
[[nodiscard]] bool within_plasma_warhead(const Position& marker, const Unit& unit);
// M210 (D-240, LA4): the declarations as their attacks are resolved: a Plasma Warhead's is made for each unit of either
// side within 6" of the centre of its marker ("rolling for each unit ... individually"), the enemy's first and its own
// last; any other as it is.
[[nodiscard]] std::vector<ShotDeclaration> resolved_shots(const GameState& state, const Unit& unit,
                                                          std::span<const ShotDeclaration> shots);

// 04.02 Select Targets: turns valid declarations into WeaponSelections, recording the Select Targets
// facts (24.05, 24.30) and the 10.06 MONSTER/VEHICLE hit roll penalty. Precondition: shot_problems
// is empty.
[[nodiscard]] std::vector<WeaponSelection> make_weapon_selections(const GameState& state, const Unit& unit,
                                                                  ShootingType type,
                                                                  std::span<const ShotDeclaration> shots);

// M203 (D-233, ST3): a rule's shooting allows `model`'s `weapon` (its RuleShooting's models and weapons; true for any
// other unit's shooting).
[[nodiscard]] bool rule_shooting_allows(const GameState& state, UnitId unit, const Model& model, const Weapon& weapon);

}  // namespace wh40k::core
