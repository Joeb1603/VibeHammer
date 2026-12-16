#pragma once

// M145 (D-147): the rules inventory's types, and a game's army rules (GameState::army_rules): each side's inventory,
// on when the game turns army rules on. The inventory is built in core/data/rules_inventory.hpp. M146 (D-148): the
// records in play (copied in, so a save or a replay is self-contained) and where each attaches.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/state/rule_record.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// M167 (D-173): NotInPlay ("not_in_play"): a rule that acts only in an army of another faction (D-163 section 4), so it
// is neither applied nor missing; its reason names the army faction it needs.
enum class RuleStatus : std::uint8_t { Engine, Record, HandWritten, NotApplied, NotInPlay };

// Whether the rule is applied (by the engine, a record or a hand-written rule).
[[nodiscard]] constexpr bool is_applied(RuleStatus s) {
    return s == RuleStatus::Engine || s == RuleStatus::Record || s == RuleStatus::HandWritten;
}

[[nodiscard]] std::string_view to_string(RuleStatus s);
[[nodiscard]] std::optional<RuleStatus> rule_status_from_string(std::string_view s);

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
    // M146 (D-148): the roster's army faction (22.02), which a record's "army_faction" and each datasheet's faction
    // keywords are checked against when the record attaches. JSON "army_faction", omitted when empty.
    std::string army_faction;
    [[nodiscard]] int applied() const;
    [[nodiscard]] int not_applied() const;  // status NotApplied (M167, D-173: not the rules not in play)
    [[nodiscard]] int not_in_play() const;
    friend bool operator==(const SideInventory&, const SideInventory&) = default;
};

// M146 (D-148): where a record attaches (D-147 section 4), computed by build_game_state: an army rule and a datasheet
// ability to each unit (or attached part, 19.04) whose datasheet has it, an enhancement to its model, a wargear ability
// to its bearers (22.04), a detachment rule to the army. A record with source models applies while one of them is in
// its unit (19.04, 22.04: "until destroyed").
struct RecordAttachment {
    std::uint32_t record = 0;     // index into ArmyRulesState::records
    Side side = Side::A;
    std::optional<UnitId> unit;   // the unit its models are in; none: the army's
    std::vector<ModelId> models;  // its source models; empty: the army's
    friend bool operator==(const RecordAttachment&, const RecordAttachment&) = default;
};

// D-147: a game's army rules: on when its scenario has "army_rules" (each side's inventory, written by
// add_army_rules); absent otherwise, so every older file reads and writes as before. M146 (D-148): the records of the
// rules applied by a record (both sides', each once) and their attachments; JSON "records" and "attachments", omitted
// when empty, so M145's blocks read and write as before. Held in GameState through Shared (one copy for every state).
struct ArmyRulesState {
    std::array<SideInventory, 2> sides;  // by side_index
    std::vector<RuleRecord> records;
    std::vector<RecordAttachment> attachments;
    // M163 (D-169): the battle is a Strike Force one (25.03), kept only when a record reads the battle size (a
    // selection's "count" by it: Warp Portals), so every older file reads and writes as before.
    bool strike_force = false;
    friend bool operator==(const ArmyRulesState&, const ArmyRulesState&) = default;
};

void to_json(nlohmann::json& j, const InventoryRule& v);
void from_json(const nlohmann::json& j, InventoryRule& v);
void to_json(nlohmann::json& j, const SideInventory& v);
void from_json(const nlohmann::json& j, SideInventory& v);
void to_json(nlohmann::json& j, const RecordAttachment& v);
void from_json(const nlohmann::json& j, RecordAttachment& v);
void to_json(nlohmann::json& j, const ArmyRulesState& v);
void from_json(const nlohmann::json& j, ArmyRulesState& v);

}  // namespace wh40k::core
