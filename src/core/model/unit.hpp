#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/geometry/primitives.hpp"
#include "core/model/characteristics.hpp"
#include "core/model/transport.hpp"
#include "core/model/unit_ability.hpp"
#include "core/model/weapon.hpp"
#include "core/state/unit_actions.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// 02.03: datasheet abilities. Loaded and displayed; unit-specific abilities are out of scope in V1.
// M103 (D-105): `ability` is the core ability the name names (24.01; parse_unit_ability), beside the text; nullopt for a
// datasheet's own ability. It is a function of the name, so it is not in the JSON: every way of making one goes
// through make_ability_text (the loader, from_json), and a state's JSON reads and writes as before. None is applied yet.
struct AbilityText {
    std::string name;
    std::string text;
    std::optional<UnitAbility> ability;
    friend bool operator==(const AbilityText&, const AbilityText&) = default;
};
[[nodiscard]] AbilityText make_ability_text(std::string name, std::string text);

// M146 (D-148): a record's grant of a core ability (24.12 Feel No Pain, 24.33 Stealth) or a keyword to a model, written
// when the game is built (an army rule's grant to its own unit's models, never an aura's). It applies while one of
// `sources` is in the model's unit (19.04, 22.04: until the source is destroyed; empty: always).
struct GrantedRule {
    std::uint32_t record = 0;            // the state's record (GameState::army_rules->records)
    std::optional<AbilityText> ability;  // a core ability
    std::string keyword;                 // or a keyword (02.05)
    std::vector<ModelId> sources;
    // M161 (D-167, G1): the record's effect whose "while" (a condition on the unit's state) the grant holds under: a
    // conditional grant, read only by the queries that take the state (granted_in_effect: never). JSON "effect", omitted
    // when none.
    std::optional<std::uint32_t> effect;
    friend bool operator==(const GrantedRule&, const GrantedRule&) = default;
};

// 01.02: a model. Its base is part of the model for all rules purposes.
struct Model {
    ModelId id;
    std::string type_name;  // datasheet model type, e.g. "Intercessor Sergeant"
    Characteristics characteristics;
    Base base;
    Position position;
    // D-074 (M65): the base's facing in degrees. An oval's is stored modulo 180, in (-90, 90]
    // (footprint_facing_deg); a round base has no facing, so its facing is always 0.
    float facing_deg = 0.0f;
    int wounds_remaining = 0;  // 02.02: destroyed at 0 or fewer
    std::vector<Weapon> weapons;
    // M139 (D-141): 25.04 "That model gains the WARLORD keyword" (model_has_keyword reads it). JSON "warlord" (true),
    // omitted when false, so every older state reads and writes as before.
    bool warlord = false;
    // M139 (D-141): 25.04: the enhancement the model has (its name; the effects are Phase 4's). JSON "enhancement",
    // omitted when nullopt.
    std::optional<std::string> enhancement;
    // M146 (D-148): the army rules' grants to this model. JSON "granted", omitted when empty.
    std::vector<GrantedRule> granted;

    friend bool operator==(const Model&, const Model&) = default;
};

