#pragma once

// M111 (D-113): Transports (18) and Firing Deck (24.14). The units embarked within a TRANSPORT are in
// GameState::embarked (not on the battlefield, app 01.02.04, so not in `units`); a disembark move (18.04) or an
// emergency disembark move (18.05) sets one up on the battlefield (03.02: action::DeployUnit). Read-only queries for the
// engine, the client logic and the bots. Deterministic: functions of the state only. The set-up's rules are
// set_up_problem_details' (core/state/deployment.hpp), which reads where the unit is; the proposals are defined beside
// it (core/state/deployment.cpp).

#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/units.hpp"
#include "core/state/game_state.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// 18.02: "Each model in that unit is within 3" of that TRANSPORT". 18.04 SET-UP DISTANCE: Rapid/Tactical 3", Combat 6";
// 18.05: 6".
inline constexpr float kEmbarkRangeMm = 3.0f * MM_PER_INCH;
inline constexpr float kDisembarkSetUpMm = 3.0f * MM_PER_INCH;
inline constexpr float kCombatDisembarkSetUpMm = 6.0f * MM_PER_INCH;
inline constexpr float kEmergencyDisembarkSetUpMm = 6.0f * MM_PER_INCH;

// The record of the unit with this id embarked within a TRANSPORT, or nullptr.
[[nodiscard]] const EmbarkedUnit* find_embarked(const GameState& state, UnitId id);
// The units embarked within `transport`, in id order.
[[nodiscard]] std::vector<const Unit*> embarked_units(const GameState& state, UnitId transport);
// The unit with this id wherever it is: on the battlefield, waiting to be set up (D-081), in strategic reserves (D-112)
// or embarked within a TRANSPORT (D-113); nullptr when there is none.
[[nodiscard]] const Unit* find_unit_anywhere(const GameState& state, UnitId id);
// M188 (D-214, RP3): the unit with this id in Strategic Reserves, those embarked within a TRANSPORT in Strategic Reserves
// among them (20.01: "your strategic reserves units (including those embarked within TRANSPORTS that are themselves
// placed in strategic reserves)"); nullptr when there is none. find_in_reserves finds only a unit that can arrive itself.
[[nodiscard]] const Unit* find_in_reserves_or_aboard(const GameState& state, UnitId id);
// M188 (D-214, app 01.02.03): whether `unit`'s TRANSPORT has sufficient remaining transport capacity for `model`, revived
// in it ("When a model revives ... to an embarked unit"); true for a unit that is not embarked.
[[nodiscard]] bool revived_model_fits(const GameState& state, const Unit& unit, const Model& model);

// ---- 18.01 Transport capacity ----

// The spaces `model` (of `unit`) takes in `capacity`: the highest `models` of the costs whose keyword it has
// (model_has_keyword, D-109), else 1.
// M174b (D-189, TP2): with `state` (records in play), a record's "transport_spaces" for the model instead.
[[nodiscard]] int model_spaces(const TransportCapacity& capacity, const Unit& unit, const Model& model,
                               const GameState* state = nullptr, const Unit* transport = nullptr);
// The spaces a unit takes: in the capacity (`main`) and in its second pool (`also`, M185, D-211).
struct TransportLoad {
    int main = 0;
    int also = 0;
    TransportLoad& operator+=(const TransportLoad& o) {
        main += o.main;
        also += o.also;
        return *this;
    }
};
// The unit's spaces: the sum of its models' spaces, each model eligible for the capacity's keywords in `main` and any
// other in `also` (one space each); M185 (D-211): a capacity of units counts the unit as one space.
[[nodiscard]] TransportLoad unit_load(const TransportCapacity& capacity, const Unit& unit,
                                      const GameState* state = nullptr, const Unit* transport = nullptr);
// M204 (D-234, FD1): how many models `model` (embarked within `transport`) counts as for its Firing Deck X (24.14): 1, or
// a record's "firing_deck" N (each of its weapons is N models' weapons).
[[nodiscard]] int firing_deck_weight(const GameState& state, const Unit& transport, ModelId model);
// The spaces the units embarked within `transport` take.
[[nodiscard]] TransportLoad load_used(const GameState& state, UnitId transport);
// unit_load's and load_used's spaces in the capacity (`main`).
[[nodiscard]] int unit_spaces(const TransportCapacity& capacity, const Unit& unit, const GameState* state = nullptr,
                              const Unit* transport = nullptr);
[[nodiscard]] int spaces_used(const GameState& state, UnitId transport);
// 18.01 / 18.02: why `unit` can't be embarked within `transport` with `used` spaces already taken, from the data alone:
// the transport has the TRANSPORT keyword and a capacity (its datasheet's "transport" block), the unit isn't a TRANSPORT
// itself (D-113), every model is eligible (every `keywords` keyword, none of `excluded_keywords`), and its spaces fit what
// is left. Rule-cited; nullopt when it can. Shared by the scenario, the army list and 18.02. M174b (D-189, TP2): with
// `state`, its records too: a model's "transport_spaces", and a leader model with "embark_as_bodyguard" eligible
// wherever its Bodyguard unit's models are.
[[nodiscard]] std::optional<std::string> capacity_problem(const Unit& transport, const Unit& unit, TransportLoad used,
                                                          const GameState* state = nullptr);
