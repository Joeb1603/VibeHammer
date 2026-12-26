#pragma once

// 05 Attack Sequence: hit rolls, wound rolls, save rolls and inflicting damage, as pure step functions
// over the target unit. The opposing player's choices (allocation order, which model to select) are
// inputs here; M5 turns them into PendingDecisions.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/dice/dice.hpp"
#include "core/model/unit.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/attacks.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

struct GameState;

// ---- 05.01 Hit Rolls ----

// HitOutcome, HitRoll and HitRolls are in attack_types.hpp (M94: the attack flow stores a batch's hit rolls while its
// wound rolls wait to be made, D-095).

// One hit roll per attack dice. Unmodified 1 fails, unmodified 6 is a critical hit, otherwise the
// modified result (D-011: net modifier capped to +-1, floor 1) must be >= BS/WS. Each critical hit of a
// [SUSTAINED HITS X] profile scores X additional hits (24.36); [TORRENT]'s automatic hits are not critical.
[[nodiscard]] HitRolls make_hit_rolls(DiceSource& dice, const AttackProfile& profile, int attack_dice);
// D-096 (M95): make_hit_rolls in two parts, so a roll can wait between them (15.02 Command Re-roll): the dice (one D6
// per attack dice, none for [TORRENT]), then their results. Judging draws no dice.
[[nodiscard]] std::vector<int> roll_hit_faces(DiceSource& dice, const AttackProfile& profile, int attack_dice);
[[nodiscard]] HitRolls judge_hit_rolls(const AttackProfile& profile, int attack_dice, std::span<const int> faces);

// ---- 05.02 Wound Rolls ----

// 05.02 table: the result required to wound for this Strength against this Toughness.
[[nodiscard]] int required_wound_roll(int strength, int toughness);

// 05.02 "target's Toughness". 19.02 / app 05.02.01 (D-109, M107): the highest T among an attached unit's bodyguard
// models on the battlefield if it has any, else the highest T among the unit's models (one T for most units).
// Throws std::logic_error for a unit with no models.
[[nodiscard]] int target_toughness(const Unit& target);
// M146 (D-148): with the records in play (the engine's form).
[[nodiscard]] int target_toughness(const GameState& state, const Unit& target);

// WoundOutcome, WoundRoll and WoundRolls are in attack_types.hpp (M61: the attack flow stores a batch's wound
// rolls while its attacker decides which to re-roll, 24.38).

// One wound roll per hit (HitRolls::hits(), sustained hits included). Unmodified 1 fails, unmodified 6 is a critical wound, otherwise the
// modified result (D-011) must be >= required_wound_roll(S, T). M99 (D-101): the profile's critical_wound_on (24.03).
// M100 (D-102): `automatic` of the hits wound automatically (24.23 [LETHAL HITS]): no roll is made for them.
[[nodiscard]] WoundRolls make_wound_rolls(DiceSource& dice, const AttackProfile& profile, int hits,
                                          int toughness, int automatic = 0);
// D-096 (M95): the results of wound-roll dice already rolled (one per hit), as make_wound_rolls judges them.
[[nodiscard]] WoundRolls judge_wound_rolls(const AttackProfile& profile, int toughness, std::span<const int> faces,
                                           int automatic = 0);

// 24.23 [LETHAL HITS] (M100, D-102): the hits that wound automatically: every critical hit of a profile with the
// ability, none without it. M102 (D-104): none with [DEVASTATING WOUNDS] too, where the attacker chooses.
[[nodiscard]] int automatic_wounds(const AttackProfile& profile, const HitRolls& hits);
// M102 (D-104): 24.23's choice is the attacker's: the profile has [LETHAL HITS] and [DEVASTATING WOUNDS] and the hit rolls
// scored a critical hit.
[[nodiscard]] bool lethal_choice_needed(const AttackProfile& profile, const HitRolls& hits);

// M102 (D-104): 24.36 with a random X (random_sustained_hits): the D6 to roll once the hit rolls stand, one roll of X
// per critical hit (0 without a random X or a critical hit); and the hits those dice give (in roll order), stored in
// `hits` (sustained_rolls, sustained_hits). Precondition: exactly that many faces.
[[nodiscard]] int random_sustained_dice(const AttackProfile& profile, const HitRolls& hits);
void apply_random_sustained_hits(const AttackProfile& profile, HitRolls& hits, std::span<const int> faces);

