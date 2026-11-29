#pragma once

// D-109 (M107): queries over an attached unit's parts (19.01-19.04). An attached unit is one Unit whose `attached`
// lists the leader and support units leading it; its own name, keywords and abilities are the bodyguard unit's, and a
// model in no part of `attached` is a bodyguard model. Each is exactly the unit's own for a unit that isn't attached.

#include <string>
#include <vector>

#include "core/model/unit.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

[[nodiscard]] inline bool is_attached(const Unit& unit) { return !unit.attached.empty(); }

// The leader or support part `model` belongs to; nullptr for a bodyguard model or a unit that isn't attached.
[[nodiscard]] const AttachedUnit* attached_part_of(const Unit& unit, ModelId model);

// 19.02: a bodyguard model (every model of a unit that isn't attached).
[[nodiscard]] bool is_bodyguard_model(const Unit& unit, ModelId model);

// 19.04 (D-109 part 5): the core abilities a model has: its own datasheet's (its part's; the unit's for a bodyguard
// model), as 24.08 and 24.12 read them ("a model with this ability").
[[nodiscard]] const std::vector<AbilityText>& model_abilities(const Unit& unit, const Model& model);

// 19.01: the leader or support part of `role`, nullptr when the unit has none.
[[nodiscard]] const AttachedUnit* attached_part(const Unit& unit, AttachedRole role);

// The bodyguard part's points and starting wounds (D-076, per part): the unit's less its leading parts'.
[[nodiscard]] int bodyguard_points(const Unit& unit);
[[nodiscard]] int bodyguard_starting_wounds(const Unit& unit);

// The part's models still in the unit (19.04: until "the last model in that leader/support unit is destroyed").
[[nodiscard]] int models_left(const Unit& unit, const AttachedUnit& part);
[[nodiscard]] int bodyguard_models_left(const Unit& unit);

// The attached unit's name for display: the bodyguard's, then each part's ("Legionaries + Chaos Lord"); the unit's
// name when it isn't attached.
[[nodiscard]] std::string attached_unit_name(const Unit& unit);

// "leader" / "support".
[[nodiscard]] const char* role_name(AttachedRole role);

// Corrupt data (throws DataError): more than one leader or one support part (24.22, 24.34), a part without models, or a
// model id in two parts. (A part's ids are its models as set up, so a destroyed model's id stays in it.)
void check_attached_parts(const Unit& unit);

}  // namespace wh40k::core