// As above, with `used` spaces of the capacity taken and none of its second pool.
[[nodiscard]] inline std::optional<std::string> capacity_problem(const Unit& transport, const Unit& unit, int used,
                                                                 const GameState* state = nullptr) {
    return capacity_problem(transport, unit, TransportLoad{used, 0}, state);
}

// ---- 18.02 Embarking ----

// App 18.02.01 Able To Embark: why `unit` (on the battlefield, having just made a normal, advance or fall-back move)
// can't embark within `transport` now; nullopt when it can. The battle has started; the transport is a friendly unit on
// the battlefield; every model of the unit is within 3" of the transport model (D-009); the unit was not set up on the
// battlefield this turn; capacity_problem.
[[nodiscard]] std::optional<std::string> embark_problem(const GameState& state, UnitId unit, UnitId transport);
// M174b (D-189, TP1): as embark_problem, with each model wholly within `rule_in`" of the TRANSPORT instead of within 3"
// (a rule's embark: "is wholly within 6\" of a friendly TRANSPORT unit, and is eligible to embark within that TRANSPORT
// unit": Duty Is Never Done); 0: within 3" (18.02).
// M204 (D-234, EM1): `within_in` (rule_in 0): every model within that many inches instead of 3" (18.02's form).
[[nodiscard]] std::optional<std::string> rule_embark_problem(const GameState& state, UnitId unit, UnitId transport,
                                                             int rule_in, int within_in = 0);
// The friendly TRANSPORTs `unit` is able to embark within now, in unit order.
[[nodiscard]] std::vector<UnitId> transports_to_embark(const GameState& state, UnitId unit);

// ---- 18.04 Disembark move / 18.05 Emergency disembark move ----

// The disembark move in progress: the one started in Move Units (FlowState::disembark), else the front emergency
// disembark owed once no attack is in progress (24.08's example); nullptr when none.
[[nodiscard]] const DisembarkInProgress* current_disembark(const GameState& state);

// The TRANSPORT made an ingress move (20.04) this phase: it was set up on the battlefield this turn (the only way a
// TRANSPORT is set up during the battle), and it is its own Movement phase.
[[nodiscard]] bool made_ingress_move_this_phase(const GameState& state, const Unit& transport);

// 18.04 ELIGIBLE IF: why the embarked `unit` can't make a disembark move now; nullopt when it can. It is its player's
// Move Units step; the unit has not been selected to move this phase (so it did not embark this phase, 09.02); its
// TRANSPORT is on the battlefield and has not made an advance or fall-back move this phase.
[[nodiscard]] std::optional<std::string> disembark_problem(const GameState& state, UnitId unit);
// 18.04 BEFORE MOVING: Rapid when the TRANSPORT made a normal or ingress move this phase, else Tactical (and Combat when
// the engine finds no Tactical set-up: disembark_mode_problem). nullopt for a unit not embarked.
[[nodiscard]] std::optional<DisembarkMode> required_disembark_mode(const GameState& state, UnitId unit);
// M174b (D-189, TP1): the modes the embarked `unit`'s TRANSPORT's records let it select now: app 18.06 Assault Disembark
// after the TRANSPORT's normal move this phase (Assault Ramp), app 18.07 Shock Disembark after its advance move (Rapid
// Disembarkation). Empty without records in play.
[[nodiscard]] std::vector<DisembarkMode> rule_disembark_modes(const GameState& state, UnitId unit);
// Why `mode` can't be selected for the embarked `unit` now (disembark_problem first); nullopt when it can. Rapid only
// when required; Tactical when Rapid is not; Combat only when Tactical is required and propose_disembark finds no
// Tactical set-up (D-113, own decision: the engine's search judges "if you can set up your unit"; TODO(if-possible));
// never Emergency.
[[nodiscard]] std::optional<std::string> disembark_mode_problem(const GameState& state, UnitId unit, DisembarkMode mode);

