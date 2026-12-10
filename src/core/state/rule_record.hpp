#pragma once

// M146 (D-148): an army rule's record (D-147 sections 2 and 3): one file per rule, data/rules/<catalogue>/<name>.json,
// "kind": "vibehammer-army-rule", read strictly (unknown keys refused, defaults omitted) and made of structure only:
// names, numbers, keywords and conditions, never prose (D-125, D-135). Its source key and the FNV-1a 64 hash of the
// source text it was written from; a record whose hash is not the source's now is stale and not applied (D-146).
//
// M146 reads the blocks it applies; any other key of D-147's closed vocabulary is refused with the milestone that adds
// it, so no rule is ever half applied:
//   effect:  "when" (absent: always; {"while": {"led": true}}; {"aura": {...}}), "who", "do"
//   do:      "modify", "grant", "critical", "cover", "ignore_modifiers", "roll_change"
// M147 (D-149) adds the "reroll" block, roll_change's die "set" to a value (01.05.08), an attack's target "within range
// of an objective" ({"target": {"within_objective_range": true}}), and the effect's "decision": "optional" and
// "limit" (01.03.01) on an effect whose blocks are all re-rolls and roll changes (M148 reads them on the others).
// Each record is kept as read (`json`: written back exactly, compared by ==); the typed form is derived from it.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/model/unit.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/state/rule_uses.hpp"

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

[[nodiscard]] std::string_view to_string(RuleKind k);
[[nodiscard]] std::optional<RuleKind> rule_kind_from_string(std::string_view s);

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

// A unit or model filter: "side" ("friendly" or "enemy", relative to the record's side; absent: either), "keywords"
// (every one) and "not_keywords" (none of them).
struct RecordUnitFilter {
    std::optional<bool> friendly;
    std::vector<std::string> keywords;
    std::vector<std::string> not_keywords;
    friend bool operator==(const RecordUnitFilter&, const RecordUnitFilter&) = default;
};

// The attacks a block is about: "type" ("ranged" or "melee"), "against" (true: the attacks that target the effect's
// unit; otherwise the attacks its models make) and "target" (a filter of the target unit's keywords). M147 (D-149): the
// target's "within_objective_range" (true: the target unit is within range of one or more objectives, 14.02; false:
// of none), read when the attack's batch is gathered.
struct RecordAttackFilter {
    std::optional<WeaponKind> type;
    bool against = false;
    RecordUnitFilter target;
    std::optional<bool> target_within_objective;
    friend bool operator==(const RecordAttackFilter&, const RecordAttackFilter&) = default;
};

// "modify": a characteristic (M, T, Sv, InSv, Ld, OC), an attack's (BS, WS, S, AP, D), a roll (hit, wound) or another
// rule's aura range ("value": a name of that rule's "values", with "rule"), by one of "set", "add", "subtract",
// "multiply", "divide", "improve" or "worsen", with an optional "bound" and "not_cumulative" group (02.02.01).
struct RecordModify {
    ModifiedValue value = ModifiedValue::Strength;
    std::optional<WeaponKind> skill;  // BS: ranged, WS: melee
    std::string rule;                 // with value AuraRange: the rule (by name) whose aura's range this is
    Modifier modifier;                // its source is set to the record's when applied
    RecordAttackFilter attacks;
    friend bool operator==(const RecordModify&, const RecordModify&) = default;
};

// "grant": a weapon ability (to the weapons of "weapons": {"type"}; absent: every weapon), a core ability (24.12 Feel No
// Pain, 24.33 Stealth) or a keyword.
struct RecordGrant {
    std::optional<WeaponAbility> weapon_ability;
    std::optional<WeaponKind> weapons;
    std::optional<AbilityText> core_ability;
    std::string keyword;
    friend bool operator==(const RecordGrant&, const RecordGrant&) = default;
};

// "critical": an unmodified hit or wound roll of "on"+ is a critical hit or wound (05.01, 05.02).
struct RecordCritical {
    bool wound = false;
    int on = 6;
    RecordAttackFilter attacks;
    friend bool operator==(const RecordCritical&, const RecordCritical&) = default;
};

// "cover": the effect's unit has the benefit of cover (13.08) against ranged attacks.
struct RecordCover {
    friend bool operator==(const RecordCover&, const RecordCover&) = default;
};

// "ignore_modifiers" (app 02.02.02): the modifiers of these values (BS, WS, S, AP, D, hit, wound; M, T, Sv, InSv, Ld,
// OC) are ignored: every detrimental one (D-147's own decision: the owner's best choice).
struct RecordIgnoreModifiers {
    std::vector<ModifiedValue> values;
    std::optional<WeaponKind> skill;  // when "BS" or "WS" is listed: that one only
    RecordAttackFilter attacks;
    friend bool operator==(const RecordIgnoreModifiers&, const RecordIgnoreModifiers&) = default;
};

