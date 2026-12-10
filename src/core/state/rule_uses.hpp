#pragma once

// M147 (D-149): a record's once-per limits (app 01.03.01: "Rules that have restrictions (e.g. 'Once per
// battle/turn/phase') only apply to the player whose rule it is") and the uses made of them. A use is a plain value of
// the game (GameState::rule_uses), never part of the shared records (D-148 decision 19): the rule's record and effect,
// whose rule it is (the side), and where it is attached (the unit its source models are in; none: the army's). Each
// use ends with its limit's scope: the phase, the turn, the battle round, or never (the battle). M148 generalises this
// to every optional use (D-147 section 4's uses).

#include <cstdint>
#include <optional>
#include <string_view>

#include <nlohmann/json.hpp>

#include "core/types/ids.hpp"

namespace wh40k::core {

// How often an effect can be used (01.03.01); None: each time it applies.
enum class RuleLimit : std::uint8_t { None, OncePerPhase, OncePerTurn, OncePerBattleRound, OncePerBattle };

[[nodiscard]] std::string_view to_string(RuleLimit l);  // "once_per_phase", ... ("" for None)
[[nodiscard]] std::optional<RuleLimit> rule_limit_from_string(std::string_view s);
[[nodiscard]] std::string_view limit_words(RuleLimit l);  // "once per phase", ... ("" for None)

// One block of one effect of one record (ArmyRulesState::records' index): what an attack keeps of the records' re-rolls
// and roll changes when its batch is gathered (AttackProfile::roll_rules), and what action::UseRule names.
struct RuleBlockRef {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    std::uint32_t block = 0;
    friend bool operator==(const RuleBlockRef&, const RuleBlockRef&) = default;
};

// A use of a limited effect: the record's effect, whose rule it is, where it is attached, and the limit it counts
// against (so its scope's end clears it without reading the record).
struct RuleUse {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    Side side = Side::A;
    std::optional<UnitId> unit;  // the attachment's unit; none: the army's (a detachment rule)
    RuleLimit limit = RuleLimit::OncePerTurn;
    friend bool operator==(const RuleUse&, const RuleUse&) = default;
};

void to_json(nlohmann::json& j, const RuleBlockRef& v);
void from_json(const nlohmann::json& j, RuleBlockRef& v);
void to_json(nlohmann::json& j, const RuleUse& v);
void from_json(const nlohmann::json& j, RuleUse& v);

}  // namespace wh40k::core