// Per-turn movement flags consumed by later phases (M7+). Reset at the start of each turn.
struct UnitTurnFlags {
    bool advanced = false;
    bool fell_back = false;
    bool moved_over_3in = false;  // 24.16 [HEAVY]
    bool made_charge_move = false;  // 11.04 (12.02 / 12.04 refer to it)
    bool fights_first = false;      // 11.04 After Moving: every model has Fights First (24.13) until end of turn
    // M101 (D-103): 10.07 "your unit remained stationary this turn" (the Remain Stationary move type, 09.04). Recorded
    // only for a unit a rule reads it for (one with an [INDIRECT FIRE] weapon), so every other state serializes as
    // before. JSON omitted when false.
    bool remained_stationary = false;
    // M108 (D-110): 16.01 "it started another action this turn" (and so, until the end of the turn, it is not eligible
    // to shoot, excluding TITANIC units, nor to declare a charge). JSON omitted when false.
    bool started_action = false;
    // M110 (D-112): the unit was set up on the battlefield this turn (an ingress move, 20.04): 24.16 [HEAVY]'s "That unit
    // was not set up on the battlefield this turn". JSON omitted when false.
    bool set_up_this_turn = false;
    // M111 (D-113): 18.04 / 18.05 After Moving: "until the end of the turn, your unit is not eligible to declare a
    // charge" (a Rapid or Combat Disembark, an emergency disembark). JSON omitted when false.
    bool cannot_charge = false;
    // M111 (D-113): 24.14 step 4: "Until the end of the turn, units embarked within this TRANSPORT are not eligible to
    // shoot." JSON omitted when false.
    bool cannot_shoot = false;
    // M111 (D-113): FAQ Q18: the unit made a disembark move (any kind) this turn. JSON omitted when false.
    bool disembarked = false;
    // M158 (D-164): the unit was set up using 24.09 Deep Strike this turn (an ingress move anywhere). Recorded only with
    // records in play (the only reader: a record's "this_turn": ["deep_strike"]). JSON omitted when false.
    bool deep_struck = false;
    // M166 (D-172): the enemy MONSTER and VEHICLE units hit by an attack made by one of this unit's [HARPOONED] weapons
    // this turn, in the order first hit. Recorded only for such a weapon. JSON "harpooned", omitted when empty.
    std::vector<UnitId> harpooned;
    // M168b (D-175): a rule's deny_arrival sent the unit back into Strategic Reserves: it cannot arrive this turn
    // (Psychostatic Disruption); a rule's charge step: the unit receives no Charge bonus this turn (11.04's Fights First,
    // [LANCE]: Merciless Pursuit). JSON "cannot_arrive" / "no_charge_bonus", omitted when false.
    bool cannot_arrive = false;
    bool no_charge_bonus = false;
    // M174 (D-187, CN2): the unit made a Normal move this turn (09.05; "In a turn a friendly Gravis unit made a normal
    // move"). Recorded only with a record in play that reads it (RuleRecord::reads_events). JSON "made_normal_move",
    // omitted when false.
    bool made_normal_move = false;
    // M203 (D-233, CN4): an enemy unit that selected this unit as a charge target ended a Charge move this turn ("was
    // charged this turn"), and the TRANSPORT the unit disembarked from this turn (18.04; "a friendly model that disembarked
    // from this TRANSPORT this turn"). Recorded only with a record in play that reads them (RuleRecord::reads_was_charged,
    // reads_disembarked_from). JSON "was_charged" / "disembarked_from", omitted when false / absent.
    bool was_charged = false;
    std::optional<UnitId> disembarked_from;
    friend bool operator==(const UnitTurnFlags&, const UnitTurnFlags&) = default;
};

