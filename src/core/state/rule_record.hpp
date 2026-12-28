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
// M148 (D-150) adds triggered effects: "when": {"on": ...} (a trigger with its phase, player, battle round, rule, unit
// filter and "if"), "for" (how long its blocks persist, app 01.02.02), "who": "army", "decision" and "limit" on a
// trigger, the steps "test", "mortal_wounds", "select", "choose", "roll" and "cp" (a gain), the filters
// {"selected": name} and an attack's "attacker", a re-roll's own "decision", and modifying A.
// M149 (D-151) adds stratagems (the source kind "stratagem" with "wahapedia"; the record's "cp", "when" and "target"),
// the steps "heal" (02.02.04, and returning models, 01.02.03) and a roll's "table", a selection's "within_in" and
// "visible", the filters' "any_keywords", an attack filter's weapon "ability", the triggers "shoot_step",
// "targets_selected" and "stratagem_targets" (with "cp": {"stratagem_cost": N}, 15.01.01), a list of phases, a
// stratagem effect's "if": {"in_aura": rule} and the lifetime "attacks".
// M159 (D-165) adds the triggers "has_fought", "destroys_unit", "destroys_model", "model_destroyed", "set_up",
// "declares_charge", "ends_charge_move", "selected_to_move", "reinforcements_step", "test_taken" and "targeted", their
// conditions (a victim, the attacks' kills, how a unit was set up, a test's outcome, the attacking unit), the block
// "battle_shock_step" (08.03), fight_on_death's forms, the steps "pool" and "end_battle_shock", a step's units "trigger"
// and its filter measured from the rule's unit or the trigger's, a roll per unit with mortal wounds, a table's rows of
// blocks, the heal step's forms, a step's "if_test" and a selection's "own".
// M160 (D-166) adds the step "to_reserves" (20.02), the blocks "set_up" (a set-up permission), "deny_set_up", "advance"
// (no Advance roll and N" more instead, or no Advance near an aura's source), "move_through", "surge" (21.01), "pile_in"
// and "enemy_fall_back" (app 09.07.01), consolidation's "set", the values "advance" (the Advance roll) and "charge"
// without a charge target, a move step's "D3+3", "instead", "engaged" and "toward", and a roll's "remain_stationary".
// M173 (D-180) adds Combat Doctrines: an effect that defines a doctrine ({"doctrine": name, "do": [blocks]}), the step
// "doctrine" (doctrines made active for units), the blocks "doctrine_active", "doctrine_never" and "doctrine_extra",
// the filter parts "doctrine" and "army_includes", rule_used's "units" (another friendly unit's use), and the muster
// parts "cannot_include", "allies" and a datasheet ability's "select" (with "leads").
// M179 (D-196) adds a test's failure that makes the trigger's unit Remain Stationary, an ends_move WHEN's
// "fell_back_from", a has_shot or has_fought WHEN's destroyed units within N" of the rule's unit, a selection of units
// in Strategic Reserves, and the muster part "at_most" (a datasheet's limit per army).
// M181b (D-199) adds a set-up permission for a repositioned unit and a forced arrival, a move step's Fall Back move of
// up to its distance, a place_unit step engaged with the selected unit, an embark step of the selected unit within the
// rule's TRANSPORT with new charge targets, a selection of the trigger's charge targets eligible to embark, a choice of
// up to N options, a TARGET that destroyed the WHEN's unit, and the muster parts "split" and "support_with".
// Each record is kept as read (`json`: written back exactly, compared by ==); the typed form is derived from it.

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/model/unit.hpp"
#include "core/model/unit_join.hpp"
#include "core/model/weapon.hpp"
#include "core/state/surging.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/move_types.hpp"
#include "core/state/rule_uses.hpp"
#include "core/types/compiled_once.hpp"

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
// M148 (D-150): "selected": the unit is one of that selection's (a triggered rule's "select" ... "as", of the record's
// side: the focus of hatred).
// M149 (D-151): "any_keywords" (at least one of them: "PSYKER/DAEMON"); and, where a rule reads them from a model or
// unit of its own (a stratagem_targets trigger: the rule's models; a selection: its subject unit), "within_in" (within
// that many inches of it) and "visible" (visible to it, 10.01).
// M158 (D-164): the unit's state a filter can require (D-163's C1-C8), read for the filter's unit when the filter is read:
// - "strength" (Rules Appendix): "starting" (at its Starting Strength), "below_starting", "below_half" (Below
//   Half-strength) or "at_or_below_half";
// - "battle_shocked" (01.07): true or false;
// - "this_turn" / "this_phase": what the unit did ("charged": made a Charge move, 11.04; "advanced"; "fell_back";
//   "disembarked", 18.04; "arrived": set up from reserves, an ingress move, app 20.03.01's "set up as Reinforcements";
//   "deep_strike": set up using 24.09 Deep Strike; "targeted": selected as the target of one or more attacks, this phase
//   only), every one listed;
// - "objective" (14.02): within range of one or more objective markers ("any"), of one its record's side controls
//   ("controlled"), of one that side does not control ("not_controlled"), or of none ("none");
// - "opponent_zone": {"wholly_within_in": N}: wholly within N" of the record's opponent's deployment zone;
// - "edge": {"within_in": N}: within N" of one or more battlefield edges;
// - "near": {"within_in": N or "engaged": true, "units": filter, "none": true}: within N" (or Engagement Range) of one or
//   more other units of the filter (never the unit itself; with "none": of none of them);
// - "in_aura": a rule's name: within that rule's aura of the record's side ("within Synapse Range of your army");
// - "models": {"contains": [model types], "at_least": N, "every_other": filter, "except": [model types]}: the unit's
//   make-up (a model of each type; N or more models; every model but the rule's own and those types matching the
//   filter's keywords);
// - "any_of": [filters]: one or more of them holds ("Battle-shocked and/or Below Half-strength").
// M163 (D-169): "none_of": [filters]: none of them holds ("excluding units that arrived from Reserves this turn");
// "all_of": [filters]: every one holds (two "used" parts: "invokes its contract" and makes the Dark Pact);
// "visible_to": filter: the unit is visible to one or more models of another unit of the filter (13.07; a unit that
// contains such a model is: "visible to a friendly HURON BLACKHEART model"); "has_ability": an ability's name: one or
// more of the unit's models has that ability on its own datasheet (19.04; "leading a unit with the Scouts 6\" ability"),
// read with the keywords (it does not change in the battle).
// A model filter (an aura's "from" and "models", an effect's "models", an attacker) can also name "types" (the model's
// type is one of them) and "bodyguard" (true: the model is in no leader or support part of its unit, 19.01).
// M159 (D-165): with "selected", "own": true: only the selection its rule's own unit made ("this model's victim": W4),
// read where the filter is about an attack's target, a destroyed unit or a step's units; and, where a filter is measured
// (a step's units), "engaged": true (within Engagement Range of the units it is measured from, 03.04).
// M162 (D-168, C3): "used": {"rule": name, "passed": bool}: the unit used that rule (a record of that name) this phase,
// and, with "passed", its own test was passed (true) or failed ("if the bearer's unit made a Dark Pact this phase and
// did not fail the resulting Leadership test").
// M168b (D-175): "below_starting_or_wounded": below its Starting Strength, or with a Starting Strength of 1 and one or more
// wounds lost ("if a unit has a Starting Strength of 1, it is considered to be below its Starting Strength while it has
// lost one or more wounds": Pall of Despair).
enum class RecordStrength : std::uint8_t { Any, Starting, BelowStarting, BelowHalf, AtOrBelowHalf, BelowStartingOrWounded };
// M164 (D-170): "destroyed_unit" (this phase only): the unit's attacks destroyed one or more enemy units this phase.
// M174 (D-187): this turn's set-up (24.16's "set up on the battlefield this turn"), a model moved more than 3" (24.16), a
// Normal move made (09.05) and Remained Stationary (09.04), and this phase's enemy model destroyed (CN2).
enum class RecordEvent : std::uint8_t {
    Charged,
    Advanced,
    FellBack,
    Disembarked,
    Arrived,
    DeepStrike,
    Targeted,
    DestroyedUnit,
    SetUp,
    MovedOver3,
    NormalMove,
    RemainedStationary,
    DestroyedModel,
    EligibleToFight,  // M177 (D-193, F1)
    // M203 (D-233, CN4): "was charged this turn": an enemy unit that selected it as a charge target ended a Charge move
    // this turn (UnitTurnFlags::was_charged; Jungle Fighters).
    WasCharged,
    // M207 (D-237): this phase's "set_up" and "normal_move" (UnitPhaseFlags::set_up and made_normal_move: "each time that
    // unit is set up on the battlefield this phase", "that has not made a Normal move ... this phase"), under the names
    // of this turn's.
    SetUpThisPhase,
    NormalMoveThisPhase,
};
enum class RecordObjectiveRange : std::uint8_t { Any, Controlled, NotControlled, None };
[[nodiscard]] std::string_view to_string(RecordEvent e);

struct RecordUnitFilter {
    std::optional<bool> friendly;
    std::vector<std::string> keywords;
    std::vector<std::string> not_keywords;
    std::string selected;
    std::vector<std::string> any_keywords;
    int within_in = 0;
    bool visible = false;
    // M158 (D-164): the unit's state (above), every part of which must hold.
    RecordStrength strength = RecordStrength::Any;
    std::optional<bool> battle_shocked;
    std::vector<RecordEvent> this_turn;
    std::vector<RecordEvent> this_phase;
    std::optional<RecordObjectiveRange> objective;
    int opponent_zone_in = 0;
    int edge_in = 0;
    int near_in = 0;
    bool near_engaged = false;
    bool near_none = false;
    std::vector<RecordUnitFilter> near;  // the units near it (one filter; a vector: the type is incomplete here)
    std::string in_aura;
    // M168 (D-174): "in_aura": {"rule": name, "not_from": [keywords]}: within that aura of a source unit with none of
    // those keywords ("within Synapse Range of your friendly TYRANIDS unit (excluding NEUROGAUNT units)": Neurocytes).
    std::vector<std::string> in_aura_not_from;
    std::vector<std::string> has_models;
    // M209 (D-239, F5): "count": N models of each of those types ("if this unit contains two models equipped with a Death
    // Korps medi-pack": Death Korps of Krieg Medi-pack).
    int has_models_count = 1;
    int at_least_models = 0;
    std::vector<RecordUnitFilter> every_other;  // one filter
    std::vector<std::string> except_models;
    std::vector<RecordUnitFilter> any_of;
    // M158 (D-164): a model filter's own parts.
    std::vector<std::string> types;
    bool bodyguard = false;
    // M164 (D-170): a model filter's "armed": {"weapons": [...], "at_least": N}: the model is equipped with N or more
    // weapons of those names, each copy counted ("equipped with 2 melee weapons in addition to its close combat weapon":
    // Devoted to Destruction).
    std::vector<std::string> armed_with;
    int armed_at_least = 0;
    // M159 (D-165): "own" (with "selected") and "engaged" (measured filters).
    bool own = false;
    bool engaged = false;
    // M209 (D-239, F6): an attack target's "own": "transport": the selection of the TRANSPORT the attacking unit
    // disembarked from this turn ("each time a friendly model that disembarked from this TRANSPORT this turn makes an attack
    // that targets that enemy unit": Transport Support; UnitTurnFlags::disembarked_from).
    bool own_transport = false;
    // M162 (D-168): "used" (above).
    std::string used;
    std::optional<bool> used_passed;
    // M163 (D-169): "none_of" and "all_of" (above), "visible_to" (one filter) and "has_ability" (above).
    std::vector<RecordUnitFilter> none_of;
    std::vector<RecordUnitFilter> all_of;
    std::vector<RecordUnitFilter> visible_to;
    std::string has_ability;
    // M164 (D-170): "led": true: a CHARACTER model is leading the unit (19.04: an attached unit with a leader part);
    // "chosen": {"as": name, "option": N}: the rule's own unit made a choice kept under that name (a "choose" step's
    // "as") and its option N is in force (The Warmaster's "this model has that ability").
    bool led = false;
    std::string chosen_as;
    std::uint32_t chosen_option = 0;
    // M168 (D-174): "objective": {"chosen": as}: within range of the objective marker its unit's choice named `as` chose
    // (a choice with "objectives": Singular Purpose's "while this model is within range of that objective marker").
    std::string objective_chosen;
    // M168b (D-175): "near_marker": {"name": N, "wholly_within_in": X}: the unit is wholly within X" of one or more of its
    // side's markers named N (GameState::markers: Surprise Assault's Tunnel Markers; Tunnel Network's and Replenishing
    // Swarms' TARGET); "moved_over": true: one of the enemy units the trigger's move passed over (EndedMove::moved_over:
    // Flying Horror, Slashing Dive), read by a select step; "attached": false: no attached unit (19.01: "excluding
    // Attached units", Falsehood), true: an attached one.
    std::string near_marker;
    int near_marker_in = 0;
    bool moved_over = false;
    std::optional<bool> attached;
    // M173 (D-180, CD4): "doctrine": name: that Combat Doctrine is active for the unit ("if the assault doctrine is active
    // for your unit"); AS3: "army_includes": filter: the unit's side's army includes a unit of that filter, of keywords
    // and datasheet names only ("if your army includes a Marneus Calgar unit": on the battlefield, in Strategic
    // Reserves, embarked or destroyed; an attached part's datasheet counts).
    std::string doctrine;
    std::vector<RecordUnitFilter> army_includes;  // one filter
    // M174 (D-187): "terrain_area": one or more models within a terrain area (TR1, D-009), or none; "hidden": every model
    // hidden (HD1, 13.09), or not; "entrenched": an "entrenched" block holds for the unit (TR2), or none does;
    // "equipped_with": [weapon abilities]: one or more of its models equipped with a weapon that has one of them of its
    // own (CN3: "equipped with one or more Torrent/Melta weapons"); "objective_state": name: within range of an objective
    // in that state for the filter's side (OB1: a "snared" objective, 14.02); near's "toughness_at_least_own": the near
    // units' T is at least the unit's (CN3: "an enemy unit with a T greater than or equal to this unit's T").
    std::optional<bool> terrain_area;
    std::optional<bool> hidden;
    std::optional<bool> entrenched;
    std::vector<WeaponAbility> equipped_with;
    std::string objective_state;
    bool near_toughness_at_least = false;
    // M174b (D-189, TP2): "carrying": filter: one or more units embarked within the unit (a TRANSPORT) are of that filter
    // ("that has an ADEPTUS ASTARTES BATTLELINE unit embarked within it": Storm and Secure; one filter); TP1:
    // "embark_within_in": N: the unit is wholly within N" of a friendly TRANSPORT it is eligible to embark within (18.01,
    // 18.02 without its 3": Duty is Never Done).
    std::vector<RecordUnitFilter> carrying;
    int embark_within_in = 0;
    // M203 (D-233, CN4): "wholly_within_in": N: wholly within N" of the unit (or models) the filter is measured from, as
    // "within_in" is (D-009: every part of every model within N" of one of those models; Smoke Grenades' TRANSPORT
    // models, Necrons' Invasion Beams); "disembarked_from": "this": the unit disembarked this turn from the unit the
    // filter is measured from, a TRANSPORT (UnitTurnFlags::disembarked_from; Transport Support); "models":
    // {"wounds_at_least": N}: one or more of its models has a W characteristic of N or more (its datasheet's: a keyword
    // grant's exclusion, read with the keywords: Armoured Infantry); near's "wholly_within_in" and edge's
    // "wholly_within_in" (every model wholly within N" of the near units' models, of one or more battlefield edges);
    // "warlord": {"keywords": [...]}: its side's WARLORD model has every one of them (Fire Zone Purge);
    // "stratagems_this_phase": [core stratagems]: the unit was targeted with one of them this phase
    // (UnitPhaseFlags::stratagems; Counterstrategist's Fire Overwatch), "not_stratagems_this_phase": with none of them.
    int wholly_within_in = 0;
    bool disembarked_from = false;
    int models_wounds_at_least = 0;
    bool near_wholly = false;
    int edge_wholly_in = 0;
    std::vector<std::string> warlord;
    std::vector<std::string> stratagems_this_phase;
    std::vector<std::string> not_stratagems_this_phase;
    // M202 (D-232, OR1): "order": name: the unit is affected by that Order (Voice of Command's: "One ASTRA MILITARUM unit
    // from your army affected by the Duty and Honour! Order"); "order": true: by one or more Orders ("While this unit is
    // being affected by an Order").
    std::string order;
    bool order_any = false;
    // M210 (D-240, LA4): "one_shot_left": weapon name: one or more of its models has that [ONE SHOT] weapon, not shot this
    // battle (24.26) nor selected in the shooting about to start ("if it has not shot with its Deathstrike missile this
    // battle").
    std::string one_shot_left;
    // Whether the filter's own parts read any of M158's state (its branches aside).
    [[nodiscard]] bool reads_own_state() const {
        return strength != RecordStrength::Any || battle_shocked || !this_turn.empty() || !this_phase.empty() ||
               objective || opponent_zone_in != 0 || edge_in != 0 || !near.empty() || !in_aura.empty() ||
               !has_models.empty() || at_least_models != 0 || !every_other.empty() || !used.empty() ||
               !visible_to.empty() || led || !chosen_as.empty() || !objective_chosen.empty() ||
               !near_marker.empty() || moved_over || attached.has_value() || !doctrine.empty() ||
               !army_includes.empty() || terrain_area.has_value() || hidden.has_value() || entrenched.has_value() ||
               !equipped_with.empty() || !objective_state.empty() || !carrying.empty() || embark_within_in != 0 ||
               edge_wholly_in != 0 || !warlord.empty() || !stratagems_this_phase.empty() ||
               !not_stratagems_this_phase.empty() ||
               !order.empty() || order_any || !one_shot_left.empty();
    }
    // Whether the filter reads any of M158's state (a filter of keywords alone reads none; a filter with branches is
    // read as one that does).
    [[nodiscard]] bool reads_state() const {
        return reads_own_state() || !any_of.empty() || !none_of.empty() || !all_of.empty();
    }
    friend bool operator==(const RecordUnitFilter&, const RecordUnitFilter&) = default;
};

// M161 (D-167, G1): a filter that reads nothing but keywords (no state, selection, distance or visibility): it holds or
// not for a unit whatever happens in the battle, so a grant under it is written when the game is built.
// M163 (D-169): its "any_of", "none_of" and "all_of" branches static too (Soul Forge Boons' "HERETIC ASTARTES VEHICLE,
// LORD DISCORDANT and VASHTORR THE ARKIFANE units").
[[nodiscard]] inline bool static_filter(const RecordUnitFilter& f) {
    const auto all_static = [](const std::vector<RecordUnitFilter>& v) {
        for (const RecordUnitFilter& x : v) {
            if (!static_filter(x)) return false;
        }
        return true;
    };
    return !f.reads_own_state() && all_static(f.any_of) && all_static(f.none_of) && all_static(f.all_of) &&
           f.selected.empty() && f.within_in == 0 && !f.visible && !f.own && !f.engaged && f.wholly_within_in == 0 &&
           !f.disembarked_from;
}

