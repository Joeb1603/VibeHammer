#pragma once

// M148 (D-150): the triggered rules waiting and being resolved (FlowState::rule_queue, FlowState::rule_running), and a
// unit's shooting waiting for the rules triggered as it was selected to shoot (FlowState::deferred_shooting).
//
// When a trigger fires, the rules it triggers are queued in 01.03.02's order (app): the active player's mandatory
// ones, then a window of their optional ones (D-096's UseStratagems, answered by UseRule or DeclineStratagems), then the
// opposing player's mandatory ones, then a window of theirs. A rule triggered meanwhile is queued behind them (it waits
// until the current list is done). The queue's head is resolved once no attack is in progress (05.04.04: a rule
// triggered by a unit destroyed waits for the attacking unit's attacks).

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/model/unit.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// A queued rule: a triggered rule to resolve, or (with `offer`) a window to open for its sides (a window set aside while
// a rule used in it was resolved keeps what it still offers).
struct QueuedRule {
    std::optional<StratagemWindow> offer;
    TriggeredRule rule;
    // M168 (D-174): a stratagem's price (Brutal Example), kept aside while the shooting it allows waits (a snap shooter,
    // or a shooting deferred for the rules its selection triggered). M207 (D-237): or a window set aside while a rule's
    // unit is to shoot or make a surge move. JSON "after_shooting", omitted when false.
    bool after_shooting = false;
    friend bool operator==(const QueuedRule&, const QueuedRule&) = default;
};

// M188 (D-214, RP2): an optional change to an activation its player has answered: its record and the unit of the bearer
// asked (none: the army's), since each bearer's use is its own. JSON "unit", omitted when absent.
struct ActivationAsked {
    std::uint32_t record = 0;
    std::optional<UnitId> unit;
    friend bool operator==(const ActivationAsked&, const ActivationAsked&) = default;
};