// 05.02 for one die: the first row of the table that applies to `unmodified`, with the (already capped, D-011)
// wound modifier, against the required result. make_wound_rolls and reroll_wound_rolls both use it.
// M99 (D-101): `critical_on` is the unmodified result that is a critical wound (6; lower with 24.03 [ANTI-X Y+]). An
// unmodified 1 still fails first.
[[nodiscard]] WoundRoll wound_roll_result(int unmodified, int modifier, int required, int critical_on = 6,
                                         int critical_on_success = 6);

// ---- 24.38 [TWIN-LINKED]: re-rolling wound rolls (D-011, D-072) ----

// Does the profile have [TWIN-LINKED] (24.38)?
[[nodiscard]] bool twin_linked(const AttackProfile& profile);

// The indices of the wound rolls that failed (05.02: an unmodified 1, or a modified result below the required roll),
// in ascending order.
[[nodiscard]] std::vector<std::size_t> failed_wound_rolls(const WoundRolls& rolls);

// One re-rolled die: its index into WoundRolls::rolls and its roll before and after.
struct WoundReroll {
    std::size_t index = 0;
    WoundRoll before;
    WoundRoll after;
    friend bool operator==(const WoundReroll&, const WoundReroll&) = default;
};

// D-011 Re-rolls: each listed wound roll is rolled again (one D6 each, in ascending index order whatever the order
// of `indices`), then the profile's capped wound modifier is applied; the new roll replaces the old one in `rolls`.
// Preconditions (std::logic_error otherwise): the indices are in range and distinct.
std::vector<WoundReroll> reroll_wound_rolls(DiceSource& dice, const AttackProfile& profile, WoundRolls& rolls,
                                            std::span<const std::size_t> indices);

// ---- 05.03 Save Rolls ----

// 05.03 Create Groups (AllocationGroup is in attack_types.hpp). Groups are in order of their first
// model in the unit.
[[nodiscard]] std::vector<AllocationGroup> create_allocation_groups(const Unit& target);
// M146 (D-148): with the records in play (the engine's form).
[[nodiscard]] std::vector<AllocationGroup> create_allocation_groups(const GameState& state, const Unit& target);
// M161 (D-167, G3): the groups of a batch of attacks of a type (a record's Sv or InSv "against ranged attacks").
[[nodiscard]] std::vector<AllocationGroup> create_allocation_groups(const GameState& state, const Unit& target,
                                                                    WeaponKind attack);
// M174 (D-187, SV1): of Psychic Attacks or the attacks of some models too (a record's InSv "against Psychic Attacks").
[[nodiscard]] std::vector<AllocationGroup> create_allocation_groups(const GameState& state, const Unit& target,
                                                                    const SaveAgainst& attack);

// 05.03 Allocation Order: `order` lists indices into `groups`. Returns nullopt if legal, otherwise a
// rule-cited reason.
[[nodiscard]] std::optional<std::string> check_allocation_order(const Unit& target,
                                                                std::span<const AllocationGroup> groups,
                                                                std::span<const std::size_t> order);

// D-273: the most allocation orders `legal_allocation_orders` lists (8!: every order of eight groups).
inline constexpr std::size_t kMaxListedAllocationOrders = 40320;

// D-273: how many legal allocation orders there are, counted without listing them and capped at `limit`.
[[nodiscard]] std::size_t legal_allocation_order_count(const Unit& target, std::span<const AllocationGroup> groups,
                                                       std::size_t limit);

// D-273: the first legal allocation order in lexicographic order, built without listing the others (empty without
// groups).
[[nodiscard]] std::vector<std::size_t> first_legal_allocation_order(const Unit& target,
                                                                    std::span<const AllocationGroup> groups);

// Every legal allocation order (permutations of group indices), in lexicographic order, built from the legal
// orders alone. D-273: with more than kMaxListedAllocationOrders legal orders (a unit whose models are all
// CHARACTER models: each is its own group), only kMaxListedAllocationOrders of them: the first legal completion of
// every legal first group, then of every legal first two groups, and so on; check_allocation_order still accepts any.
[[nodiscard]] std::vector<std::vector<std::size_t>> legal_allocation_orders(
    const Unit& target, std::span<const AllocationGroup> groups);

// Applies an order: groups[order[0]], groups[order[1]], ...
[[nodiscard]] std::vector<AllocationGroup> order_groups(std::span<const AllocationGroup> groups,
                                                        std::span<const std::size_t> order);

// 05.03 Make Save Rolls: one D6 per attack that wounded, in roll order (unmodified).
[[nodiscard]] std::vector<int> make_save_rolls(DiceSource& dice, int wounds);

// ---- 05.04 Inflict Damage ----

enum class SaveOutcome : std::uint8_t {
    AttackFails,     // saved: the attack fails
    InflictsDamage,  // the attack inflicts damage
};