// The attacks a block is about: "type" ("ranged" or "melee"), "against" (true: the attacks that target the effect's
// unit; otherwise the attacks its models make) and "target" (a filter of the target unit's keywords). M147 (D-149): the
// target's "within_objective_range" (true: the target unit is within range of one or more objectives, 14.02; false:
// of none), read when the attack's batch is gathered.
// M148 (D-150): "attacker": a filter of the attacking model's keywords (19.03: its own).
struct RecordAttackFilter {
    std::optional<WeaponKind> type;
    bool against = false;
    RecordUnitFilter target;
    std::optional<bool> target_within_objective;
    // M175 (D-191, F7): the target's "within_in": N: the target unit is within N" of the attacking unit (D-009: of one
    // or more of its models; "attacks that target an enemy unit within 9\" of this unit": Purgatus Tactics), read when
    // the attack's batch is gathered. 0: not read.
    int target_within_in = 0;
    // M178 (D-195, F7): the target's "visible": true: the target unit is visible to the attacking model (10.01; "ranged
    // attacks that target a visible enemy unit": Targeter Optics), read when the attack's batch is gathered.
    bool target_visible = false;
    std::optional<RecordUnitFilter> attacker;
    // M149 (D-151): "ability": the weapons with that weapon ability of their own (Let the Galaxy Burn's "Torrent
    // weapons"); read on A only. M174b (D-189, WA2): on any value, and a list ("ability": [...], `any_ability`): the
    // weapons with one or more of those abilities of their own ("[Melta]/[Torrent] attacks": Forgefather).
    std::optional<WeaponAbility> ability;
    std::vector<WeaponAbility> any_ability;
    // M150 (D-152): "if the bearer's unit Fell Back this turn": the attacking unit made a fall-back move this turn.
    bool fell_back = false;
    // M158 (D-164): the attack itself (C9): a Psychic Attack (22.03: its weapon has [PSYCHIC]); the target is the closest
    // eligible enemy unit (D-010: tied for closest among the enemy units visible to the attacking model); the target is
    // hidden (13.09: every model of it); the attack's S is greater than the target's T (both as modified). A "target" or
    // an "attacker" may also require M158's unit state (RecordUnitFilter), the attacker's read on the attacking unit
    // (with "against" too: "if that enemy unit is Battle-shocked").
    bool psychic = false;
    bool closest = false;
    bool hidden = false;
    bool s_greater_than_t = false;
    // M174 (D-187, CN1): the attack's S less than the target's T ("a unit with a T greater than this unit's S"), or at
    // most it, both as modified.
    bool s_less_than_t = false;
    bool s_at_most_t = false;
    // M161 (D-167): the weapons of these names (G5: a weapon by name: Weapon::name, read as the profile's name or the part
    // before " - ", case aside), the weapons without any of these abilities of their own (G2: "excluding Blast
    // weapons"), and, on a modify of AP only, the attacks whose wound roll is a Critical Wound (G5: "on a Critical
    // Wound, improve the Armour Penetration characteristic of that attack by 1").
    std::vector<std::string> weapons;
    std::vector<WeaponAbility> without;
    bool critical_wound = false;
    // M174b (D-189, WA2): "not_weapons": the weapons of none of these names (read as "weapons"): "Other melee weapons"
    // beside the named ones (Full-throttle Assault).
    std::vector<std::string> not_weapons;
    // M203 (D-233, AT3): "half_range": true: the target is within half the weapon's range (24.25 [MELTA], 24.30 [RAPID
    // FIRE]: WeaponSelection::target_within_half_range, a "half_range" block's too; FURIOUS FUSILLADE, PROTOCOL OF THE
    // CONQUERING TYRANT); "cover": true/false: the target has the benefit of cover against the attack (13.08,
    // WeaponSelection::benefit_of_cover; Urban Warfare); "damage": {"at_most": N} or {"equal": N}: the attack's D
    // characteristic, fixed (a random D never matches; Fleshmetal Fusion). Read when the attack's batch is gathered.
    bool half_range = false;
    std::optional<bool> cover;
    int damage_at_most = 0;
    int damage_equal = 0;
    // M203 (D-233, AT4): "against": "closest": the attacks of enemy models whose closest eligible target is the effect's
    // unit (D-010: no other enemy unit visible to the attacking model is closer), whatever they target (COURAGEOUS
    // DIVERSION, read literally: D-230 section 6). With it `against` is true.
    bool against_closest = false;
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
    // M150 (D-152): with value ChargeRoll ("charge"): the charge target the modifier needs ("each time you select your
    // focus of hatred as a target of that unit's charge, add 1 to the Charge roll"), read when charge targets are
    // selected (11.04). M160 (D-166, M1): absent, the modifier is of every Charge roll made for the unit ("add 1 to
    // Advance and Charge rolls made for the bearer's unit"); AdvanceRoll ("advance") is the Advance roll's (09.06).
    std::optional<RecordUnitFilter> charge_target;
    // M158 (D-164): with value BattleShockRoll ("battle_shock_test"; "tests": Leadership tests too, 01.06.01): the
    // modifier of each Battle-shock (and Leadership) test taken for the effect's unit ("subtract 1 from that test").
    bool leadership_tests = false;
    // M163 (D-169): a charge roll's modifier "for each" unit of `per` other than the effect's unit (From All Sides: "for
    // each other HERETIC ASTARTES unit from your army that made a Charge move this phase"), at most `per_max` in all;
    // "against": of the Charge rolls of enemy units that select the effect's unit as a target of their charge
    // (Siegecraft), and with "not_cumulative": "negative" (`alone_negative`) not cumulative with the roll's other
    // negative modifiers (own decision: the most negative one of them applies).
    std::vector<RecordUnitFilter> per;  // one filter
    int per_max = 0;
    // M204 (D-234, FD1): "per": {"embarked_models": N}: the modifier is made once for each N models embarked within the
    // effect's TRANSPORT (rounding down): "+1 to its OC for every 3 models embarked" (Rapid Strike Vehicle).
    int per_embarked = 0;
    bool charge_against = false;
    bool alone_negative = false;
    // M203 (D-233, MD1): "instead_of": "battle_shock": a modify of OC that applies while the unit is battle-shocked instead
    // of 01.07's OC '-' (the pipeline's `instead_of`, D-147: Death Mask of Ollanius' "subtract 1 ... instead of changing it
    // to 0").
    bool instead_of_battle_shock = false;
    friend bool operator==(const RecordModify&, const RecordModify&) = default;
};

// "grant": a weapon ability (to the weapons of "weapons": {"type"}; absent: every weapon), a core ability (24.12 Feel No
// Pain, 24.33 Stealth) or a keyword.
// M151 (D-153): a weapon ability granted to the attacks of "attacks" (the attacking model's keywords, the target's:
// Hyper Adaptations' "each time a TYRANIDS model makes an attack that targets an enemy INFANTRY or SWARM unit, that
// attack has [SUSTAINED HITS 1]"), decided when the attack's batch is gathered (the target is known then).
struct RecordGrant {
    std::optional<WeaponAbility> weapon_ability;
    std::optional<WeaponKind> weapons;
    std::optional<AbilityText> core_ability;
    std::string keyword;
    RecordAttackFilter attacks;
    // M203 (D-233, GR1): "rule": a rule's name: the record of that rule (an army rule's or a datasheet ability's, as the
    // game carries it) is attached to the units the effect holds for when the game is built (Designated Targets' Signal
    // Flares, Battalion Commander's Voice of Command): a static effect only.
    std::string rule;
    friend bool operator==(const RecordGrant&, const RecordGrant&) = default;
};

