#pragma once

#include <span>
#include <string>
#include <string_view>

#include "core/model/unit.hpp"

namespace wh40k::core {

// M146 (D-148): a record's grant to a model applies while one of its source models is in the unit (19.04, 22.04).
// M161 (D-167): a conditional grant (GrantedRule::effect) is never in effect here: grant_holds_now reads it with the state.
[[nodiscard]] bool granted_in_effect(const Unit& unit, const GrantedRule& g);

// 02.05: does the unit have this keyword? Case-insensitive; faction keywords count too.
// D-109 (M107): 19.03 / app 02.05.01 / FAQ Q51: an attached unit has a keyword while one of its models has it
// (model_has_keyword); one with no model left has every part's keywords (D-109 part 5).
[[nodiscard]] bool has_keyword(const Unit& unit, std::string_view keyword);

// D-109 (M107): 19.03 "models in an attached unit do not gain the keywords of other models in that unit": the keywords
// of the model's own datasheet (its part's; the unit's for a bodyguard model or a unit that isn't attached).
// M139 (D-141): 25.04: WARLORD is the keyword of the one model that gained it (Model::warlord), never a datasheet's.
[[nodiscard]] bool model_has_keyword(const Unit& unit, const Model& model, std::string_view keyword);

// 24.01 / app 02.05.01 (M99, D-101): does the unit have any one of these keywords (a series separated by slashes means
// any one of them)? A keyword's singular and plural are alike ("Vehicle" / "Vehicles"), as is_explosives_or_grenades.
[[nodiscard]] bool has_any_keyword(const Unit& unit, std::span<const std::string> keywords);

// Keyword checks for one model (Mixed Keywords in Units, Rules Appendix; app 02.05.01): the model's own keywords
// (model_has_keyword; D-109, M107: an attached unit's leader has its own).
[[nodiscard]] bool is_character(const Unit& unit, const Model& model);
[[nodiscard]] bool is_monster_or_vehicle(const Unit& unit, const Model& model);
// D-099 (M97): 15.05's EXPLOSIVES/GRENADES model: either keyword, singular or plural alike (app 02.05.01 Using Keywords).
[[nodiscard]] bool is_explosives_or_grenades(const Unit& unit, const Model& model);

// Rules Appendix, Destroyed: when every model in a unit has been destroyed, that unit is destroyed.
// Destroyed models are removed from Unit::models.
[[nodiscard]] bool is_destroyed(const Unit& unit);

}  // namespace wh40k::core