// Per-phase selection flags. Reset when the phase starts.
struct UnitPhaseFlags {
    bool selected_to_move = false;  // 09.02
    // D-005: dice rolled for a move stand for the rest of the phase, even if the move is reverted.
    std::optional<int> advance_roll;           // 09.06
    bool desperate_escape_hazards_made = false;  // 09.07
    bool selected_to_shoot = false;  // 10.02; reset when the Shooting phase starts
    bool declared_charge = false;    // 11.02; reset when the Charge phase starts
    std::optional<int> charge_roll;  // 11.02 Make Charge Roll (2D6 total); stands for the phase (D-018)
    // Fight phase (12); reset when the Fight phase starts.
    bool piled_in = false;                      // 12.02: one pile-in move per unit in the Pile In step
    bool engaged_at_fight_step_start = false;   // 12.04 / 12.06
    bool selected_to_fight = false;             // 12.04
    bool eligible_to_fight_this_phase = false;  // 12.08 Eligible If
    bool selected_for_overrun = false;          // 12.03 Eligible If
    bool forced_to_fight = false;               // 12.08 Engaging Consolidation: became eligible to fight
    // D-097 (M96): 15.12 Counteroffensive: Fights First (24.13) until the end of the phase (cleared on leaving the End
    // of Fight phase step). A charge move's Fights First lasts the turn (UnitTurnFlags::fights_first).
    bool fights_first = false;
    bool consolidated = false;                  // 12.07: one consolidation move per unit
    // M108 (D-110): 10.04-10.07 and 15.09 AFTER SHOOTING: "until the end of the phase, your unit is not eligible to
    // start an action". Set by a Shoot only in a game with actions (GameState::actions), so every other state reads and
    // writes as before; cleared on leaving each End of Phase step. JSON omitted when false.
    bool cannot_start_action = false;
    // M111 (D-113): 18.04 Rapid Disembark: "If that TRANSPORT made a normal ... move this phase". Recorded only for a
    // unit with a transport capacity (the only one a rule reads it for), so every other state reads and writes as
    // before. JSON omitted when false.
    bool made_normal_move = false;
    // M111 (D-113): 18.04 Combat Disembark's hazard rolls (06.03) were made this phase; they stand for the phase (D-005),
    // so a set-up cancelled and tried again rolls none. JSON omitted when false.
    bool disembark_hazards_made = false;
    // M112 (D-114): 15.03 Epic Challenge: "Until the end of the phase, that model's melee weapons have the [PRECISION]
    // ability": the CHARACTER model selected. Cleared on leaving each End of Phase step. JSON omitted when absent.
    std::optional<ModelId> epic_challenge;
    // M112 (D-114): 15.10 Smokescreen: until the end of the phase, the target of an attack at this SMOKE unit, or at a
    // unit not fully visible to the attacking model because of its models, has the benefit of cover. Cleared on leaving
    // each End of Phase step. JSON omitted when false.
    bool smokescreen = false;
    // M113 (D-115): 21.02 ELIGIBLE IF "Your unit has not moved this phase" / AFTER MOVING "cannot move again this
    // phase": the unit made a move (or was set up by one) this phase. Recorded only in a game with surge rules (the only
    // rule that reads it), so every other state reads and writes as before; cleared on leaving each End of Phase step.
    // JSON omitted when false.
    bool moved = false;
    // M158 (D-164): the unit was selected as the target of one or more attacks this phase (10.02's or 12.04's targets).
    // Recorded only with records in play (the only reader: a record's "this_phase": ["targeted"]); cleared on leaving
    // each End of Phase step. JSON omitted when false.
    bool targeted = false;
    // M159 (D-165, T8): a record's 08.03 battle_shock_step block with "no_other_tests" had the unit take its Battle-shock
    // test this phase: it takes no other Battle-shock test (a rule's) in the same phase. Set only with such a block in
    // play; cleared on leaving each End of Phase step. JSON omitted when false.
    bool no_other_battle_shock_tests = false;
    // M162 (D-168): the rules the unit used this phase, by name, and those whose own test it passed (a record's filter
    // part "used": "if this unit made a Dark Pact this phase"). Recorded only with a record in play that reads them;
    // cleared on leaving each End of Phase step. JSON omitted when empty.
    std::vector<std::string> rules_used;
    std::vector<std::string> rules_passed;
    // M203 (D-233, CN4): the stratagems that targeted the unit this phase, by their JSON names (stratagem_key: "targeted
    // with the Fire Overwatch Stratagem this phase"). Recorded only with a record in play that reads them
    // (RuleRecord::reads_stratagems); cleared on leaving each End of Phase step. JSON omitted when empty.
    std::vector<std::string> stratagems;
    // M164 (D-170): the unit's attacks destroyed one or more enemy units this phase (a record's "this_phase":
    // ["destroyed_unit"]: Warp Strike, Soul Eater). Recorded only with a record in play that reads it; cleared on leaving
    // each End of Phase step. JSON omitted when false.
    bool destroyed_unit = false;
    // M207 (D-237): the unit was set up on the battlefield this phase (an ingress move, a disembark or a rule's set-up: a
    // record's "this_phase": ["set_up"], Voice of Command). Recorded only with a record in play that reads it; cleared on
    // leaving each End of Phase step. JSON omitted when false.
    bool set_up = false;
    // M168b (D-175): the units this unit cannot target this phase (a rule's drop_attacks: Formless Horror). Cleared on
    // leaving each End of Phase step. JSON "cannot_target", omitted when empty.
    std::vector<UnitId> cannot_target;
    // M174 (D-187, CN2): the unit's attacks destroyed one or more enemy models this phase ("If this model destroyed an
    // enemy model this phase": Righteous Fury). Recorded only with a record in play that reads it; cleared on leaving
    // each End of Phase step. JSON omitted when false.
    bool destroyed_model = false;
    // M210 (D-240, LA4): the unit placed or moved a marker of its own this phase (a place_marker step with "replaces":
    // "you did not use its Deathstrike Missile ability to Designate Target or Adjust Target this phase"). Cleared on
    // leaving each End of Phase step. JSON omitted when false.
    bool placed_marker = false;
    friend bool operator==(const UnitPhaseFlags&, const UnitPhaseFlags&) = default;
};

// D-088 (M88): the record behind 13.09 Hidden: whether the unit made one or more ranged attacks during this turn and
// during the previous turn. Kept only on a battlefield with terrain (the only place 13.09 reads it): a Shoot action
// sets this_turn; leaving the End of Turn step, previous_turn takes this_turn and this_turn clears.
// M174 (D-187, HD1): `before`: this_turn as it stood before the unit's last Shoot (a record's "keep_hidden" step puts it
// back: "Those attacks do not prevent that unit from being hidden"). Recorded only with records in play; JSON omitted
// when false.
struct RangedAttackRecord {
    bool this_turn = false;
    bool previous_turn = false;
    bool before = false;
    friend bool operator==(const RangedAttackRecord&, const RangedAttackRecord&) = default;
};

// D-109 (M107): 19.01 Forming Attached Units. A leader (24.22) or support (24.34) unit leading a bodyguard unit, as a
// part of the attached unit it forms with it: its datasheet's name, keywords and abilities (held by its own models:
// 19.03, 19.04, D-109 part 5), its models by id as set up, and its points and starting wounds (D-076, per part).
// M210 (D-240, LA1): Joined: a unit that joined the unit in the Declare Battle Formations step and counts as part of it
// for the rest of the battle (Loyal Protector; UnitJoin, unit_join.hpp): part of the unit's own body, whose models are
// bodyguard models, or, with `joined_to`, of the leader part at that index of `Unit::attached` (a COMMAND SQUAD leading
// a unit).
enum class AttachedRole : std::uint8_t { Leader, Support, Joined };