struct SaveCheck {
    int unmodified = 0;
    int modified = 0;               // after AP (D-011: floor 1, no cap)
    bool invulnerable_save = false;  // the InSv row stopped the attack
    SaveOutcome outcome = SaveOutcome::InflictsDamage;
    friend bool operator==(const SaveCheck&, const SaveCheck&) = default;
};

// 05.04 Check Save Roll against the current allocation group, first matching row: unmodified 1
// inflicts damage; result >= InSv fails; result + AP >= Sv fails; otherwise inflicts damage.
[[nodiscard]] SaveCheck check_save_roll(int unmodified, const AllocationGroup& group, int armour_penetration);

// 05.04 Current Allocation Group: the first group (in allocation order) with a model still in the unit.
// nullopt when every model in every group is destroyed.
[[nodiscard]] std::optional<std::size_t> current_allocation_group(const Unit& target,
                                                                  std::span<const AllocationGroup> ordered);

// 05.04 Select Model: models of the current group still in the unit; only wounded ones if any are.
[[nodiscard]] std::vector<ModelId> selectable_models(const Unit& target, const AllocationGroup& group);

struct DamageResult {
    ModelId model;
    int damage = 0;        // D of the attack (or 1 for a mortal wound)
    int wounds_lost = 0;   // min(damage, wounds the model had); the rest is lost (no spill-over)
    bool destroyed = false;
    // M104 (D-106): 24.12 Feel No Pain: one D6 per wound the model would lose (`damage`), each X+ a wound not lost;
    // wounds_lost then counts the others. Empty without the ability; omitted from JSON then.
    std::vector<int> feel_no_pain{};
    friend bool operator==(const DamageResult&, const DamageResult&) = default;
};

// M104 (D-106): 24.12 Feel No Pain: the D6s for `wounds` wounds that model `model` of `unit` would lose, one per wound,
// in order. Called only when the unit has a readable Feel No Pain (feel_no_pain, core_abilities.hpp). The engine rolls
// them from its dice or hands back the rolls a RollDice{FeelNoPain} made; a preview passes feel_no_pain_stand_in.
using FeelNoPainRoller = std::function<std::vector<int>(const Unit& unit, ModelId model, int wounds)>;
// The preview's stand-in (as damage_stand_in for a random D): every die a 1, so every wound is lost ("up to").
[[nodiscard]] std::vector<int> feel_no_pain_stand_in(const Unit& unit, ModelId model, int wounds);
// 24.12: how many of `dice` are a wound not lost (X+), for Feel No Pain X+.
[[nodiscard]] int wounds_not_lost(int x, std::span<const int> dice);

// 05.04 Resolve Damage / 06.02 Resolve Damage: the model loses `damage` wounds; at 0 or fewer it is
// destroyed and removed from the unit (the engine keeps a copy for the rules triggered by its destruction: 24.08,
// M104). Throws std::logic_error if the model is not in the unit. M104 (D-106): with Feel No Pain X+ (24.12) one D6 is
// rolled by `fnp` per wound it would lose and each X+ is not lost; a unit with the ability and no roller is a
// programmer error (std::logic_error: the ability is never ignored).
// D-144 follow-up: `origin` is what the wounds come from (a Feel No Pain with a condition applies only to its own: a
// normal attack's wound by default; 24.10's and 06.02's are mortal wounds, a [PSYCHIC] weapon's a psychic attack's).
// M168 (D-174): the X of a model's Feel No Pain for a wound of `origin` with the records' conditional grants read
// (model_feel_no_pain's state form); empty: the unit's own form (as before).
using FeelNoPainOf = std::function<std::optional<int>(const Unit& unit, const Model& model, WoundOrigin origin)>;
DamageResult resolve_damage(Unit& target, ModelId model, int damage, const FeelNoPainRoller& fnp = {},
                            WoundOrigin origin = {}, const FeelNoPainOf& fnp_of = {});

// D-144 follow-up: what an attack's wounds come from: a psychic attack when the profile has [PSYCHIC] (24.29), and with
// `mortal` the mortal wounds of a critical wound (24.10).
[[nodiscard]] WoundOrigin attack_wound_origin(const AttackProfile& profile, bool mortal);

// The opposing player's choices, as inputs (M5 turns them into PendingDecisions). They are only
// called when there is more than one legal option; the returned choice must be one of the options
// (std::logic_error otherwise).
using ModelChooser = std::function<ModelId(const Unit& target, std::span<const ModelId> options)>;
using AllocationOrderChooser = std::function<std::vector<std::size_t>(
    const Unit& target, std::span<const AllocationGroup> groups,
    std::span<const std::vector<std::size_t>> legal_orders)>;