// "critical": an unmodified hit or wound roll of "on"+ is a critical hit or wound (05.01, 05.02).
// M163 (D-169, Codex on PR 120): with "successful": true only a successful one is ("a successful unmodified Hit roll of
// 5+ scores a Critical Hit": the roll must still hit or wound after its modifiers).
struct RecordCritical {
    bool wound = false;
    int on = 6;
    bool successful = false;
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
// M164 (D-170): Leadership: a rule's Leadership test (01.06), re-rolled whole when it fails ("you can re-roll
// Leadership tests taken for that unit").
// M168b (D-175): "surge": a surge move's distance roll (21.02; Synaptic Goading).
// M174b (D-189, RR1): "attacks": a roll to determine a weapon's A (04.03, D-069: a ranged batch's random A, or a melee
// weapon's before its targets, D-104; "rolls to determine the A of a weapon": Nightforged Battery); "hazard": a hazard
// roll made for the unit (06.03: [HAZARDOUS], a Desperate Escape or a disembark's).
enum class RecordRoll : std::uint8_t { Hit, Wound, Save, Damage, Advance, Charge, BattleShock, Leadership, Surge, Attacks,
                                       Hazard };
[[nodiscard]] std::string_view to_string(RecordRoll r);

// M147 (D-149): which dice a re-roll is of (app 01.05.02: a die is re-rolled once, before modifiers; a roll of several
// dice added together is re-rolled whole).
enum class RecordDice : std::uint8_t {
    Ones,  // "ones": each die of the roll that shows a 1 (a hit, wound or save roll, or the advance roll)
    Any,   // "any": any of the roll's dice, the roller's pick (each attack's hit, wound or save roll)
    One,   // "one": one roll (one die; a roll of several dice added together in full)
    // M174b (D-189, RR1): "ones_and_twos": each die of the roll that shows a 1 or a 2 ("re-roll wound rolls of 1 and 2":
    // Eye of the Pack), as "ones".
    OnesAndTwos,
};
// The highest face a re-roll of `d` picks ("ones" 1, "ones_and_twos" 2); 0: any face.
[[nodiscard]] constexpr int reroll_face_limit(RecordDice d) {
    return d == RecordDice::Ones ? 1 : d == RecordDice::OnesAndTwos ? 2 : 0;
}

// "reroll": the effect's unit's (or bearer's) rolls of a kind, of the attacks of "attacks" (hit, wound and damage
// rolls). Mandatory unless the effect is "decision": "optional"; "any" and "one" are always the roller's decision.
// M148 (D-150): a re-roll's own "decision": "optional" (the roller's), for a triggered effect whose trigger is mandatory
// (Despoilers: "you can re-roll").
struct RecordReroll {
    RecordRoll roll = RecordRoll::Hit;
    RecordDice dice = RecordDice::Ones;
    RecordAttackFilter attacks;
    bool optional = false;
    // M168 (D-174): a Charge roll's re-roll "each time this unit declares a Charge that targets one or more units" of a
    // filter (Raider's Due: within range of an objective marker). 11.02 selects the targets after the roll (own
    // decision): it is offered while such an enemy unit is within 12", and once used the targets include one.
    std::optional<RecordUnitFilter> charge_target;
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

// M150 (D-152): D-147 block 8 (`move`) as a consolidation's: models can move `add` inches more (12.08's 3"), as long
// as the unit ends the move engaged where `end_engaged` (a model that moved more than 3" then needs it), and, where
// `normal_move_in` is set, the unit can make a Normal move of up to that many inches instead of the consolidation move
// (unengaged, within `normal_move_in_aura`'s range when named).
// M160 (D-166, M5): or `set`: models can move up to that many inches instead of 3" ("up to 6\" instead of up to 3\"": A
// Gory Path), passive too (with `set` or `add` alone).
struct RecordConsolidation {
    int add = 0;
    bool end_engaged = false;
    int normal_move_in = 0;
    std::string normal_move_in_aura;
    int set = 0;
    // M174b (D-189, MV4): "objective_mode": true: the unit can select the objective consolidation mode (12.08) regardless
    // of the move's Before Moving restrictions, while one or more objectives are within 3" of it (Establish Supremacy:
    // "your unit can move out of engagement range"); it ends that move unengaged and within range (app 12.08 After
    // Moving).
    bool objective_mode = false;
    // M181 (D-198, F1): "set": "D3+3": a random distance instead of 3" ("can move up to D3+3\"": Tactical Focus, Singular
    // Will), rolled as the move starts (RollDice{FightMove}, the unit's player's; MoveInProgress::fight_move_in).
    std::optional<DiceExpr> set_dice{};
    friend bool operator==(const RecordConsolidation&, const RecordConsolidation&) = default;
};

// M150 (D-152): D-147 block 8 (`move`) as eligibility: the unit is eligible to shoot (10.02) or to declare a charge
// (11.02) in a turn in which it advanced or fell back.
struct RecordEligible {
    bool shoot_after_advance = false;
    bool shoot_after_fall_back = false;
    bool charge_after_advance = false;
    bool charge_after_fall_back = false;
    // M163 (D-169): "is still eligible to declare a charge" after a Rapid Disembark (18.04) from a TRANSPORT that made a
    // Normal move this turn (Raid Leader; not after its ingress move).
    bool charge_after_rapid_disembark = false;
    // M178 (D-195, F1): "disembarking": the units that disembark from the rule's TRANSPORT that the Rapid Disembark
    // eligibility is for ("Each time a unit with the Deep Strike ability disembarks from this model after it has made a
    // Normal move, that unit is still eligible to declare a charge": Aerial Assault); absent: every unit.
    std::optional<RecordUnitFilter> disembarking;
    // M174b (D-189, AC1): 16.01's eligibility to start an action: "action": ["advanced", "fell_back", "engaged",
    // "battle_shocked"] (an Advance or Fall Back move made this turn, being engaged or battle-shocked does not prevent it:
    // Flexible Asset, Tactical Mainstay), and "shoot": ["action"] (starting an action does not prevent the unit from being
    // eligible to shoot: Tactical Mainstay).
    bool action_after_advance = false;
    bool action_after_fall_back = false;
    bool action_engaged = false;
    bool action_battle_shocked = false;
    bool shoot_after_action = false;
    friend bool operator==(const RecordEligible&, const RecordEligible&) = default;
};

// M151 (D-153): D-147 block 13, "fight_on_death": each time a model of the effect's unit is destroyed while it holds, if
// that model has not fought this phase, its player rolls one D6: on `on`+ it is not removed from play and fights with
// its unit after the attacking unit has finished making its attacks (app 05.04.05; Death Frenzy).
// M159 (D-165, T13): "roll": false (no roll: the model always stays, Hysterical Frenzy), "melee": true (only a model
// destroyed by a melee attack, Death Blow), and "modifiers" of the D6 ({"add" or "subtract": N, "if": a filter of the
// model's unit}: "adding 1 to the result if it is a Khorne unit"). M175 (D-191, F2): a modifier's "if" may read a Combat
// Doctrine ("with +1 to that roll if the assault doctrine is active for your unit": Duty in Death).
struct RecordFightOnDeathModifier {
    int add = 0;
    RecordUnitFilter unit_if;
    friend bool operator==(const RecordFightOnDeathModifier&, const RecordFightOnDeathModifier&) = default;
};
struct RecordFightOnDeath {
    int on = 4;
    bool roll = true;
    bool melee = false;
    std::vector<RecordFightOnDeathModifier> modifiers;
    // M175 (D-191, F2): "with_unit": true: the model is not removed, but its unit is not made to fight next: "do not
    // remove that model from the battlefield. When your unit has fought, or at the end of the phase (whichever comes
    // first), that model is removed from the battlefield" (A Worthy Death, Duty in Death).
    bool with_unit = false;
    // M204 (D-234, SD1): "shoot_on_death": {"on": N, "at": "destroyer", "as": "normal", "phase": "shooting"}: the same
    // block read as shooting on death: a model destroyed by an enemy unit's attacks (in its opponent's Shooting phase
    // only with "phase") is not removed from play on an N+; once the attacking unit has finished making its attacks it
    // can shoot (its unit's RuleShoot, those models only), then it is removed (its Deadly Demise then: Death Befitting An
    // Officer, Final Duty). Never read as a fight on death.
    bool shoot = false;
    bool at_destroyer = false;
    bool normal_only = false;
    bool shooting_phase = false;
    friend bool operator==(const RecordFightOnDeath&, const RecordFightOnDeath&) = default;
};

// M159 (D-165, T8): "battle_shock_step": in 08.03's Battle-shock step of its player's Command phase, the effect's unit
// takes a Battle-shock test even if it is neither Battle-shocked nor at or below Half-strength (one roll a unit,
// 08.03.01), with "add" ("subtract": negative) on that test, and with "no_other_tests" it takes no other Battle-shock
// test (a rule's) for the rest of the phase ("do not need to take any other Battle-shock tests in the same phase").
// M168b (D-175): "wounded_single": true: a unit with a Starting Strength of 1 is below it while it has lost one or more
// wounds (Pall of Despair: "if a unit has a Starting Strength of 1, it is considered to be below its Starting Strength
// while it has lost one or more wounds").
struct RecordBattleShockStep {
    int add = 0;
    bool no_other_tests = false;
    bool wounded_single = false;
    friend bool operator==(const RecordBattleShockStep&, const RecordBattleShockStep&) = default;
};

// ---- M160 (D-166): reserves, set-up and moves ----

// R2: "set_up": a permission for the unit's set-ups from Reserves (20.03, 20.04, 24.09), every one of them or (with
// `deep_strike`) only those using 24.09 Deep Strike ("The bearer's unit can be set up using the Deep Strike ability in
// ..."): from the first battle round ("from_round": 1, "in the Reinforcements step of your first, second or third
// Movement phase, regardless of any mission rules"; a unit that started the battle in Reserves, not a repositioned one),
// the battle round treated as `round_plus` higher ("treat the current battle round number as being one higher than it
// actually is"), and Deep Strike's set-up more than `more_than_in` inches from every enemy unit instead of 8" ("anywhere
// on the battlefield that is more than 6\" horizontally away from all enemy units").
// M166 (D-172): `your_movement_phase` holds it only for a set-up in its player's own Movement phase (Subterranean
// Tunnels' "In your Movement phase": not 15.07 Rapid Ingress at the end of the opponent's).
// M168b (D-175): or ("marker": {"name": N, "wholly_within_in": X, "more_than_in": Y}) a unit set up from Reserves in its
// player's Reinforcements step can be set up wholly within X" of one of its side's markers named N and more than Y"
// horizontally away from every enemy unit, instead of its usual area (Surprise Assault's Tunnel Markers).
struct RecordSetUpPermission {
    bool deep_strike = false;
    int from_round = 0;
    std::string marker;
    int marker_in = 0;
    int marker_more_than_in = 0;
    int round_plus = 0;
    int more_than_in = 0;
    bool your_movement_phase = false;
    // M181b (D-199, F2): "repositioned": true: a "from_round": 1 permission holds for a repositioned unit too (20.02: one
    // a rule placed into Strategic Reserves: "Place this unit in strategic reserves. This unit can make an ingress move in
    // your next Movement phase (including in your first turn)": Mist-wreathed Shadow Realms, Acrobatic Escape); "must":
    // true: in its player's Movement phase the unit must make that ingress move when it can be set up (Acrobatic
    // Escape's "must make an ingress move"; it stays only when no legal set-up is found).
    bool repositioned = false;
    bool must = false;
    // M204 (D-234, RS1): "edge_in": N: an ingress move sets the unit up wholly within N" of a battlefield edge instead of
    // 20.04's 6" ("wholly within 8\" of the battlefield edge": IMPOSING ARRIVAL), with "more_than_in" (if set) more than
    // that from every enemy unit instead of 8"; 20.04's other clauses (not in the opponent's deployment zone before the
    // third battle round) still hold.
    int edge_in = 0;
    friend bool operator==(const RecordSetUpPermission&, const RecordSetUpPermission&) = default;
};

// R3: "deny_set_up": enemy units set up on the battlefield from Reserves (an ingress move, 20.04; 24.09 Deep Strike)
// cannot be set up within `within_in` inches of the effect's models (the bearer, or the unit's models).
struct RecordDenySetUp {
    int within_in = 12;
    friend bool operator==(const RecordDenySetUp&, const RecordDenySetUp&) = default;
};

// M1 and M6: "advance": "do not make an Advance roll; instead, until the end of the phase, add `instead`\" to the Move
// characteristic" (09.06), or ("forbidden", an aura on enemy units only) the unit cannot start or end an Advance move
// within the aura's range ("Enemy units cannot start or end an Advance move within 6\" of this unit").
struct RecordAdvance {
    int instead = 0;
    bool forbidden = false;
    friend bool operator==(const RecordAdvance&, const RecordAdvance&) = default;
};

// M2: "move_through": each time the unit makes a move of `moves`, its models can move through the models of `models`
// (enemy models: friendly ones pass anyway, 03.01 / D-027; absent: none) and the terrain features `terrain` names (every
// one, or those `height_at_most`" or less in height; 13.06), and with `taller_roll` through taller ones too, a D6 being
// rolled after its unit has moved if one did (on a 1 the unit is Battle-shocked); with `desperate_escape_passed` its
// Desperate Escape hazard rolls are passed (app 09.07.01, FAQ Q13).
enum class RecordTerrainPass : std::uint8_t { None, All, UpTo };
struct RecordMoveThrough {
    std::vector<MoveType> moves;
    std::optional<RecordUnitFilter> models;
    RecordTerrainPass terrain = RecordTerrainPass::None;
    int height_at_most = 0;
    bool taller_roll = false;
    bool desperate_escape_passed = false;
    friend bool operator==(const RecordMoveThrough&, const RecordMoveThrough&) = default;
};

// M3: "surge": "In your opponent's Shooting phase, when an enemy unit has shot, if <condition> as a result of those
// attacks, this unit can make a surge move of up to <distance>" (21.01, 21.02; D-115's form as a record's block).
struct RecordSurge {
    DiceExpr distance{1, 6, 0};
    SurgeCondition condition = SurgeCondition::ModelDestroyed;
    friend bool operator==(const RecordSurge&, const RecordSurge&) = default;
};

// M5: "pile_in": each time the unit Piles In (12.03), its models can move up to `set` inches instead of 3", and `add`
// inches more.
struct RecordPileIn {
    int set = 0;
    int add = 0;
    std::optional<DiceExpr> set_dice{};  // M181 (D-198, F1): "set": "D3+3" (DEVOUT PUSH), as RecordConsolidation's
    friend bool operator==(const RecordPileIn&, const RecordPileIn&) = default;
};

// M6: "enemy_fall_back": each time an enemy unit of `units` within Engagement Range of the effect's unit Falls Back, it
// must take Desperate Escape tests (app 09.07.01: the Desperate Escape mode, a hazard roll for each model), each hazard
// roll with `hazard`'s modifiers ("if that enemy unit is also Battle-shocked, subtract 1 from each of those Desperate
// Escape tests").
struct RecordEnemyFallBack {
    RecordUnitFilter units;
    std::vector<RecordFightOnDeathModifier> hazard;
    friend bool operator==(const RecordEnemyFallBack&, const RecordEnemyFallBack&) = default;
};

// ---- M161 (D-167): grants, stratagems and objectives ----

// M166 (D-172): "always_in_aura": the effect's unit is always within that rule's aura of its army ("the selected units
// are always considered to be within Synapse Range of your army", Neuroloids): read by every reader of the aura (its
// effects and a filter's "in_aura"), on the battlefield, for the aura's units.
struct RecordAlwaysInAura {
    std::string rule;
    friend bool operator==(const RecordAlwaysInAura&, const RecordAlwaysInAura&) = default;
};

// G4: "no_cover": the effect's unit cannot have the benefit of cover (13.08) against attacks, whatever would give it
// (terrain, Stealth, a record, Smokescreen, [INDIRECT FIRE]): "until the end of the phase, that unit cannot have the
// Benefit of Cover".
struct RecordNoCover {
    friend bool operator==(const RecordNoCover&, const RecordNoCover&) = default;
};

// G4: "ineligible": the effect's unit is not eligible to shoot (10.02) and/or to declare a charge (11.02) ("until the end
// of the turn, it is not eligible to declare a charge"; "that enemy unit is not eligible to shoot this phase").
// M174b (D-189): "embark": not eligible to embark within a TRANSPORT (18.02; MV2: Purgation Push), "fall_back": it cannot
// make a Fall Back move (09.07; MV5: Black Rage).
struct RecordIneligible {
    bool shoot = false;
    bool charge = false;
    bool embark = false;
    bool fall_back = false;
    friend bool operator==(const RecordIneligible&, const RecordIneligible&) = default;
};

// G4: "targetable_within": the effect's unit "can only be selected as the target of a ranged attack if the attacking
// model is within `in`\"", or within `lone_operative_in`\" while the unit has Lone Operative (24.24; "or, if your unit
// has the Lone Operative ability, if the attacking model is within 6\"").
struct RecordTargetableWithin {
    int in = 0;
    int lone_operative_in = 0;
    friend bool operator==(const RecordTargetableWithin&, const RecordTargetableWithin&) = default;
};

// G6: "rider": riders on another rule (by its record's name, "Dark Pacts") each time the effect's unit uses it: its choice
// made of every option ("both_options": "select both abilities"), its test's modifier ("test_add": "subtract 1 from the
// resulting Leadership test"), its failed test re-rolled ("test_reroll": "can re-roll Leadership rolls") or its test
// passed ("test_passed": "automatically passes the Leadership test"), and mortal wounds added to those it inflicts on
// the unit ("mortal_wounds_add": "if it suffers one or more mortal wounds as a result of that Dark Pact, add 1").
struct RecordRider {
    std::string rule;
    bool both_options = false;
    int test_add = 0;
    bool test_reroll = false;
    bool test_passed = false;
    int mortal_wounds_add = 0;
    // M166 (D-172): "army": true: a rider on the rule each time its army uses it (Psychic Terror: "if one or more
    // Neurotyrants from your army are on the battlefield when you unleash the Shadow in the Warp, subtract 1 from the
    // Battle-shock test each enemy unit must take as a result"): held by a unit of the rule's side on the battlefield,
    // applied to the tests that use makes (each record once, however many units hold it). Only "test_add".
    bool army = false;
    friend bool operator==(const RecordRider&, const RecordRider&) = default;
};

// G6: "lose_rule": the effect's units do not have the rule of that name ("HERETIC ASTARTES models from your army lose
// the Dark Pacts ability"): its attachment to them is not made when the game is built.
// M181 (D-198, F8): in a triggered effect, "Lone Operative": its units do not have that core ability while the entry
// holds ("Enemy units do not have Lone Operative": Dead-shot), read by lone_operative_mm(state, unit).
struct RecordLoseRule {
    std::string rule;
    friend bool operator==(const RecordLoseRule&, const RecordLoseRule&) = default;
};

// S2: "overwatch": Fire Overwatch (15.08) and the effect's unit: its snap shooting scores hits on an unmodified hit roll
// of `hits_on`+ instead of 6 (15.09; "hits are scored on unmodified Hit rolls of 5+"), or ("forbidden") enemy units
// cannot use it to shoot at this unit ("Enemy units cannot use the Fire Overwatch Stratagem to shoot at this unit").
struct RecordOverwatch {
    int hits_on = 0;
    bool forbidden = false;
    friend bool operator==(const RecordOverwatch&, const RecordOverwatch&) = default;
};

// M151 (D-153): D-147's long tail: a clause no block covers and no other rule of the catalogues needs, applied by a small
// hand-written rule behind the record interface (the record names it, so the inventory, staleness and the notice treat
// it like any record; its status is "hand_written"). The names known:
// - "hive_predators" (Hyper Adaptations): each time a TYRANIDS model makes an attack that targets an enemy CHARACTER
//   unit, if a Critical Hit is scored, that attack has [PRECISION] (an attack pool of its own, app 05.03.02);
// - "black_crusade" (Black Crusade): the unit's bolt pistols, boltguns and combi-bolters have [DEVASTATING WOUNDS] while
//   the unit has not already inflicted 6 wounds this turn using that ability (counted on the effect's entry).
struct RecordHandWritten {
    std::string name;
    friend bool operator==(const RecordHandWritten&, const RecordHandWritten&) = default;
};
// M168 (D-174): "blast": {"fewer_than_five": true}: the unit is treated as containing fewer than five models for the
// purpose of [BLAST] (24.05: Preservation Imperative), read when the attacks at it are gathered.
struct RecordBlast {
    friend bool operator==(const RecordBlast&, const RecordBlast&) = default;
};
// M168 (D-174): "selected_up_to": {"as": name, "times": N}: the unit can be selected by a "once_each" selection named
// `as` up to N times while their entries are in force ("The bearer's unit can be regenerated up to twice per phase,
// instead of once": Regenerating Monstrosity, Feed the Swarm's "regenerated").
struct RecordSelectedUpTo {
    std::string as;
    int times = 2;
    friend bool operator==(const RecordSelectedUpTo&, const RecordSelectedUpTo&) = default;
};

// M168 (D-174): "deadly_demise": {"automatic": true}: a stratagem's effect at a deadly_demise WHEN: no D6 is rolled for
// that model's Deadly Demise; its mortal wounds are inflicted as on a 6 (24.08; a random number still rolled).
// M204 (D-234, DD1): "deadly_demise": {"on": N, "modifiers": [{"add": N, "if": filter}], "weapons": [names]}: a Deadly
// Demise succeeds on an N+ instead of a 6 (24.08's D6, its modifiers for the destroyed model's unit folded in: a +1 to the
// roll is a success one lower): a passive block on the model's own records (Unstable Payload: "on a 4+ instead"), or,
// with "weapons", on the attacker's: an enemy model destroyed by an attack made with a weapon of those names (Armour
// Obliteration: "on a 3+ instead"), or a stratagem's effect at a deadly_demise or a destroyed moment for its TARGET's
// queued Deadly Demises (DISHARMONISATION CASCADE, SPITEFUL DEMISE; NOBLE SACRIFICE's "+1 if ARMIGER"). The lowest holds.
struct RecordDeadlyDemise {
    bool automatic = false;
    int on = 0;  // 0: "automatic" (M168)
    std::vector<RecordFightOnDeathModifier> modifiers;
    std::vector<std::string> weapons;
    friend bool operator==(const RecordDeadlyDemise&, const RecordDeadlyDemise&) = default;
};

// M168 (D-174): "retaliate": {"per": "attack_allocated" | "model_destroyed", "type": "melee" | "ranged", "max_dice": N}:
// while its entry holds for the unit, each attack of that type allocated to it (an attack that wounds, 05.03), or each of
// its models destroyed by an attack, adds a die for the attacking unit (at most N per attacking unit); once that unit's
// attacks are resolved, the record's "retaliation" effect runs with those dice ("per": "counted") on it ("units":
// "trigger"): Brutal Attrition, Selfless Demise.
// "destroys_model": each enemy model the unit's own attacks destroy, its dice the unit's once its attacks are resolved
// (Glut of Souls: "each time it makes an attack that destroys an enemy model, roll one D6 ... after all of its attacks
// have been resolved"; the retaliation effect's subject is then the unit).
// M210 (D-240, LA3): "enemy_wound_lost": each wound an enemy model loses while its unit is within Engagement Range of the
// unit, by whatever takes it, the unit's own once the attacking unit's attacks are resolved, or at once outside attacks
// (CALLOUS SACRIFICE).
enum class RetaliatePer : std::uint8_t { AttackAllocated, ModelDestroyed, DestroysModel, EnemyWoundLost };
// "victim": only the models of this filter destroyed count ("if one or more enemy CHARACTER models were destroyed as a
// result of those attacks"); "as": the count's name, read by a retaliation effect that names it.
struct RecordRetaliate {
    RetaliatePer per = RetaliatePer::AttackAllocated;
    std::optional<WeaponKind> type;
    int max_dice = 0;
    std::optional<RecordUnitFilter> victim;
    std::string as;
    friend bool operator==(const RecordRetaliate&, const RecordRetaliate&) = default;
};

inline constexpr std::string_view kHivePredators = "hive_predators";
inline constexpr std::string_view kBlackCrusade = "black_crusade";
inline constexpr int kBlackCrusadeWounds = 6;  // "has not already inflicted 6 wounds this turn"
// - "bodyguard_lists" (M164, D-170: Attached Unit, a wargear Leader): a Muster Armies rule of which leaders can be
//   attached to the unit, which BSData's bodyguard lists (a datasheet's "bodyguards", 19.01) already carry: nothing in
//   play (D170_BodyguardLists checks the lists against the rule).
inline constexpr std::string_view kBodyguardLists = "bodyguard_lists";
// - "core_definition" (M165, D-171: Ambush Predators' "Deep Strike"): a detachment's copy of a core ability's own
//   definition (24.09), which the engine plays wherever a unit has that ability: nothing more in play.
// - "rule_listed" (M165, D-171: Higher Imperatives): a rule giving units another rule that BSData already links on their
//   datasheets (Protean Purpose on both Norn datasheets): nothing in play; the linked rule's own record applies it.
inline constexpr std::string_view kCoreDefinition = "core_definition";
inline constexpr std::string_view kRuleListed = "rule_listed";
// - "warlord_listed" (M166, D-172: Hunter Organism, "This model cannot be your Warlord"): a Muster Armies rule the
//   catalogue's Warlord rules already carry (D-139: its Warlord entry is hidden; army_problems refuses it): nothing in
//   play.
// - "army_rule_copy" (M166, D-172: the Hyperadapted Raveners' wargear Shadow in the Warp): a wargear ability whose text is
//   the army rule of that name: its bearers' unit has the army rule (22.02 read as for the datasheet's own), attached
//   when the game is built (attach_records); nothing else in play.
inline constexpr std::string_view kWarlordListed = "warlord_listed";
inline constexpr std::string_view kArmyRuleCopy = "army_rule_copy";
// - "detachment_listed" (M168, D-174: Protean Purpose): an army rule BSData links on datasheets that a detachment gives
//   them (Talons of the Norn Queen's Higher Imperatives): nothing in play; the detachment's rule of that name applies it,
//   only in that detachment.
inline constexpr std::string_view kDetachmentListed = "detachment_listed";
// - "transport_listed" (M178, D-195: a Space Marines TRANSPORT's Transport ability): a transport capacity the fetch tool
//   already reads into the datasheet's "transport" block (M111, D-113: capacity, keywords, exclusions, spaces; 18):
//   nothing more in play.
inline constexpr std::string_view kTransportListed = "transport_listed";
// - "limit_listed" (M180, D-197: Inquisitorial Henchmen, Navy Bodyguards): a Muster Armies allowance of units that don't
//   count towards a category's number, which BSData's conditional category limits already count (D-154: "Assigned
//   Agents - Retinue" raised per INQUISITOR and VOIDFARERS CHARACTER unit): nothing in play.
inline constexpr std::string_view kLimitListed = "limit_listed";
// - "muster_listed" (M181b, D-199: Assigned Agents): a Muster Armies rule the muster checks already carry: its caps are
//   BSData's conditional category limits (D-154) and its DEDICATED TRANSPORT clause is app 18.01's (D-113: a DEDICATED
//   TRANSPORT that starts with no unit embarked is refused): nothing in play.
inline constexpr std::string_view kMusterListed = "muster_listed";
// - "section_listed" (M201, D-231: the abilities of a datasheet's own profile section, "Psychic Abilities", "Warmaster",
//   "Shadow Form", "Primarch of the First Legion", which the fetch tool reads since PF1): one of the texts the
//   datasheet's ability naming the section ("This model has the psychic abilities listed in the Psychic Abilities
//   section") already applies through its own record, written from Wahapedia's texts before BSData's section was read
//   (D-163 section 4, D-178 section 5): nothing more in play.
inline constexpr std::string_view kSectionListed = "section_listed";
// M168b (D-175): hand-written rules applied in play (D-153: named, never keyed on a rule's name elsewhere):
// - "fortification" (the FORTIFICATION army rule): while an enemy unit is only within Engagement Range of one or more of
//   the rule's side's FORTIFICATION units, it can still be selected as the target of ranged attacks (04.02's unengaged
//   target), each such attack -1 to hit unless made with a [PISTOL] weapon, and its models take no Desperate Escape test
//   for Falling Back while Battle-shocked unless they would move over enemy models (09.07);
// - "malign_cover" (Malign Cover): a ranged attack's target has the benefit of cover (13.08) when one of its models is not
//   fully visible to the attacking model because of the rule's FORTIFICATION model (decided when the targets are
//   selected, as 15.10's Smokescreen, D-114);
// - "mortal_thralls" (Mortal Thralls): while its entry holds, each wound roll an enemy unit would make for an attack that
//   targets the entry's unit, when the entry's selected DAMNED unit is visible to the attacking model and an eligible
//   target of that attack, is not made: the DAMNED unit suffers mortal wounds equal to that attack's Damage instead.
inline constexpr std::string_view kFortification = "fortification";
inline constexpr std::string_view kMalignCover = "malign_cover";
inline constexpr std::string_view kMortalThralls = "mortal_thralls";
// M181 (D-198, F7): "selfless_protector" (Selfless Protector): each ranged attack allocated to an IMPERIAL KNIGHTS model
// of the rule's side, other than the rule's own, when that model is not fully visible to the attacking unit's models
// because of the rule's model: the benefit of cover (decided when the targets are selected, as Malign Cover's) and a 4+
// invulnerable save against that attack (read at 05.03's groups, SaveAgainst's attacker).
inline constexpr std::string_view kSelflessProtector = "selfless_protector";
// The hand-written names with nothing to apply in play (a passive effect's only block).
[[nodiscard]] inline bool inert_hand_written(std::string_view name) {
    return name == kBodyguardLists || name == kCoreDefinition || name == kRuleListed || name == kWarlordListed ||
           name == kArmyRuleCopy || name == kDetachmentListed || name == kTransportListed || name == kLimitListed ||
           name == kMusterListed || name == kSectionListed;
}

// M168 (D-174): "tally": {"destroyed_by": filter}: while its entry holds, each enemy model destroyed by a unit of its side
// of the filter adds one to the entry's tally (ActiveRuleEffect::wounds): "Keep a tally of how many enemy models are
// destroyed by NURGLE LEGIONES DAEMONICA models from your army during the battle" (Tally of Pestilence).
struct RecordTally {
    RecordUnitFilter destroyed_by;
    friend bool operator==(const RecordTally&, const RecordTally&) = default;
};

// ---- M168b (D-175): the long tail's blocks ----

// "close_quarters": {"weapons": [names], "no_hit_penalty": true}: the effect's models can make ranged attacks with
// `weapons` at enemy units within Engagement Range of their unit (10.06's close-quarters shooting: even a [BLAST] one)
// provided no other friendly unit is within Engagement Range of that enemy unit; with `no_hit_penalty` their ranged
// attacks suffer no -1 to hit for their unit being engaged (10.06's MONSTER/VEHICLE models): Siege Shield.
// M203 (D-233, AT4): "weapons": "all": every ranged weapon (Ceaseless Cannonade); "abilities": the weapons with one of
// these abilities of their own (POINT-BLANK BARRAGE's [BLAST] weapons); "no_hit_penalty": {"except": [abilities]}: the
// attacks with a weapon of one of them keep 10.06's penalty (Ceaseless Cannonade's [INDIRECT FIRE] weapons).
// M209 (D-239, F1): "no_hit_penalty" without weapons or abilities: no weapon gains 10.06's shooting, the penalty is not
// suffered (Close-quarters Warfare).
struct RecordCloseQuarters {
    std::vector<std::string> weapons;
    bool no_hit_penalty = false;
    bool every_ranged = false;
    std::vector<WeaponAbility> abilities;
    std::vector<WeaponAbility> penalty_kept;
    friend bool operator==(const RecordCloseQuarters&, const RecordCloseQuarters&) = default;
};
// M210 (D-240, LA3): "targets_unengaged": true: for selecting the targets of ranged weapons, enemy units are not within
// Engagement Range of the effect's unit (CALLOUS SACRIFICE): 04.02's and 17.03's checks of an engaged target. The unit's
// own close-quarters shooting (10.06) stays (own decision: the rule only lifts a restriction).
struct RecordTargetsUnengaged {
    friend bool operator==(const RecordTargetsUnengaged&, const RecordTargetsUnengaged&) = default;
};
// "use_datasheet": {"datasheet": its file (data/units/...), "unless_types": [model types]}: while the unit contains no
// model of those types, it uses that datasheet (its name, keywords and abilities, and their records: ArmyRulesState::templates); the
// switch happens once, the first time none is left ("If, at any point, this unit contains no Pink Horrors models, use
// the Blue Horrors datasheet for this unit").
struct RecordUseDatasheet {
    std::string datasheet;
    std::vector<std::string> unless_types;
    friend bool operator==(const RecordUseDatasheet&, const RecordUseDatasheet&) = default;
};
// "set_back_up": {"on": N}: when the effect's model is destroyed (the effect's "limit": the first time), at the end of the
// phase its player rolls a D6 (RollKind::SetBackUp): on N+ it is set back up with its full wounds, as close as possible
// to where it was destroyed and not within Engagement Range of an enemy model (FlowState::set_back_ups; Chirurgeon,
// Delightful Agonies).
struct RecordSetBackUp {
    int on = 2;
    // M204 (D-234): "wounds": "D3": set back up with a random number of wounds remaining (Tough to Kill: "with D3 wounds
    // remaining"; its player's RollDice{SetBackUpWounds} once the D6 succeeds; at most its W). Unset: `wounds`.
    std::optional<DiceExpr> wounds_dice;
    // M176 (D-192, F4): "wounds": N: set back up with N wounds remaining ("with 3 wounds remaining": Ordained Sacrifice;
    // at most its W), instead of its full wounds. 0 (omitted): full.
    int wounds = 0;
    friend bool operator==(const RecordSetBackUp&, const RecordSetBackUp&) = default;
};
// "surge_options": {"reroll": true, "objective": true}: the surge move of the unit its entry holds for: its distance D6
// can be re-rolled, and it can end as close as possible to the closest objective marker instead of the closest enemy unit
// (21.02; Synaptic Goading).
// M174b (D-189, MV1): "objective": "instead": "instead of selecting a surge target, you can select the closest objective
// to that unit" (Fist of the God-Emperor's New Rule): the move has no surge target (21.02: then engaged with no enemy
// unit), each moved model ends closer to that objective.
struct RecordSurgeOptions {
    bool reroll = false;
    bool objective = false;
    bool objective_instead = false;
    friend bool operator==(const RecordSurgeOptions&, const RecordSurgeOptions&) = default;
};
// "start_in_reserves": {"uncounted": true}: the unit starts the battle in Strategic Reserves (20.01), and it (with the units
// embarked within it) counts toward no limit on Reserves (Aerial Seeding). M181d (D-203): {}: it starts there and counts
// toward the limit as any unit placed in Strategic Reserves (Drop Pod Assault: "must start the battle in strategic
// reserves").
struct RecordStartInReserves {
    bool uncounted = false;
    friend bool operator==(const RecordStartInReserves&, const RecordStartInReserves&) = default;
};
// "arrival_disembark": {"more_than_in": N, "no_embark": true}: the units embarked within it disembark as soon as it is set
// up from Reserves, each model more than N" from every enemy model (18.04's set-up otherwise); then no unit can embark
// within it (Aerial Seeding).
// M174b (D-189, TP1): "assault": true: the units disembark by an assault disembark move (app 18.06: no After Moving
// restriction) instead of a Rapid Disembark ("must make a disembark/assault disembark move": Drop Pod Assault).
struct RecordArrivalDisembark {
    int more_than_in = 0;
    bool no_embark = false;
    bool assault = false;
    friend bool operator==(const RecordArrivalDisembark&, const RecordArrivalDisembark&) = default;
};
// "marker_removal": {"name": N, "within_in": X, "not_keywords": [...]}: one of its side's markers named N is removed when
// an enemy model (not of those keywords) ends any kind of move within X" of it (Surprise Assault).
struct RecordMarkerRemoval {
    std::string name;
    int within_in = 3;
    std::vector<std::string> not_keywords;
    // M207 (D-237): "at": "end_of_phase": "at the end of every phase, if an enemy unit is within 1\" of a ... token you
    // set up, that token is removed" (Vox-relay beacon), instead of as an enemy unit's move ends.
    bool end_of_phase = false;
    friend bool operator==(const RecordMarkerRemoval&, const RecordMarkerRemoval&) = default;
};
// "overrides" is an effect's key (RecordEffect::overrides), not a block.

// M173 (D-180): the Combat Doctrines' passive parts, each a block of its own: "doctrine_active": [names] (CD3: those
// doctrines are active for the effect's unit in addition to any other, while the effect holds: "The tactical doctrine
// is active for this unit in addition to any other combat doctrine"), "doctrine_never": [names] (CD3: they cannot be
// active for it: "The devastator/tactical doctrine cannot be active for this unit"), and "doctrine_extra":
// {"doctrines": [names], "one_of": bool} (CD2, an army's: each of those doctrines can be selected one additional time
// per battle, or with "one_of" one of them can: "You can select the assault doctrine or tactical doctrine one
// additional time per battle"). One of the three lists is set.
struct RecordDoctrine {
    std::vector<std::string> active;
    std::vector<std::string> never;
    std::vector<std::string> extra;
    bool one_of = false;
    friend bool operator==(const RecordDoctrine&, const RecordDoctrine&) = default;
};

// M174 (D-187, TR2): "entrenched": true: the effect's unit is entrenched while the effect holds (its "while": in a
// terrain area, not set up this turn, no model moved more than 3"; none: always, Defensive Mastery). Read by the filter
// part "entrenched"; an effect with this block reads no "entrenched" or "doctrine" condition (no loop).
struct RecordEntrenched {
    friend bool operator==(const RecordEntrenched&, const RecordEntrenched&) = default;
};
// M174 (D-187, PS1): "psyker_level": N: the unit's psyker level (Librarian (Psyker Level 1); the highest of its rules'
// counts); "psychic_limit": true: in a battle round the unit can use psychic abilities whose total psychic level (an
// effect's "psychic_level") is at most its psyker level (Librarius, for the units it holds for).
struct RecordPsyker {
    int level = 0;
    bool limit = false;
    friend bool operator==(const RecordPsyker&, const RecordPsyker&) = default;
};

// ---- M174b (D-189): moves, transports, actions and weapons ----

// TP1: "disembark": {"mode": "assault" or "shock", "after": "normal" or "advance"} on a TRANSPORT: in its player's
// Movement phase, once it has ended a Normal (Advance) move this phase, the units embarked within it can make an assault
// (shock) disembark move (app 18.06, 18.07; Assault Ramp, Rapid Disembarkation). {"within": true} on the disembarking
// unit: each of its models can be set up within the set-up distance of its TRANSPORT instead of wholly within it
// (Aggressive Disembarkation).
struct RecordDisembark {
    std::optional<DisembarkMode> mode;  // Assault or Shock
    MoveType after = MoveType::Normal;
    bool within = false;
    // M204 (D-234, EM1): "after_advance": true, on the embarked unit's own records: it can disembark after its TRANSPORT
    // has Advanced this phase (18.04's eligibility waived for it), as a Rapid disembark (not eligible to declare a charge
    // this turn), and it counts as having made a Normal move this phase (Vanguard Honours).
    bool after_advance = false;
    friend bool operator==(const RecordDisembark&, const RecordDisembark&) = default;
};
// TP2: "no_embark": true on a TRANSPORT: units cannot embark within it (Deployment Complete: it is set up on the
// battlefield by its ingress move and every unit within it disembarks then).
struct RecordNoEmbark {
    friend bool operator==(const RecordNoEmbark&, const RecordNoEmbark&) = default;
};
// TP2: "transport_spaces": {"models": filter, "spaces": N}: for transport capacity (18.01) each model of the effect's
// unit of that model filter takes up the space of N models, 0-3 (Faithful Cenobytes 0, Curse of the Wulfen 2), instead
// of the TRANSPORT's own count for it.
struct RecordTransportSpaces {
    RecordUnitFilter models;
    int spaces = 1;
    // M204 (D-234, FD1): "firing_deck": N: each weapon of such a model counts as N models' weapons for a TRANSPORT's
    // Firing Deck X (24.14: the models selected count N each against X; Embarking's "2 models' weapons");
    // "as_keywords": [keywords]: the model can embark as if it had those keywords, for 18.01's capacity (Compact: "as if
    // it were an INFANTRY model"); "transports": filter: only within a TRANSPORT of that filter (Compact's "ASTRA
    // MILITARUM TRANSPORT"; Embarking's "a TRANSPORT"). "spaces" 0-12 since M204 (Compact: 7).
    int firing_deck = 1;
    std::vector<std::string> as_keywords;
    std::optional<RecordUnitFilter> transports;
    friend bool operator==(const RecordTransportSpaces&, const RecordTransportSpaces&) = default;
};
// TP2: "embark_as_bodyguard": true: while the effect's model leads a unit (19.01), it can embark within any TRANSPORT its
// bodyguard unit can: 18.01's keywords are read on the bodyguard's models alone (Authority of the Inquisition).
struct RecordEmbarkAsBodyguard {
    friend bool operator==(const RecordEmbarkAsBodyguard&, const RecordEmbarkAsBodyguard&) = default;
};
// WA1: "remove": {"weapon_ability": name, "attacks": filter}: the weapons of the effect's models (of the attacks of the
// filter, read without a target) do not have that ability ("Do not have [Heavy]": Walking Fortress; "Do not have
// [Blast]": Forged in Fire), wherever their abilities are read (a grant of it too).
struct RecordRemoveAbility {
    WeaponAbility ability;
    RecordAttackFilter attacks;
    friend bool operator==(const RecordRemoveAbility&, const RecordRemoveAbility&) = default;
};
// WA1: "rapid_fire": {"full_range": true, "attacks": filter}: the [RAPID FIRE] attacks of the filter benefit from it when
// targeting units up to that attack's maximum range (24.30's half range read as its range: Codex Fire-Patterns).
struct RecordRapidFireRange {
    RecordAttackFilter attacks;
    friend bool operator==(const RecordRapidFireRange&, const RecordRapidFireRange&) = default;
};
// WA4: "weapon": {"name": N, "type": ..., "profiles": [...]}: the effect's model has this weapon too (a datasheet's
// weapon entry, data/units' form; Imperium's Sword, its profile from Wahapedia), added when the game is built.
struct RecordAddWeapon {
    Weapon weapon;
    friend bool operator==(const RecordAddWeapon&, const RecordAddWeapon&) = default;
};
// ST1: "no_stratagems": {"all": true} or {"core": [names], "wahapedia": [ids]}: the effect's unit cannot be targeted by
// its controlling player's stratagems: every one (Coronal Susurrant), or those named (a core stratagem's JSON name; a
// faction stratagem by its Wahapedia id: Inner Circle's Tactical Dreadnought Fortitude).
struct RecordNoStratagems {
    bool all = false;
    std::vector<std::string> core;
    std::vector<std::string> wahapedia;
    friend bool operator==(const RecordNoStratagems&, const RecordNoStratagems&) = default;
};
// ST2: "explosives": {"range_in": N}: when the effect's unit is the TARGET of Explosives (15.05), the enemy unit can be
// one within N" of its model instead of 8" (still visible and unengaged); once per battle where the effect's "limit"
// says, counted when an enemy unit beyond 8" is selected (Gheistskull).
struct RecordExplosives {
    int range_in = 8;
    friend bool operator==(const RecordExplosives&, const RecordExplosives&) = default;
};

// M188 (D-214, RP2): "on_activation": {"name": N, ...}: each time the unit an effect holds for (its own, while led, in an
// aura) activates the activation N (RecordEffect::activation: Reanimation Protocols), its heal changes: "heal": D3 more
// wounds healed, rolled with its own dice ("that unit heals an additional D3 wounds": Nanoscarab Reanimation Beam), "add":
// N added to its roll ("+1 to the roll": Recursive Reanimation), or "reroll": its player can re-roll its dice ("you can
// re-roll the dice to see how many wounds are regenerated": Their Number is Legion). One of the three per block.
struct RecordOnActivation {
    std::string name;
    DiceExpr heal = DiceExpr::fixed(0);
    int add = 0;
    bool reroll = false;
    friend bool operator==(const RecordOnActivation&, const RecordOnActivation&) = default;
};

// ---- M203 (D-233): conditions, attacks and stratagems ----

// CV1: "screen": the effect's models screen others: a ranged attack's target model of `models` (a model filter, its
// side the record's; absent: every model) that is not fully visible to the attacking model (`per_model` false: to the
// attacking model, for its whole unit, 15.10's reading) or to every model in the attacking unit (`per_model` true: as
// the attack is allocated to it, D-198's reading) because of the effect's models has the benefit of cover against it;
// with `self`, the effect's own unit is its target's too ("either your unit, or a unit that is not fully visible ...
// because of one or more models in your unit": SUMP-SMOG SCREEN). 15.10 Smokescreen's and D-198's Selfless Protector's
// cover query, generalised (STALWART PROTECTOR, Rolling Fortress, Reinforced Cover). An invulnerable save from a screen
// is no form (Codex on PR 204: no text of batches 4.4-4.6 reads one; Selfless Protector's stays hand-written).
struct RecordScreen {
    std::optional<RecordUnitFilter> models;
    bool per_model = false;
    bool self = false;
    friend bool operator==(const RecordScreen&, const RecordScreen&) = default;
};
// AT3: "half_range": {"attacks": filter}: the attacks of the filter count their target as within half range (24.25,
// 24.30 and the "half_range" filter part: "that target is always considered to be within half range of that weapon",
// Close-range Titan Killer).
struct RecordHalfRange {
    RecordAttackFilter attacks;
    friend bool operator==(const RecordHalfRange&, const RecordHalfRange&) = default;
};
// ST3: "only_target": {"selected": name, "if_eligible": bool, "type": "ranged"/"melee"}: the effect's unit's models can
// only target the units of that selection of its side with those attacks ("each time a model in your unit fights, it can
// only target that enemy unit": ENGINE OF WRATH); with `if_eligible`, only while one of them is an eligible target
// ("if that enemy unit is an eligible target, you can only select that enemy unit": MERCILESS FUSILLADE).
struct RecordOnlyTarget {
    std::string selected;
    bool if_eligible = false;
    std::optional<WeaponKind> type;
    friend bool operator==(const RecordOnlyTarget&, const RecordOnlyTarget&) = default;
};
// ST3: "shocked_target": true: its player can target the effect's unit with stratagems while it is battle-shocked (01.07's
// bar waived: Grim Determination).
struct RecordShockedTarget {
    friend bool operator==(const RecordShockedTarget&, const RecordShockedTarget&) = default;
};

// ---- M202 (D-232): Astra Militarum's Orders (OR2-OR4) ----

// An Order block, one kind per JSON key, read for the models (or the unit) its effect holds for:
// - "order_allowance": {"count": N, "units": filter, "only": [names]}: OR2, an OFFICER model's Orders line ("This OFFICER
//   can issue up to 2 Orders to REGIMENT units. This OFFICER can only issue the Duty and Honour! and Fix Bayonets!
//   Orders"): N Orders each battle round, to units of the filter, of those Orders (none listed: any it can issue);
// - "order_count": {"add": N, "command_phase": true}: OR3, N more Orders each battle round, counted with the
//   allowance on its datasheet ("Add 1 to the number of Orders each OFFICER model ... can issue, as stated on their datasheet");
//   "command_phase": only for Orders issued in its player's Command phase ("In your Command phase, the bearer can issue
//   one additional Order"); with its effect's "limit", that many times (Servo-scribes' once per battle);
// - "order_range": {"in": N} (the model's Orders reach units within N", not 6": Laud Hailer, Master Vox);
//   {"marker": name, "within_in": N, "units": filter} (a unit of the filter within N" of one of its side's markers of
//   that name is within range of every OFFICER of its side: the Vox-relay Beacon); {"regardless": true, "units": filter}
//   (units of the filter at any range); {"embarked": true} (the model issues Orders while its unit is embarked within a
//   TRANSPORT, measured from that TRANSPORT's models: VOX-RELAY); "next": true on any of them: only for the model's next
//   Order (its effect's entry ends once it has issued one: Decisive Command);
// - "order_eligible": {"units": filter, "orders": [names]}: OR3, each allowance of the model can also issue Orders to
//   units of the filter, and those Orders too ("Add SQUADRON to the list of units each OFFICER unit ... can issue Orders
//   to"; "COMMISSAR models can issue the Take Aim! Order");
// - "order_also": OR3, the Order is also issued to other units (RecordOrderAlso);
// - "orders_at_once": N: OR4, the unit can be affected by up to N different Orders at the same time (Command Rod);
// - "order_lasting": {"battle": true}: OR4, an Order issued to the unit affects it until a new Order is issued to it, it
//   is battle-shocked or the battle ends (Independent Operatives); {"battle_shock": false}: Orders issued to it do not
//   cease when it becomes battle-shocked (Grim Determination);
// - "order_with": name: OR4, when the unit is issued an Order it is also affected by that Order (Stalwart's Honours);
// - "share_orders": true: OR4, the units this effect's entries hold for share their Orders: each is affected by the
//   Orders affecting the others (COORDINATED ACTION's two units, until the end of the phase).
enum class OrderBlockKind : std::uint8_t { Allowance, Count, Range, Eligible, Also, AtOnce, Lasting, With, Share };

// OR3's "order_also": the other units, "up_to": N (its player's choice of none to N), "any": true (any number) or
// "every": true (every one, no choice: Decisive Command's "every other eligible friendly unit within 6" of that
// eligible unit"); "units": their filter, each one also eligible for the Order (not battle-shocked, its "to"), its
// "within_in" measured from the unit first issued it; "own_unit": only when that unit is the issuer's own (Exemplary
// Officer); "if_to": that unit's filter (Calm Under Fire's SQUADRON); "orders": only for those Orders (OVER THE TOP's
// Move! Move! Move!); "regardless": at any range from the issuer (otherwise within its range, as the first unit);
// "first_in_phase": only for the first Order a unit of its army issues in this Command phase (Decisive Command).
struct RecordOrderAlso {
    int up_to = 1;
    bool any = false;
    bool every = false;
    RecordUnitFilter units;
    bool own_unit = false;
    std::optional<RecordUnitFilter> if_to;
    std::vector<std::string> orders;
    bool regardless = false;
    bool first_in_phase = false;
    // M207 (D-237): "eligible": false: every unit named, whichever units the OFFICER can issue Orders to ("you can select
    // up to two other PLATOON units ... That Order is also issued to each of those units": Exemplary Officer).
    bool any_unit = false;
    friend bool operator==(const RecordOrderAlso&, const RecordOrderAlso&) = default;
};

struct RecordOrders {
    OrderBlockKind kind = OrderBlockKind::Allowance;
    int count = 0;                         // an allowance's N, a count's added N, orders_at_once's N
    std::optional<RecordUnitFilter> units;  // an allowance's, a marker's or regardless range's, an eligible's
    std::vector<std::string> orders;       // an allowance's "only", an eligible's and (M207, D-237) a range's "orders"
    bool command_phase = false;            // a count's
    int range_in = 0;                      // a range's "in", a marker's "within_in"
    std::string marker;                    // a range's
    bool regardless = false;               // a range's
    bool embarked = false;                 // a range's
    // M209 (D-239, F4): an embarked range's "one_officer": true: one OFFICER model embarked within the TRANSPORT each of
    // its player's Command phases, whatever its number of Orders ("one OFFICER model embarked within this TRANSPORT can
    // issue Orders": Mobile Command Vehicle), read from IssuedOrder::through.
    bool one_officer = false;
    bool next = false;                     // a range's or an also's
    RecordOrderAlso also;
    bool battle = false;                   // a lasting's
    bool keep_on_battle_shock = false;     // a lasting's {"battle_shock": false}
    std::string with;                      // order_with's Order
    friend bool operator==(const RecordOrders&, const RecordOrders&) = default;
};

using RecordBlockVariant = std::variant<RecordModify, RecordGrant, RecordCritical, RecordCover, RecordIgnoreModifiers,
                                 RecordRollChange, RecordReroll, RecordSetRoll, RecordConsolidation, RecordEligible,
                                 RecordFightOnDeath, RecordHandWritten, RecordBattleShockStep, RecordSetUpPermission,
                                 RecordDenySetUp, RecordAdvance, RecordMoveThrough, RecordSurge, RecordPileIn,
                                 RecordEnemyFallBack, RecordNoCover, RecordIneligible, RecordTargetableWithin,
                                 RecordRider, RecordLoseRule, RecordOverwatch, RecordAlwaysInAura, RecordBlast,
                                 RecordSelectedUpTo, RecordDeadlyDemise, RecordRetaliate, RecordTally,
                                 RecordCloseQuarters, RecordUseDatasheet, RecordSetBackUp, RecordSurgeOptions,
                                 RecordStartInReserves, RecordArrivalDisembark, RecordMarkerRemoval, RecordDoctrine,
                                 RecordEntrenched, RecordPsyker, RecordDisembark, RecordNoEmbark, RecordTransportSpaces,
                                 RecordEmbarkAsBodyguard, RecordRemoveAbility, RecordRapidFireRange, RecordAddWeapon,
                                 RecordNoStratagems, RecordExplosives, RecordOrders,          // M202 (D-232)
                                 RecordScreen, RecordHalfRange, RecordOnlyTarget, RecordShockedTarget,  // M203
                                 RecordOnActivation,                                          // M188 (D-214)
                                 RecordTargetsUnengaged>;                                     // M210 (D-240)

WH40K_VARIANT_COMPILED_ONCE(RecordBlock, RecordBlockVariant);

enum class RecordWhen : std::uint8_t {
    Always,  // while the source is on the battlefield (22.04: a wargear ability while its bearer is)
    Led,     // {"while": {"led": true}}: while a CHARACTER model is leading the effect's unit (19.04)
    Aura,    // {"aura": ...} (22.01)
    // M151 (D-153): {"while": {"wounds_remaining": {"from": X, "to": Y}}}: while the rule's model has X-Y wounds
    // remaining (a datasheet's damaged profile: the Tyrannofex's "Damaged: 1-5 Wounds Remaining"); "this_model" only.
    WoundsRemaining,
};
enum class RecordWho : std::uint8_t {
    Unit,     // "unit": every model of the unit that has the rule (the whole attached unit, 19.04)
    Models,   // "this_model" / "bearer": the rule's own models (an enhancement's, a wargear ability's bearers)
    Leaders,  // "leaders": the models of the CHARACTER leading the unit (19.04)
    Army,     // M148 (D-150): "army": the rule is the army's, used once for it (a trigger's who)
    // M158 (D-164): "selected": the effect's blocks hold for the units its "select" step selected, friendly or enemy
    // ("until the end of the phase, each time a model in that unit makes an attack, subtract 1 from the Hit roll": W1);
    // a triggered effect's or a stratagem's with a select step.
    Selected,
    // M164 (D-170): "trigger": a triggered effect's blocks hold for the unit the trigger is about (Reorder Reality: "that
    // enemy unit's ranged weapons have the [HAZARDOUS] ability"), for its "for".
    Trigger,
};

// M148 (D-150): the triggers (D-147 section 2's "on").
enum class RecordTrigger : std::uint8_t {
    StartOfBattleRound,  // "start_of_battle_round" (07.01; "round": that battle round only)
    StartOfTurn,         // "start_of_turn" (07.02)
    EndOfTurn,           // "end_of_turn" (07.02 End of Turn step)
    StartOfPhase,        // "start_of_phase"
    EndOfPhase,          // "end_of_phase"
    CommandPhase,        // "command_phase": in the Command phase, resolved in 08.04 Command Abilities
    SelectedToShoot,     // "selected_to_shoot" (10.02)
    SelectedToFight,     // "selected_to_fight" (12.04)
    HasShot,             // "has_shot": the unit's (or model's) ranged attacks are resolved
    Destroyed,           // "destroyed": a unit of "units" is destroyed (resolved once the attacks are, 05.04.04)
    AttackAllocated,     // "attack_allocated": an attack allocated to the rule's model (05.04)
    RuleUsed,            // "rule_used": the unit used the rule "rule" (Despoilers after a Dark Pact)
    // M149 (D-151):
    ShootStep,         // "shoot_step": a stratagem's WHEN "your Shooting phase", used at the Shoot decision (10.02)
    TargetsSelected,   // "targets_selected": just after a unit has selected its targets (10.02 / 04.02 with its Shoot
                       // action; 12.04 once its melee attacks are declared)
    StratagemTargets,  // "stratagem_targets": a unit is targeted with a stratagem (15.01.01's cost changes)
    // M150 (D-152): "ends_move": an enemy unit (the trigger's unit, "units") ends a move in the Movement phase (a normal,
    // advance or fall-back move, "moves"; an ingress or disembark move too when "moves" is absent).
    EndsMove,
    // M150 (D-152): "consolidate_step": a stratagem's WHEN "just before a unit from your army Consolidates", used at the
    // Consolidate decision (12.07), as shoot_step at the Shoot decision.
    ConsolidateStep,
    // M150 (D-152): "deployed": "after both players have deployed their armies" (the Redeploy stage, the Companion's
    // step 9).
    Deployed,
    // M159 (D-165):
    HasFought,           // "has_fought": the unit's (or model's) melee attacks are resolved (T1)
    DestroysUnit,        // "destroys_unit": the rule's unit (its models) destroyed an enemy unit of "victim" (T2)
    DestroysModel,       // "destroys_model": the rule's unit (its models) destroyed an enemy model of "victim" (T2)
    ModelDestroyed,      // "model_destroyed": a model of the rule's unit is destroyed (T3)
    SetUp,               // "set_up": a unit is set up on the battlefield during the battle ("how") (T5)
    DeclaresCharge,      // "declares_charge": the rule's unit declares a charge (11.02 step 1, before its roll) (T6)
    EndsChargeMove,      // "ends_charge_move": the rule's unit ends a Charge move (11.04) (T6)
    SelectedToMove,      // "selected_to_move": a unit is selected to make a move of "moves" (09.02, before it) (T7)
    ReinforcementsStep,  // "reinforcements_step": the start of the Move Units step (app 09.02.03) (T9)
    TestTaken,           // "test_taken": a unit takes a Battle-shock or Leadership test ("tests", "if") (T10)
    Targeted,            // "targeted": a unit ("by") selects the rule's unit as a target of its attacks (T12)
    // M168 (D-174): "deadly_demise": a stratagem's WHEN only: a model with Deadly Demise was just destroyed, before its
    // D6 (24.08; "units": its unit), offered once the attacks are resolved (Detonator, Corrosive Viscera).
    DeadlyDemise,
    // M168b (D-175): "suffers_mortal_wounds": a stratagem's WHEN only: a unit of its side ("units") is about to suffer a
    // set of mortal wounds (06.02's, outside an attack), before its Feel No Pain rolls (Catalytic Biofortification).
    SuffersMortalWounds,
    // M168b (D-175): "makes_surge_move": a stratagem's WHEN only: just before a unit of its side makes a surge move, before
    // its distance roll (21.02; Synaptic Goading).
    MakesSurgeMove,
    // M168b (D-175): "ends_any_move": the rule's own unit ("units": "self") or an enemy unit ends any kind of move (a
    // normal, advance, fall-back, charge, pile-in, consolidation, surge or rule's move; not a set-up), in any phase
    // (Floating Death).
    EndsAnyMove,
    // M174 (D-187, TG1): "selects_charge_targets": a unit selects its charge targets (11.04 Before Moving: its
    // StartChargeMove), before its Charge move; a stratagem's WHEN too ("when an enemy unit selects charge targets").
    SelectsChargeTargets,
    // M181 (D-198, F1): "pile_in_step": a stratagem's WHEN "when a unit is selected to make a pile-in move", used at the
    // Pile In decision (12.02; TARGET "about_to_pile_in"), as consolidate_step at the Consolidate decision.
    PileInStep,
    // M181 (D-198, F6): "opponent_gains_cp": the rule's opponent gains CP as the result of a rule (a record's CP gained;
    // never 08.02's, nor a gain made by an opponent_gains_cp rule: Spy Network).
    OpponentGainsCp,
};
[[nodiscard]] std::string_view to_string(RecordTrigger t);

enum class RecordPhase : std::uint8_t { Any, Command, Movement, Shooting, Charge, Fight };
enum class RecordPlayer : std::uint8_t { Any, Self, Opponent };  // whose turn: the rule's player's, the opponent's

struct RecordOn {
    std::vector<RecordTrigger> on;  // one or more
    // M168 (D-174): "weapons": destroys_model: the destroying attack's weapon is one of these (Swallow Whole: "as a result
    // of an attack made by this model's gaping maw").
    std::vector<std::string> weapons;
    RecordPhase phase = RecordPhase::Any;
    std::vector<RecordPhase> phases;  // M149 (D-151): "phase" as a list (any of them); empty: `phase`
    // M168 (D-174, Codex on PR 125): each listed phase's player (Any: `player`'s), an element {"phase", "player"}
    // ("Your opponent's Shooting phase or the Fight phase": Corrosive Viscera's trigger is no enemy unit's).
    std::vector<RecordPlayer> phase_players;
    RecordPlayer player = RecordPlayer::Any;
    int round = 0;                           // start_of_battle_round: 0 each
    // M168b (D-175): "from_round" / "to_round": only in battle round N onwards ("from the second battle round onwards":
    // Screaming Descent) or up to N ("during the first or second battle round": Psychostatic Disruption); 0: any.
    int from_round = 0;
    int to_round = 0;
    std::string rule;                        // rule_used: the rule's name
    std::optional<RecordUnitFilter> units;   // the trigger's unit
    bool wounded = false;                    // "if": {"wounded": true}: a subject model has lost wounds (02.02.05)
    // M150 (D-152): ends_move's "moves" (empty: every move of the phase) and "if": {"unengaged": true} (the rule's unit
    // is not within Engagement Range of an enemy unit).
    std::vector<MoveType> moves;
    bool unengaged = false;
    // M159 (D-165): destroys_unit's and destroys_model's "victim" (the enemy unit or model destroyed: its keywords, a
    // model's own, 19.03); has_shot's and has_fought's "if": {"destroyed": {"units" or "models": filter}} (those attacks
    // destroyed one or more enemy units or models of it); set_up's "how"; test_taken's "tests" (absent: both; true:
    // Battle-shock tests) and its "if" ({"passed": bool}), and rule_used's ({"passed": bool, "result_at_least": N}: the
    // rule's own test); targeted's "by" (the attacking unit, measured from the rule's models).
    std::optional<RecordUnitFilter> victim;
    std::optional<RecordUnitFilter> destroyed_units;
    std::optional<RecordUnitFilter> destroyed_models;
    std::vector<RecordSetUp> how;
    std::optional<bool> battle_shock_tests;
    std::optional<bool> passed;
    int result_at_least = 0;
    std::optional<RecordUnitFilter> by;
    // M176 (D-192, F9): a stratagem's destroyed WHEN's "by_enemy": true: "when a friendly DEATH COMPANY unit is
    // destroyed by an enemy unit" (Death Begets Vengeance): an enemy unit destroyed it (the trigger's destroyer).
    bool by_enemy = false;
    // M162 (D-168, T11): rule_used's "if": {"option": N}: the used rule's choice was its option N (1-based), or every
    // option (a rider's "select both abilities"): "each time a unit ... gains [LETHAL HITS] as the result of a Dark Pact".
    std::uint32_t option = 0;
    // M163 (D-169, Codex on PR 120): has_shot's and has_fought's "bearer": true: the rule's models' own attacks ("after
    // the bearer has shot, select one enemy unit hit by one or more of those attacks"), whatever the effect's "who": the
    // trigger needs one of them to have attacked, and only their hits are its candidates.
    bool bearer = false;
    // M164 (D-170): "if": {"unit": filter}: the rule's unit holds this filter (its state, keywords or models) when the
    // trigger fires.
    std::optional<RecordUnitFilter> unit_if;
    // M164 (D-170): ends_move's "units": "self": the rule's own unit ended its move ("after this unit ends a Normal
    // move": Plunder).
    bool self = false;
    // Codex on PR 121 (D-170): deployed's "if": {"on_battlefield": true}: the rule's unit is on the battlefield, or
    // embarked within a TRANSPORT that is ("if this unit is on the battlefield (or any TRANSPORT it is embarked within is
    // on the battlefield)": Fleet Command), where another deployed rule's holds in reserves too (Alien Cunning's).
    bool on_battlefield = false;
    // M166 (D-172, Codex on PR 123): "one_or_more": true: the trigger is about "one or more units from your army with
    // this ability" (Grasping Tendrils: "an enemy unit within Engagement Range of one or more units ... with this
    // ability is selected to Fall Back, you can roll one D6"): one use for its side each time, however many of its
    // units hold it (the first attached).
    bool one_or_more = false;
    // M168 (D-174): attack_allocated's "if": {"psychic": true}: the allocated attack is a Psychic Attack (22.03: Null
    // Nodules' "when a Psychic Attack is allocated to the bearer").
    bool psychic_attack = false;
    // M168b (D-175): has_shot's "if": {"targets": filter}: the shooting unit's attacks targeted a unit of this filter,
    // measured from the rule's models ("when an enemy unit makes a ranged attack that targets a friendly HERETIC
    // ASTARTES unit within 3\" of this model, after that enemy unit has shot": Guns Blazing, with "units" of the enemy).
    std::optional<RecordUnitFilter> targets;
    // M174b (D-189, TP2): "if": {"embarked": true}: the rule's unit is embarked within a TRANSPORT on the battlefield when
    // the trigger fires ("if this unit is embarked within a Transport unit": Damocles-Class Uplink); its rule is found
    // while it is embarked, its steps' "from": "transport" measured from that TRANSPORT.
    bool embarked = false;
    // M207 (D-237): set_up's "if": {"transport": {"within_in": N}}: a friendly unit disembarked from a TRANSPORT within
    // N" of the rule's models ("Each time a friendly ... unit disembarks from a Transport within 6\" of this model").
    int transport_within_in = 0;
    // M181 (D-198, F4): has_shot's "hit_with": the rule's models scored a hit with one of these weapons (a profile's name
    // or its stem, as `weapons` elsewhere; "if this model scored a hit with its Jindarii tox-cycler": Tox-cycler).
    std::vector<std::string> hit_with{};
    // M181 (D-198, F9): has_fought's "if": {"destroyed": "self"}: the rule's own model was destroyed by those attacks
    // ("when an enemy unit has fought, if this model was destroyed by those attacks": Death Vision of Sanguinius): heard
    // by its destroyed model, about the enemy unit (TriggeredRule::about_model: the model as it was).
    bool destroyed_self = false;
    // M179 (D-196, F2): an ends_move WHEN's "if": {"fell_back_from": true}: the trigger's unit, ending a Fall Back
    // move, was engaged with the rule's unit as that move began ("when an enemy unit that was engaged with this unit
    // ends a fall-back move": Exploit Their Cowardice; EndedMove::left).
    bool fell_back_from = false;
    // M179 (D-196, F3): "destroyed"'s "within_in": N: a unit those attacks destroyed had one or more of its models they
    // destroyed within N" of the rule's unit where it was destroyed ("if those attacks destroyed a friendly DARK ANGELS
    // unit within 6\" of this unit": Storm of Vengeance).
    int destroyed_within_in = 0;
    // M203 (D-233, CN5): "if": {"on_battlefield": "itself"}: the rule's unit itself is on the battlefield (not embarked:
    // Guerrilla Honours' "if the bearer is on the battlefield"); ends_any_move's "units" and "moves" (the moving unit's
    // filter and its move types: Tripwires' Normal, Advance, Charge or Fall Back moves in any phase) and "from": "unit"
    // (the units' "within_in" measured from every model of the rule's unit, an attached one whole, 19.01: "within 8" of
    // the bearer's unit"). M206 (D-236): an ends_move trigger's "from": "unit" too (Screening Line).
    bool on_battlefield_itself = false;
    bool from_unit = false;
    // M202 (D-232, OR1): an army rule's (a detachment rule's) "holders": filter: the trigger is heard by each unit of its
    // side on the battlefield of the filter, as that unit's own rule (measured from its models; "who": "unit" is that
    // unit): an Order's triggered rule ("On My Signal (Order): ... Each time an enemy unit ends a Normal or Advance move
    // within 8\" of this unit, this unit can make a Normal move": "holders": {"order": "On My Signal"}).
    std::optional<RecordUnitFilter> holders;
    friend bool operator==(const RecordOn&, const RecordOn&) = default;
};

// M148 (D-150): the units a step is about: the effect's subject unit, the units the effect selected, or a filter.
// M159 (D-165): or the unit the trigger is about ("trigger": the destroyed, set-up, moving or tested unit; a destroys
// trigger's victim; a targeted trigger's attacking unit; a stratagem's WHEN unit), and, for the mortal wounds of a roll
// made for each unit of a filter, the unit rolled for (Each, not spelled).
enum class RecordUnits : std::uint8_t { Subject, Selected, Filter, Trigger, Each };

// M159 (D-165): where a step's filter ("within_in", "visible", "engaged") is measured from: the rule's unit (its own
// models where the effect is the bearer's), or the trigger's unit ("from": "trigger"; never a destroyed unit, own
// decision). M167 (D-173 section 11): or every model of the rule's unit ("from": "unit": "this model's unit", an attached
// unit whole, 19.01), where the rule's own models are one part of it.
// M168 (D-174): or a destroys_unit trigger's victim's last model ("from": "victim": "each other unit from your opponent's
// army that is within 3\" of it ... before removing the last model in that unit": Executioner).
// M174b (D-189, TP2): Transport: measured from the TRANSPORT the rule's unit is embarked within ("within 6\" of that
// Transport unit").
// M181 (D-198, F5): Selected: measured from each unit the effect's select step selected, a selected unit within 0" of
// itself ("the target unit and each other enemy unit within 6\" of the target unit": Thundershock).
enum class RecordFrom : std::uint8_t { Rule, Trigger, Unit, Victim, Transport, Selected };

// "test": a Leadership test (01.06.01) or a battle-shock test (01.07.02) for each of `units`, each modifier added to it
// (an amount, or only for a unit within "within" of a unit of "of"); on a failed Leadership test, the "fail" mortal
// wounds on that unit.
struct RecordTestModifier {
    int add = 0;  // "add" or "subtract" (negative)
    int within_in = 0;
    std::optional<RecordUnitFilter> of;
    // M158 (D-164): "if": only for a tested unit of this filter ("subtracting 1 if that enemy unit is Below
    // Half-strength"; C10).
    std::optional<RecordUnitFilter> unit_if;
    friend bool operator==(const RecordTestModifier&, const RecordTestModifier&) = default;
};
// M159 (D-165, K2): mortal wounds on each unit of a filter ("each enemy unit within 6\" of this model"), measured
// `from` the rule's unit or the trigger's.
struct RecordMortalWounds {
    DiceExpr amount = DiceExpr::fixed(1);
    RecordUnits units = RecordUnits::Subject;
    bool psychic = false;  // 22.03: a psychic ability's mortal wounds are a psychic attack
    RecordUnitFilter filter;
    RecordFrom from = RecordFrom::Rule;
    // M168 (D-174): "model": true: on the rule's own model alone ("that PSYKER model suffers D3 mortal wounds"): the
    // excess is lost once it is destroyed (06.02 on that model; Feel No Pain per wound until then).
    bool model = false;
    // M168b (D-175): "amount": "counted": a retaliation's count (TriggeredRule::count: Mortal Thralls' Damage redirected).
    bool counted = false;
    friend bool operator==(const RecordMortalWounds&, const RecordMortalWounds&) = default;
};
// M159 (D-165, K2): a test's filter is measured `from` the rule's unit or the trigger's ("each enemy unit within 6\" of
// this model must take a Battle-shock test").
struct RecordTest {
    bool battle_shock = false;
    RecordUnits units = RecordUnits::Subject;
    RecordUnitFilter filter;
    std::vector<RecordTestModifier> modifiers;
    std::optional<RecordMortalWounds> fail;
    RecordFrom from = RecordFrom::Rule;
    // M179 (D-196, F4): "fail": [{"remain_stationary": "trigger"}]: a failed test makes the tested unit, the trigger's
    // unit selected to Fall Back, Remain Stationary instead ("that unit must take a Leadership test: if that test is
    // failed, that unit must Remain Stationary instead": Transfixing Gaze).
    bool fail_stationary = false;
    friend bool operator==(const RecordTest&, const RecordTest&) = default;
};
// "select": `count` units of "units" (on the battlefield; "hit": hit by the subject's attacks), kept as "as".
// M149 (D-151): the filter's "within_in" and "visible" are measured from the subject unit; a selection "as" a name
// replaces its side's earlier selection of that name (Endless Ire's new focus of hatred).
// M159 (D-165): "hit" with "psychic": hit by those attacks made with a [PSYCHIC] weapon (22.03; C9); the filter's
// "within_in", "visible" and "engaged" measured `from` the trigger's unit ("from": "trigger").
enum class RecordBecomes : std::uint8_t { Nothing, Trigger, Unit };
struct RecordSelect {
    RecordUnitFilter units;
    bool hit = false;
    int count = 1;
    // M163 (D-169): "count": {"incursion": N, "strike_force": M} (25.03's battle size, ArmyRulesState::strike_force;
    // 0: `count` at either) and "up_to": true (one to that many: Warp Portals).
    int count_strike_force = 0;
    bool up_to = false;
    std::string as;
    bool psychic = false;
    // M164 (D-170): "once_each": a unit an entry of the same rule in force still holds selected can't be selected
    // ("each model can only be selected for this ability once per Command phase": Master of Mechanisms).
    bool once_each = false;
    // M168 (D-174): "once_each": "named": an entry of any rule of its side whose selection has the same "as" counts too
    // ("A unit can only be regenerated once per phase": Feed the Swarm's and Reclaim Biomass's "regenerated").
    bool once_each_named = false;
    RecordFrom from = RecordFrom::Rule;
    // M165 (D-171): "targets": true: one of the units the subject unit's attacks target (10.02 / 12.04: its selected
    // targets; "Select one enemy unit that was selected as the target of one or more of your unit's attacks").
    bool targets = false;
    // M167 (D-173, G5): with "hit": the units hit by attacks made with these weapons ("hit by one or more of those
    // attacks made with an Acheron flame cannon"; a profile's name or its stem before " - ", as `weapons` elsewhere).
    std::vector<std::string> weapons;
    // M168 (D-174): "destroyer": true: the unit that destroyed the trigger's unit (a destroyed WHEN's: "the enemy unit
    // that just destroyed your HARVESTER unit"), read from the trigger like "hit".
    bool destroyer = false;
    // M176 (D-192, F5): "count": "all": every unit of the filter, selected without a decision ("Visible enemy units within
    // 6\" of your unit": Skyborne Surveillance).
    bool all = false;
    // M179 (D-196, F5): the units' "in_reserves": true: units in Strategic Reserves alone ("select up to one friendly
    // SPACE WOLVES unit in strategic reserves": High King of Fenris).
    bool in_reserves = false;
    // M181b (D-199, F1): "charge_targets": true: one of the charge targets the trigger's charging unit selected (a
    // selects_charge_targets trigger's: "that was one of those charge targets"); "embark": true: a unit eligible to embark
    // within the rule's own unit, a TRANSPORT, with every model within 3" of it (18.02: "is eligible to embark within this
    // TRANSPORT. If every model in that unit is within 3\" of this TRANSPORT").
    bool charge_targets = false;
    bool embark = false;
    // M207 (D-237): "becomes": the unit selected is, for the effect's later steps, the trigger's unit ("trigger": the
    // enemy unit the rule's shooting is at) or the unit the steps are of ("unit": "select one enemy unit ... and one
    // friendly REGIMENT unit ... That REGIMENT unit can then either ...": Counterstrategist).
    RecordBecomes becomes = RecordBecomes::Nothing;
    // M203 (D-233): AT3: with "hit", the units hit by attacks made with weapons with one of these abilities of their own
    // ("one or more of those attacks made with an Indirect Fire weapon scored a hit": Remorseless Barrage); CN5: "other":
    // true: never the rule's own unit ("one other IMPERIAL KNIGHTS model": the Knights' KC1).
    std::vector<WeaponAbility> abilities;
    bool other = false;
    // M209 (D-239, F2): "others": a filter: with a named weapon's "targets" and "within_in", which units within that
    // distance of a target join it, instead of `units` ("the target unit and every other enemy INFANTRY unit within 3\" of
    // that unit": Tremor Quake; no "side": either side's, "every other unit within 3\"": Concussive Wave).
    std::optional<RecordUnitFilter> others;
    friend bool operator==(const RecordSelect&, const RecordSelect&) = default;
};
// "choose": one of `options` lists of blocks (their blocks are the effect's, RecordEffect::block_option).
// M151 (D-153): the object form {"options": [...], "as": name, "unlike": name}: the option chosen is kept under `as`
// (Hyper Adaptations' "hyper_adaptation"), and the option its side keeps under `unlike` can't be chosen (Predatory
// Imperative: "You cannot select the same Hyper-adaptation you selected at the start of the first battle round"; the
// two records list the same options in the same order).
struct RecordChoose {
    std::uint32_t options = 0;
    std::string as;
    std::string unlike;
    // M158 (D-164): "once_each": each option can be chosen once per battle by its side (Synaptic Imperatives: F2).
    bool once_each = false;
    // M168 (D-174): "objectives": true: the options after the named ones are the battlefield's objective markers, in the
    // mission's order (Singular Purpose: "Select one objective marker"), read by "objective": {"chosen": as}.
    bool objectives = false;
    // M181 (D-198, F10): a choice of one option, kept under `as`, is made as its step starts, without a decision (an
    // army's rule used for its effect alone: Howling Onslaught's "friendly ... units benefit from the Master of Wolves
    // rule", read by the "chosen" filter part).
    // M181b (D-199, F5): "up_to": N: one to N of the options, a set (kOptionSet) read by "chosen" for each option in it
    // ("select up to two Primarch of the First Legion abilities"); 0: one option.
    int up_to = 0;
    friend bool operator==(const RecordChoose&, const RecordChoose&) = default;
};
// M149 (D-151): a row of a roll's table: on a face from `from` to `to`, these mortal wounds.
// M159 (D-165, K6): or (and) blocks that hold from then (the row is the effect's option `option`, 1-based, as a
// choice's: RecordEffect::block_option), and mortal wounds on the subject, the selected units or the trigger's unit
// ("on a 1, that PSYKER suffers D3 mortal wounds").
struct RecordTableRow {
    int from = 1;
    int to = 6;
    std::optional<RecordMortalWounds> mortal_wounds;
    std::uint32_t option = 0;
    // M168 (D-174): "select": true: in a roll for each unit, the unit rolled for is added to the effect's selection
    // (its later steps' "selected": "on a 5+, that unit suffers 3 mortal wounds and must take a Battle-shock test").
    bool select = false;
    friend bool operator==(const RecordTableRow&, const RecordTableRow&) = default;
};
// M158 (D-164): a modifier of a roll step's D6 (C10): "add" N if the rule's unit (its own models: the bearer) is of the
// filter "if", or N for each unit on the battlefield of the filter "per" ("for each Battle-shocked enemy unit").
struct RecordRollModifier {
    int add = 1;
    std::optional<RecordUnitFilter> if_subject;
    std::optional<RecordUnitFilter> per;
    // M181 (D-198, F9): "if_engaged_with": a unit of this filter was within Engagement Range of the rule's model where it
    // was destroyed (TriggeredRule::about_model; "+2 to that roll if this model was engaged with an enemy WARLORD unit").
    std::optional<RecordUnitFilter> engaged_with;
    // M209 (D-239, F3): "near_models": {"within_in": N, "models": a filter of model keywords and types}: one or more
    // friendly models of the filter within N" of the rule's models, its own unit's too ("adding 1 to the result if there
    // are one or more friendly OFFICER models within 6\"": Vox-caster).
    std::optional<RecordUnitFilter> near_models;
    int near_in = 0;
    friend bool operator==(const RecordRollModifier&, const RecordRollModifier&) = default;
};
// "roll": one D6; on "on"+ the player gains "cp" CP. M149 (D-151): or a table of results ("table": Fleshy Curse's D6).
// M158 (D-164): "modifiers" of the D6 (its CP form).
// M159 (D-165, K2): "units": one D6 for each unit of a filter (measured `from` the rule's unit or the trigger's), or for
// the trigger's unit, each roll's success ("on"+) or row inflicting its mortal wounds on that unit; and a success's
// mortal wounds ("do": [{"mortal_wounds": ...}]) in place of the CP.
struct RecordRollStep {
    int on = 4;
    int cp = 0;
    std::vector<RecordTableRow> table;
    std::vector<RecordRollModifier> modifiers;
    RecordUnits units = RecordUnits::Subject;
    RecordUnitFilter filter;
    RecordFrom from = RecordFrom::Rule;
    std::optional<RecordMortalWounds> success;
    // M160 (D-166, M6): a success makes the trigger's unit, selected to Fall Back, Remain Stationary instead ("do":
    // [{"remain_stationary": "trigger"}]: "on a 3+, that enemy unit must Remain Stationary instead").
    bool success_stationary = false;
    // M168 (D-174): a success selects the unit rolled for ("do": [{"select": "rolled"}]: "roll one D6: on a 2+ that unit
    // must make a Battle-shock test", the test a later step on the "selected" units).
    bool success_select = false;
    // M168 (D-174): "options": N: N D6s, each face f making the effect's choice option f hold too (the effect's option
    // becomes the set: kOptionSet; Creations of Bile's "randomly determine two by rolling two D6", duplicates no more);
    // "reroll_if_warlord": the player can re-roll one or more of the dice if their WARLORD has one of these keywords
    // (a datasheet's name is one, app 02.01.01: "If FABIUS BILE is your WARLORD ... you can re-roll one or both").
    int option_dice = 0;
    std::vector<std::string> reroll_if_warlord;
    // M204 (D-234, AR1): "max_successes": N or {"incursion": N, "strike_force": M}: in a roll for each unit, at most that
    // many successes count (the units rolled for in unit order; later ones fail): "a maximum number of enemy units can
    // become shaken ... Incursion 2, Strike Force 3" (Creeping Barrage). 0: no maximum.
    int max_successes = 0;
    int max_successes_strike_force = 0;
    friend bool operator==(const RecordRollStep&, const RecordRollStep&) = default;
};
// M149 (D-151): "heal": the subject unit heals `amount` wounds (app 02.02.04: each wound to a model that has lost
// wounds, else revives a destroyed model, not a CHARACTER, with one wound), or ("return_models": true) its player can
// return up to `amount` destroyed models to it (app 01.02.03, with full wounds). Each returned model is set up by its
// player (decision::ReturnModel).
// M159 (D-165, K3): "dice": "all" (each model of it that has lost wounds regains them all: Grotesque Regeneration),
// "one_model" (one model, its player's pick, regains up to the amount: app 02.02.04's excess is lost), "models" (only the
// models of this filter heal or return: "destroyed BATTLELINE models", "Bodyguard models"), and "units": "selected"
// (the unit the effect's one select step selected). An effect of the rule's own model ("who": "this_model") heals only
// that model and revives none.
struct RecordHeal {
    DiceExpr amount = DiceExpr::fixed(1);
    bool return_models = false;
    bool all = false;
    bool one_model = false;
    std::optional<RecordUnitFilter> models;
    RecordUnits units = RecordUnits::Subject;
    // M168 (D-174): "dice": "counted" with "on": N: a retaliation's dice (the triggered rule's count), one wound for each
    // N+, at most "max" ("roll one D6: on 5+, your unit regains 1 lost wound ... (to a maximum of 6 wounds)").
    int counted_on = 0;
    int max = 0;
    // M168b (D-175): "w_at_most": N: only destroyed models with a Wounds characteristic of N or less return ("destroyed
    // models with a Wounds characteristic of 1": Replenishing Swarms).
    int w_at_most = 0;
    // M188 (D-214, HL1): "dice": "mortal_wounds": as many wounds as the mortal wounds the effect inflicted before it
    // ("that enemy unit suffers D3 mortal wounds and this model regains up to that many lost wounds": Matter Absorption;
    // RuleResolution::inflicted), none where it inflicted none.
    bool from_mortal_wounds = false;
    friend bool operator==(const RecordHeal&, const RecordHeal&) = default;
};
// "cp": the player gains that many CP.
struct RecordCp {
    int amount = 1;
    friend bool operator==(const RecordCp&, const RecordCp&) = default;
};
// M150 (D-152): D-147 block 8 (`move`) as a step: the subject makes a Normal move of up to `up_to` inches (D6: rolled
// first), outside its own Movement phase (app 07.02.01, app 03.01.04). The effect's last step.
// M160 (D-166, M4): `up_to` D3+3 too; "instead": another distance for a unit of a filter ("up to 6\", or up to 12\" if it
// is a MOUNTED unit"); "engaged": "fall_back" (a Fall Back move of up to M when its unit is engaged: "Otherwise, your unit
// can make a Fall Back move"); "toward": "trigger" (each model moved ends closer to the trigger's unit: "must end that
// move as close as possible to that enemy unit"; the hard part, TODO(if-possible)).
struct RecordMoveStep {
    DiceExpr up_to = DiceExpr::fixed(6);
    std::optional<RecordUnitFilter> instead_if;
    int instead_up_to = 0;
    bool fall_back_if_engaged = false;
    bool toward_trigger = false;
    // M174b (D-189, MV2): "end": "objective_range": the unit must end that move within range of an objective (14.02,
    // D-009: one or more of its models; Purgation Push).
    bool end_in_objective_range = false;
    // M175 (D-191, F1): "up_to": "M": a Normal move of up to the unit's Move characteristic ("your unit can make a normal
    // move": Wind-swift Evasion); `up_to` is then unread.
    bool up_to_m = false;
    // M181b (D-199, F3): "fall_back": true: the move is a Fall Back move (09.07) of up to `up_to` (D6: rolled first), not
    // a Normal one ("this unit can make a fall-back move of up to D6\"": Acrobatic Escape).
    bool fall_back = false;
    friend bool operator==(const RecordMoveStep&, const RecordMoveStep&) = default;
};
// M150 (D-152): app 03.02.03: up to `up_to` units of `units` are redeployed, one at a time (in strategic reserves too
// where `reserves`, regardless of their limit: the Companion's step 9).
// M174 (D-187, CN3): "up_to": "D3": a random number of units, rolled as the step starts (Warrant of Trade).
struct RecordRedeploy {
    RecordUnitFilter units;
    int up_to = 1;
    std::optional<DiceExpr> up_to_dice{};
    bool reserves = false;
    // M203 (D-233, CN5): "other": true: never the rule's own unit ("select up to three other ... units": Guerrilla Honours).
    bool other = false;
    friend bool operator==(const RecordRedeploy&, const RecordRedeploy&) = default;
};
// M159 (D-165, K1): "pool": a number of D6 ("dice": N; or one per model of the rule's unit, per such model within
// Engagement Range of the units suffering them, or per wound remaining of the rule's models: "per"), each "on"+ a
// success inflicting `mortal_wounds` on the units (the selected units, the trigger's or the subject), at most
// `max_dice` dice and `max_mortal_wounds` in all ("to a maximum of six D6", "to a maximum of 6 mortal wounds").
// M168 (D-174): Counted: "per": "counted": a retaliation's dice (RecordRetaliate, the triggered rule's count).
// M204 (D-234, AR1): TargetModel: "per": "target_model": one D6 for each model of the unit suffering them ("roll one D6
// for each model in that enemy unit": MINEFIELD).
enum class RecordPoolPer : std::uint8_t { Fixed, Model, ModelEngaged, WoundRemaining, Counted, TargetModel };
struct RecordPool {
    int dice = 0;
    RecordPoolPer per = RecordPoolPer::Fixed;
    int on = 4;
    DiceExpr mortal_wounds = DiceExpr::fixed(1);
    int max_dice = 0;
    int max_mortal_wounds = 0;
    RecordUnits units = RecordUnits::Selected;
    bool psychic = false;
    friend bool operator==(const RecordPool&, const RecordPool&) = default;
};
// M159 (D-165, C2): "end_battle_shock": the units are no longer Battle-shocked (01.07; Demagogue).
struct RecordEndBattleShock {
    RecordUnits units = RecordUnits::Selected;
    friend bool operator==(const RecordEndBattleShock&, const RecordEndBattleShock&) = default;
};
// M160 (D-166, R1): "to_reserves": the units (the subject, or the units the effect selected) are removed from the
// battlefield and placed into Strategic Reserves: repositioned units (20.02). The effect's last step.
struct RecordToReserves {
    RecordUnits units = RecordUnits::Subject;
    friend bool operator==(const RecordToReserves&, const RecordToReserves&) = default;
};
// M161 (D-167, O1): "secure": each objective its player controls that the subject unit is within range of (14.02)
// is secured (14.03: "that objective marker remains under your control until your opponent's Level of Control over it
// is greater than yours at the end of a phase"), as M109's secure rules secure one.
// M174 (D-187, OB1): "secure": {"select": true, "no_units": filter, "controlled": "previous_phase"}: its player selects
// one objective that meets every condition given (no unit of the filter within range of it, 14.02: "That no enemy units
// (excluding AIRCRAFT units) are within range of"; the subject unit was controlling it at the end of the previous phase,
// Unit::controlled_objectives), and that one is secured; read for a subject destroyed too (IN SACRIFICE, VICTORY).
struct RecordSecure {
    bool select = false;
    std::optional<RecordUnitFilter> no_units;
    bool controlled_previous_phase = false;
    // M204 (D-234, EM1): "from": "transport": the rule's unit is measured from the TRANSPORT it is embarked within when it
    // is embarked ("if ... that unit (or any TRANSPORT it is embarked within) is within range of it": Bold Leadership).
    bool from_transport = false;
    friend bool operator==(const RecordSecure&, const RecordSecure&) = default;
};
// M168 (D-174): "surge_move": the subject unit (a stratagem's TARGET) can make a surge move of up to `distance` (21.01,
// 21.02: "Your unit can make a surge move of up to D6\""), offered as the step is resolved.
struct RecordSurgeStep {
    DiceExpr distance{1, 6, 0};
    friend bool operator==(const RecordSurgeStep&, const RecordSurgeStep&) = default;
};
// M168 (D-174): "destroy_model": the subject unit's models of `models` are destroyed, the first of them in its model
// order with `up_to` 1 (own decision: "That Dark Disciple model is then destroyed", "one Bodyguard model in that unit is
// destroyed"), every one with "all" (0: "select one or more BRIMSTONE HORROR models", own decision: all of them); with
// `on`, a D6 for each and only those on `on`+ ("for each BRIMSTONE HORROR model you select, roll one D6: on a 4+, that
// model is destroyed"), and `mortal_wounds` for each destroyed on the effect's selected unit ("... and that enemy unit
// suffers 1 mortal wound").
// M168b (D-175): "units": "selected": a model of the unit the effect selected instead of the subject's (Falsehood's), its
// player's pick; "silent": true: destroyed "ignoring any rules that are triggered when a model is destroyed" (no
// trigger, deadly demise or fight on death).
struct RecordDestroyModel {
    RecordUnitFilter models;
    RecordUnits units = RecordUnits::Subject;
    bool silent = false;
    int up_to = 1;
    int on = 0;
    int mortal_wounds = 0;
    // M204 (D-234, DD1): "deadly_demise": false: the model destroyed suffers no Deadly Demise ("instead of using this
    // model's Deadly Demise ability": Demolition Charges; its own steps roll instead).
    bool no_deadly_demise = false;
    // M210 (D-240, LA3): "dice": "counted" (a retaliation's): its D6s are rolled together, then one model is destroyed for
    // each `on`+, each its player's pick ("roll one D6: on a 4+, one model from your unit is destroyed").
    bool counted = false;
    friend bool operator==(const RecordDestroyModel&, const RecordDestroyModel&) = default;
};
// M168 (D-174): "tally_cp": {"at_least": N, "cp": M}: if its record's tally (a "tally" entry of its side) is N or more,
// the player gains M CP and the tally is reset to 0.
struct RecordTallyCp {
    int at_least = 1;
    int cp = 1;
    friend bool operator==(const RecordTallyCp&, const RecordTallyCp&) = default;
};
// ---- M168b (D-175): the long tail's steps ----

// "place_unit": a unit set up by the rule (decision::SetUpByRule, its player's), or placed in Strategic Reserves:
// - what: "datasheet" (a new unit of that datasheet, by its file, data/units/..., added to the army with `models`
//   models: a template, ArmyRulesState::templates; "per_model": one for each model of the rule's unit), "copy" (a new unit identical to the
//   trigger's destroyed unit, its bodyguard part at its Starting Strength: "copy": "trigger") or "subject" (the rule's
//   own unit: from Reserves, or with "again" removed from the battlefield first);
// - "reserves": true: into Strategic Reserves (20.01) instead of the battlefield;
// - the set-up's area: every model within `within_in` of the rule's model (Spore Mine Cysts), wholly within
//   `wholly_within_in` of the rule's unit ("of": "unit") or model ("of": "model"), more than `more_than_in` horizontally
//   away from every enemy unit, wholly within `marker_in` of one of its side's markers named `marker` ("other": not one
//   the unit was wholly within before), within Engagement Range only of the trigger's unit ("engage": "trigger":
//   Parasitic Infection's destroyed model's unit), anywhere on the battlefield otherwise;
// - "at_destroyed": true: placed by the engine as close as possible to where the effect's destroyed model was (its
//   destroy_model step's), within Engagement Range only of the units it was, and ("attach": true) attached to that
//   model's unit as its Leader (19.01: Falsehood).
// A new unit with no legal set-up is not added. The effect's last step but a select and a test after it (Screaming
// Descent's "Then select one enemy unit ... Battle-shock test").
enum class PlaceWhat : std::uint8_t { Datasheet, Copy, Subject };
struct RecordPlaceUnit {
    PlaceWhat what = PlaceWhat::Subject;
    std::string datasheet;
    DiceExpr models = DiceExpr::fixed(1);
    bool per_model = false;
    bool reserves = false;
    bool again = false;
    int within_in = 0;
    int wholly_within_in = 0;
    bool of_model = false;
    int more_than_in = 0;
    std::string marker;
    int marker_in = 0;
    bool other_marker = false;
    bool engage_trigger = false;
    bool at_destroyed = false;
    bool attach = false;
    // M181b (D-199, F4): "engage_selected": true: the unit (its subject, from Strategic Reserves) is set up engaged with
    // the unit the effect selected, wholly on the battlefield and within Engagement Range of no other enemy unit, its
    // ingress move's other area and its 8" replaced ("This unit can make an ingress move and must be set up engaged with
    // that enemy unit": Miraculous Saviour).
    bool engage_selected = false;
    friend bool operator==(const RecordPlaceUnit&, const RecordPlaceUnit&) = default;
};
// "place_marker": its player places a marker named `name` (a circle of `diameter_mm`) wholly on the battlefield, within
// `within_in` of the rule's unit and more than `more_than_in` horizontally away from every enemy unit (decision::
// PlaceMarker; GameState::markers): Surprise Assault's Tunnel Marker.
// M174 (D-187, TK1): "anywhere": true: wholly on the battlefield, nothing else ("set up one Teleport Homer token for this
// unit on the battlefield"; its unit may be in Strategic Reserves); "own": true: the marker is its unit's
// (RuleMarker::unit: a cost change's "marker" reads its unit's own).
struct RecordPlaceMarker {
    std::string name;
    float diameter_mm = 40.0f;
    int within_in = 1;
    int more_than_in = 3;
    bool anywhere = false;
    bool own = false;
    bool outside_opponent_zone = false;  // "anywhere ... that is not in your opponent's deployment zone"
    // M210 (D-240, LA4): "replaces": true (with "own"): its unit has one such marker: placed when it has none, otherwise
    // moved to anywhere else (Designate Target, Adjust Target); recorded in UnitPhaseFlags::placed_marker.
    bool replaces = false;
    friend bool operator==(const RecordPlaceMarker&, const RecordPlaceMarker&) = default;
};
// "detonate": {"within_in": N, "table": rows}: for each model of the rule's unit within N" of one or more enemy units, in
// model order, its player selects one of those units, the model is destroyed, then a D6 on the table (each row's mortal
// wounds on the unit selected): Floating Death.
struct RecordDetonate {
    int within_in = 3;
    std::vector<RecordTableRow> table;
    friend bool operator==(const RecordDetonate&, const RecordDetonate&) = default;
};
// "add_models": {"on": N, "rows": [{"type": T, "add": U, "count": K}]}: a D6 for the destroyed model the trigger is about
// (a model_destroyed trigger's): on N+, if the rule's unit is still on the battlefield, K models of type U (its
// datasheet's: ArmyRulesState::model_templates) are added to it, by the destroyed model's type T, each set up by the
// engine at the legal spot nearest where the destroyed model was (own decision, D-175: Split).
struct RecordAddRow {
    std::string type;
    std::string add;
    int count = 1;
    friend bool operator==(const RecordAddRow&, const RecordAddRow&) = default;
};
struct RecordAddModels {
    int on = 4;
    std::vector<RecordAddRow> rows;
    friend bool operator==(const RecordAddModels&, const RecordAddModels&) = default;
};
// "shoot": "trigger": the rule's unit shoots as if it were its Shooting phase, every attack at the trigger's unit
// (FlowState::rule_shooter, decision::ShootOutOfPhase): Guns Blazing. The effect's last step.
// M174b (D-189, ST2): {"shoot": {"at": "trigger", "as": "snap" or "normal", "normal_if": filter}}: the shooting types
// the rule allows: snap shooting (15.09) only, with normal shooting too while the unit is of "normal_if" ("snap
// shooting, or if your unit is at half-strength or below, normal shooting": Power of the Machine Spirit), or normal
// shooting only (Burning Vengeance). "shoot": "trigger" (D-175) allows any but snap shooting.
enum class RecordShootAs : std::uint8_t { Any, Snap, Normal };
// M203 (D-233, ST3): "at": "selected" (the unit the effect's select step selected: "it can only target that enemy unit",
// the destroyer a select step took: Fiery Vengeance, PROTOCOL OF THE VENGEFUL STARS) or "any" (no target restriction:
// Servo-sentry); absent: the trigger's unit (D-175). "models": a model filter and "weapons": names: only those models
// shoot, with those weapons ("the Tempestor Aquilon can shoot with its sentry weapon").
enum class RecordShootAt : std::uint8_t { Trigger, Selected, Any };
struct RecordShootStep {
    RecordShootAs as = RecordShootAs::Any;
    std::optional<RecordUnitFilter> normal_if;
    RecordShootAt at = RecordShootAt::Trigger;
    std::optional<RecordUnitFilter> models;
    std::vector<std::string> weapons;
    // M207 (D-237): "hits_on_sixes": true, with "at": "trigger": "an unmodified Hit roll of 6 is required to score a hit,
    // irrespective of the attacking weapon's Ballistic Skill or any modifiers" (no snap shooting: Counterstrategist).
    bool hits_on_sixes = false;
    friend bool operator==(const RecordShootStep&, const RecordShootStep&) = default;
};
// M174b (D-189, TP1): "embark": {"wholly_within_in": N}: the rule's unit embarks within a friendly TRANSPORT it is
// wholly within N" of and eligible to embark within (18.01, 18.02 without its 3"), its player's pick (the Embark
// decision) when more than one can take it (Duty is Never Done).
// M181b (D-199, F1): "embark": {"selected": true}: the unit the effect selected embarks within the rule's own unit (a
// TRANSPORT) at once; "new_charge_targets": true: the trigger's charging unit then selects new charge targets for that
// charge move (11.04: its Charge move not begun; "That enemy unit can then select new charge targets": Combat
// Embarkation).
// M209 (D-239, F7): "selected" with "wholly_within_in": N: wholly within N" of the TRANSPORT instead of 18.02's 3" (Mount
// Up!: "one friendly ... unit ... that is wholly within 6\" of this TRANSPORT"; 0: 18.02's).
struct RecordEmbarkStep {
    int wholly_within_in = 6;
    bool selected = false;
    bool new_charge_targets = false;
    // M204 (D-234, EM1): "within_in": N: every model of the unit within N" of the TRANSPORT (18.02's form: "every model
    // ... is within 3\" of an ASTRA MILITARUM TRANSPORT"), instead of wholly within; "transports": a filter of the
    // TRANSPORTs it can embark within (its keywords). The subject's embark (no "selected") can make new charge targets
    // too (HASTY EXTRACTION: a charge target that embarks).
    int within_in = 0;
    std::optional<RecordUnitFilter> transports;
    friend bool operator==(const RecordEmbarkStep&, const RecordEmbarkStep&) = default;
};
// M174b (D-189, TP1): "disembark": true: the rule's unit, embarked within a TRANSPORT on the battlefield, can make a
// disembark move now (18.04's modes: Tactical where it can be set up so, Combat otherwise; no normal or advance move
// follows out of the Move Units step: Burning Vengeance), its player's decision (CancelDisembark keeps it embarked).
// M208 (D-238): {"passengers": true}: the units embarked within the rule's own TRANSPORT instead, one after the other
// ("one or more units embarked within this TRANSPORT can disembark from it": Airborne Insertion), each its player's
// decision; the rule is offered only while a unit is embarked within it.
struct RecordDisembarkStep {
    bool passengers = false;
    friend bool operator==(const RecordDisembarkStep&, const RecordDisembarkStep&) = default;
};
// "charge": "selected": the rule's unit declares a charge as if it were its Charge phase, its only charge target the unit
// the effect selected, and it gets no Charge bonus (own decision: 11.04's Fights First, and [LANCE]): Merciless Pursuit.
// The effect's last step.
struct RecordChargeStep {
    friend bool operator==(const RecordChargeStep&, const RecordChargeStep&) = default;
};
// "cancel_attacks": true: the rule's unit, selected to shoot, makes none of its attacks ("instead of making any attacks
// with its ranged weapons": Seed Spore Mines, Seed Mucolids).
struct RecordCancelAttacks {
    friend bool operator==(const RecordCancelAttacks&, const RecordCancelAttacks&) = default;
};
// "drop_attacks": "trigger": the trigger's unit's attacks that target the rule's unit are not made, and it cannot target
// the rule's unit for the rest of the phase (UnitPhaseFlags::cannot_target): Formless Horror.
struct RecordDropAttacks {
    friend bool operator==(const RecordDropAttacks&, const RecordDropAttacks&) = default;
};
// "deny_arrival": "trigger": the trigger's unit, just set up from Strategic Reserves, goes back into them and cannot arrive
// this turn (UnitTurnFlags::cannot_arrive): Psychostatic Disruption.
struct RecordDenyArrival {
    int on = 0;  // {"on": N}: only on a D6 of N+ (its player's, D-095); 0 ("trigger"): always
    friend bool operator==(const RecordDenyArrival&, const RecordDenyArrival&) = default;
};
// "copy_abilities": "selected": the rule's models' datasheet abilities are replaced by the selected unit's CHARACTER
// part's for the effect's "for" (their records' attachments: ArmyRulesState::suspended): Soul Link.
struct RecordCopyAbilities {
    friend bool operator==(const RecordCopyAbilities&, const RecordCopyAbilities&) = default;
};

// M173 (D-180, CD1-CD3): "doctrine": Combat Doctrines made active for units, for the effect's "for": the options
// ("doctrines": names; absent: every doctrine its side's records define, in their order), "all": true (every option at
// once: "the assault doctrine, devastator doctrine and tactical doctrine are active for this unit"), "copy": true (the
// doctrines the rule that triggered this one made active for its unit: "the selected combat doctrine is active for this
// unit"), otherwise one of them, the rule's player's choice where there are several (ChooseRuleOption); "select": true
// when the text selects it ("select one combat doctrine"): a selection counts against each doctrine's once per battle
// (CD2); "in_addition": true (in addition to any other: neither replacing nor replaced); "units": "subject" (the default:
// the rule's unit, the stratagem's target), "selected" (the effect's select step's), "trigger" (the unit the trigger is
// about) or a filter of its side's units (keywords, abilities and state: on the battlefield, in Strategic Reserves or
// embarked: "friendly ADEPTUS ASTARTES units with this ability").
struct RecordDoctrineStep {
    std::vector<std::string> doctrines;
    bool all = false;
    bool copy = false;
    bool select = false;
    bool in_addition = false;
    RecordUnits units = RecordUnits::Subject;
    RecordUnitFilter filter;  // with RecordUnits::Filter
    friend bool operator==(const RecordDoctrineStep&, const RecordDoctrineStep&) = default;
};

// M174 (D-187, PS1): "psychic_roll": true: a psychic ability's psychic roll, its first step: one D6 (the rule's
// player's); on a 1 the rule's unit is battle-shocked (01.07), and the effect goes on either way.
struct RecordPsychicRoll {
    friend bool operator==(const RecordPsychicRoll&, const RecordPsychicRoll&) = default;
};
// M174 (D-187, TR3): "select_feature": {"visible": true, "units": filter}: its player selects one terrain feature (visible
// to a model of the rule's unit with "visible", D-187's 2D reading); the effect's entry keeps it, and its blocks
// ("who": "selected") hold for the units of the filter within that feature (D-009) while the entry is in force
// (Priority Target Identified: "That terrain feature is identified until the end of the turn. While an enemy unit is
// within an identified terrain feature, ... +3" detection range").
struct RecordSelectFeature {
    bool visible = false;
    RecordUnitFilter units;
    friend bool operator==(const RecordSelectFeature&, const RecordSelectFeature&) = default;
};
// M174 (D-187, HD1): "keep_hidden": true: a has_shot effect's: those attacks don't prevent the unit from being hidden
// (13.09's "made no ranged attacks this turn": its ranged attacks this turn count as they stood before that shooting).
struct RecordKeepHidden {
    friend bool operator==(const RecordKeepHidden&, const RecordKeepHidden&) = default;
};
// M174 (D-187, OB1): "objective_state": {"name": N}: each objective the subject unit is controlling (its player controls
// it, the unit within range of it) is in state N for the effect's "for" ("that objective is snared"); with "end": true,
// each objective in state N (its side's) that the trigger's unit is within range of is no longer ("That objective is no
// longer snared"). The filter part "objective_state" reads it.
struct RecordObjectiveState {
    std::string name;
    bool end = false;
    friend bool operator==(const RecordObjectiveState&, const RecordObjectiveState&) = default;
};
// M175 (D-191, F5): "fight_next": true: a Fight phase stratagem's: its unit has Fights First until the end of the phase
// and must be the next unit its player selects to fight (15.12 Counteroffensive's EFFECT, D-097: Transhuman Swiftness).
struct RecordFightNext {
    friend bool operator==(const RecordFightNext&, const RecordFightNext&) = default;
};
// M188 (D-214, RP1, RP3): "activate": N (or {"name": N, ...}): the activation N (RecordEffect::activation: "your unit's
// Reanimation Protocols activate") is run for the subject unit, or ("units": "selected") for each unit the effect's select
// step selected ("for each of your NECRONS units in Reserves, that Reserves unit's Reanimation Protocols activate"), each
// unit that has it (its record attached to the unit) on the battlefield or in Strategic Reserves, as soon as this rule is
// resolved, in that order. "add": N wounds more, where the unit is of "add_if" (absent: always): "If it is a Cryptek
// unit, it reanimates an additional 1 wound" (Potentiality Syphon).
struct RecordActivate {
    std::string name;
    RecordUnits units = RecordUnits::Subject;
    int add = 0;
    std::optional<RecordUnitFilter> add_if;
    friend bool operator==(const RecordActivate&, const RecordActivate&) = default;
};
// M188 (D-214, SM1): "select_model": its player selects one model (not a unit), a ChooseRuleOption over the candidates in
// unit then model order: a model of a friendly unit on the battlefield of "units" (keywords read on the model, 19.03; its
// unit's side), within "within_in" of the rule's models (D-009, base to base), or of the rule's unit's models of "from"
// ("within 12\" of a CRYPTEK model in your unit"); with "lost_wounds", one that has lost wounds (a heal's: own decision,
// a model with none would regain nothing); with "once_each", none an entry of this rule in force (its side's, its "for")
// selected ("Each model can only be selected for this ability once per turn"). The effect's "selected" is that model's
// unit and that model alone (RuleResolution::selected_models): a heal's "units": "selected" heals it, a "selected"
// effect's blocks and grants hold for it ("that model has the CRYPTEK keyword"). "as" names the selection (M206, D-236):
// a later rule's `{"select": {"units": {"selected": N, ...}, "count": "all"}}` then selects that model's unit and that
// model alone (Engine Speaker: "add 3\" to the Move characteristic of the selected VEHICLE model").
struct RecordSelectModel {
    RecordUnitFilter units;
    int within_in = 0;
    std::optional<RecordUnitFilter> from;
    bool lost_wounds = false;
    bool once_each = false;
    std::string as;
    friend bool operator==(const RecordSelectModel&, const RecordSelectModel&) = default;
};

// M202 (D-232, OR2): "issue_order": OFFICER models of the rule's unit issue Orders (Voice of Command: "Each time an
// OFFICER model issues an Order, select one of the Orders below, then select one eligible friendly unit within 6\" of
// that OFFICER model to issue it to"): its player chooses an officer model, an Order it can issue and the unit (a friendly unit its
// allowance names, within range, not battle-shocked, one the Order can be issued to) in one ChooseRuleOption, "issue no
// more Orders" listed last (D-232 section 2), then the other units an "order_also" issues it to (SelectRuleTargets,
// none listed last); again while the officers' allowances have Orders left this battle round. "up_to": N Orders at most ("can issue one Order");
// "uncounted": true: not counted against its allowances' counts, nor stopped by them ("This is not counted towards the
// number of Orders the bearer can issue each battle round"); "to": "trigger": to the unit its trigger is about, at any
// range ("issue 1 Order to that REGIMENT unit": Mechanised Spearhead); "by": "unit": the rule's unit selects one Order
// to affect itself, no officer (Warrior Elite), with "in_addition": true it neither replaces the unit's other Orders nor
// is replaced by them. An Order affects its unit until the start of its player's next Command phase (OR1: the engine's
// lifetime, not the effect's "for"; "order_lasting" changes it).
struct RecordIssueOrder {
    int up_to = 0;  // 0: as many as the allowances allow
    bool uncounted = false;
    bool to_trigger = false;
    bool by_unit = false;
    bool in_addition = false;
    friend bool operator==(const RecordIssueOrder&, const RecordIssueOrder&) = default;
};

using RecordStepVariant =
    std::variant<RecordTest, RecordMortalWounds, RecordSelect, RecordChoose, RecordRollStep, RecordCp,
                                RecordHeal, RecordMoveStep, RecordRedeploy, RecordPool, RecordEndBattleShock,
                                RecordToReserves, RecordSecure, RecordSurgeStep, RecordDestroyModel, RecordTallyCp,
                                RecordPlaceUnit, RecordPlaceMarker, RecordDetonate, RecordAddModels, RecordShootStep,
                                RecordChargeStep, RecordCancelAttacks, RecordDropAttacks, RecordDenyArrival,
                                RecordCopyAbilities, RecordDoctrineStep, RecordPsychicRoll, RecordSelectFeature,
                                RecordKeepHidden, RecordObjectiveState, RecordEmbarkStep, RecordDisembarkStep,
                                RecordFightNext, RecordIssueOrder, RecordActivate, RecordSelectModel>;

WH40K_VARIANT_COMPILED_ONCE(RecordStep, RecordStepVariant);

// M159 (D-165, K4 and C10): a step's "if_test": it is resolved only when the effect's last test (its last unit's) was
// passed ("passed": true) or failed (false), with a result of at least `result_at_least` ("if the result of that test
// was 8 or more").
struct RecordTestGate {
    bool passed = true;
    int result_at_least = 0;
    friend bool operator==(const RecordTestGate&, const RecordTestGate&) = default;
};

// 22.01: an aura's range from its source models ("from": a filter of the rule's own models; absent: all of them) to the
// models of units of "units". The range is one of the record's "values" by name (another rule can modify it) or inches.
struct RecordAura {
    std::optional<RecordUnitFilter> from;
    std::string range_value;  // the name in "values", or empty
    int range_in = 0;
    RecordUnitFilter units;
    // M158 (D-164): "models": the aura holds for the models of this filter within range ("while a friendly War Dog model
    // is within 6\" of this model, ... that War Dog model": W3), measured to each of them; absent: the unit as 22.01.
    std::optional<RecordUnitFilter> models;
    // M177 (D-193, the review): "from": "unit": measured from every model of the unit its rule's models are in, not
    // from those models alone ("each enemy unit ... engaged with this unit", an enhancement's: Coronal Susurrant).
    bool from_unit = false;
    friend bool operator==(const RecordAura&, const RecordAura&) = default;
};

enum class Stratagem : std::uint16_t;  // M161 (D-167): an id (core/state/stratagems.hpp)

struct RecordEffect {
    RecordWhen when = RecordWhen::Always;
    RecordAura aura;  // with RecordWhen::Aura
    RecordWho who = RecordWho::Unit;
    std::vector<RecordBlock> blocks;
    // M147 (D-149): "decision": "optional" (the roller's decision, declining listed first) and "limit" (01.03.01), read
    // on an effect whose blocks are all re-rolls and roll changes.
    bool optional = false;
    RuleLimit limit = RuleLimit::None;
    // M148 (D-150): a triggered effect: its trigger, its steps in order, each block's option (0: always; k: the choose
    // step's option k, 1-based), how long its blocks persist ("for"), and an attack_allocated effect's D set to 0.
    std::optional<RecordOn> trigger;
    std::vector<RecordStep> steps;
    std::vector<std::uint32_t> block_option;
    RuleLifetime lifetime = RuleLifetime::Phase;
    bool zero_damage = false;
    // M168 (D-174): an attack_allocated effect's other form: a core ability granted to the bearer for its "for" (Null
    // Nodules' Feel No Pain 5+ against Psychic Attacks), begun as the attack is allocated, before its damage.
    bool allocated_grant = false;
    // M149 (D-151): a stratagem_targets effect's change to the stratagem's CP cost (15.01.01: "cp": {"stratagem_cost":
    // -1}); and a stratagem's effect that holds only for a target within that rule's aura when used ("if": {"in_aura":
    // "Synapse"}: Rapid Regeneration's 5+).
    std::optional<int> stratagem_cost;
    // M161 (D-167, S1, S2): the cost change's other forms: "for 0CP" ("free"), only for these core stratagems
    // ("stratagems": "You can target this unit with the Heroic Intervention Stratagem for 0CP"), "and can do so even if
    // you have already targeted a different unit with that Stratagem this phase" ("regardless": 15.01's once per phase
    // waived for that use), and an increase of the opponent's use ("opponent": "when your opponent targets a unit from
    // their army within 12\" of this model with a stratagem ... increase the CP cost of that use by 1CP"; own decision:
    // applied whenever it can be, within its limit).
    bool cost_free = false;
    std::vector<Stratagem> cost_stratagems;
    bool cost_regardless = false;
    // M176 (D-192, F10): with "regardless", "uncounted": true: "That use does not prevent any uses of that stratagem on
    // other units this phase" (Grimnar's Mark): the use is not counted against 15.01's once per phase.
    bool cost_uncounted = false;
    bool cost_opponent = false;
    // M177 (D-193, F2): "wahapedia": the faction stratagems (by their records' Wahapedia ids) a change is for, beside
    // the core ones of "stratagems" ("when you use the Into Darkness Stratagem, that use is -1CP": Unparalleled
    // Tactician); "any_target": the change holds whatever unit the use targets, while a unit holding the rule (the
    // rule's unit, or for an army's rule a unit of the trigger's "units") is on the battlefield.
    std::vector<std::string> cost_wahapedia;
    bool cost_any_target = false;
    // M167 (D-173): "multiply": N: the rule's player's own uses on the rule's unit cost N times the stratagem's stated CP
    // (Striding Colossus); 0: none. Not a 15.01.01 change (stratagem_cost stays unset): it scales the stated cost.
    int cost_multiply = 0;
    std::string if_in_aura;
    // M151 (D-153): with RecordWhen::WoundsRemaining, the range of the model's wounds remaining (02.02.05) it holds in.
    int wounds_from = 0;
    int wounds_to = 0;
    // M158 (D-164): "while": a condition on the rule's own unit (its models: the bearer's, a selection's subject),
    // read whenever the effect's blocks are (a passive, triggered or stratagem effect; with an aura, on the aura's
    // source unit): M158's unit state and "on_battlefield" (true: "while this model is on the battlefield").
    std::optional<RecordUnitFilter> while_unit;
    bool while_on_battlefield = false;
    // M206 (D-236): "from": "unit": its positional parts measured from every model of the rule's unit, an attached one
    // whole (19.01: "this unit is within range of an objective": Cadia Stands!), not from the rule's own models alone.
    bool while_from_unit = false;
    // M158 (D-164): "models": the effect's blocks hold only for the unit's models of this filter (CHARACTER, Bodyguard,
    // DAMNED models: W3); a read for the whole unit holds when one of its models is of it.
    std::optional<RecordUnitFilter> models;
    // M158 (D-164): each step's own condition on the rule's unit (the stratagem's target, the triggered rule's subject):
    // "if" (absent: always) and, with "unless", its negation ("if your unit is a BATTLELINE unit, ... instead").
    std::vector<std::optional<RecordUnitFilter>> step_if;
    std::vector<bool> step_unless;
    // M159 (D-165): each step's "if_test" (K4).
    std::vector<std::optional<RecordTestGate>> step_gate;
    // M164 (D-170): each step's "if_option" (1-based; 0: none): made only when the effect's choice chose that option
    // ("select one of the following: ... or ...": Choice Samples).
    std::vector<std::uint32_t> step_option;
    // M163 (D-169): the effect has blocks gated by its test ({"if_test": {"passed": true}, block}): each is of option 1
    // (block_option), which its persisting entry takes when the test is passed (the effect has no choice or table).
    bool block_if_passed = false;
    // M165 (D-171): or by its failed test ({"if_test": {"passed": false}, block}: "If that Battle-shock test was failed,
    // subtract 1 from the Wound roll as well"): of option 1 too, taken when the test is failed.
    bool block_if_failed = false;
    // Codex on PR 121 (D-170): "cumulative": true: a battle-long effect made again adds an entry of its own beside the
    // one in force (Soul Eater's +1 A for each Fight phase), where another is not made again (Adaptive Biology's).
    bool cumulative = false;
    // M168 (D-174): "replaces": a rule's name: as this effect begins, the entries of that rule (and this effect's) in force
    // for the same unit end ("this replaces the previous selection": Protean Purpose).
    std::string replaces;
    // M168b (D-175): "overrides": a rule's name: while this effect's entry holds for a unit, that rule's entries (its
    // army's choice) hold not for that unit ("that Synaptic Imperative is active for your unit instead of any other
    // Synaptic Imperative that is active for your army": Imperative Dominance).
    std::string overrides;
    // M168 (D-174): "retaliation": true: a stratagem's effect not run when it is used: run for each attacking unit its
    // "retaliate" block counted dice for, once that unit's attacks are resolved (its "trigger": that unit).
    bool retaliation = false;
    // M168 (D-174): "retaliation": {"count": name, "unless": name}: run only when the named count has dice, and not when
    // the "unless" count has some ("... select one enemy unit ... If the enemy WARLORD was destroyed ..., each enemy unit
    // ... instead": Specimens for the Spider); its steps need no counted dice.
    std::string retaliation_count;
    std::string retaliation_unless;
    // Codex on PR 121 (D-170): "limit_for": "army": the once-per limit is shared by every unit with the rule ("one
    // PSYKER with this ability can use it": Death Hex), where another's is each unit's own.
    bool limit_army = false;
    // M178 (D-195, F8): "limit_for": "unit" on a cost change of its own unit's uses (a stratagem_targets trigger
    // without "units"): the once-per limit is each unit's ("Once per phase, per unit": Sentinel Protocols), counted
    // by the use's target, where a cost change's is otherwise the army's (D-151).
    bool limit_unit = false;
    // M178 (D-195, F4): "limit_as": N (1-based): the once-per limit is shared with the record's effect N, an earlier
    // effect with the same limit ("once per battle round, ... at the end of your opponent's Shooting phase or Fight
    // phase": Tactical Fluidity's two moments), counted as that effect's use (0-based here).
    std::optional<std::uint32_t> limit_as;
    // M173 (D-180, CD1): "doctrine": name: the effect is that Combat Doctrine's own ({"doctrine": "assault", "do":
    // [blocks]}): its blocks hold for a unit of its side while that doctrine is active for it (never otherwise).
    std::string doctrine;
    // M202 (D-232, OR1): "order": name: the effect is that Order's definition ({"order": "Take Aim!", "do": [blocks]}):
    // its blocks hold for a unit while the Order affects it (an entry of GameState::rule_effects), only for the models of
    // its "models" ("Only ASTRA MILITARUM models gain the benefit of an Order issued to their unit"); "to": the units it
    // can be issued to, keywords only ("This Order can only be issued to ARMOURED SKIRMISHER units"; absent: any).
    std::string order;
    std::optional<RecordUnitFilter> order_to;
    // M174 (D-187, PS1): "psychic_level": N: the effect is a psychic ability of that level (its name's "(Psychic Level
    // N)"), counted against its unit's psyker level in a battle round where a "psychic_limit" holds for the unit.
    int psychic_level = 0;
    // M174 (D-187, TK1): a cost change's "marker": {"name": N, "within_in": X, "more_than_in": Y}: offered only while
    // the target unit's own marker of that name is on the battlefield; a Rapid Ingress use with it sets the unit up
    // within X" of that marker (D-009) and more than Y" from every enemy unit (instead of 20.04's area), and the marker
    // is then removed (Teleport Homer).
    std::string cost_marker;
    int cost_marker_in = 0;
    int cost_marker_more_than_in = 0;
    // M174 (D-187, OB1): a stratagem's reaction: an effect with its own trigger ("when": {"on": ...}), not run when the
    // stratagem is used but heard as a rule of its side while the objective state its units filter names is in force
    // ("While an objective is snared, when an enemy unit ends a move within range of that objective").
    bool reaction = false;
    // M208 (D-238): a stratagem's lasting trigger: an effect with its own trigger and a "for" ("Until the end of the
    // phase, each time an enemy unit ends a Charge move within Engagement Range of your unit, roll one D6 for each model
    // in that enemy unit": MINEFIELD), not run when the stratagem is used but heard as its TARGET's own rule until then
    // (an entry of GameState::rule_effects).
    bool lasting = false;
    // M188 (D-214, RP1): "activation": N: the effect is the named activation's definition (Reanimation Protocols): a
    // triggered effect of its unit whose steps run each time the unit activates it, by its own trigger or by another
    // rule's "activate" step (RecordActivate), and whose heal "on_activation" blocks change (RecordOnActivation).
    std::string activation;
    // M203 (D-233, ST3): a stratagem's "steps": "once": with several TARGET units, the effect's steps are made once (for
    // the first target) and its blocks hold for every target ("Select one enemy unit ... each time your selected REGIMENT
    // and SQUADRON units make an attack that targets that enemy unit": FIELDS OF FIRE; MERCILESS FUSILLADE).
    bool steps_once = false;
};

// M150 (D-152): the effect ends in a Normal move (its last step).
// M168b (D-175): an effect that sets its own unit up (from Reserves: a place_unit step on its subject, not "again"), and
// one that adds models to its unit.
[[nodiscard]] inline bool places_own_unit(const RecordEffect& e) {
    return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
        const auto* p = std::get_if<RecordPlaceUnit>(&st);
        return p != nullptr && p->what == PlaceWhat::Subject && !p->again;
    });
}
// M174 (D-187, TK1): an effect that sets up a marker of its own unit's anywhere ("set up one Teleport Homer token for
// this unit on the battlefield": its unit may be in Strategic Reserves).
[[nodiscard]] inline bool places_own_marker(const RecordEffect& e) {
    return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
        const auto* p = std::get_if<RecordPlaceMarker>(&st);
        return p != nullptr && p->anywhere;
    });
}
[[nodiscard]] inline bool adds_models(const RecordEffect& e) {
    return std::any_of(e.steps.begin(), e.steps.end(),
                       [](const RecordStep& st) { return std::holds_alternative<RecordAddModels>(st); });
}
[[nodiscard]] inline bool has_move_step(const RecordEffect& e) {
    return !e.steps.empty() && std::holds_alternative<RecordMoveStep>(e.steps.back());
}
// M207 (D-237): a select step's unit "becomes" the trigger's or the unit of the effect's later steps.
[[nodiscard]] inline bool reassigns_unit(const RecordEffect& e) {
    return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
        const auto* x = std::get_if<RecordSelect>(&st);
        return x != nullptr && x->becomes != RecordBecomes::Nothing;
    });
}
// M160 (D-166): the effect ends in a move into Strategic Reserves (its last step).
[[nodiscard]] inline bool has_to_reserves_step(const RecordEffect& e) {
    return !e.steps.empty() && std::holds_alternative<RecordToReserves>(e.steps.back());
}

