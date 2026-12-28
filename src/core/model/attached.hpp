#pragma once

// D-109 (M107): queries over an attached unit's parts (19.01-19.04). An attached unit is one Unit whose `attached`
// lists the leader and support units leading it; its own name, keywords and abilities are the bodyguard unit's, and a
// model in no part of `attached` is a bodyguard model. Each is exactly the unit's own for a unit that isn't attached.
// M210 (D-240, LA1): `attached` lists the units that joined it too (AttachedRole::Joined): a joined unit counts as part
// of the unit it joined, the unit's own body (its models are bodyguard models) or, with `joined_to`, a leader's part. Its
// models keep their own datasheet's keywords and abilities (attached_part_of), as every part's do.

#include <string>
#include <vector>

#include "core/model/unit.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// 19.01: a leader or support unit leads it (a unit that others only joined is no attached unit, D-240).
[[nodiscard]] bool is_attached(const Unit& unit);

// The leader, support or joined part `model` belongs to; nullptr for a model of the unit's own datasheet.
[[nodiscard]] const AttachedUnit* attached_part_of(const Unit& unit, ModelId model);
// The leader or support part `model` counts as part of: its own, or the one its unit joined; nullptr for a bodyguard
// model (a model that joined the unit's body included) or a unit that isn't attached.
[[nodiscard]] const AttachedUnit* leading_part_of(const Unit& unit, ModelId model);

// 19.02: a bodyguard model (every model of a unit that isn't attached; not leading_part_of).
[[nodiscard]] bool is_bodyguard_model(const Unit& unit, ModelId model);

// 19.04 (D-109 part 5): the core abilities a model has: its own datasheet's (its part's; the unit's for a bodyguard
// model), as 24.08 and 24.12 read them ("a model with this ability").
[[nodiscard]] const std::vector<AbilityText>& model_abilities(const Unit& unit, const Model& model);

// 19.01: the leader or support part of `role`, nullptr when the unit has none.
[[nodiscard]] const AttachedUnit* attached_part(const Unit& unit, AttachedRole role);

// The points and starting wounds of the unit's own datasheet (D-076, per part): the unit's less its other parts'.
[[nodiscard]] int bodyguard_points(const Unit& unit);
[[nodiscard]] int bodyguard_starting_wounds(const Unit& unit);

// The part's models still in the unit (19.04: until "the last model in that leader/support unit is destroyed").
[[nodiscard]] int models_left(const Unit& unit, const AttachedUnit& part);
[[nodiscard]] int bodyguard_models_left(const Unit& unit);

// The attached unit's name for display: the bodyguard's, then each part's ("Legionaries + Chaos Lord"); the unit's
// name when it isn't attached.
[[nodiscard]] std::string attached_unit_name(const Unit& unit);

// "leader" / "support" / "joined".
[[nodiscard]] const char* role_name(AttachedRole role);

// Corrupt data (throws DataError): more than one support part or four leader parts (24.22, 24.34; M210, D-240: a rule may
// let more than one Leader unit lead a unit, at most four: LeaderLimit), a part without models, a model id in two parts,
// or a joined part whose `joined_to` is no leader or support part. (A part's ids are its models as set up, so a destroyed
// model's id stays in it.)
void check_attached_parts(const Unit& unit);

}  // namespace wh40k::core