// The engine's set-up for the embarked `unit` disembarking in `mode` (Rapid, Tactical or Combat), as if it had started
// now: its formation at the legal spot closest to the TRANSPORT model, else its models one by one, each at the closest
// legal spot keeping the unit coherent; nullopt when none is found. Always legal (set_up_problems is empty for it once
// the disembark has started).
[[nodiscard]] std::optional<action::DeployUnit> propose_disembark(const GameState& state, UnitId unit, DisembarkMode mode);
// 18.05: the engine's plan for the emergency disembark in progress (current_disembark is an Emergency): the whole unit
// unengaged if it can; else engaged (the app's "Or"); else as many models as it can (the others are left out:
// destroyed). `engage_any`: no unengaged set-up of every model was found, so a model may be set up engaged;
// `max_omitted`: how many models a set-up may leave out (no more than the proposal does). nullopt without one.
struct EmergencyPlan {
    action::DeployUnit proposal;  // its models empty when none can be set up (CannotSetUp then)
    bool engage_any = false;
    std::size_t max_omitted = 0;
    friend bool operator==(const EmergencyPlan&, const EmergencyPlan&) = default;
};
[[nodiscard]] std::optional<EmergencyPlan> emergency_disembark_plan(const GameState& state);
// The proposal of the disembark in progress (DisembarkSetUp's, EmergencyDisembark's): propose_disembark in its mode,
// or the emergency plan's proposal (nullopt when it places no model).
[[nodiscard]] std::optional<action::DeployUnit> propose_current_disembark(const GameState& state);

// What a disembark of `unit` may do, for the client's drawing and the bots (set_up_problems is the rule): every model
// wholly within `distance_mm` of the TRANSPORT model (`transport`, its pose; for an emergency its pose when destroyed),
// unengaged unless engaging `may_engage` (Combat) or any enemy (`engage_any`, an emergency with no unengaged set-up);
// after the TRANSPORT's ingress move this turn (Rapid) also 20.04's rules (D-112's IngressArea). nullopt unless the unit
// is disembarking now (current_disembark) or is embarked and `mode` is given.
struct DisembarkArea {
    Side side = Side::A;
    UnitId unit;
    UnitId transport_unit;
    DisembarkMode mode = DisembarkMode::Tactical;
    PosedModel transport;
    float distance_mm = 0.0f;
    std::vector<UnitId> may_engage;
    bool engage_any = false;
    bool ingress_rules = false;
    bool deep_strike = false;        // with ingress_rules: the TRANSPORT's 24.09 (only the 8")
    bool enemy_zone_barred = false;  // with ingress_rules: before battle round 3
    std::vector<PosedModel> enemy_models;
    friend bool operator==(const DisembarkArea&, const DisembarkArea&) = default;
};
[[nodiscard]] std::optional<DisembarkArea> disembark_area(const GameState& state, UnitId unit,
                                                          std::optional<DisembarkMode> mode = std::nullopt);

// D-009 "wholly within X of that TRANSPORT": every part of `model`'s base within `distance_mm` of `transport`'s base. A
// round base exactly; an oval by its circumscribing circle (own decision, conservative: it never accepts a placement that
// isn't wholly within; TODO(oval-wholly-within)).
[[nodiscard]] bool wholly_within_of(const BasePose& model, const BasePose& transport, float distance_mm);

// ---- 24.08: the scout move of a DEDICATED TRANSPORT (24.31) ----

// 24.31: the DEDICATED TRANSPORT `unit` has one or more units embarked within it and every model embarked within it has
// Scouts: the lowest X among those units' Scouts (scout_move_mm per unit; D-113, own decision); nullopt otherwise.
[[nodiscard]] std::optional<float> dedicated_transport_scouts_mm(const GameState& state, const Unit& unit);
// The scout move's maximum distance (24.32): the unit's own Scouts X" (scout_move_mm), or for a DEDICATED TRANSPORT
// the embarked units' (dedicated_transport_scouts_mm), the higher of the two; nullopt with neither.
[[nodiscard]] std::optional<float> scout_move_distance_mm(const GameState& state, const Unit& unit);

// ---- 24.14 Firing Deck ----

// 24.14 steps 1-2: the embarked models' weapons the TRANSPORT `transport` could take now: for each model embarked within
// it whose unit hasn't been selected to shoot this phase, each ranged weapon that isn't [ONE SHOT], in unit, model and
// weapon order. Empty for a unit with no readable Firing Deck or nothing embarked.
[[nodiscard]] std::vector<FiringDeckWeapon> firing_deck_options(const GameState& state, UnitId transport);
// 24.14 Firing Deck X for the unit (its highest instance, D-105), nullopt without a readable one.
[[nodiscard]] std::optional<int> firing_deck_x(const Unit& unit);
// Why `a.firing_deck` can't be used by `a.unit` now; nullopt when it can (and always for an empty list): a Shoot of the
// unit's player's own Shoot step (not snap shooting), the unit has Firing Deck X, at most X weapons, each model once,
// each one of firing_deck_options.
[[nodiscard]] std::optional<std::string> firing_deck_problem(const GameState& state, const action::Shoot& a);
// 24.14 step 3: the state with `a.firing_deck`'s weapons appended to the TRANSPORT model's own, in order (the state the
// shots are validated against and that shot_options plans with). Precondition: firing_deck_problem is nullopt.
[[nodiscard]] GameState with_firing_deck(const GameState& state, const action::Shoot& a);

}  // namespace wh40k::core
