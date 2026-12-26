#pragma once

// D-114 (M112): the pure queries behind 15.03 Epic Challenge and 15.10 Smokescreen: the CHARACTER models Epic Challenge
// can select, whether it can do something (D-097's ruling: a window is offered only when the stratagem can do
// something), the SMOKE units, and Smokescreen's benefit of cover for one attacking model and one target unit.
// Read-only: the engine, the client and the bots use the same functions (D-024).

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// D-114 (own decision): 15.03 can do something only if an enemy unit with a CHARACTER model is within 5" of the unit
// (12.03's pile-in targets of an overrun fight; a normal fight's targets are engaged, within 2"): the only units its
// melee attacks can target this fight.
inline constexpr float kEpicChallengeReachInches = 5.0f;

// 15.03 EFFECT: "Select one CHARACTER model in your unit": the unit's CHARACTER models (02.05.01: a model's own
// keywords, D-109) with one or more melee weapon profiles that do not already have [PRECISION] (D-114: for the others
// the effect does nothing), in model order.
[[nodiscard]] std::vector<ModelId> epic_challenge_models(const Unit& unit);

// 15.03 TARGET ("That CHARACTER unit") and D-097's ruling, for `unit` just selected to fight: why it can't be targeted,
// or nullopt. A CHARACTER unit is one with a CHARACTER model (02.05.01); one of them must be selectable
// (epic_challenge_models), and an enemy unit with a CHARACTER model must be within 5" (kEpicChallengeReachInches).
[[nodiscard]] std::optional<std::string> epic_challenge_problem(const GameState& state, const Unit& unit);

// 15.10 TARGET: a SMOKE unit (02.05.01: one or more of its models has the keyword).
[[nodiscard]] bool is_smoke_unit(const Unit& unit);

// 15.10 TARGET and D-097's ruling, for `unit` at the start of the opponent's Shooting phase: why it can't be targeted,
// or nullopt. It must be a SMOKE unit, and (D-114, own decision) an enemy unit must be able to shoot this phase (on the
// battlefield, eligible to shoot by 10.02, with a ranged weapon).
[[nodiscard]] std::optional<std::string> smokescreen_problem(const GameState& state, const Unit& unit);

// 15.10 EFFECT, for one attack by `attacker` at `target`: "each time an attack targets either your SMOKE unit, or a unit
// that is not fully visible to the attacking model because of one or more models in your SMOKE unit, the target has the
// benefit of cover against that attack (13.08)". True when `target` is a unit with Smokescreen this phase, or when a
// unit of the target's side with Smokescreen (other than the target) has models that stop one or more models of
// `target` being fully visible to `attacker` (06.01 Unit Fully Visible: every model; D-114: the SMOKE models' bases as
// the only blockers, as D-088 judges terrain alone for 13.08).
[[nodiscard]] bool smokescreen_cover(const GameState& state, const Model& attacker, const Unit& target);

// M168b (D-175): Malign Cover (the hand-written "malign_cover"), for the attacks of `attacking` at `target`: a unit of
// the target's side with the rule (the Noctilith Crown, other than the target) has models that stop one or more models
// of `target` being fully visible to every model of `attacking` ("not fully visible to every model in the attacking
// unit": one attacking model screened is enough; Codex review) (own decision: decided when the targets are selected and
// judged for the unit, as 15.10's Smokescreen, D-114, with the rule's models' bases as the only blockers).
[[nodiscard]] bool malign_cover(const GameState& state, const Unit& attacking, const Unit& target);

// M181 (D-198, F7): Selfless Protector (the hand-written "selfless_protector"), for the ranged attacks of `attacking`
// at `target`, an IMPERIAL KNIGHTS unit: the record of a unit of the target's side with the rule (the Knight Defender,
// other than the target) whose models stop `model` (absent: one or more models of `target`) being fully visible to
// every model of `attacking` (one attacking model screened is enough, as Malign Cover), or nullopt. Its benefit of
// cover is decided when the targets are selected (for the unit, 13.08: every model screened or meeting 13.08's own
// conditions; the review of M181); its 4+ invulnerable save for each model the attack is allocated to (05.03's
// groups).
[[nodiscard]] std::optional<std::uint32_t> selfless_protector(const GameState& state, const Unit& attacking,
                                                             const Unit& target, const Model* model = nullptr);

// M203 (D-233, CV1): the records' "screen" blocks, for a ranged attack of `attacker` (a model of `attacking`) at
// `target`: whether the target has the benefit of cover against it. A block of a unit of the target's side (the
// effect's unit, other than the target unless "self") screens a model of its `models` filter: without "per_model",
// 15.10's reading (the target is the effect's unit itself with "self", or one or more of its models of `models` is not
// fully visible to `attacker` because of the effect's models); with "per_model", Selfless Protector's (D-198: every
// model of `target` is one of `models` not fully visible to one or more models of `attacking` because of the effect's
// models, or meets 13.08's own conditions, `meets_cover`, and one at least is screened). Only blocks with "cover".
[[nodiscard]] bool record_screen_cover(const GameState& state, const Unit& attacking, const Model& attacker,
                                       const Unit& target, const std::function<bool(const Model&)>& meets_cover);
// M203 (D-233, CV1): the best invulnerable save a "screen" block with "invuln" gives `model` (of `target`) against a
// ranged attack of `attacking`, with its record; nullopt: none. Screened as above: by 15.10's reading, one or more of
// the target's `models` not fully visible to the attacking model `attacker` (any of `attacking`'s when not known; Codex
// on PR 204); with "per_model", `model` itself one of them, not fully visible to one or more attacking models.
struct ScreenInvuln {
    std::uint32_t record = 0;
    int invuln = 0;
};
[[nodiscard]] std::optional<ScreenInvuln> record_screen_invuln(const GameState& state, const Unit& attacking,
                                                               const Unit& target, const Model& model,
                                                               std::optional<ModelId> attacker = std::nullopt);

}  // namespace wh40k::core