// "roll_change": the effect's unit takes its battle-shock tests on 3D6 instead of 2D6 (01.07, Synapse).
struct RecordRollChange {
    int dice = 3;
    friend bool operator==(const RecordRollChange&, const RecordRollChange&) = default;
};

// M147 (D-149): the rolls a record re-rolls or sets a die of: "hit", "wound", "save", "damage", "advance", "charge" and
// "battle_shock".
enum class RecordRoll : std::uint8_t { Hit, Wound, Save, Damage, Advance, Charge, BattleShock };
[[nodiscard]] std::string_view to_string(RecordRoll r);

// M147 (D-149): which dice a re-roll is of (app 01.05.02: a die is re-rolled once, before modifiers; a roll of several
// dice added together is re-rolled whole).
enum class RecordDice : std::uint8_t {
    Ones,  // "ones": each die of the roll that shows a 1 (a hit, wound or save roll, or the advance roll)
    Any,   // "any": any of the roll's dice, the roller's pick (each attack's hit, wound or save roll)
    One,   // "one": one roll (one die; a roll of several dice added together in full)
};

// "reroll": the effect's unit's (or bearer's) rolls of a kind, of the attacks of "attacks" (hit, wound and damage
// rolls). Mandatory unless the effect is "decision": "optional"; "any" and "one" are always the roller's decision.
struct RecordReroll {
    RecordRoll roll = RecordRoll::Hit;
    RecordDice dice = RecordDice::Ones;
    RecordAttackFilter attacks;
    friend bool operator==(const RecordReroll&, const RecordReroll&) = default;
};

// "roll_change" with "set" (app 01.05.08): one die of a roll set to a value, the roller's decision; the rules that
// would take effect had that value been rolled take effect (a 6 is a critical hit).
struct RecordSetRoll {
    RecordRoll roll = RecordRoll::Hit;
    int value = 6;
    RecordAttackFilter attacks;
    friend bool operator==(const RecordSetRoll&, const RecordSetRoll&) = default;
};

using RecordBlock = std::variant<RecordModify, RecordGrant, RecordCritical, RecordCover, RecordIgnoreModifiers,
                                 RecordRollChange, RecordReroll, RecordSetRoll>;

enum class RecordWhen : std::uint8_t {
    Always,  // while the source is on the battlefield (22.04: a wargear ability while its bearer is)
    Led,     // {"while": {"led": true}}: while a CHARACTER model is leading the effect's unit (19.04)
    Aura,    // {"aura": ...} (22.01)
};
enum class RecordWho : std::uint8_t {
    Unit,     // "unit": every model of the unit that has the rule (the whole attached unit, 19.04)
    Models,   // "this_model" / "bearer": the rule's own models (an enhancement's, a wargear ability's bearers)
    Leaders,  // "leaders": the models of the CHARACTER leading the unit (19.04)
};

// 22.01: an aura's range from its source models ("from": a filter of the rule's own models; absent: all of them) to the
// models of units of "units". The range is one of the record's "values" by name (another rule can modify it) or inches.
struct RecordAura {
    std::optional<RecordUnitFilter> from;
    std::string range_value;  // the name in "values", or empty
    int range_in = 0;
    RecordUnitFilter units;
    friend bool operator==(const RecordAura&, const RecordAura&) = default;
};

struct RecordEffect {
    RecordWhen when = RecordWhen::Always;
    RecordAura aura;  // with RecordWhen::Aura
    RecordWho who = RecordWho::Unit;
    std::vector<RecordBlock> blocks;
    // M147 (D-149): "decision": "optional" (the roller's decision, declining listed first) and "limit" (01.03.01), read
    // on an effect whose blocks are all re-rolls and roll changes.
    bool optional = false;
    RuleLimit limit = RuleLimit::None;
    friend bool operator==(const RecordEffect&, const RecordEffect&) = default;
};

struct RuleRecord {
    nlohmann::json json;  // as read; to_json writes it back exactly
    // Derived from `json` by parse_rule_record:
    RuleKey key;
    std::string hash;                                     // "fnv1a64:..."
    std::string army_faction;                             // 22.02 ("If your Army Faction is ..."); empty: none
    std::vector<std::pair<std::string, int>> values;      // "values" (a rule's own numbers, inches for a range)
    std::vector<RecordEffect> effects;
    [[nodiscard]] std::optional<int> value(std::string_view name) const;
    friend bool operator==(const RuleRecord& a, const RuleRecord& b) { return a.json == b.json; }
};

// Reads a record strictly (DataError with `where` otherwise).
[[nodiscard]] RuleRecord parse_rule_record(const nlohmann::json& j, const std::string& where);

// Whether the record is the one for the inventory's key (D-147 section 3's keys).
[[nodiscard]] bool record_is_for(const RuleRecord& record, const RuleKey& key);

void to_json(nlohmann::json& j, const RuleRecord& v);
void from_json(const nlohmann::json& j, RuleRecord& v);

}  // namespace wh40k::core
