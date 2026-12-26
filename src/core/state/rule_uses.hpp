#pragma once

// M147 (D-149): a record's once-per limits (app 01.03.01: "Rules that have restrictions (e.g. 'Once per
// battle/turn/phase') only apply to the player whose rule it is") and the uses made of them. A use is a plain value of
// the game (GameState::rule_uses), never part of the shared records (D-148 decision 19): the rule's record and effect,
// whose rule it is (the side), and where it is attached (the unit its source models are in; none: the army's). Each
// use ends with its limit's scope: the phase, the turn, the battle round, or never (the battle). M148 generalises this
// to every optional use (D-147 section 4's uses): a triggered rule's use (an optional one, or a limited mandatory one)
// counts here too (D-150).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/model/unit.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// How often an effect can be used (01.03.01); None: each time it applies.
// M222 (D-252, KO3): UntilRefreshed ("until_refreshed"): an expended Enhancement's use, spent until its side fulfils an
// Oath (Valour's Reward: "Each time you fulfil your Oath, each expended Enhancement is no longer expended"); never ended
// by a phase, turn or battle round.
enum class RuleLimit : std::uint8_t { None, OncePerPhase, OncePerTurn, OncePerBattleRound, OncePerBattle, UntilRefreshed };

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
    // M158 (D-164): a choice's option chosen, kept for the battle where the choice is "once_each" (F2). JSON "option",
    // omitted when absent.
    std::optional<std::uint32_t> option{};
    friend bool operator==(const RuleUse&, const RuleUse&) = default;
};

// M148 (D-150): how long a triggered rule's effect lasts (app 01.02.02 Persisting Rules Effects): until the end of the
// phase (the default when the text names none), the turn, the battle round, the start of its player's next Command
// phase, or the battle.
// M149 (D-151): "attacks": until the attacking unit the effect was used against has finished making its attacks
// (Contemptuous Disregard; ended once its attacks are resolved, and at the end of the phase at the latest).
// M158 (D-164): until the start of its player's next turn, next Movement phase or next Shooting phase, until the end of
// its player's next Fight phase or of the opponent's next turn (ended once that Fight phase or turn has started and
// ends: ActiveRuleEffect::armed), and until its unit has shot (or the end of the phase).
enum class RuleLifetime : std::uint8_t {
    Phase,
    Turn,
    BattleRound,
    UntilYourNextCommandPhase,
    Battle,
    Attacks,
    UntilYourNextTurn,
    UntilYourNextMovementPhase,
    UntilYourNextShootingPhase,
    UntilEndOfYourNextFightPhase,
    UntilEndOfOpponentsNextTurn,
    UntilHasShot,
    // M174 (D-187, DU1): "until the end of your opponent's next Movement phase": armed as the opponent's Movement phase
    // starts, ended as it ends.
    UntilEndOfOpponentsNextMovementPhase,
    // M181 (D-198, F1): "fight_move": until the unit's next pile-in or consolidation move ends (DEVOUT PUSH's "that pile-in
    // or consolidation move"), or the phase ends.
    FightMove,
};

[[nodiscard]] std::string_view to_string(RuleLifetime l);  // "phase", "turn", "battle_round", ...
[[nodiscard]] std::optional<RuleLifetime> rule_lifetime_from_string(std::string_view s);

// M148 (D-150): a triggered rule's effect that persists (app 01.02.02) and the selection it made, one mechanism for
// both (GameState::rule_effects): the record's effect, whose rule it is, its subject (the unit and models its blocks
// hold for; no unit: every unit of the army), the option chosen (a "choose" step; its blocks hold from then), the units
// selected under a name ("focus": read by `{"selected": "focus"}` filters of every record of that side) and its
// lifetime. A plain value of the game, never part of the shared records (D-148 decision 19); an effect ends with its
// lifetime, and a selected unit stays selected wherever it is (in reserves, embarked or destroyed).
// M161 (D-167, G6): an entry's option when a rider makes the choice "select both abilities": every option's blocks hold.
inline constexpr std::uint32_t kEveryOption = 0xFFFFFFFFu;
// M168 (D-174): an option that is a set of a choice's options (a roll step's "options": each die's face): this bit and
// one bit per option (bit k: option k, 0-based).
inline constexpr std::uint32_t kOptionSet = 0x80000000u;
inline constexpr bool option_set_holds(std::uint32_t set, std::uint32_t option) {
    return set != kEveryOption && (set & kOptionSet) != 0 && option < 31 && (set & (1u << option)) != 0;
}