struct AttachedUnit {
    AttachedRole role = AttachedRole::Leader;
    std::optional<std::uint32_t> joined_to{};  // M210 (D-240): JSON omitted when absent
    std::string name;  // 02.01: the leader or support unit's datasheet name
    std::vector<std::string> faction_keywords;
    std::vector<std::string> keywords;
    std::vector<AbilityText> abilities;
    std::vector<ModelId> models;  // the part's models as set up (19.04: "the last model in that leader/support unit")
    int points = 0;
    int starting_wounds = 0;
    friend bool operator==(const AttachedUnit&, const AttachedUnit&) = default;
};

// 01.02: a unit of one or more models.
// D-109 (M107): an attached unit (19.01: "a single unit for all rules purposes") is one Unit: `name`,
// `faction_keywords`, `keywords` and `abilities` are its bodyguard unit's, `attached` lists the leader and support
// units leading it, and `models` (the bodyguard's first), `starting_strength`, `points` and `starting_wounds` are the
// whole unit's. A model in no part of `attached` is a bodyguard model. Read keywords and abilities through
// core/model/keywords.hpp and core/model/attached.hpp, which take the model's part.
struct Unit {
    UnitId id;
    Side side = Side::A;
    std::string name;  // 02.01 datasheet name
    std::vector<std::string> faction_keywords;  // 02.05
    std::vector<std::string> keywords;          // 02.05
    std::vector<AbilityText> abilities;
    std::vector<Model> models;
    int starting_strength = 0;  // number of models when added to the army (Rules Appendix)
    // D-076 (M67): the unit's points (scenario "points"; 0: none given) and its starting wounds, the sum of the W
    // characteristic of every model as set up (Starting Strength, Rules Appendix; 0 when it has no points). Both are
    // fixed for the game and omitted from the JSON at 0, so older files are unchanged.
    int points = 0;
    int starting_wounds = 0;
    bool battle_shocked = false;  // 01.07
    UnitTurnFlags turn_flags;
    UnitPhaseFlags phase_flags;
    // D-088 (M88): JSON "ranged_attacks", omitted when both are false (always, without terrain).
    RangedAttackRecord ranged_attacks;
    // D-109 (M107): the leader and support units leading this one (19.01), leader first (M210, D-240: then the units that
    // joined it). JSON "attached", omitted when empty, so every unit that isn't attached reads and writes as before.
    std::vector<AttachedUnit> attached;
    // M108 (D-110): 16.01: the action the unit is performing, from its start until it completes or does not (it moved,
    // left the battlefield or was battle-shocked). JSON "performing", omitted when absent.
    std::optional<PerformingAction> performing;
    // M111 (D-113): 18.01: the unit's transport capacity (its datasheet's "transport" block), for a TRANSPORT unit of one
    // model. JSON "transport", omitted when absent, so every older file reads and writes as before.
    std::optional<TransportCapacity> transport;
    // M114 (D-116): 20.02 Repositioned Units: the unit was removed from the battlefield and placed in strategic reserves
    // during the battle (23.02: an AIRCRAFT unit at the end of the opponent's turn), so 20.03 does not destroy it at the
    // end of the third battle round. Set from then on. JSON "repositioned", omitted when false.
    bool repositioned = false;
    // M149 (D-151): app 01.02.03 / 02.02.04: the unit's destroyed models as they were set up, in the order destroyed,
    // kept only while its side has a record that heals or returns models (a model returned or revived leaves the list).
    // JSON "destroyed_models", omitted when empty, so every older file reads and writes as before.
    std::vector<Model> destroyed_models;
    // M174 (D-187, PS1): the total psychic level of the psychic abilities the unit used this battle round, counted only
    // where a "psychic_limit" holds for it (Librarius); reset as each battle round starts. JSON "psychic_levels", omitted
    // at 0.
    int psychic_levels = 0;
    // M174 (D-187, OB1): the objectives (by index) the unit was controlling (its player controlled it, the unit within
    // range of it, 14.02) at the end of the previous phase ("that your unit was controlling at the end of the previous
    // phase"), only with a record in play that reads it. Each end of phase's control check records them in
    // `controlling_objectives`, which become `controlled_objectives` as that phase's end step is left (Codex on PR 141:
    // the end step's rules still read the phase before). JSON "controlled_objectives" and "controlling_objectives",
    // omitted when empty.
    std::vector<std::uint32_t> controlled_objectives;
    std::vector<std::uint32_t> controlling_objectives;

    friend bool operator==(const Unit&, const Unit&) = default;
};

}  // namespace wh40k::core
