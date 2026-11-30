#pragma once

// M114 (D-116): 23 Aircraft, as read-only queries: which units and models are AIRCRAFT, the moves they may make (23.02),
// the enemy units a pile-in, consolidation or surge move ignores (23.02), a unit engaged solely with AIRCRAFT units
// (23.02), and who may charge and fight whom (23.04). The engine applies them (engine/movement.cpp, engine/fight.cpp,
// engine/charge.cpp, engine/surging.cpp, engine/reserves.cpp); 23.01's placing in reserves is the loader's and the army
// list's (data/).

#include <string>

#include "core/model/unit.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::core {

// 23: an AIRCRAFT unit is one with an AIRCRAFT model (has_keyword, app 02.05.01; an attached unit through any of its
// models, D-109).
[[nodiscard]] bool is_aircraft(const Unit& unit);

// 23.02 "its models can be moved through AIRCRAFT models": the model has the AIRCRAFT keyword itself (model_has_keyword,
// 19.03).
[[nodiscard]] bool model_is_aircraft(const Unit& unit, const Model& model);

// 23.02: "Each time a unit makes a pile-in, consolidation or surge move, unless that unit can FLY, ... ignore AIRCRAFT
// units for the purposes of selecting enemy units and determining the closest enemy unit": does `mover` (making one of
// those moves) ignore `enemy`? (`enemy` is an AIRCRAFT unit and `mover` can't FLY, 21.03.)
[[nodiscard]] bool ignores_as_aircraft(const Unit& mover, const Unit& enemy);

// 23.02: "Being engaged solely with one or more AIRCRAFT units does not prevent a unit from being eligible to make a
// normal or advance move": the unit is engaged, and every enemy unit it is engaged with is an AIRCRAFT unit.
[[nodiscard]] bool engaged_solely_with_aircraft(const GameState& state, const Unit& unit);

// 23.02 "AIRCRAFT units are only eligible to make an ingress move (20.04); they are not eligible to make any other type
// of move": the reason `unit` can't make a move of `move` (its name, e.g. "normal"), or nothing if it isn't AIRCRAFT.
[[nodiscard]] std::optional<std::string> aircraft_move_problem(const Unit& unit, std::string_view move);

// 23.04: may `model` of `attacker` make melee attacks that target `target`? "AIRCRAFT units ... can only make melee
// attacks that target FLYING units" and "only FLYING models can make melee attacks that target AIRCRAFT units". The
// rule-cited reason if not, or nothing.
[[nodiscard]] std::optional<std::string> aircraft_melee_problem(const Unit& attacker, const Model& model,
                                                                const Unit& target);

// 23.04 "Only FLYING units can select AIRCRAFT units as a charge target": may `unit` select `target`?
[[nodiscard]] bool may_select_as_charge_target(const Unit& unit, const Unit& target);

}  // namespace wh40k::core