// 24.38 (D-072): the attacker's choice of a [TWIN-LINKED] batch's wound rolls to re-roll (indices into
// rolls.rolls), asked only when at least one of them failed, as the engine asks.
using WoundRerollChooser = std::function<std::vector<std::size_t>(const WoundRolls& rolls)>;
// 24.23 (M102, D-104): the attacker's choice of how many critical hits wound automatically, for a profile with
// [LETHAL HITS] and [DEVASTATING WOUNDS] (asked only when it scored one).
using AutomaticWoundChooser = std::function<int(const HitRolls& hits)>;
// D-069: rolls a random D (the profile's) for one attack that inflicts damage, after its model is selected (05.04).
// Never called for a fixed D. The engine rolls from its DiceSource; the casualty check and preview use
// damage_stand_in (random_characteristics.hpp), which rolls nothing.
using DamageRoller = std::function<CharacteristicRoll(const DiceExpr& damage)>;

struct SaveStep {
    std::optional<std::size_t> group;  // index into the ordered groups; nullopt: attack lost
    std::optional<SaveCheck> check;
    std::optional<DamageResult> damage;
    // D-069: the random D rolled for this attack once its model was selected (DamageResult::damage is its value).
    // nullopt for a fixed D; omitted from JSON then.
    std::optional<CharacteristicRoll> damage_roll{};
    friend bool operator==(const SaveStep&, const SaveStep&) = default;
};

struct InflictDamageResult {
    std::vector<SaveStep> steps;  // one per save roll, lowest roll first
    int models_destroyed = 0;
    int attacks_lost = 0;  // save rolls left after every model in the unit was destroyed
    friend bool operator==(const InflictDamageResult&, const InflictDamageResult&) = default;
};

// 05.04 for a set of save rolls, lowest to highest, against groups in allocation order. Each save
// roll is checked against the current group first; a model is selected only when the attack
// inflicts damage. (Selecting first, as written, gives the same result: every model in a group has
// the same Sv and InSv, and a failed attack does nothing to the selected model.) `choose_model` is called
// only when there is more than one legal model, or for every damaging step when `ask_when_forced`
// (D-051's preview, which follows each step). D-069: a random D is rolled by `roll_damage` for each attack that
// inflicts damage, after its model is selected; a random D without a roller is a programmer error (std::logic_error).
// M148 (D-150): `zero_damage` is asked for each attack that inflicts damage, once its model is selected (05.04 Select
// Model: the attack is allocated to it), with the attack's index among the save rolls (lowest first): true sets that
// attack's D to 0 (a record's "attack allocated" rule, Resilient Organism; app 02.02.01: a value set to 0 is final, so
// no damage roll is made for it).
using AllocationGate = std::function<bool(std::size_t step, const Unit& target, ModelId model)>;
// M164 (D-170): `adjust` changes an attack's D once its model is selected (after its damage roll): a record's D halved
// "each time an attack is allocated to this model" (Formidably Resilient).
using DamageAdjust = std::function<int(const Unit& target, ModelId model, int damage)>;
[[nodiscard]] InflictDamageResult inflict_damage(Unit& target, std::span<const AllocationGroup> ordered_groups,
                                                 std::span<const int> save_rolls,
                                                 const AttackProfile& profile, const ModelChooser& choose_model,
                                                 bool ask_when_forced = false, const DamageRoller& roll_damage = {},
                                                 const FeelNoPainRoller& fnp = {},
                                                 const AllocationGate& zero_damage = {},
                                                 const DamageAdjust& adjust = {}, const FeelNoPainOf& fnp_of = {});

// ---- One batch, 05.01 to 05.04 ----

// ---- 24.10 [DEVASTATING WOUNDS] (M99, D-101) ----

// The wound rolls of a batch split by what follows them: `saves` attacks go on to the save rolls (05.03), `devastating`
// critical wounds of a [DEVASTATING WOUNDS] profile end their attack sequence and inflict mortal wounds (24.10).
struct WoundSplit {
    int saves = 0;
    int devastating = 0;
    friend bool operator==(const WoundSplit&, const WoundSplit&) = default;
};
[[nodiscard]] WoundSplit split_wounds(const AttackProfile& profile, const WoundRolls& rolls);

// One critical wound's mortal wounds: the weapon's D (rolled when random), on one model.
struct DevastatingStep {
    DamageResult damage;  // damage: the D mortal wounds; wounds_lost: those the model lost (the rest are lost, 24.10)
    std::optional<CharacteristicRoll> damage_roll{};  // D-069: a random D, rolled for this critical wound
    friend bool operator==(const DevastatingStep&, const DevastatingStep&) = default;
};
struct DevastatingWoundsResult {
    std::vector<DevastatingStep> steps;  // one per critical wound that reached a model
    int models_destroyed = 0;
    int critical_wounds_lost = 0;  // critical wounds left when the unit was destroyed
    friend bool operator==(const DevastatingWoundsResult&, const DevastatingWoundsResult&) = default;
};

