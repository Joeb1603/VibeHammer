#pragma once

// JSON for engine actions and events (and the roll/result types events carry).
// Actions and events are encoded as {"kind": "<name>", ...fields}; events also carry "rule".

#include <nlohmann/json.hpp>

#include "core/engine/actions.hpp"
#include "core/engine/events.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/serialization/json.hpp"

namespace wh40k::core {

void to_json(Json& j, const TwoD6& v);
void from_json(const Json& j, TwoD6& v);
void to_json(Json& j, const LeadershipRoll& v);
void from_json(const Json& j, LeadershipRoll& v);
void to_json(Json& j, const BattleShockRoll& v);
void from_json(const Json& j, BattleShockRoll& v);
void to_json(Json& j, const HazardRolls& v);
void from_json(const Json& j, HazardRolls& v);
void to_json(Json& j, const MortalWoundsResult& v);
void from_json(const Json& j, MortalWoundsResult& v);

void to_json(Json& j, HitOutcome v);
void from_json(const Json& j, HitOutcome& v);
void to_json(Json& j, const HitRoll& v);
void from_json(const Json& j, HitRoll& v);
void to_json(Json& j, const HitRolls& v);
void from_json(const Json& j, HitRolls& v);
void to_json(Json& j, WoundOutcome v);
void from_json(const Json& j, WoundOutcome& v);
void to_json(Json& j, const WoundRoll& v);
void from_json(const Json& j, WoundRoll& v);
void to_json(Json& j, const WoundRolls& v);
void from_json(const Json& j, WoundRolls& v);
void to_json(Json& j, const WoundReroll& v);
void from_json(const Json& j, WoundReroll& v);
void to_json(Json& j, SaveOutcome v);
void from_json(const Json& j, SaveOutcome& v);
void to_json(Json& j, const SaveCheck& v);
void from_json(const Json& j, SaveCheck& v);
void to_json(Json& j, const DamageResult& v);
void from_json(const Json& j, DamageResult& v);
void to_json(Json& j, const SaveStep& v);
void from_json(const Json& j, SaveStep& v);
void to_json(Json& j, const InflictDamageResult& v);
void from_json(const Json& j, InflictDamageResult& v);
void to_json(Json& j, const DevastatingStep& v);  // D-101 (24.10)
void from_json(const Json& j, DevastatingStep& v);
void to_json(Json& j, const DevastatingWoundsResult& v);
void from_json(const Json& j, DevastatingWoundsResult& v);
void to_json(Json& j, const FiringDeckWeapon& v);  // D-113
void from_json(const Json& j, FiringDeckWeapon& v);
void to_json(Json& j, const ModelPlacement& v);  // D-081
void from_json(const Json& j, ModelPlacement& v);
void to_json(Json& j, RollKind v);  // D-095
void from_json(const Json& j, RollKind& v);
void to_json(Json& j, Stratagem v);  // D-096
void from_json(const Json& j, Stratagem& v);
void to_json(Json& j, WindowTiming v);  // D-096
void from_json(const Json& j, WindowTiming& v);
void to_json(Json& j, StratagemMode v);  // D-097
void from_json(const Json& j, StratagemMode& v);

namespace action {
// GameAction is a std::variant of action:: types, so ADL finds these here.
void to_json(Json& j, const GameAction& v);
void from_json(const Json& j, GameAction& v);
}  // namespace action

namespace event {
// GameEvent is a std::variant of event:: types, so ADL finds these here.
void to_json(Json& j, const GameEvent& v);
void from_json(const Json& j, GameEvent& v);
}  // namespace event

// GameAction and GameEvent are classes of this namespace (core/types/compiled_once.hpp, D-290), so ADL (nlohmann's
// serializer) looks for their JSON functions here.
inline void to_json(Json& j, const GameAction& v) { action::to_json(j, v); }
inline void from_json(const Json& j, GameAction& v) { action::from_json(j, v); }
inline void to_json(Json& j, const GameEvent& v) { event::to_json(j, v); }
inline void from_json(const Json& j, GameEvent& v) { event::from_json(j, v); }

}  // namespace wh40k::core
