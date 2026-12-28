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

#include "core/model/unit.hpp"
#include "core/state/record_index.hpp"
#include "core/state/rule_record.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// M167 (D-173): NotInPlay ("not_in_play"): a rule that acts only in an army of another faction (D-163 section 4), so it
// is neither applied nor missing; its reason names the army faction it needs. M171 (D-178): or Crucible content, out
// (D-163 section 4), its reason saying so.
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

// M168b (D-175): a unit a rule can add to the army in play (Seed Spore Mines' SPORE MINES, Unending Waves' copy) or a
// datasheet a unit can switch to (Horrors are Pink's Blue Horrors), built with the game and never in play itself: its
// datasheet's models (its maximum of each model type, default wargear) or, for a copy, its unit's bodyguard part as it
// started; the attachments its records would have (19.04, 22.04). A unit added takes new ids (`next_unit`,
// `next_model`) and the first models it needs.
struct UnitTemplate {
    Side side = Side::A;
    std::string key;  // a datasheet file (data/units/...), or "copy:<unit id>"
    Unit unit;
    std::vector<RecordAttachment> attachments;
    friend bool operator==(const UnitTemplate&, const UnitTemplate&) = default;
};

// M168b (D-175): a model a rule can add to a unit (Split's Blue and Brimstone Horrors): of a model type of its unit's
// datasheet, with its default wargear, built with the game.
struct ModelTemplate {
    UnitId unit;
    Model model;
    friend bool operator==(const ModelTemplate&, const ModelTemplate&) = default;
};

// M168b (D-175): a model's datasheet abilities replaced for a while (Soul Link's copy_abilities): the attachments taken
// away and those lent, restored when the rule's effect ends.
struct AbilitySwap {
    std::uint32_t record = 0;
    Side side = Side::A;
    UnitId unit;
    ModelId model;
    std::vector<RecordAttachment> removed;
    std::vector<RecordAttachment> added;
    friend bool operator==(const AbilitySwap&, const AbilitySwap&) = default;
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
    // M168b (D-175): the units and models rules can add in play, the swaps in effect, and the ids a unit or model added
    // takes next. The one exception to "fixed for the game": a rule that adds a unit, switches a datasheet, attaches a
    // leader or swaps abilities in play writes a new value (copy on write: every other copy keeps its own). JSON
    // "templates", "model_templates", "swaps", "next_unit", "next_model", each omitted when empty or 0, so every older file
    // reads and writes as before.
    std::vector<UnitTemplate> templates;
    std::vector<ModelTemplate> model_templates;
    std::vector<AbilitySwap> swaps;
    std::uint32_t next_unit = 0;
    std::uint32_t next_model = 0;
    // M214 (D-245): the index of the records and attachments above, built as the value is put into its Shared (which
    // makes it immutable): derived, so neither operator== nor the JSON reads it. A copy that is changed (edit_rules) has a
    // stale one until it is put into a Shared again.
    RecordIndex index;
    void prepare_shared() { index = build_record_index(*this); }
    friend bool operator==(const ArmyRulesState&, const ArmyRulesState&) = default;
};

void to_json(nlohmann::json& j, const InventoryRule& v);
void from_json(const nlohmann::json& j, InventoryRule& v);
void to_json(nlohmann::json& j, const SideInventory& v);
void from_json(const nlohmann::json& j, SideInventory& v);
void to_json(nlohmann::json& j, const RecordAttachment& v);
void from_json(const nlohmann::json& j, RecordAttachment& v);
void to_json(nlohmann::json& j, const UnitTemplate& v);
void from_json(const nlohmann::json& j, UnitTemplate& v);
void to_json(nlohmann::json& j, const ModelTemplate& v);
void from_json(const nlohmann::json& j, ModelTemplate& v);
void to_json(nlohmann::json& j, const AbilitySwap& v);
void from_json(const nlohmann::json& j, AbilitySwap& v);
void to_json(nlohmann::json& j, const ArmyRulesState& v);
void from_json(const nlohmann::json& j, ArmyRulesState& v);

}  // namespace wh40k::core