// M222 (D-252, KO1): an Oath's Deed and how far it is (an Oath's entry: its Quality is the entry's option). `deed` is
// the definition's Deed (0-based); `random` whether its Deed or Quality was rolled for; `additional` an additional
// Oath's (Heroes of Legend); `cp` what fulfilling it gains (Code Chivalric's 2CP or 3CP, an additional Oath's 1CP);
// `fulfilled` its Deed completed (the army Honoured);
// `target` and `target_model` the enemy CHARACTER model Lay Low the Tyrant selected; `tally` the enemy units destroyed
// this battle round (Reap a Great Tally). JSON "oath" on the entry, its parts omitted when unset.
struct OathState {
    std::uint32_t deed = 0;
    bool random = false;
    bool additional = false;
    int cp = 0;
    bool fulfilled = false;
    std::optional<UnitId> target{};
    std::optional<ModelId> target_model{};
    int tally = 0;
    friend bool operator==(const OathState&, const OathState&) = default;
};

struct ActiveRuleEffect {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    Side side = Side::A;
    std::optional<UnitId> unit;
    std::vector<ModelId> models;          // empty: every model of the unit
    std::optional<std::uint32_t> option;  // 0-based
    std::string name;                     // a selection's name; empty: none
    std::vector<UnitId> selected;
    RuleLifetime until = RuleLifetime::Phase;
    // M151 (D-153): the wounds the unit has inflicted using the effect's ability (Black Crusade's "while that unit has
    // not already inflicted 6 wounds this turn using that ability"). JSON "wounds", omitted when 0.
    int wounds = 0;
    // M158 (D-164): an end-of lifetime's turn or phase has started (UntilEndOfYourNextFightPhase,
    // UntilEndOfOpponentsNextTurn): its end ends the effect. JSON "armed", omitted when false.
    bool armed = false;
    // M173 (D-180, CD3): a Combat Doctrine's entry (its record and effect the doctrine's own) made active "in addition to
    // any other": neither replacing the unit's other doctrines nor replaced by them. JSON "in_addition", omitted when
    // false.
    bool in_addition = false;
    // M174 (D-187): the objective an "objective_state" step put in its state (OB1; "name" is the state), and the terrain
    // feature a "select_feature" step selected (TR3: its area and its place in that area). JSON "objective" and
    // "feature", omitted when absent.
    std::optional<std::uint32_t> objective{};
    std::optional<std::pair<std::uint32_t, std::uint32_t>> feature{};
    // M222 (D-252, KO1): an Oath's entry (its record and effect the Oath's definition's). JSON "oath", omitted when
    // absent.
    std::optional<OathState> oath{};
    friend bool operator==(const ActiveRuleEffect&, const ActiveRuleEffect&) = default;
};

// M148 (D-150): a triggered rule: the record's effect, whose rule it is, its subject (the unit and models it is for;
// no unit: the army's) and, after a unit has shot, the units its attacks hit (Death Scream's candidates).
// M159 (D-165): how a unit is set up on the battlefield (a set_up trigger's "how"): from strategic reserves (20.02),
// with Deep Strike (24.09), or disembarking (18.02). Its JSON name is "reserves", "deep_strike" or "disembark".
enum class RecordSetUp : std::uint8_t { Reserves, DeepStrike, Disembark };
[[nodiscard]] std::string_view to_string(RecordSetUp h);
[[nodiscard]] std::optional<RecordSetUp> record_set_up_from_string(std::string_view s);

struct TriggeredRule {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    Side side = Side::A;
    std::optional<UnitId> unit;
    std::vector<ModelId> models;      // empty: every model of the unit
    std::vector<UnitId> candidates;
    // M159 (D-165): the other unit its trigger is about (the destroyed unit, the victim's, the destroyer's, the
    // attacker's, an enemy unit set up, moved, charging or tested): its steps' "trigger". Omitted from JSON when absent.
    std::optional<UnitId> about{};
    // M168 (D-174): a destroys_unit trigger's victim's last model as it was (05.04.06), for a step's "from": "victim"
    // ("each other unit ... within 3\" of it ... before removing the last model": Executioner). Omitted when absent.
    std::optional<Model> about_model{};
    // M168 (D-174): a retaliation's dice (a pool "per": "counted"). Omitted from JSON when 0.
    int count = 0;
    // M173 (D-180, CD1): a rule_used rule's: the Combat Doctrines the used rule made active for its unit (a doctrine
    // step's "copy": "the selected combat doctrine is active for this unit"). Omitted from JSON when empty.
    std::vector<std::string> doctrines{};
    friend bool operator==(const TriggeredRule&, const TriggeredRule&) = default;
};

void to_json(nlohmann::json& j, const TriggeredRule& v);
void from_json(const nlohmann::json& j, TriggeredRule& v);
void to_json(nlohmann::json& j, const ActiveRuleEffect& v);
void from_json(const nlohmann::json& j, ActiveRuleEffect& v);

void to_json(nlohmann::json& j, const RuleBlockRef& v);
void from_json(const nlohmann::json& j, RuleBlockRef& v);
void to_json(nlohmann::json& j, const RuleUse& v);
void from_json(const nlohmann::json& j, RuleUse& v);

}  // namespace wh40k::core
