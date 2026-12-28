#pragma once

// M146 (D-148): the army rules' records in play (GameState::army_rules: the records, where each attaches): which of
// their effects hold for a unit or a model now, read by the characteristic queries (core/rules/characteristics.hpp),
// the weapon abilities query, an attack's values when its batch is gathered, the benefit of cover and the battle-shock
// test. An effect holds:
// - always / {"while": {"led": true}}: for the unit (or models) its attachment names, while one of its source models is
//   in that unit (19.04, 22.04); an army's (a detachment rule) for every unit of its side;
// - as an aura (22.01): for a unit of its filter on the battlefield with a model within range of one of its source
//   models on the battlefield (a model is within range of its own aura); the same aura applies to a unit once, however
//   many sources reach it.
// A grant of a core ability or a keyword is written into the models when the game is built (Model::granted), so the
// unit-only queries read it. With army rules off (no attachment) every function here returns at its first check.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/model/unit.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/terrain.hpp"

namespace wh40k::core {
struct ArmyRulesState;
}

namespace wh40k::core {

struct GameState;
struct RuleMarker;

// Whether a record is in play (army rules on with an attachment): the off path's one check.
[[nodiscard]] bool records_in_play(const GameState& state) noexcept;
// M174 (D-187): a record in play has `flag` set (RuleRecord::reads_normal_move, ...): the engine then records what it
// reads.
[[nodiscard]] bool any_record(const GameState& state, bool RuleRecord::*flag);
// M174 (D-187, TR2): an "entrenched" block of the unit's own side holds for it.
[[nodiscard]] bool unit_entrenched(const GameState& state, const Unit& unit);
// M174 (D-187, PS1): the unit's psyker level (the highest "psyker_level" block that holds for it; 0: none) and whether a
// "psychic_limit" block holds for it (Librarius: its psychic abilities' levels in a battle round at most its level).
struct PsykerLevel {
    int level = 0;
    bool limited = false;
};
[[nodiscard]] PsykerLevel psyker_level(const GameState& state, const Unit& unit);
// M174 (D-187, TR3): the terrain feature (its area and its place in it) is visible to `observer` (own decision, 2D).
[[nodiscard]] bool feature_visible_to_model(const GameState& state, const Model& observer, std::size_t area,
                                            std::size_t feature);
// M174 (D-187, TR3): the terrain features a select_feature step of `unit`'s rule can select (visible to one or more of
// its models where the step says so), by area then feature: a ChooseRuleOption's options in order.
[[nodiscard]] std::vector<std::pair<std::uint32_t, std::uint32_t>> feature_candidates(const GameState& state,
                                                                                      std::optional<UnitId> unit,
                                                                                      const RecordSelectFeature& sf);
// M174 (D-187, OB1): the objectives a secure step's "select" can select for `side`'s rule of `unit` (a destroyed unit
// too): no unit of "no_units" within range (14.02), one `unit` was controlling at the end of the previous phase where
// the step says so, none `side` has already secured. A ChooseRuleOption's options in order.
[[nodiscard]] std::vector<std::uint32_t> secure_candidates(const GameState& state, Side side, std::optional<UnitId> unit,
                                                           const RecordSecure& sec);
// M149 (D-151): `unit` is within the aura of side `side`'s army rule named `rule` (its record's name: "Synapse"; the
// unit is then "within Synapse Range of your army").
[[nodiscard]] bool in_rule_aura(const GameState& state, Side side, std::string_view rule, const Unit& unit);
// M168 (D-174): the same from source units with none of `not_from` (Neurocytes' "excluding NEUROGAUNT units").
[[nodiscard]] bool in_rule_aura(const GameState& state, Side side, std::string_view rule, const Unit& unit,
                                const std::vector<std::string>& not_from);
// M148 (D-150): `unit` matches the filter `f` read for side `side` (friendly or enemy to it, its selections by name,
// keywords).
[[nodiscard]] bool record_unit_matches(const GameState& state, const RecordUnitFilter& f, Side side, const Unit& unit);
// M159 (D-165): with the filter's "own" selection read as `owner`'s (the selection its rule made); without an owner an
// "own" filter holds for no unit (the form above too).
[[nodiscard]] bool record_unit_matches(const GameState& state, const RecordUnitFilter& f, Side side, const Unit& unit,
                                       std::optional<UnitId> owner);
// Codex on PR 122 (D-171): `record_unit_matches` with the filter's positional parts ("near", "edge", the opponent's
// zone, an objective) measured from `own` (the rule's own models: an enhancement's bearer); empty: every model.
[[nodiscard]] bool record_unit_matches_from(const GameState& state, const RecordUnitFilter& f, Side side,
                                            const Unit& unit, const std::vector<ModelId>& own);
// M150 (D-152): why `unit` can't make a rule's Normal move now (outside its Movement phase: Skulking Horrors,
// Millennia of Experience, Overrun's), or nullopt: on the battlefield, every model with a Move (02.02), not AIRCRAFT
// (23.02), unengaged (09.05; engaged solely with AIRCRAFT units does not count, 23.02) and no Normal move made this
// phase (app 09.05.01).
[[nodiscard]] std::optional<std::string> rule_move_problem(const GameState& state, const Unit& unit);
// M160 (D-166, M4): why `unit` can't make the move of effect `e`'s move step now, or nullopt: a step with "engaged":
// "fall_back" is a Fall Back move while the unit is engaged (on the battlefield, every model with a Move, not AIRCRAFT;
// 09.07), otherwise rule_move_problem's Normal move. An effect with no move step: nullopt.
[[nodiscard]] std::optional<std::string> record_move_step_problem(const GameState& state, const Unit& unit,
                                                                  const RecordEffect& e);
// M150 (D-152): `unit` is in side `side`'s selection named `name` (its focus of hatred).
[[nodiscard]] bool in_named_selection(const GameState& state, Side side, const std::string& name, UnitId unit);

// The records' modifiers of a model's characteristic (M, T, Sv, InSv, Ld, OC), each with its record as source, and
// whether a record has its detrimental modifiers ignored (02.02.02).
struct RecordValueEffects {
    std::vector<Modifier> modifiers;
    IgnoreModifiers ignore;
};
// M161 (D-167, G3): `attack` is the type of the attacks the value is read for (Sv and InSv at 05.03's groups): a
// modifier "against ranged attacks" holds only there; absent, only the modifiers of every attack.
[[nodiscard]] RecordValueEffects record_characteristic_effects(const GameState& state, const Unit& unit,
                                                               const Model& model, ModifiedValue value,
                                                               std::optional<WeaponKind> attack = std::nullopt);
// M174 (D-187, SV1): and a modifier "against Psychic Attacks" or "against attacks made by X models" holds only for such
// attacks.
[[nodiscard]] RecordValueEffects record_characteristic_effects(const GameState& state, const Unit& unit,
                                                               const Model& model, ModifiedValue value,
                                                               const SaveAgainst& against);
// M174 (D-187, SV1; Codex on PR 141): for each model of `target`, whether each of its Sv and InSv modifiers "against
// attacks made by X models" holds against an attack by `model` of `attacker`, in a fixed order: two attacks whose keys
// differ are not identical (04.03: their saves differ), so they are not one batch. Empty without such a modifier.
[[nodiscard]] std::vector<bool> attacker_save_key(const GameState& state, const Unit& target, const Unit& attacker,
                                                  const Model& model);

// What the records give one attack, decided when its batch is gathered (04.03; the batch's AttackProfile keeps the
// result, so a save is self-contained): the weapon abilities granted, the modifiers of its BS/WS, S, AP, D and of its
// hit and wound rolls (the attacker's, and those of attacks against the target, 05.04.02), the values whose
// detrimental modifiers are ignored (02.02.02) and its critical thresholds.
// M147 (D-149): and the re-rolls and roll changes of its hit, wound and damage rolls (AttackProfile::roll_rules).
struct RecordAttackEffects {
    std::vector<WeaponAbility> granted;
    std::vector<std::pair<ModifiedValue, Modifier>> modifiers;
    std::vector<ModifiedValue> ignore;
    int critical_hit_on = 6;
    int critical_wound_on = 6;
    int critical_hit_on_success = 6;    // M163 (D-169): "a successful unmodified Hit roll of X+"
    int critical_wound_on_success = 6;  // M163 (D-169): "a successful unmodified Wound roll of X+"
    std::vector<RuleBlockRef> roll_rules;
    bool precision_on_critical_hit = false;          // M151 (D-153): Hive Predators
    std::optional<RuleBlockRef> devastating_count;  // M151 (D-153): Black Crusade's [DEVASTATING WOUNDS], counted
    std::vector<Modifier> critical_wound_ap;        // M161 (D-167, G5): AP's modifiers "on a Critical Wound"
    int snap_hits_on = 6;                           // M161 (D-167, S2): a snap shot's unmodified hit roll that hits
    // M174b (D-189, WA1): the abilities of the kinds the weapon does not have (its own and granted: "Do not have
    // [Heavy]"), and [RAPID FIRE] up to its maximum range (24.30's half range read as its range).
    std::vector<WeaponAbility> removed;
    bool rapid_fire_full_range = false;
    // M203 (D-233, AT3): a "half_range" block holds for the attack: its target is always within half range (24.25,
    // 24.30: Close-range Titan Killer), read by make_weapon_selection.
    bool always_half_range = false;
    [[nodiscard]] bool removes(const WeaponAbility& kind) const;
    template <typename T>
    [[nodiscard]] bool removes() const {
        for (const WeaponAbility& a : removed) {
            if (std::holds_alternative<T>(a)) return true;
        }
        return false;
    }
    [[nodiscard]] bool empty() const;
    [[nodiscard]] std::vector<Modifier> of(ModifiedValue value) const;
    [[nodiscard]] IgnoreModifiers ignores(ModifiedValue value) const;
    template <typename T>
    [[nodiscard]] bool grants() const {
        for (const WeaponAbility& a : granted) {
            if (std::holds_alternative<T>(a)) return true;
        }
        return false;
    }
};
// M203 (D-233, AT3): what an attack filter's "half_range" and "cover" parts read of the attack (its WeaponSelection's,
// decided at Select Targets: 24.25 / 24.30's half range, 13.08's cover). Without them (null) those parts never match.
struct AttackFacts {
    bool half_range = false;
    bool cover = false;
};
[[nodiscard]] RecordAttackEffects record_attack_effects(const GameState& state, const Unit& attacker,
                                                        const Model& model, const WeaponProfile& profile,
                                                        const Unit& target, const AttackFacts* facts = nullptr);

// M158 (D-164): `m` of `unit` is of a model filter of keywords, types and "bodyguard" (an effect's "models").
[[nodiscard]] bool record_model_matches(const RecordUnitFilter& f, const Unit& unit, const Model& m);

// M158 (D-164): the records' modifiers of a Battle-shock test (`battle_shock`) or a Leadership test taken for `unit`:
// modify blocks of "battle_shock_test" (Battle-shock tests) and "tests" (both, 01.06.01 / 01.07.02) that hold for it,
// an enemy aura's too (W2), each with its source. Empty without records in play.
[[nodiscard]] std::vector<Modifier> record_test_modifiers(const GameState& state, const Unit& unit, bool battle_shock);

// M148 (D-150): option `option` (0-based) of a triggered effect's choice in words, from the record as written: its
// grants as "[LETHAL HITS]", its other blocks as their JSON ("Option 2" if the record has none).
[[nodiscard]] std::string rule_option_label(const GameState& state, std::uint32_t record, std::uint32_t effect,
                                            std::uint32_t option);

// M148 (D-150): the A of `profile` (one of `model`'s weapons) with the records' modifiers of it (app 02.02.01; Chance
// for Glory's +1), read where the A is (04.02 and the attack dice); nullopt when none applies (or no record is in play).
// M174b (D-189, WA3): the weapon's Range (mm) with the records' modifiers of it ("This unit's ranged attacks have +6\"
// R": Thunderous Force; "improve the Range characteristic of those weapons by 6\"": Kraken Rounds), in inches
// (02.02.01); the profile's own without one (nullopt: a melee weapon).
// M174b (D-189, RR1): the records' modifier of the hazard rolls made for this weapon (24.15: "+1 to hazard rolls made for
// its Plasma Incinerator and Plasma Pistol weapons"), 0 without one.
[[nodiscard]] int record_hazard_modifier(const GameState& state, const Unit& unit, const Model& model,
                                         const WeaponProfile& profile);
[[nodiscard]] std::optional<float> record_weapon_range_mm(const GameState& state, const Unit& unit, const Model& model,
                                                          const WeaponProfile& profile);
// M203 (D-233, AT3): with `facts`, a modifier of the attacks within half range or at a target with the benefit of cover
// holds as they say (without them, it doesn't).
[[nodiscard]] std::optional<DiceExpr> record_weapon_attacks(const GameState& state, const Unit& unit, const Model& model,
                                                            const WeaponProfile& profile,
                                                            const AttackFacts* facts = nullptr);

// The weapon abilities the records grant `profile` (one of `model`'s weapons) now, added to `out`.
void add_record_weapon_abilities(const GameState& state, const Unit& unit, const Model& model,
                                 const WeaponProfile& profile, WeaponAbilities& out);

// M161 (D-167, G2): whether a record of side `side` in play (a passive, triggered or stratagem effect, a choice's option)
// grants a weapon ability of `kind`'s alternative (its X aside): what may be granted later, for the flags recorded
// only for a unit a rule reads them for (10.07's "remained stationary").
[[nodiscard]] bool record_may_grant(const GameState& state, Side side, const WeaponAbility& kind);

// 13.08: a record gives the unit the benefit of cover against ranged attacks.
[[nodiscard]] bool record_cover(const GameState& state, const Unit& unit);
// M161 (D-167, G4): a record's "no_cover" holds for `unit`: it cannot have the benefit of cover (13.08), whatever gives it.
[[nodiscard]] bool record_no_cover(const GameState& state, const Unit& unit);
// M161 (D-167, G4): the attack of `model`'s `profile` at `target` can't give it the benefit of cover: the target's
// "no_cover", or [IGNORES COVER] granted for the attacks at it (a grant's "attacks", decided as the batch is gathered).
[[nodiscard]] bool record_denies_cover(const GameState& state, const Unit& attacker, const Model& model,
                                       const WeaponProfile& profile, const Unit& target);

// 01.07: the D6 the unit's battle-shock test rolls: 2, or 3 with a record's roll change (Synapse).
[[nodiscard]] int battle_shock_dice(const GameState& state, const Unit& unit);
// M159 (D-165, T8): 08.03 "in the Battle-shock step of your opponent's Command phase, if an enemy unit that is below
// its Starting Strength is within ... that enemy unit must take a Battle-shock test": the battle_shock_step blocks that
// hold for `unit` (an aura of the other side's reaching it): whether one does, their net modifier of that test, and
// whether the unit then takes no other Battle-shock test that phase.
struct BattleShockStepRule {
    bool holds = false;
    int add = 0;
    bool no_other_tests = false;
    bool wounded_single = false;          // M168b (D-175)
    std::optional<std::uint32_t> record;  // the first record with one (a modifier's source)
};
[[nodiscard]] BattleShockStepRule battle_shock_step_rule(const GameState& state, const Unit& unit);
// M153 (D-155): the records whose roll change makes the unit's battle-shock test 3D6 now (Synapse), each once, in record
// order; empty with none (battle_shock_dice is then 2).
[[nodiscard]] std::vector<std::uint32_t> battle_shock_dice_records(const GameState& state, const Unit& unit);

// ---- M153 (D-155): read-only views for the client ----

// An aura in play (22.01): a record's passive aura effect of side `side`, the source models on the battlefield it is
// measured from with each one's range (its own "range_in", or another record's change of it: Synaptic Linchpin), and the
// units it applies to now (aura_holds), in unit order.
struct AuraSourceModel {
    ModelId model;
    float range_mm = 0.0f;
    friend bool operator==(const AuraSourceModel&, const AuraSourceModel&) = default;
};
struct AuraInPlay {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    Side side = Side::A;
    std::vector<AuraSourceModel> sources;
    std::vector<UnitId> affected;
    friend bool operator==(const AuraInPlay&, const AuraInPlay&) = default;
};
// Every aura in play, by record, effect and side; empty with army rules off.
[[nodiscard]] std::vector<AuraInPlay> auras_in_play(const GameState& state);

// An effect of a record that holds for a unit (or one of its models) now: its passive effects and the triggered
// effects' persisting entries (with the option chosen), as the readers see them (for_each_effect).
struct RecordInEffect {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    std::optional<std::uint32_t> option;
    friend bool operator==(const RecordInEffect&, const RecordInEffect&) = default;
};
// Those of `unit` (`model`: of that model; nullptr: of the unit as a whole), each once, in for_each_effect's order;
// empty with army rules off.
[[nodiscard]] std::vector<RecordInEffect> records_in_effect(const GameState& state, const Unit& unit, const Model* model);

// ---- M150 (D-152) ----

// A record makes `unit` eligible to shoot (`charge`: to declare a charge) in a turn in which it made a `move` move
// (Advance or FallBack: Eager for Vengeance's "eligible to shoot and declare a charge in a turn in which it Fell Back").
// Read by 10.02 (unit_shoot_problem, shooting_type_problem) and 11.02 (declare_charge_problem); false with no record.
[[nodiscard]] bool record_eligible_after(const GameState& state, const Unit& unit, bool charge, MoveType move);
// M163 (D-169): whether a record keeps `unit` eligible to declare a charge after its Rapid Disembark (18.04) from a
// TRANSPORT that made a Normal move this turn (Raid Leader); M178 (D-195, F1): `unit` holds the rule (the disembarking
// unit or its TRANSPORT) and `disembarking` is the unit that disembarks (Aerial Assault's filter).
[[nodiscard]] bool record_charges_after_rapid_disembark(const GameState& state, const Unit& unit,
                                                        const Unit& disembarking);
// M161 (D-167, G4): a record's "ineligible" makes `unit` not eligible to declare a charge (`charge`) or to shoot.
[[nodiscard]] bool record_ineligible(const GameState& state, const Unit& unit, bool charge);
// M174b (D-189): a record's "ineligible": {"embark": true} (18.02: "not eligible to ... embark within a TRANSPORT",
// MV2) and {"fall_back": true} ("it cannot make a fall-back move", MV5) for `unit` now.
[[nodiscard]] bool record_cannot_embark(const GameState& state, const Unit& unit);
// M174b (D-189, ST2): an "explosives" block holding for `unit` and not spent: 15.05's enemy unit within `range_in` of
// the model instead of 8"; `use` is recorded when an enemy unit beyond 8" is selected (where the effect has a limit).
struct RecordExplosivesRange {
    int range_in = 8;
    RuleUse use{};
};
[[nodiscard]] std::optional<RecordExplosivesRange> record_explosives(const GameState& state, const Unit& unit);
// M174b (D-189, ST1): the record whose "no_stratagems" block bars `unit` from being targeted with `s` (every one, a core
// stratagem by its key, a faction stratagem by its Wahapedia id), or nullopt.
[[nodiscard]] std::optional<std::uint32_t> record_no_stratagems(const GameState& state, const Unit& unit, Stratagem s);
// M174b (D-189, TP2): the space a "transport_spaces" block gives `model` of `unit` (its highest where several hold;
// nullopt: the TRANSPORT's own count, 18.01), "embark_as_bodyguard" on `model` (it embarks wherever its Bodyguard unit
// can), and "no_embark" on `transport` (no unit can embark within it).
[[nodiscard]] std::optional<int> record_transport_spaces(const GameState& state, const Unit& unit, const Model& model,
                                                         const Unit* transport = nullptr);
// M204 (D-234, FD1): the "transport_spaces" in force for `model` of `unit` within `transport` (null: only blocks with no
// "transports" filter): the most spaces, the most models' weapons each of its weapons counts as for Firing Deck (24.14),
// and the keywords it embarks as if it had (18.01).
struct RecordTransportSpaceInForce {
    int spaces = 1;
    int firing_deck = 1;
    std::vector<std::string> as_keywords;
};
[[nodiscard]] std::optional<RecordTransportSpaceInForce> record_transport_space(const GameState& state, const Unit& unit,
                                                                                const Model& model,
                                                                                const Unit* transport = nullptr);
[[nodiscard]] bool record_embarks_as_bodyguard(const GameState& state, const Unit& unit, const Model& model);
[[nodiscard]] bool record_no_embark(const GameState& state, const Unit& transport);
// M174b (D-189, TP1): the "disembark_mode" blocks holding for `transport` (Assault Ramp: an assault disembark after
// its normal move; Rapid Disembarkation: a shock disembark after its advance move).
[[nodiscard]] std::vector<RecordDisembark> record_disembark_modes(const GameState& state, const Unit& transport);
// M174b (D-189, TP1): "disembark_within" holds for the embarked `unit` (Aggressive Disembarkation: its models set up
// within the set-up distance of its TRANSPORT instead of wholly within).
[[nodiscard]] bool record_disembark_within(const GameState& state, const Unit& unit);
// M204 (D-234, EM1): the embarked unit can disembark after its TRANSPORT has Advanced (its own "disembark_after_advance").
[[nodiscard]] bool record_disembarks_after_advance(const GameState& state, const Unit& unit);
// M174b (D-189, TP1): a stratagem in play targets an embarked unit its WHEN is about ("TARGET": {"embarked": true}):
// an embarked unit's disembark move then fires selected_to_move (none fires for it otherwise: every older game).
[[nodiscard]] bool embarked_targets_in_play(const GameState& state);
[[nodiscard]] bool record_cannot_fall_back(const GameState& state, const Unit& unit);
// M174b (D-189, AC1): the "eligible" blocks holding for `unit` now, their action parts (and "shoot": ["action"])
// together (the shooting and charge parts are record_eligible_after's).
[[nodiscard]] RecordEligible record_eligibility(const GameState& state, const Unit& unit);
// M161 (D-167, S2): a record's "overwatch" "forbidden" on `target`: enemy units cannot use Fire Overwatch (snap shooting,
// 15.09) to shoot at it.
[[nodiscard]] bool record_overwatch_forbidden(const GameState& state, const Unit& target);
// M161 (D-167, G4): a record's "targetable_within" on `target`: why `model` can't select it as the target of a ranged
// attack (the attacking model more than the block's distance away: its "lone_operative_in" while the unit has Lone
// Operative, 24.24), or nothing.
[[nodiscard]] std::optional<std::string> record_targetable_problem(const GameState& state, const Model& model,
                                                                   const Unit& target);
// The net of the records' modifiers of `unit`'s charge roll for the charge targets `targets` (Eager for Vengeance: +1
// when its focus of hatred is one of them, 11.04); 0 with no record.
// M163 (D-169, Codex on PR 120): `widest` gives the bound of every set of targets drawn from `targets` (the widest a
// charge can reach): no target's modifiers "against" the roll (Siegecraft) and no negative one for a charge target, so
// a penalty of a unit that may not be selected never narrows the others' reach.
[[nodiscard]] int record_charge_bonus(const GameState& state, const Unit& unit, const std::vector<UnitId>& targets,
                                      bool widest = false);
// M153 (D-155): the same modifiers, each with its record as source (record_charge_bonus is their net), for the client's
// charge card.
[[nodiscard]] std::vector<Modifier> record_charge_modifiers(const GameState& state, const Unit& unit,
                                                            const std::vector<UnitId>& targets, bool widest = false);
// The consolidation block in force for `unit` that allows a Normal move instead (Overrun's, "until the end of the
// phase"), or nullopt. M160 (D-166): a block that only sets or adds distance is record_fight_move_distance's.
[[nodiscard]] std::optional<RecordConsolidation> record_consolidation(const GameState& state, const Unit& unit);
// M174b (D-189, MV4): a "consolidation": {"objective_mode": true} block holds for `unit`: it can select the objective
// consolidation mode regardless of the move's Before Moving restrictions (Establish Supremacy).
[[nodiscard]] bool record_objective_mode(const GameState& state, const Unit& unit);

// ---- M147 (D-149): re-rolls and roll changes ----

// The re-roll and set blocks (RecordReroll, RecordSetRoll) of `roll` that hold now for a roll of `unit`'s made for
// `model` (nullptr: for the unit: a "bearer" effect then holds when one of its models is in the unit; own decision),
// in record, effect and block order. Hit, wound and damage rolls take theirs from the attack (AttackProfile::roll_rules)
// instead: this is for the save, advance, charge and battle-shock rolls.
[[nodiscard]] std::vector<RuleBlockRef> record_roll_rules(const GameState& state, const Unit& unit, const Model* model,
                                                          RecordRoll roll);

// M148 (D-150): whether a re-roll or set block is the roller's decision: its effect's (D-149), or, in a triggered effect
// (whose "decision" is the use of the rule), the block's own ("reroll": {..., "decision": "optional"}).
[[nodiscard]] bool roll_rule_optional(const GameState& state, const RuleBlockRef& ref);

// A rule block's effect and block (the refs are the game's own: ArmyRulesState::records).
[[nodiscard]] const RecordEffect& record_effect(const GameState& state, const RuleBlockRef& ref);
[[nodiscard]] const RecordBlock& record_block(const GameState& state, const RuleBlockRef& ref);

// The record's name as the inventory shows it (a datasheet's ability, an enhancement), for events and the client.
[[nodiscard]] std::string record_name(const GameState& state, std::uint32_t record);
// M168 (D-174): a "blast" block holds for `unit` (fewer than five models for [BLAST], 24.05).
[[nodiscard]] bool record_blast_fewer(const GameState& state, const Unit& unit);
// M168 (D-174): `side`'s WARLORD model has one of these keywords (a datasheet's name is one, app 02.01.01), wherever its
// unit is (a roll of options' "reroll_if_warlord").
[[nodiscard]] bool warlord_has_keyword(const GameState& state, Side side, const std::vector<std::string>& keywords);
// M168 (D-174): the models of `unit` a destroy_model step can destroy (of its filter), in model order.
[[nodiscard]] std::vector<ModelId> destroy_candidates(const RecordDestroyModel& step, const Unit& unit);
// M188 (D-214, RP1): the definition of activation `name` (RecordEffect::activation) that `unit` has: a record of its
// side attached to it (one of its parts', 19.04) with an effect of that activation; nullopt where it has none (it then
// doesn't activate: own decision, D-214).
struct ActivationRef {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
};
[[nodiscard]] std::optional<ActivationRef> unit_activation(const GameState& state, const Unit& unit, std::string_view name);
// M188 (D-214, RP2): what the "on_activation" blocks of activation `name` that hold for `unit` (its own side's rules:
// its own, while led, in an aura) change in its heal: the dice added, the number added to its roll, whether its dice can
// be re-rolled, and the records that change it (in record order, once each).
// An optional change (its player's use, "decision": "optional", within its once-per limit) is listed apart, its addition
// counted only once used: once for each unit its rule is attached to (`source`; none: the army's) from which it holds,
// since "the bearer can use this ability" is each bearer's own use (01.03.01; the PR's review).
struct ActivationOption {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    int add = 0;
    std::optional<UnitId> source;
    friend bool operator==(const ActivationOption&, const ActivationOption&) = default;
};
struct ActivationChanges {
    DiceExpr heal = DiceExpr::fixed(0);
    int add = 0;
    bool reroll = false;
    std::vector<std::uint32_t> records;
    std::vector<ActivationOption> optional;
};
[[nodiscard]] ActivationChanges activation_changes(const GameState& state, const Unit& unit, std::string_view name);
// M188 (D-214, RP2): the optional change the running activation's heal asks about now (before its roll): the first of
// its subject's optional changes whose limit is not spent and that this heal has not asked about.
[[nodiscard]] std::optional<ActivationOption> pending_activation_option(const GameState& state);
// M188 (D-214, SM1): the models a select_model step of triggered rule `rule` can select now, in unit then model order:
// see RecordSelectModel.
[[nodiscard]] std::vector<std::pair<UnitId, ModelId>> select_model_candidates(const GameState& state,
                                                                              const TriggeredRule& rule,
                                                                              const RecordSelectModel& step);
// M168 (D-174): how many times `unit` can be selected by a "once_each" selection named `as` (1 without a
// "selected_up_to" block for it).
[[nodiscard]] int record_selection_times(const GameState& state, const Unit& unit, const std::string& as);
// M168 (D-174): the inches other records add to the range `rule` (a rule's name) measures from `models` of `su` (every
// model of it when empty): the most any of them gets (Crown of Worms' "add 3\" to the range of the bearer's Warpsmith,
// Master of Mechanisms and Enrage Machine Spirits abilities", a modify of that rule's "range_in"). 0 without records.
[[nodiscard]] int rule_range_bonus_in(const GameState& state, Side side, const std::string& rule, const Unit& su,
                                      const std::vector<ModelId>& models);
// M162 (D-168): the muster rule of marks a record attached to `side` carries (the Marks of Chaos), nullptr without one.
[[nodiscard]] const RecordMarks* record_marks(const GameState& state, Side side);
// M161 (D-167, G6): the riders on the rule of record `record` that hold for `unit` (a "rider" block naming its rule).
[[nodiscard]] std::vector<RecordRider> record_riders(const GameState& state, const Unit& unit, std::uint32_t record);
// M166 (D-172): the "army" riders on `record` used by side `side`: held by its units on the battlefield, each rider's
// record once (Psychic Terror's "one or more Neurotyrants").
[[nodiscard]] std::vector<RecordRider> army_riders(const GameState& state, Side side, std::uint32_t record);
// M164 (D-170): a record lets `unit`'s failed Leadership tests (a rule's, 01.06) be re-rolled (its "reroll" of
// "leadership": own decision, always used on a failed test, whole, as a rider's "test_reroll"). With `battle_shock`, a
// rule's Battle-shock test and the records' "battle_shock" re-rolls (Codex on PR 121: Lord of the Traitor Legions'
// aura re-rolls a Battle-shock test that Shadow in the Warp causes, not only the Battle-shock step's).
[[nodiscard]] bool record_leadership_reroll(const GameState& state, const Unit& unit, bool battle_shock = false);
// M164 (D-170): an attack's D as allocated to `model` of `unit`: the "this_model" records' D modifiers of attacks
// against it ("each time an attack is allocated to this model, halve the Damage characteristic of that attack"), through
// 02.02.01's pipeline (own decision: after the attack's own D and its roll). `damage` unchanged without one.
[[nodiscard]] int record_allocated_damage(const GameState& state, const Unit& unit, ModelId model, int damage);
// The same as an inflict_damage adjustment; empty without a record in play that has one.
[[nodiscard]] std::function<int(const Unit&, ModelId, int)> record_damage_adjust(const GameState& state);

// 01.03.01: where a use of record `record`'s limited effect by `side`'s `unit` counts: the unit its attachment is in
// (the attachment holding for `unit`), or none for the army's (a detachment rule).
[[nodiscard]] std::optional<UnitId> record_use_unit(const GameState& state, std::uint32_t record, Side side,
                                                    UnitId unit);

// M151 (D-153): app 05.04.05: a fight-on-death block in force for `unit` (Death Frenzy's): its D6's success and its
// record. None without the records in play.
// M159 (D-165, T13): `on` 0: no roll (the model is not removed); else the D6's success with the block's modifiers for
// `unit`'s keywords folded in (a +1 to the roll is a success one lower; at least 1). A "melee" block holds only for a
// model destroyed by a melee attack (`by_melee`). The block kept: one with no roll first, then the lowest success.
// M159 (D-165): `model` is the dying model, read by a bearer's ("this_model") or a leader's block and an effect's
// "models" (none: any model of the unit, as before).
struct RecordFightOnDeathInForce {
    int on = 4;
    std::uint32_t record = 0;
    bool with_unit = false;  // M175 (D-191, F2)
};
[[nodiscard]] std::optional<RecordFightOnDeathInForce> record_fight_on_death(const GameState& state, const Unit& unit,
                                                                             bool by_melee = true,
                                                                             const Model* model = nullptr);

// M204 (D-234, SD1): the shoot on death in force for `model` of `unit` (its own records, the lowest success): its D6's
// success, record, and whether it shoots only at the destroyer, only by normal shooting, and only in the opponent's
// Shooting phase.
struct RecordShootOnDeathInForce {
    int on = 3;
    std::uint32_t record = 0;
    bool at_destroyer = false;
    bool normal_only = false;
    bool shooting_phase = false;
};
[[nodiscard]] std::optional<RecordShootOnDeathInForce> record_shoot_on_death(const GameState& state, const Unit& unit,
                                                                             const Model& model);
// M204 (D-234, DD1): the success of `model`'s Deadly Demise D6 (24.08's 6): its own passive "deadly_demise" blocks, and
// those of `attacker`'s records whose "weapons" name `weapon` (the profile that destroyed it), each with its modifiers for
// `unit`'s keywords folded in; the lowest, at least 2.
[[nodiscard]] int record_deadly_demise_need(const GameState& state, const Unit& unit, const Model& model,
                                            std::optional<UnitId> attacker, std::string_view weapon);

// ---- M160 (D-166): reserves, set-up and moves ----

// R2: the set-up permissions in force for `unit` (its own passive blocks, read in Reserves too), with their records.
struct RecordSetUpRule {
    std::uint32_t record = 0;
    RecordSetUpPermission permission;
};
[[nodiscard]] std::vector<RecordSetUpRule> record_set_up_permissions(const GameState& state, const Unit& unit);

// R3: a model on the battlefield of `side`'s opponent whose rule denies set-ups from Reserves within `range_mm` of it.
struct SetUpDenial {
    ModelId model;
    UnitId unit;
    float range_mm = 0.0f;
    std::uint32_t record = 0;
};
[[nodiscard]] std::vector<SetUpDenial> record_set_up_denials(const GameState& state, Side side);

// M1: the records' modifiers of `unit`'s Advance or Charge roll (`roll`: AdvanceRoll, or ChargeRoll without a charge
// target), each with its record, and whether its detrimental modifiers are ignored (an ignore_modifiers block).
[[nodiscard]] RecordValueEffects record_roll_effects(const GameState& state, const Unit& unit, ModifiedValue roll);
// M1: an Advance with no Advance roll in force for `unit`: the inches added to its M for the move (the largest), and
// its record. None with no such block.
struct RecordAdvanceInstead {
    int inches = 0;
    std::uint32_t record = 0;
};
[[nodiscard]] std::optional<RecordAdvanceInstead> record_advance_instead(const GameState& state, const Unit& unit);
// M6: the record whose aura (an enemy unit's) stops `unit` starting or ending an Advance move where it stands now.
[[nodiscard]] std::optional<std::uint32_t> record_advance_forbidden(const GameState& state, const Unit& unit);

// M2: what the records let `model` of `unit` move through in a move of `type`: enemy models of a filter, terrain
// features (every one, or those `height_mm` or less in height; with `taller_roll` the taller ones too, a D6 owed after
// the move), and whether its Desperate Escape test (its hazard roll, app 09.07.01) is passed. Empty with no block.
struct RecordMovePass {
    std::vector<RecordUnitFilter> models;
    bool all_terrain = false;
    float height_mm = 0.0f;
    bool taller_roll = false;
    bool desperate_escape_passed = false;
    std::optional<std::uint32_t> record;  // the first block's, for the log
    [[nodiscard]] bool any() const { return record.has_value(); }
    [[nodiscard]] bool passes_model(const Unit& other, const Model& o) const;
    [[nodiscard]] bool passes_feature(const TerrainFeature& f) const;  // `taller_roll` included
    [[nodiscard]] bool taller(const TerrainFeature& f) const;          // passed only with the D6 after the move
};
[[nodiscard]] RecordMovePass record_move_pass(const GameState& state, const Unit& unit, const Model& model, MoveType type);

// M3: the surge moves the records allow `unit` (21.01: a passive "surge" block), in record, effect and block order.
struct RecordSurgeRule {
    RuleBlockRef ref;
    RecordSurge surge;
};
[[nodiscard]] std::vector<RecordSurgeRule> record_surges(const GameState& state, const Unit& unit);
// Whether a record in play has a surge block (a surge move can then be offered; 21.02's "moved this phase" is kept).
[[nodiscard]] bool record_surges_in_play(const GameState& state);

// M5: a pile-in's (12.03) or a consolidation's (12.08) distance for `unit`: the largest distance set (3" without one),
// the inches added, and the inches added only "as long as your unit can end that move within Engagement Range"
// (Overrun's).
struct FightMoveDistance {
    int base_in = 3;
    int add_in = 0;
    int engaged_add_in = 0;
    // M181 (D-198, F1): a block's random distance instead ("set": "D3+3"), the first in force, and its record: rolled as
    // the move starts (MoveInProgress::fight_move_in).
    std::optional<DiceExpr> roll{};
    std::optional<std::uint32_t> roll_record{};
};
[[nodiscard]] FightMoveDistance record_fight_move_distance(const GameState& state, const Unit& unit, MoveType type);

// M6: whether an enemy unit engaged with `unit` holds an enemy_fall_back block for it (its Fall Back must be a Desperate
// Escape, app 09.07.01), the first such record, and the net modifier of `unit`'s hazard rolls (each record once).
struct RecordFallBackForce {
    std::optional<std::uint32_t> record;
    int hazard_modifier = 0;
};
[[nodiscard]] RecordFallBackForce record_enemy_fall_back(const GameState& state, const Unit& unit);

// M160 (D-166, M2 and M6): `unit`'s Desperate Escape hazard rolls (app 09.07.01): one for each model whose tests a
// "move_through" block doesn't pass (FAQ Q13: a passed test is no roll), each with the modifier of the engaged enemy
// units' "enemy_fall_back" blocks. Without records in play: one per model, unmodified.
[[nodiscard]] int desperate_escape_dice(const GameState& state, const Unit& unit);
[[nodiscard]] int desperate_escape_modifier(const GameState& state, const Unit& unit);

// M160 (D-166, M1): `unit`'s Advance roll (its phase flag) with its records' modifiers ("add 1 to Advance rolls", an
// enemy's "subtract 2"; the detrimental ones ignored where a record says so), at least 1 (02.02.01); the roll itself
// without records in play. Precondition: the roll is made.
[[nodiscard]] int advance_roll_total(const GameState& state, const Unit& unit);

// ---- M168b (D-175): the long tail ----

// A marker_removal block of `side`'s records (Surprise Assault): its markers named `name` an enemy model ends a move
// within `within_in` of are removed (not by models of `not_keywords`).
struct MarkerRemovalRule {
    std::uint32_t record = 0;
    std::string name;
    int within_in = 3;
    std::vector<std::string> not_keywords;
    bool end_of_phase = false;  // M207 (D-237)
};
[[nodiscard]] std::vector<MarkerRemovalRule> record_marker_removals(const GameState& state, Side side);
// The set_back_up blocks in force for `model` of `unit` (as it was before it was destroyed), with their effect's limit.
struct SetBackUpRule {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    int on = 2;
    RuleLimit limit = RuleLimit::None;
    int wounds = 0;  // M176 (D-192, F4): "with N wounds remaining" (0: its full wounds)
    std::optional<DiceExpr> wounds_dice{};  // M204 (D-234): "with D3 wounds remaining"
};
[[nodiscard]] std::vector<SetBackUpRule> record_set_back_ups(const GameState& state, const Unit& unit, const Model& model);
// A use_datasheet block in force for `unit` whose model types are all gone: the datasheet it uses now.
struct DatasheetSwitch {
    std::uint32_t record = 0;
    std::string datasheet;
};
[[nodiscard]] std::optional<DatasheetSwitch> record_datasheet_switch(const GameState& state, const Unit& unit);
// The close_quarters blocks in force for `model` (merged), the surge_options and arrival_disembark blocks for `unit`.
[[nodiscard]] std::optional<RecordCloseQuarters> record_close_quarters(const GameState& state, const Unit& unit,
                                                                       const Model& model);
[[nodiscard]] std::optional<RecordSurgeOptions> record_surge_options(const GameState& state, const Unit& unit);
[[nodiscard]] std::optional<RecordArrivalDisembark> record_arrival_disembark(const GameState& state, const Unit& unit);
// A start_in_reserves block attached to `unit` (read when the game is built).
[[nodiscard]] bool record_starts_in_reserves(const ArmyRulesState& rules, UnitId unit);
// A hand-written block `name` in force for `unit`.
[[nodiscard]] bool has_hand_written_block(const GameState& state, const Unit& unit, std::string_view name);
// M181 (D-198): the first record whose hand-written block `name` is in force for `unit`, or nullopt.
[[nodiscard]] std::optional<std::uint32_t> hand_written_record(const GameState& state, const Unit& unit,
                                                              std::string_view name);
// M181 (D-198, F8): a triggered effect's "lose_rule": "Lone Operative" holds for `unit` (Dead-shot's "Enemy units do not
// have Lone Operative"): it has no Lone Operative while the entry holds.
[[nodiscard]] bool record_lone_operative_lost(const GameState& state, const Unit& unit);
// M203 (D-233, AT4): the attacks with `profile` keep 10.06's -1 to hit for an engaged MONSTER/VEHICLE model despite a
// close_quarters block's "no_hit_penalty" (its "except" abilities: Ceaseless Cannonade's [INDIRECT FIRE] weapons).
[[nodiscard]] bool record_close_quarters_penalty_kept(const RecordCloseQuarters& cq, const WeaponProfile& profile);
// M203 (D-233, ST3): an "only_target" block in force for `unit` for attacks of `kind`: its models can only target the
// units of `units` (its selection's, of the record's side); with `if_eligible`, only while one of them is an eligible
// target (MERCILESS FUSILLADE). Nullopt: no restriction.
struct OnlyTargets {
    std::vector<UnitId> units;
    bool if_eligible = false;
    std::uint32_t record = 0;
};
[[nodiscard]] std::optional<OnlyTargets> record_only_targets(const GameState& state, const Unit& unit, WeaponKind kind);
// M203 (D-233, CV1): the "screen" blocks in force for `unit` (its models screen others), each with its record.
[[nodiscard]] std::vector<std::pair<std::uint32_t, RecordScreen>> record_screens(const GameState& state, const Unit& unit);
// M203 (D-233, ST3): a "shocked_target" block holds for `unit`: its player can target it with stratagems while it is
// battle-shocked (01.07's bar waived: Grim Determination).
[[nodiscard]] bool record_shocked_target(const GameState& state, const Unit& unit);
// "fortification": `unit` is within Engagement Range only of enemy FORTIFICATION units with the rule (and of one at least).
[[nodiscard]] bool fortification_engaged_only(const GameState& state, const Unit& unit);

// M210 (D-240, LA3): an engaged enemy unit that can be selected as the target of ranged weapons as if it were unengaged
// (04.02): each unit it is engaged with has a "targets_unengaged" block in force (CALLOUS SACRIFICE), or with
// `fortifications` is a FORTIFICATION with its rule (as fortification_engaged_only).
[[nodiscard]] bool engagement_lifted(const GameState& state, const Unit& unit, bool fortifications);

// M210 (D-240, LA4): "in your Shooting phase" for a unit selected to shoot: the Shoot step of its player's turn, and not
// a rule's own shooting (app 07.02.01 Out of Phase Rules).
[[nodiscard]] bool own_shooting_phase(const GameState& state, const Unit& unit);
// M210 (D-240, LA4): `unit`'s marker of a place_marker step with "replaces" ("its Deathstrike Target marker"); nullptr
// while it has none on the battlefield.
[[nodiscard]] const RuleMarker* target_marker(const GameState& state, const Unit& unit);
// Whether `unit` has a rule of its own with such a step.
[[nodiscard]] bool has_target_marker_rule(const GameState& state, const Unit& unit);
// Whether such a step of `unit`'s own is offered as it is selected to shoot now ("you can do one of the following in
// addition to resolving this model's ranged attacks"), so it can be selected to shoot with no weapon to shoot.
[[nodiscard]] bool places_target_marker(const GameState& state, const Unit& unit);
// "close_quarters": `model`'s `profile` is a weapon its block names, and `target` (engaged with `unit`) is engaged with
// no other unit of `unit`'s side: it can target it (10.06's [BLAST] exception lifted: Siege Shield).
[[nodiscard]] bool record_close_quarters_allows(const GameState& state, const Unit& unit, const Model& model,
                                                const WeaponProfile& profile, const Unit& target);
// "fortification": `unit` is battle-shocked and engaged only with FORTIFICATIONs holding the rule: its models take no
// Desperate Escape tests when it Falls Back, and none moves over enemy models (own decision: such a model would test).
[[nodiscard]] bool fortification_spares_tests(const GameState& state, const Unit& unit);
// The rules (by name) an entry in force for `unit` overrides (RecordEffect::overrides: Imperative Dominance).
[[nodiscard]] std::vector<std::string> overridden_rules(const GameState& state, const Unit& unit);

// ---- M173 (D-180): Combat Doctrines ----
// A Combat Doctrine a side's records define ({"doctrine": name, "do": [...]}): its definition's record and effect.
struct DoctrineRef {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    std::string name;
    friend bool operator==(const DoctrineRef&, const DoctrineRef&) = default;
};
// The doctrines `side`'s records define, in record order (the first definition of a name).
[[nodiscard]] std::vector<DoctrineRef> side_doctrines(const ArmyRulesState& rules, Side side);
[[nodiscard]] std::optional<DoctrineRef> find_doctrine(const ArmyRulesState& rules, Side side, std::string_view name);
// The doctrines active for `unit` now (CD1, CD3): those its entries make active, then those active in addition to any
// other ("doctrine_active"), none that cannot be active for it ("doctrine_never").
[[nodiscard]] std::vector<std::string> active_doctrines(const GameState& state, const Unit& unit);
[[nodiscard]] bool doctrine_active(const GameState& state, const Unit& unit, std::string_view name);
// CD3: `name` cannot be active for `unit` ("doctrine_never").
[[nodiscard]] bool doctrine_never(const GameState& state, const Unit& unit, std::string_view name);
// CD2: how often `side` has selected `name` this battle, and whether it can select it again (each doctrine once per
// battle, and once more for each extra selection its army's rules allow: "doctrine_extra", D-180 section 3).
[[nodiscard]] int doctrine_selections(const GameState& state, Side side, std::string_view name);
[[nodiscard]] bool doctrine_selectable(const GameState& state, Side side, std::string_view name);
// AS3: `side`'s army includes a unit of `filter` (keywords and datasheet names; wherever it is, or destroyed).
[[nodiscard]] bool army_includes(const GameState& state, Side side, const RecordUnitFilter& filter);

// ---- M202 (D-232): Orders ----
// An Orders block (RecordOrders) of its own side's rules that holds for `unit` (and `model`; nullptr: the unit as a
// whole): its record's effect and block, and the block. In the order the effects are read (for_each_effect's).
struct OrderBlockRef {
    RuleBlockRef ref;
    const RecordOrders* block = nullptr;
};
[[nodiscard]] std::vector<OrderBlockRef> order_blocks(const GameState& state, const Unit& unit, const Model* model);

}  // namespace wh40k::core