// M149 (D-151): a stratagem's TARGET (15.01): its units ("units": the record's side's), and what else they must be:
// the unit its WHEN is about ("the_trigger_unit"), a target of that unit's attacks ("targeted"), not yet selected to
// shoot this phase, or eligible to fight (12.04); "count": {"up_to": N, "in_aura": rule}: up to N units within that
// rule's aura, or one other (Adrenal Surge, Endless Swarm).
struct RecordTarget {
    RecordUnitFilter units;
    // M174 (D-187, TG1): "charge_target": true: a unit the WHEN's charging unit selected as a charge target (a
    // selects_charge_targets WHEN's: "that was selected as a charge target by that enemy unit this phase").
    bool charge_target = false;
    bool trigger_unit = false;
    bool targeted = false;
    bool not_selected_to_shoot = false;
    bool eligible_to_fight = false;
    int up_to = 1;
    std::string in_aura;
    // M150 (D-152): "not within Engagement Range of one or more enemy units"; "within N\" of that enemy unit" (the
    // trigger's unit); "within Engagement Range of" a selection ("engaged_with": "focus"); the unit about to consolidate
    // (consolidate_step).
    bool unengaged = false;
    int near_trigger_unit = 0;
    std::string engaged_with;
    bool about_to_consolidate = false;
    bool about_to_pile_in = false;  // M181 (D-198, F1): the unit about to pile in (pile_in_step)
    // M161 (D-167, S3): "more than N\" away from all enemy units" (Ignore it, Strike Hard).
    int away_in = 0;
    // M168 (D-174): "just_destroyed": the destroyed unit its WHEN is about ("One HARVESTER unit from your army that was
    // just destroyed. You can use this Stratagem on that unit even though it was just destroyed").
    bool just_destroyed = false;
    // M168 (D-174): "not_selected_to_fight": not selected to fight this phase (12.04: Glut of Souls).
    bool not_selected_to_fight = false;
    // M162 (D-168): "that was eligible to fight this phase" (12.04's eligible units, UnitPhaseFlags::
    // eligible_to_fight_this_phase); "hit by one or more of those attacks" (a has_shot WHEN's attacking unit's).
    bool was_eligible_to_fight = false;
    bool hit = false;
    // M168 (D-174): "wounded": "that lost one or more wounds as a result of those attacks" (a has_shot WHEN's).
    bool wounded = false;
    // M175 (D-191, F3): "lost_models": "if those attacks destroyed a model in a friendly ADEPTUS ASTARTES unit. TARGET:
    // That ADEPTUS ASTARTES unit" (a has_shot WHEN's: a unit one or more of whose models those attacks destroyed).
    bool lost_models = false;
    // M165 (D-171): "count": {"up_to": N, "units": filter}: two to N units only of this filter, or one of the TARGET's
    // ("up to two VANGUARD INVADER units from your army, or one other TYRANIDS INFANTRY unit"; one filter).
    std::vector<RecordUnitFilter> up_to_units;
    // M165 (D-171): "in_reserves": true: units in Strategic Reserves (20.01), not on the battlefield ("One TYRANIDS unit
    // from your army that is in Reserves").
    bool in_reserves = false;
    // M168 (D-174, Codex on PR 125): "model": a models filter (as an effect's "models"): one model of the unit of it is
    // the TARGET, selected with the stratagem (UseStratagem::model; "One HERETIC ASTARTES CHARACTER model in that unit":
    // Eye of the Gods), and the effect is that model's (19.04).
    std::optional<RecordUnitFilter> model;
    // M174b (D-189, TP1): "embarked": true: a unit embarked within a TRANSPORT on the battlefield (with "trigger_unit":
    // the embarked unit its WHEN is about: Aggressive Disembarkation); "embarked": "targeted": embarked within a
    // TRANSPORT the WHEN's attacking unit targeted ("One friendly unit embarked within that TRANSPORT unit": Burning
    // Vengeance).
    bool embarked = false;
    bool embarked_in_targeted = false;
    // M176 (D-192, F6): "fell_back_from": true: a unit the WHEN's unit was engaged with when its Fall Back move began (an
    // ends_move WHEN's of "moves": ["fall_back"]: "an enemy unit that was engaged with a friendly SANGUINARY GUARD unit
    // ends a fall-back move. TARGET: That SANGUINARY GUARD unit": Inexorable Valour).
    bool fell_back_from = false;
    // M181b (D-199, F6): "destroyer": true: the enemy unit that destroyed the WHEN's unit (the window's destroyer; "TARGET:
    // That enemy unit": Death Begets Vengeance), with "units" of the enemy's side: the stratagem targets an enemy unit
    // (15.01's one stratagem per unit per phase counts it; 01.07's battle-shock is its own player's).
    bool destroyer = false;
    // M203 (D-233, ST3): "also": the TARGET's further parts, each further units of its own filter beside the first (the
    // main part, `units`): exactly N, up to N, at least N or any number (D-237: all 0), within N" of and visible to the main
    // part's unit ("within_in", "visible": its models seeing it), or within Engagement Range of an enemy unit the main
    // part's unit is too ("engaged_with_same"); the TARGET's other conditions are every target's (own decision). Each
    // is a target of the use (15.01: UseStratagem::also, after the main part's).
    struct Also {
        RecordUnitFilter units;
        int exactly = 0;
        int up_to = 0;
        int at_least = 0;
        int within_in = 0;
        bool visible = false;
        bool engaged_with_same = false;
        friend bool operator==(const Also&, const Also&) = default;
    };
    std::vector<Also> also;
    friend bool operator==(const RecordTarget&, const RecordTarget&) = default;
};
// M149 (D-151): a stratagem record's own parts: its CP cost, its WHEN (a trigger with its phases, player and unit
// filter) and its TARGET; its EFFECT is the record's effects, each for its targets ("who": the unit, 15.01.03).
// M168b (D-175): "once_per_battle": true: its RESTRICTIONS' "You can only use this Stratagem once per battle" (15.01's
// once-per-battle list, as 15.04's: Unending Waves); JSON omitted when false.
struct RecordStratagem {
    int cp = 1;
    RecordOn when;
    RecordTarget target;
    bool once_per_battle = false;
    friend bool operator==(const RecordStratagem&, const RecordStratagem&) = default;
};

