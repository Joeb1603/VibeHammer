#pragma once

// M145 (D-147): a model's characteristics in play (02.01), read through the modifier pipeline (02.02.01). Every rule
// reads a model's M, T, Sv, InSv, W, Ld and OC here, never `Model::characteristics` directly: the datasheet's values
// are the base, and the modifiers come from the rules that apply (in M145 only 01.07's battle-shock; records add theirs
// from M146, which threads the state's army rules in).
//
// D-147 (own decision): the queries take the unit and the model (01.07's source is the unit's); the state's records join
// them in M146.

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

// 02.02: a model that has lost one or more wounds (fewer wounds left than its W).
[[nodiscard]] bool is_wounded(const Unit& unit, const Model& model);

}  // namespace wh40k::core