// The triggered rule being resolved: its steps in order (RecordEffect::steps), each a decision of its player's or a
// roll (D-095).
struct RuleResolution {
    TriggeredRule rule;
    std::uint32_t step = 0;           // the step being resolved
    bool started = false;             // the step's units to test (or to wound) are listed in `owed`
    std::vector<UnitId> owed;         // in order
    std::vector<UnitId> selected;     // this resolution's selection ("select")
    std::optional<UnitId> wounded;    // a unit owed `mortal_wounds` (06.02)
    int mortal_wounds = 0;
    bool mortal_rolled = false;       // their dice are rolled
    // M149 (D-151): a "heal" step's wounds (or models to return) still owed to the subject once rolled (`started`); the
    // models returned or revived by this resolution (not among the models that started the phase on the battlefield,
    // app 01.02.03); a "roll" table's row whose mortal wounds are being inflicted.
    int heal_left = 0;
    std::vector<ModelId> returned;
    std::optional<std::uint32_t> row;
    // M150 (D-152): a move step's D6 once rolled (its "up to" distance); a redeploy step's units redeployed so far, and
    // the one removed from the battlefield and waiting to be deployed again (in GameState::undeployed). Each omitted
    // from JSON when unset.
    std::optional<int> distance;
    std::vector<UnitId> redeployed;
    std::optional<UnitId> redeploying;
    // M159 (D-165): a roll step's success whose mortal wounds are being inflicted; the effect's last test's outcome
    // (its "if_test" gates and a rule_used trigger's "passed"); a heal of one model's model, once it has regained a
    // wound. Each omitted from JSON when unset.
    bool success = false;
    std::optional<bool> test_passed;
    int test_result = 0;
    std::optional<ModelId> healed_model;
    // M164 (D-170): the option its choice step chose (0-based), read by a later step's "if_option".
    std::optional<std::uint32_t> chosen;
    // M168 (D-174): a roll of options' dice once rolled, and the dice its player re-rolls (a bit per die; 0: none, or
    // re-rolled). Each omitted from JSON when unset.
    std::vector<int> faces;
    std::optional<std::uint32_t> reroll;
    // M168 (D-174): a destroy_model step's models picked (`started` once picked; `faces` their D6s, in order).
    std::vector<ModelId> doomed;
    // M168b (D-175): a place_unit step's unit being set up (in GameState::undeployed), the destroyed model it is set up
    // close to (Falsehood's, as it was), the enemy units it may be set up engaged with, and the markers its unit was
    // wholly within before it was removed ("another Tunnel Marker"); a detonate step's models still to detonate; an
    // add_models step's models still to set up (by type). Each omitted from JSON when unset.
    std::optional<UnitId> placing;
    std::optional<Model> destroyed_at;
    std::vector<UnitId> engage;
    std::vector<std::uint32_t> markers_before;
    std::vector<ModelId> detonating;
    std::vector<std::string> adding;
    // M173 (D-180): a doctrine step's doctrine chosen (`started` once chosen), then the doctrines the rule made active
    // (a rule_used trigger's: TriggeredRule::doctrines). Omitted from JSON when empty.
    std::vector<std::string> doctrines;
    // M174 (D-187, OB1): an "objective_state" end step's objectives, those in its state the trigger's unit was within
    // range of as the rule started (Codex on PR 141: its other steps may destroy the unit first). Omitted from JSON
    // when empty.
    std::vector<std::uint32_t> state_objectives;
    // M188 (D-214): a select_model step's model (SM1: `selected` holds its unit), and the mortal wounds the effect's last
    // set inflicted (HL1: a heal "dice": "mortal_wounds" reads them). Each omitted from JSON when unset.
    std::vector<ModelId> selected_models;
    int inflicted = 0;
    // M188 (D-214, RP2): an activation's heal: the optional changes its player has answered (used or not) and the wounds
    // the used ones add. Each omitted from JSON when unset.
    std::vector<ActivationAsked> activation_asked;
    int activation_added = 0;
    // M202 (D-232, OR2): an issue_order step's Orders issued so far, and the Order being issued: its officer model (none:
    // the unit's own, "by": "unit") and name once chosen (ChooseRuleOption), then the unit first issued it, waiting for
    // the others an "order_also" issues it to (SelectRuleTargets). Each omitted from JSON when unset.
    int orders_issued = 0;
    std::optional<ModelId> order_officer;
    std::string order;
    std::optional<UnitId> order_unit;
    // OR3: the "order_also" blocks already resolved for the Order being issued, and the units it was also issued to by
    // them: every block that applies is resolved in turn (Codex on PR 196). Each omitted from JSON when empty.
    std::vector<RuleBlockRef> order_also_done;
    std::vector<UnitId> order_also_units;
    // M207 (D-237): the rule's own unit, kept while a select step's unit "becomes" the one its later steps are of
    // (`rule`.unit), and put back once the rule is resolved. Omitted from JSON when unset.
    std::optional<UnitId> user;
    friend bool operator==(const RuleResolution&, const RuleResolution&) = default;
};

// 10.02: a unit selected to shoot, its targets selected, whose attacks start once the rules triggered by its selection
// are resolved (Dark Pacts' test and mortal wounds come first: the attacks are gathered with the pact's ability).
struct DeferredShooting {
    UnitId unit;
    AttackContext context;
    std::vector<WeaponSelection> selections;
    ShootingType type = ShootingType::Normal;
    friend bool operator==(const DeferredShooting&, const DeferredShooting&) = default;
};

void to_json(nlohmann::json& j, const QueuedRule& v);
void from_json(const nlohmann::json& j, QueuedRule& v);
void to_json(nlohmann::json& j, const RuleResolution& v);
void from_json(const nlohmann::json& j, RuleResolution& v);
void to_json(nlohmann::json& j, const DeferredShooting& v);
void from_json(const nlohmann::json& j, DeferredShooting& v);

}  // namespace wh40k::core