// M162 (D-168, U1): a detachment rule's part of the Muster Armies step that is list building, read by the muster checks
// (core/data/muster.hpp), never by play: the Marks of Chaos ("muster": {"marks": ...}). Each unit of `units` that has
// none of `keywords` must gain one of them, chosen when mustering (ArmyUnit::mark), no mark of `forbidden`'s for the
// units of its filter, and, with `same_mark`, a leader or support unit and its bodyguard unit ("attached", 19.01), and a
// unit and the TRANSPORT it starts embarked within ("embarked", 18.01), share the same one.
struct RecordMarkForbidden {
    std::string mark;
    RecordUnitFilter units;
    friend bool operator==(const RecordMarkForbidden&, const RecordMarkForbidden&) = default;
};
struct RecordMarks {
    std::vector<std::string> keywords;
    RecordUnitFilter units;
    std::vector<RecordMarkForbidden> forbidden;
    bool same_attached = false;
    bool same_embarked = false;
    friend bool operator==(const RecordMarks&, const RecordMarks&) = default;
};

// M168 (D-174, own decision): a detachment rule's other muster parts, read by the muster checks and written into the
// game when it is built (the scenario's unit "gains"): keywords its units have ("keywords": Leader-beasts' BATTLELINE,
// Keywords' BURROWER), datasheets that can be the WARLORD although their own rule says they cannot ("warlord": Vanguard
// Prime), and units the player selects when mustering ("select", ArmyUnit::selected: Keywords' Trygon CHARACTER, Masters
// of Misdirection's Infiltrators), up to a number by battle size, each gaining keywords or core abilities, and with
// "attached" the CHARACTER units attached to it (19.01; no EPIC HERO) too.
// M208 (D-238): "if_warlord": the keywords are had only while the WARLORD's datasheet is of the filter ("If a friendly
// MILITARUM TEMPESTUS OFFICER model is your WARLORD": Fire Zone Purge).
struct RecordMusterKeywords {
    RecordUnitFilter units;
    std::vector<std::string> keywords;
    std::optional<RecordUnitFilter> if_warlord{};
    friend bool operator==(const RecordMusterKeywords&, const RecordMusterKeywords&) = default;
};
struct RecordMusterSelect {
    RecordUnitFilter units;
    int up_to_incursion = 0;
    int up_to_strike_force = 0;
    int up_to_onslaught = 0;  // read as written (no Onslaught battle size yet)
    bool models = false;      // "select up to 2 TRYGON models": the cap counts models
    std::vector<std::string> keywords;
    std::vector<std::string> abilities;  // core abilities, by name ("Infiltrators")
    bool attached = false;
    // M173 (D-180, AS4): "leads": true: while the selected unit is leading a unit (19.01), that unit's models gain the
    // selection (both the leader's and its bodyguard's: "While the selected unit is leading a unit, models in that unit
    // have the Infiltrators ability"); the selected unit alone gains nothing.
    bool leads = false;
    // M203 (D-233, MU1): "up_to": "any": one or more units with no cap ("you can select one or more ASTRA MILITARUM
    // TITANIC units": the Steel Hammer's Keywords); "exactly": N: N units exactly, at each battle size ("select 3 WAR DOG
    // units": the Knights' KM1).
    bool any = false;
    int exactly = 0;
    friend bool operator==(const RecordMusterSelect&, const RecordMusterSelect&) = default;
};
// M173 (D-180, AS2): "allies": units of `units` can be included in the army ("You can include Deathwatch units in your
// army, even though they do not have the same Chapter faction keyword as other units in your army"; another detachment
// rule's "cannot_include" waived for them), their points together at most `points` (0: no cap), none the WARLORD's
// unit with "not_warlord", and units of `enhancement_units` given only enhancements of this rule's detachment ("Kill
// Team units can only contain enhancements taken from this detachment").
struct RecordMusterAllies {
    RecordUnitFilter units;
    int points = 0;
    bool not_warlord = false;
    std::optional<RecordUnitFilter> enhancement_units;
    friend bool operator==(const RecordMusterAllies&, const RecordMusterAllies&) = default;
};
// M179 (D-196, F6): "at_most": [{"units": filter, "count": N}]: the army can include at most N units of the filter
// ("You cannot include more than one EMPEROR'S CHAMPION unit in your army": Chosen of the Emperor).
struct RecordMusterAtMost {
    RecordUnitFilter units;
    int count = 1;
    friend bool operator==(const RecordMusterAtMost&, const RecordMusterAtMost&) = default;
};
struct RecordMusterBodyguard {
    std::string as;
    RecordUnitFilter leaders;
    friend bool operator==(const RecordMusterBodyguard&, const RecordMusterBodyguard&) = default;
};
// M181b (D-199, LS1): a datasheet's (or its linked army rule's) "split": the unit can be split into two units in the
// Declare Battle Formations step (ArmyUnit::split): the second of the models of `types` ("one containing all Wolf Guard
// Headtaker models and all leader/support models, the other containing all Hunting Wolves models": Let Loose the
// Wolves), or (`equal`) of the second half of its models in their list order, each containing as equal a number of
// models as possible (Old Greymanes); each with a new Starting Strength, its leader and support units in the first.
struct RecordMusterSplit {
    std::vector<std::string> types;
    bool equal = false;
    friend bool operator==(const RecordMusterSplit&, const RecordMusterSplit&) = default;
};
struct RecordMuster {
    std::string rule;  // the detachment rule's name ("name"): what ArmyUnit::selected and a unit's "gains" name
    std::vector<RecordMusterKeywords> keywords;
    std::optional<RecordUnitFilter> warlord;
    std::vector<RecordMusterSelect> select;
    // M173 (D-180, AS1): "cannot_include": [filters]: the army can't include a unit of any of them (the chapters'
    // restriction: "it cannot include any ADEPTUS ASTARTES units drawn from any other Chapter"; "your army cannot include
    // any AGENTS OF THE IMPERIUM DEATHWATCH units").
    std::vector<RecordUnitFilter> cannot_include;
    std::optional<RecordMusterAllies> allies;  // M173 (D-180, AS2)
    // M174b (D-189, AT1): a datasheet ability's "bodyguard": [{"as": datasheet, "leaders": filter}]: a leader of the
    // filter that can be attached to a unit of datasheet `as` (19.01, with the roster's detachments and enhancement) can
    // be attached to the record's datasheet instead ("If a MINISTORUM PRIEST or INQUISITOR model from your army with the
    // Leader ability can be attached to a SISTERS OF BATTLE SQUAD, it can be attached to this unit instead": Attached Unit).
    std::vector<RecordMusterBodyguard> bodyguards;
    std::vector<RecordMusterAtMost> at_most;  // M179 (D-196, F6)
    std::optional<RecordMusterSplit> split;    // M181b (D-199, LS1)
    // M181b (D-199, LS2): a datasheet ability's "support_with": filter: while the army includes a unit of the filter (its
    // keywords and datasheet names: AS3's "army_includes"), the datasheet's Leader ability is the Support ability (24.34),
    // its bodyguard units the same ("If your army includes a Marneus Calgar unit, replace this unit's Leader ability with
    // the Support ability": Captain of the Honour Guard).
    std::optional<RecordUnitFilter> support_with;
    // M185 (D-211, X11): a datasheet ability's "no_enhancements": true: its units can't be given Enhancements ("This
    // model cannot be given Enhancements": C'tan Shard, the Transcendent C'tan).
    bool no_enhancements = false;
    std::optional<UnitJoin> join;        // M210 (D-240, LA1): a datasheet ability's "join" (unit_join.hpp)
    std::optional<LeaderLimit> leaders;  // M210 (D-240, LA2): a datasheet's or its army rule's "leaders"
    friend bool operator==(const RecordMuster&, const RecordMuster&) = default;
};

