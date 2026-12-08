#pragma once

// M145 (D-147): the rules inventory's types, and a game's army rules (GameState::army_rules): each side's inventory,
// on when the game turns army rules on. The inventory is built in core/data/rules_inventory.hpp.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace wh40k::core {

enum class RuleKind : std::uint8_t {
    CoreAbility,       // a datasheet's core ability (24), typed from its name (D-105)
    ArmyRule,          // a shared rule linked from datasheets (Synapse, Dark Pacts)
    DatasheetAbility,  // a datasheet's own ability
    WargearAbility,    // an ability on a model-type or wargear entry (22.04)
    DetachmentRule,
    Enhancement,
    Stratagem,
};
enum class RuleStatus : std::uint8_t { Engine, Record, HandWritten, NotApplied };

[[nodiscard]] std::string_view to_string(RuleKind k);
[[nodiscard]] std::string_view to_string(RuleStatus s);
[[nodiscard]] std::optional<RuleKind> rule_kind_from_string(std::string_view s);
[[nodiscard]] std::optional<RuleStatus> rule_status_from_string(std::string_view s);

// D-147's source key: an army rule by name; a datasheet's ability by the datasheet's BSData id and the ability's name; a
// wargear ability by the datasheet's id, the entry and the name; a detachment rule and an enhancement by BSData id; a
// stratagem by Wahapedia id; a core ability by its name.
struct RuleKey {
    RuleKind kind = RuleKind::ArmyRule;
    std::string id;     // BSData's (a datasheet's for its abilities), or Wahapedia's for a stratagem; empty for an army rule
    std::string name;   // the ability's or rule's name (army rules, abilities)
    std::string entry;  // a wargear ability's entry ("" for a model type's own)
    friend bool operator==(const RuleKey&, const RuleKey&) = default;
};

struct InventoryRule {
    RuleKey key;
    std::string name;                // as shown
    std::string hash;                // "fnv1a64:..." of the source text (a stub's for a stratagem)
    std::vector<std::string> units;  // the datasheets that have it, in list order, once each; empty: the army's
    RuleStatus status = RuleStatus::NotApplied;
    std::string reason;  // rule-cited: how it is applied, or why not
    friend bool operator==(const InventoryRule&, const InventoryRule&) = default;
};

struct SideInventory {
    std::vector<InventoryRule> rules;
    [[nodiscard]] int applied() const;
    [[nodiscard]] int not_applied() const;
    friend bool operator==(const SideInventory&, const SideInventory&) = default;
};

// D-147: a game's army rules: on when its scenario has "army_rules" (each side's inventory, written by
// add_army_rules); absent otherwise, so every older file reads and writes as before.
struct ArmyRulesState {
    std::array<SideInventory, 2> sides;  // by side_index
    friend bool operator==(const ArmyRulesState&, const ArmyRulesState&) = default;
};

void to_json(nlohmann::json& j, const InventoryRule& v);
void from_json(const nlohmann::json& j, InventoryRule& v);
void to_json(nlohmann::json& j, const SideInventory& v);
void from_json(const nlohmann::json& j, SideInventory& v);
void to_json(nlohmann::json& j, const ArmyRulesState& v);
void from_json(const nlohmann::json& j, ArmyRulesState& v);

}  // namespace wh40k::core