// 24.10 with 06.02, after the batch's normal damage: each critical wound inflicts the weapon's D in mortal wounds on one
// model, "a maximum of one model for each critical wound; any remaining mortal wounds inflicted by that attack are
// lost". The model is selected as 06.02 selects it for the first mortal wound (mortal_wound_candidates: a wounded
// non-CHARACTER model first, ...); that model takes every mortal wound of the critical wound (D-101). `choose` is
// called when there is more than one candidate, or always with `ask_when_forced`; a random D is rolled by `roll_damage`
// once the model is selected (as 05.04, D-069). Stops when the unit is destroyed.
// M101 (D-103): `first_to` is the CHARACTER model of the group selected for a [PRECISION] attack (app 24.28.01: its
// mortal wounds "are first applied to the CHARACTER group that was selected ... if that group is not already
// destroyed"): while that model is in the unit it takes each critical wound's mortal wounds, before 06.02's order.
// D-144 follow-up: `psychic`: the weapon has [PSYCHIC] (24.29), so the mortal wounds are a psychic attack's too.
[[nodiscard]] DevastatingWoundsResult inflict_devastating_wounds(Unit& target, int critical_wounds,
                                                                 const DiceExpr& damage, const ModelChooser& choose,
                                                                 bool ask_when_forced = false,
                                                                 const DamageRoller& roll_damage = {},
                                                                 std::optional<ModelId> first_to = std::nullopt,
                                                                 const FeelNoPainRoller& fnp = {},
                                                                 bool psychic = false,
                                                                 const FeelNoPainOf& fnp_of = {});

// ---- 24.28 [PRECISION] (M101, D-103) ----

// Does the profile have [PRECISION]?
[[nodiscard]] bool precision(const AttackProfile& profile);
// The groups in allocation order with the group of `character` (the CHARACTER model selected for a [PRECISION] attack)
// moved to the front: it "is the current allocation group" until it is destroyed (24.28, 05.04.01), then the declared
// order applies. Without a selection: `ordered` as it is.
[[nodiscard]] std::vector<AllocationGroup> with_precision_group_first(std::vector<AllocationGroup> ordered,
                                                                      std::optional<ModelId> character);

struct BatchResult {
    HitRolls hits;
    WoundRolls wounds;                   // after any re-rolls (24.38)
    std::vector<WoundReroll> rerolls;    // 24.38: the re-rolled wound rolls, if any
    std::vector<AllocationGroup> allocation_order;  // empty if nothing wounded
    std::vector<int> save_rolls;                    // in roll order
    InflictDamageResult damage;
    std::vector<AttackDiceRoll> attack_rolls{};  // D-069 (04.03): the batch's random A, rolled first
    int attack_dice = 0;                          // the dice resolved (the batch's, plus its random A)
    // M99 (D-101): 24.10's mortal wounds, inflicted after the normal damage (06.02); empty without the ability.
    DevastatingWoundsResult devastating{};
    friend bool operator==(const BatchResult&, const BatchResult&) = default;
};

// Resolves the attack sequence for one batch of attack dice against `target`, in the engine's dice order: the batch's
// random A (D-069, 04.03), hit rolls, wound rolls, the attacker's re-rolls of a [TWIN-LINKED] batch (24.38;
// `choose_rerolls` is called only when a wound roll failed, and is required then), save rolls, then a random D for
// each attack that inflicts damage (D-069, 05.04). M99 (D-101): the critical wounds of a [DEVASTATING WOUNDS] batch
// make no save roll; their mortal wounds follow the normal damage (`choose_model` selects their models too, 06.02).
// M104 (D-106): 24.12 Feel No Pain's D6s are rolled from `dice` for each model that would lose wounds, just after its
// damage is known (the engine's order).
// Precondition: the target still has models ("Target No Longer Eligible or Viable" is an app-only rule
// not yet supplied; std::logic_error otherwise).
[[nodiscard]] BatchResult resolve_attack_batch(DiceSource& dice, Unit& target, const AttackBatch& batch,
                                               const AllocationOrderChooser& choose_order,
                                               const ModelChooser& choose_model,
                                               const WoundRerollChooser& choose_rerolls = {},
                                               const AutomaticWoundChooser& choose_automatic = {});

}  // namespace wh40k::core