struct RuleRecord {
    nlohmann::json json;  // as read; to_json writes it back exactly
    // Derived from `json` by parse_rule_record:
    RuleKey key;
    // M158 (D-164, F1): the other datasheets whose ability has the same name and text (the source's "datasheets": one
    // record for a text on several datasheets, "Damaged: 1-5 Wounds Remaining"); record_is_for reads them.
    std::vector<std::string> also_ids;
    std::string hash;                                     // "fnv1a64:..."
    // M168b (D-175): the hashes of the rule's other texts this record also applies (one shared rule worded differently on
    // two datasheets: Floating Death's Spore Mines and Mucolid Spores). JSON source "also_hashes", omitted when empty.
    std::vector<std::string> also_hashes;
    [[nodiscard]] bool hash_matches(const std::string& h) const {
        return h == hash || std::find(also_hashes.begin(), also_hashes.end(), h) != also_hashes.end();
    }
    std::string army_faction;                             // 22.02 ("If your Army Faction is ..."); empty: none
    std::vector<std::pair<std::string, int>> values;      // "values" (a rule's own numbers, inches for a range)
    std::vector<RecordEffect> effects;
    std::optional<RecordStratagem> stratagem;  // M149 (D-151): a stratagem's record
    // M162 (D-168): a detachment rule's Marks of Chaos (list building); and whether a filter of the record reads "used"
    // (the engine then keeps the units' rules used this phase: UnitPhaseFlags::rules_used).
    std::optional<RecordMarks> marks;
    std::optional<RecordMuster> muster;  // M168 (D-174): its other muster parts
    bool reads_used = false;
    // M164 (D-170): whether a filter of the record reads "this_phase": ["destroyed_unit"] (the engine then records
    // UnitPhaseFlags::destroyed_unit).
    bool reads_destroyed_unit = false;
    // M174 (D-187): whether a filter of the record reads "this_turn": ["normal_move"] or ["remained_stationary"],
    // "this_phase": ["destroyed_model"], whether it keeps a unit hidden after shooting (a "keep_hidden" step) and whether
    // it reads the objectives a unit controlled at the end of the previous phase (a "secure" step's "controlled"): the
    // engine then records UnitTurnFlags::made_normal_move and remained_stationary, UnitPhaseFlags::destroyed_model,
    // RangedAttackRecord::before and Unit::controlled_objectives); and whether it reads "hidden" (the engine then
    // records a unit's ranged attacks as they start, not as it is selected to shoot: Codex on PR 141).
    bool reads_normal_move = false;
    bool reads_remained_stationary = false;
    bool reads_destroyed_model = false;
    bool keeps_hidden = false;
    bool reads_controlled = false;
    bool reads_hidden = false;
    // M203 (D-233, CN4): whether a filter of the record reads "this_turn": ["was_charged"], "disembarked_from" or
    // "stratagems_this_phase" (the engine then records UnitTurnFlags::was_charged and disembarked_from and
    // UnitPhaseFlags::stratagems).
    bool reads_was_charged = false;
    bool reads_against_closest = false;  // M203 (D-233, AT4): an attack filter's "against": "closest"
    // M203 (D-233, AT3; Codex on PR 204): a select step's units hit by weapons of some "abilities" (the engine then keeps
    // each hitting selection's profile abilities as its batch hits: AttackFlow::hit_abilities).
    bool reads_hit_abilities = false;
    bool has_screen = false;             // M203 (D-233, CV1): a "screen" block
    bool counts_enemy_wounds = false;    // M210 (D-240, LA3): a "retaliate" block "per": "enemy_wound_lost"
    bool reads_disembarked_from = false;
    bool reads_set_up_phase = false;     // M207 (D-237): "this_phase": ["set_up"] (UnitPhaseFlags::set_up)
    bool reads_stratagems = false;
    // M173 (D-180): whether the record defines a Combat Doctrine or has a doctrine block, step or filter part (the
    // engine then reads the doctrines: record_effects' for_each_effect).
    bool doctrines = false;
    // M202 (D-232): whether the record defines an Order or has an Order block, step or filter part (the engine then reads
    // the Orders: GameState::orders_issued, the entries' ends on battle-shock).
    bool orders = false;
    // M167 (D-173): "not_in_play": {"army_faction": X}: the rule acts only in an army of faction X (D-163 section 4: the
    // allied units' rules that need LEGIONES DAEMONICA): no effects; the inventory's status "not_in_play" elsewhere.
    std::string not_in_play;
    // M171 (D-178): "not_in_play": {"crucible": true}: Crucible content, out (D-163 section 4, batch 4.3's ruling 4): no
    // effects; the inventory's status "not_in_play" in every army, its reason saying why.
    bool crucible = false;
    // M167 (D-173): "any_army_faction": true: a shared rule (source kind army_rule) that is each datasheet's own ability
    // (*Invulnerable Save, Huntmaster, Scuttling Walker): 22.02's army faction check doesn't apply to it.
    bool any_army_faction = false;
    // M204 (D-234, DD1): a destroyed moment's stratagem changing its TARGETs' Deadly Demise (SPITEFUL DEMISE): the
    // Deadly Demise rolls then wait for the rules triggered before them (offer_deadly_demise).
    bool demise_on_destroyed = false;
    [[nodiscard]] std::optional<int> value(std::string_view name) const;
    friend bool operator==(const RuleRecord& a, const RuleRecord& b) { return a.json == b.json; }
};

// Reads a record strictly (DataError with `where` otherwise).
[[nodiscard]] RuleRecord parse_rule_record(const nlohmann::json& j, const std::string& where);

// M151 (D-153): the record names a hand-written rule (a RecordHandWritten block): the inventory's status is then
// "hand_written" (D-147's long tail), the name of the first such rule in `name`.
[[nodiscard]] bool has_hand_written(const RuleRecord& record, std::string* name = nullptr);

// Whether the record is the one for the inventory's key (D-147 section 3's keys).
[[nodiscard]] bool record_is_for(const RuleRecord& record, const RuleKey& key);

void to_json(nlohmann::json& j, const RuleRecord& v);
void from_json(const nlohmann::json& j, RuleRecord& v);

}  // namespace wh40k::core
