#pragma once

// M145 (D-147): a model's characteristics in play (02.01), read through the modifier pipeline (02.02.01). Every rule
// reads a model's M, T, Sv, InSv, W, Ld and OC here, never `Model::characteristics` directly: the datasheet's values
// are the base, and the modifiers come from the rules that apply (01.07's battle-shock; since M146 the records', through
// the forms that take the state).
//
// D-147 (own decision): the queries take the unit and the model (01.07's source is the unit's). M146 (D-148): the forms
// that take the state add the records in play (record_characteristic_effects: modifiers and 02.02.02's ignoring); every
// rule in the engine reads those. The forms without the state see the core sources only (the same with army rules off),
// for code that has no state (tests, the unit's own data). W is not modified by a record (D-148, own decision).

#include <optional>

#include "core/model/unit.hpp"
#include "core/rules/modifier_pipeline.hpp"

namespace wh40k::core {

// Each with the modifiers that apply; `none` for a characteristic of '-'.
[[nodiscard]] ModifiedDistance model_move(const Unit& unit, const Model& model);  // only when the model has an M
[[nodiscard]] Modified model_toughness(const Unit& unit, const Model& model);
[[nodiscard]] Modified model_save(const Unit& unit, const Model& model);
[[nodiscard]] Modified model_invuln_save(const Unit& unit, const Model& model);
[[nodiscard]] Modified model_wounds(const Unit& unit, const Model& model);
[[nodiscard]] Modified model_leadership(const Unit& unit, const Model& model);
[[nodiscard]] Modified model_objective_control(const Unit& unit, const Model& model);

// The values alone, as the rules read them ('-' is nullopt).
[[nodiscard]] std::optional<float> move_mm(const Unit& unit, const Model& model);  // M; '-': can't move (02.02)
[[nodiscard]] int toughness(const Unit& unit, const Model& model);
[[nodiscard]] std::optional<int> save_characteristic(const Unit& unit, const Model& model);
[[nodiscard]] std::optional<int> invuln_save_characteristic(const Unit& unit, const Model& model);
[[nodiscard]] int wounds_characteristic(const Unit& unit, const Model& model);
[[nodiscard]] std::optional<int> leadership_characteristic(const Unit& unit, const Model& model);
[[nodiscard]] std::optional<int> objective_control_characteristic(const Unit& unit, const Model& model);

struct GameState;
[[nodiscard]] ModifiedDistance model_move(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] Modified model_toughness(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] Modified model_save(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] Modified model_invuln_save(const GameState& state, const Unit& unit, const Model& model);
// M161 (D-167, G3): Sv and InSv against an attack of a type: with the records' modifiers of that type's attacks too.
[[nodiscard]] Modified model_save(const GameState& state, const Unit& unit, const Model& model, WeaponKind attack);
[[nodiscard]] Modified model_invuln_save(const GameState& state, const Unit& unit, const Model& model, WeaponKind attack);
// M174 (D-187, SV1): against attacks of a type, Psychic Attacks or the attacks of some models.
[[nodiscard]] Modified model_save(const GameState& state, const Unit& unit, const Model& model, const SaveAgainst& attack);
[[nodiscard]] Modified model_invuln_save(const GameState& state, const Unit& unit, const Model& model,
                                         const SaveAgainst& attack);
[[nodiscard]] Modified model_leadership(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] Modified model_objective_control(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] std::optional<float> move_mm(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] int toughness(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] std::optional<int> save_characteristic(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] std::optional<int> invuln_save_characteristic(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] std::optional<int> leadership_characteristic(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] std::optional<int> objective_control_characteristic(const GameState& state, const Unit& unit,
                                                                  const Model& model);

// 02.02: a model that has lost one or more wounds (fewer wounds left than its W).
[[nodiscard]] bool is_wounded(const Unit& unit, const Model& model);

}  // namespace wh40k::core
