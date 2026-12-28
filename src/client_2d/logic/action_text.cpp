#include "action_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/card_rules.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight_types.hpp"
#include "core/rules/flying.hpp"
#include "core/rules/super_heavy_walker.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/rules/move_types.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/rules/surging.hpp"
#include "core/state/deployment.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"
#include "card_text.hpp"
#include "datasheet_view.hpp"
#include "core/rules/secondaries.hpp"
#include "move_plan.hpp"
#include "order_choice.hpp"
#include "stratagem_picks.hpp"
#include "unit_style.hpp"
#include "warhead_view.hpp"

namespace wh40k::client {

namespace {

// D-185: "1 wound", "3 wounds": a count and its noun, singular or plural.
template <typename N>
std::string counted(N n, std::string_view noun) {
    return std::to_string(n) + " " + std::string(noun) + (n == 1 ? "" : "s");
}

// D-181 (item 17): an attack batch's button by its weapon, target and abilities: "Resolve Monstrous scything talons at
// Intercessor Squad (Extra Attacks)"; "Resolve attack batch N" when the batch can't be read.
std::string batch_label(const core::GameState& state, std::size_t index) {
    const std::string fallback = "Resolve attack batch " + std::to_string(index);
    if (!state.flow.attack || index >= state.flow.attack->batches.size()) return fallback;
    const core::AttackFlow& f = *state.flow.attack;
    const core::AttackBatch& batch = f.batches[index];
    if (batch.selections.empty() || batch.selections.front() >= f.selections.size()) return fallback;
    const core::WeaponSelection& sel = f.selections[batch.selections.front()];
    const core::Model* m = core::find_model(state, sel.attacker);
    if (m == nullptr || sel.weapon_index >= m->weapons.size()) return fallback;
    const core::Weapon& w = m->weapons[sel.weapon_index];
    const std::string weapon = sel.profile_index < w.profiles.size() ? w.profiles[sel.profile_index].name : w.name;
    std::string text = "Resolve " + weapon + " at " + unit_display_name(state, batch.target);
    std::string abilities;
    for (const core::WeaponAbility& a : batch.profile.attack_time_abilities) {
        std::string label = weapon_ability_label(a);
        if (label.size() > 2 && label.front() == '[' && label.back() == ']') label = label.substr(1, label.size() - 2);
        bool start = true;  // "EXTRA ATTACKS" -> "Extra Attacks"
        for (char& ch : label) {
            if (ch >= 'A' && ch <= 'Z' && !start) ch = static_cast<char>(ch - 'A' + 'a');
            start = ch == ' ';
        }
        abilities += (abilities.empty() ? "" : ", ") + label;
    }
    if (!abilities.empty()) text += " (" + abilities + ")";
    return text;
}

std::string unit_name(const core::GameState& state, core::UnitId id) {
    // D-065: "Termagants 2 (5)" when a side has several units; "Termagants (5)" otherwise, as before. D-081: a unit not
    // yet set up is named the same way.
    const core::Unit* u = state.find_unit(id);
    if (u == nullptr) u = core::find_undeployed(state, id);
    if (u == nullptr) u = core::find_in_reserves(state, id);  // M110 (D-112)
    if (u == nullptr) u = core::find_unit_anywhere(state, id);  // M111 (D-113): embarked within a TRANSPORT
    // D-185: the board's name alone ("Termagants 2"), without the unit id the board never shows; a name another unit of
    // the other side also has (a mirror match) says its side (unit_player_name).
    if (u == nullptr) return "Unit " + std::to_string(id.v);
    return unit_player_name(state, id);
}

std::string units(const core::GameState& state, const std::vector<core::UnitId>& ids) {
    std::string out;
    for (const core::UnitId id : ids) out += (out.empty() ? "" : " + ") + unit_name(state, id);
    return out;
}

// M149 (D-151): "ENDLESS SWARM: ", the name of the rule whose step is resolving (empty when none).
std::string running_rule(const core::GameState& state) {
    if (!state.flow.rule_running || !state.army_rules) return "";
    return core::record_name(state, state.flow.rule_running->rule.record) + ": ";
}

// (21.3", 28.0"): a position in inches, one decimal.
std::string at_inches(const core::Position& p) {
    const auto one = [](float mm) {
        const long tenths = std::lround(core::mm_to_inches(mm) * 10.0f);
        return std::to_string(tenths / 10) + "." + std::to_string(std::labs(tenths % 10));
    };
    return "(" + one(p.x) + "\", " + one(p.y) + "\")";
}

}  // namespace

std::string window_decline_label(const core::WindowInfo& info) {
    if (info.rule_options.empty()) return "No stratagem";
    return info.options.empty() ? "Decline" : "Use none";
}

std::string roll_label(core::RollKind roll) {
    switch (roll) {
        case core::RollKind::Advance: return "Advance roll";
        case core::RollKind::Charge: return "Charge roll";
        case core::RollKind::BattleShock: return "Battle-shock roll";
        case core::RollKind::Hazard: return "Hazard rolls";
        case core::RollKind::RandomAttacks: return "Attack dice";
        case core::RollKind::Hit: return "Hit rolls";
        case core::RollKind::Wound: return "Wound rolls";
        case core::RollKind::Save: return "Save rolls";
        case core::RollKind::Damage: return "Damage roll";  // D-096: one attack's D
        case core::RollKind::Explosives: return "Explosives dice";           // D-099 (15.05)
        case core::RollKind::CrushingImpact: return "Crushing Impact dice";  // D-099 (15.06)
        case core::RollKind::SustainedHits: return "Sustained hits";        // D-104 (24.36)
        case core::RollKind::MeleeAttacks: return "Attack dice";            // D-104 (04.02)
        case core::RollKind::FeelNoPain: return "Feel No Pain rolls";       // D-106 (24.12)
        case core::RollKind::DeadlyDemise: return "Deadly Demise roll";     // D-106 (24.08)
        case core::RollKind::DeadlyDemiseWounds: return "Deadly demise mortal wounds";  // D-106 (24.08)
        case core::RollKind::Surge: return "Surge move distance";  // D-115 (21.02)
        case core::RollKind::Mobile: return "Super-Heavy Walker roll";  // D-117 (24.35)
        case core::RollKind::RollOff: return "Roll-off";  // D-128 (app 01.05.05)
        case core::RollKind::SecondaryDraw: return "Draw a secondary mission";  // D-129
        case core::RollKind::Reroll: return "Re-rolls";  // D-149 (app 01.05.02)
        case core::RollKind::RuleTest: return "Rule's test";                  // D-150 (app 01.06.01, 01.07.02)
        case core::RollKind::RuleMortalWounds: return "Rule's mortal wounds";  // D-150 (06.02)
        case core::RollKind::RuleRoll: return "Rule's roll";                   // D-150
        case core::RollKind::FightOnDeath: return "Fight on death roll";       // D-153 (app 05.04.05)
        case core::RollKind::SetBackUp: return "Set back up roll";             // D-175
        case core::RollKind::FightMove: return "Pile-in or consolidation distance";  // D-198
    }
    return "Roll";
}

std::string step_heading(const core::GameState& before, core::Side side, const core::GameAction& action) {
    const std::string& army = before.side(side).name;
    return (army.empty() ? std::string(side == core::Side::A ? "Side A" : "Side B") : army) + ": " +
           action_label(before, action);
}

std::string move_type_words(core::MoveType type) {
    switch (type) {
        case core::MoveType::RemainStationary: return "Remain stationary";
        case core::MoveType::FallBack: return "Fall back";
        case core::MoveType::PileIn: return "Pile-in";
        default: return std::string(core::move_type_name(type));
    }
}

namespace {

template <class T>
concept NamesUnit = requires(const T& a) { a.unit; };
template <class T>
concept NamesAttacker = requires(const T& a) { a.attacker; } && !std::same_as<T, core::action::ChooseAttacker>;
template <class T>
concept NamesTarget = requires(const T& a) { a.target; };
template <class T>
concept NamesTargets = requires(const T& a) { a.targets; };
template <class T>
concept NamesTransport = requires(const T& a) { a.transport; };
template <class T>
concept NamesEnemy = requires(const T& a) { a.enemy; };

}  // namespace

std::vector<core::UnitId> action_units(const core::GameState& state, const core::GameAction& action) {
    std::vector<core::UnitId> out;
    const auto add = [&](const auto& id) {
        std::optional<core::UnitId> unit;
        if constexpr (std::convertible_to<decltype(id), std::optional<core::UnitId>>) unit = id;
        if (!unit || state.find_unit(*unit) == nullptr) return;
        if (std::find(out.begin(), out.end(), *unit) == out.end()) out.push_back(*unit);
    };
    std::visit(
        [&](const auto& a) {
            using T = std::decay_t<decltype(a)>;
            if constexpr (NamesUnit<T>) add(a.unit);
            if constexpr (NamesAttacker<T>) add(a.attacker);
            // D-189 (M174b): a surge move to an objective instead of a surge target only holds the closest enemy's place.
            bool aimed = true;
            if constexpr (std::same_as<T, core::action::StartSurgeMove>) aimed = !a.instead;
            if constexpr (NamesTarget<T>) {
                if (aimed) add(a.target);
            }
            if constexpr (std::same_as<T, core::action::SelectAttackBatch>) {
                if (state.flow.attack && a.batch < state.flow.attack->batches.size()) {
                    add(state.flow.attack->batches[a.batch].target);
                }
            }
            if constexpr (NamesTargets<T>) {
                for (const auto& t : a.targets) add(t);
            }
            if constexpr (NamesTransport<T>) add(a.transport);
            if constexpr (NamesEnemy<T>) add(a.enemy);
            if constexpr (std::same_as<T, core::action::SelectRuleTargets>) {
                for (const core::UnitId u : a.units) add(u);
            }
            if constexpr (std::same_as<T, core::action::UseStratagem>) {
                for (const core::UnitId u : a.also) add(u);
            }
            if constexpr (std::same_as<T, core::action::DeclareCharge>) add(a.harpooned);
            if constexpr (std::same_as<T, core::action::RetargetAttacks>) {
                for (const core::AttackRetarget& r : a.retargets) add(r.target);
            }
            if constexpr (std::same_as<T, core::action::StartAction>) {
                if (a.subject && a.subject->kind == core::SubjectKind::Unit) add(core::UnitId{a.subject->index});
            }
            if constexpr (std::same_as<T, core::action::HealWound>) {
                if (const core::Unit* u = core::find_unit_of_model(state, a.model)) add(u->id);
            }
        },
        action);
    return out;
}

std::string action_label(const core::GameState& state, const core::GameAction& action) {
    namespace a = core::action;
    return std::visit(
        [&](const auto& x) -> std::string {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, a::StartMove>) {
                // M110 (D-112): app 09.02.01: a unit in strategic reserves that remains stationary stays there.
                if (core::find_in_reserves(state, x.unit) != nullptr) {
                    return "Stay in strategic reserves: " + unit_name(state, x.unit);
                }
                // M111 (D-113): an embarked unit that remains stationary stays embarked.
                if (const core::EmbarkedUnit* e = core::find_embarked(state, x.unit)) {
                    return "Stay embarked: " + unit_name(state, x.unit) + " (in " + unit_name(state, e->transport) + ")";
                }
                if (state.flow.disembarked_move == x.unit) {  // 18.04 Tactical Disembark's move
                    return move_type_words(x.move_type) + " move after disembarking: " +
                           unit_name(state, x.unit);
                }
                std::string s = move_type_words(x.move_type) + ": " + unit_name(state, x.unit);
                if (x.fall_back_mode) s += " (" + std::string(core::fall_back_mode_name(*x.fall_back_mode)) + ")";
                // M168b (D-175): the Fortification rule spares the tests but for the models that move over enemy models.
                if (!x.crossing.empty()) {
                    s += ", " + std::to_string(x.crossing.size()) +
                         (x.crossing.size() == 1 ? " model moving" : " models moving") +
                         " over enemy models (each takes its test)";
                }
                // D-045 / D-005: an Advance roll made earlier this phase is kept, not rolled again.
                const core::Unit* u = state.find_unit(x.unit);
                if (x.move_type == core::MoveType::Advance && u != nullptr && u->phase_flags.advance_roll) {
                    s += " (advance roll kept: +" + std::to_string(*u->phase_flags.advance_roll) + "\")";
                }
                return s;
            } else if constexpr (std::is_same_v<T, a::ProposeModelMove>) {
                // D-074 part 3: "Move model 54 (turns 45° then moves 3.00\")" when the proposal turns it.
                std::string s = "Move model " + std::to_string(x.model.v);
                if (x.facings.empty() || !state.flow.move) return s;
                std::vector<core::Position> points;
                if (const std::optional<core::Position> start = core::move_start_position(state, x.model)) {
                    points.push_back(*start);
                }
                std::vector<float> facings;
                if (const std::optional<float> f = core::move_start_facing_deg(state, x.model)) facings.push_back(*f);
                points.insert(points.end(), x.path.begin(), x.path.end());
                facings.insert(facings.end(), x.facings.begin(), x.facings.end());
                if (facings_turn_deg(facings) < 0.05f) return s;
                return s + " (" + describe_path(points, facings, true) + ")";
            } else if constexpr (std::is_same_v<T, a::CommitUnitMove>) {
                return "Commit move";
            } else if constexpr (std::is_same_v<T, a::ResetUnitMove>) {
                return "Reset move";
            } else if constexpr (std::is_same_v<T, a::Shoot>) {
                std::string s = std::string(core::shooting_type_name(x.type)) + " shooting: " + unit_name(state, x.unit);
                if (!x.firing_deck.empty()) {  // M111 (D-113): 24.14
                    s += " (Firing Deck: " + std::to_string(x.firing_deck.size()) + " weapon" +
                         (x.firing_deck.size() == 1 ? "" : "s") + ")";
                }
                if (const core::Unit* u = state.find_unit(x.unit); x.shots.empty() && u != nullptr &&
                                                                   core::places_target_marker(state, *u)) {
                    s += " with no weapons (its target marker only)";  // M210 (D-240, LA4)
                }
                return s;
            } else if constexpr (std::is_same_v<T, a::EndShootStep>) {
                return "End Shooting phase";
            } else if constexpr (std::is_same_v<T, a::DeclareCharge>) {
                // M166 (D-172): using [HARPOONED] on a unit it hit.
                if (x.harpooned) {
                    return "Declare charge: " + unit_name(state, x.unit) + " ([HARPOONED] " + unit_name(state, *x.harpooned) +
                           ": +2 to its charge roll, must end engaged with it)";
                }
                return "Declare charge: " + unit_name(state, x.unit);
            } else if constexpr (std::is_same_v<T, a::StartChargeMove>) {
                return "Charge " + units(state, x.targets);
            } else if constexpr (std::is_same_v<T, a::SkipChargeMove>) {
                return "Make no charge move";
            } else if constexpr (std::is_same_v<T, a::EndChargeStep>) {
                return "End Charge phase";
            } else if constexpr (std::is_same_v<T, a::StartPileIn>) {
                return "Pile in: " + unit_name(state, x.unit) + " towards " + units(state, x.targets);
            } else if constexpr (std::is_same_v<T, a::SkipPileIn>) {
                return "No overrun pile-in";
            } else if constexpr (std::is_same_v<T, a::EndPileIns>) {
                return "End pile-in moves";
            } else if constexpr (std::is_same_v<T, a::SelectToFight>) {
                return "Fight (" + std::string(core::fight_type_name(x.type)) + "): " + unit_name(state, x.unit);
            } else if constexpr (std::is_same_v<T, a::PassFight>) {
                return "Pass";
            } else if constexpr (std::is_same_v<T, a::Fight>) {
                return "Fight with " + unit_name(state, x.unit);
            } else if constexpr (std::is_same_v<T, a::StartConsolidation>) {
                // M150 (D-152): "Normal move instead: Termagants (7), up to 6\"" (Overrun).
                if (x.normal_move) return "Normal move instead of consolidating: " + unit_name(state, x.unit);
                if (x.objective) {  // M90 (D-091): Objective Consolidation
                    const bool known = state.mission && *x.objective < state.mission->objectives.size();
                    return "Consolidate: " + unit_name(state, x.unit) + " onto " +
                           (known ? state.mission->objectives[*x.objective].name
                                  : "objective " + std::to_string(*x.objective));
                }
                return "Consolidate: " + unit_name(state, x.unit) + " towards " + units(state, x.targets);
            } else if constexpr (std::is_same_v<T, a::EndConsolidations>) {
                return "End consolidation moves";
            } else if constexpr (std::is_same_v<T, a::RemoveModelForCoherency>) {
                return "Remove model " + std::to_string(x.model.v);
            } else if constexpr (std::is_same_v<T, a::SelectAttackBatch>) {
                return batch_label(state, x.batch);  // D-181 (item 17)
            } else if constexpr (std::is_same_v<T, a::DeclareAllocationOrder>) {
                std::string order;
                for (const auto i : x.order) order += (order.empty() ? "" : ", ") + std::to_string(i);
                return "Allocation order: groups " + order;
            } else if constexpr (std::is_same_v<T, a::OrderCasualties>) {
                return "Order casualties: " + unit_name(state, x.target);
            } else if constexpr (std::is_same_v<T, a::RerollWoundRolls>) {
                // 24.38 (D-072): "Re-roll all failed" when the dice are exactly the failed ones of the pending batch.
                if (x.indices.empty()) return "Keep the wound rolls";
                if (state.flow.attack && state.flow.attack->wound_rerolls) {
                    std::vector<std::size_t> chosen = x.indices;
                    std::sort(chosen.begin(), chosen.end());
                    if (chosen == core::failed_wound_rolls(state.flow.attack->wound_rerolls->rolls)) {
                        return "Re-roll all failed (" + std::to_string(chosen.size()) + ")";
                    }
                }
                return "Re-roll " + std::to_string(x.indices.size()) + " wound roll" + (x.indices.size() == 1 ? "" : "s");
            } else if constexpr (std::is_same_v<T, a::DeployUnit>) {
                // D-081: a filled DeployUnit among the buttons is the engine's proposal (Auto-place's spot).
                if (const auto* d = state.pending ? std::get_if<core::decision::SetUpByRule>(&state.pending->kind)
                                                  : nullptr) {
                    // M168b (D-175): "SEED SPORE MINES: set up Spore Mines (9) (auto-place)".
                    return core::record_name(state, d->record) + ": set up " + unit_name(state, x.unit) +
                           (x.models.empty() ? " (by hand)" : " (auto-place)");
                }
                if (core::find_embarked(state, x.unit) != nullptr) {
                    // M111 (D-113): a disembark move's set-up (18.04) or an emergency disembark's (18.05).
                    const core::DisembarkInProgress* d = core::current_disembark(state);
                    const bool emergency = d != nullptr && d->mode == core::DisembarkMode::Emergency;
                    return std::string(emergency ? "Emergency disembark: " : "Disembark: ") + unit_name(state, x.unit) +
                           (x.models.empty() ? " (by hand)" : " (auto-place)");
                }
                if (core::find_in_reserves(state, x.unit) != nullptr) {
                    // M110 (D-112): 24.31's set-up from reserves before the battle, otherwise an ingress move (20.04).
                    const std::string what = state.flow.stage == core::Stage::PreBattle ? "Set up from strategic reserves: "
                                                                                       : "Ingress move: ";
                    return what + unit_name(state, x.unit) + (x.models.empty() ? " (by hand)" : " (auto-place)");
                }
                if (x.models.empty()) return "Set up " + unit_name(state, x.unit) + " by hand";
                return "Set up " + unit_name(state, x.unit) + " (auto-place)";
            } else if constexpr (std::is_same_v<T, a::CannotSetUp>) {
                if (const auto* d = state.pending ? std::get_if<core::decision::SetUpByRule>(&state.pending->kind)
                                                  : nullptr) {
                    return core::record_name(state, d->record) + ": " + unit_name(state, x.unit) +
                           " can't be set up (no legal place)";  // M168b (D-175)
                }
                if (core::find_embarked(state, x.unit) != nullptr) {  // M111 (D-113): 18.05
                    return "No model can be set up: " + unit_name(state, x.unit) + " is destroyed";
                }
                return "Can't be set up: " + unit_name(state, x.unit) + " (counts as destroyed)";
            } else if constexpr (std::is_same_v<T, a::RetargetAttacks>) {
                // 04.03.03 (D-093): "Retarget 3 weapons at Termagants", or "Let them be lost".
                if (x.retargets.empty()) return "Select no new targets (the attacks are lost)";
                std::vector<core::UnitId> targets;
                for (const auto& r : x.retargets) {
                    if (std::find(targets.begin(), targets.end(), r.target) == targets.end()) targets.push_back(r.target);
                }
                const std::string n = std::to_string(x.retargets.size()) + " weapon" + (x.retargets.size() == 1 ? "" : "s");
                return "Retarget " + n + " at " + units(state, targets);
            } else if constexpr (std::is_same_v<T, a::RollDice>) {
                // M147 (D-149): "Roll: re-roll the Wound rolls of 1 (Veterans of the Long War)".
                if (x.roll == core::RollKind::Reroll) {
                    std::string s = "Roll: re-roll ";
                    if (const auto& w = state.flow.window; w && w->roll) s += "the " + roll_label(*w->roll) + " of 1 ";
                    else s += "the 1s ";
                    s += "for " + unit_name(state, x.unit);
                    if (const auto info = core::roll_dice_info(state); info && !info->reroll_rules.empty()) {
                        s += " (";
                        for (std::size_t i = 0; i < info->reroll_rules.size(); ++i) {
                            s += (i == 0 ? "" : ", ") + info->reroll_rules[i];
                        }
                        s += ")";
                    }
                    return s;
                }
                return "Roll: " + roll_label(x.roll) + " for " + unit_name(state, x.unit);  // D-095
            } else if constexpr (std::is_same_v<T, a::UseStratagem>) {
                // D-096: "Command Re-roll (1 CP): die 3 (a 1)", "Insane Bravery (1 CP): Termagants pass".
                // M149 (D-151): the cost after a 15.01.01 change, with the rule's name: "Explosives (0 CP, Lord of
                // Chaos): ..."; a faction stratagem by its name and its targets: "ENDLESS SWARM (1 CP): Termagants (5)
                // + Termagants 2 (6)".
                std::vector<core::UnitId> targets{x.unit};
                targets.insert(targets.end(), x.also.begin(), x.also.end());
                // M167 (D-173): the stated cost multiplied first (Striding Colossus), by the target's player.
                const int stated = core::stratagem_base_cost(state, x.stratagem, x.mode);
                const core::Unit* target = core::find_unit_anywhere(state, x.unit);
                // The side using it, whose answer is pending: its target can be an enemy unit.
                const int cost = target == nullptr
                                     ? core::discounted_cost(state, stated, x.discount)
                                     : core::stratagem_use_total(state, state.pending ? state.pending->side : target->side,
                                                                 x.stratagem, x.mode, targets, x.discount);
                const std::string changed = x.discount ? ", " + core::record_name(state, x.discount->record) : "";
                const std::string head =
                    core::stratagem_label(state, x.stratagem) + " (" + std::to_string(cost) + " CP" + changed + ")";
                if (!core::is_core_stratagem(x.stratagem)) {
                    // M168 (D-174, Codex on PR 125): a TARGET model: "EYE OF THE GODS (1 CP): Legionaries (3), its
                    // Chaos Lord (model 12)".
                    std::string model;
                    if (x.model && target != nullptr) {
                        for (const core::Model& m : target->models) {
                            if (m.id == *x.model) model = ", its " + m.type_name + " (model " + std::to_string(m.id.v) + ")";
                        }
                    }
                    return head + ": " + units(state, targets) + model;
                }
                // D-097 (M96): "Fire Overwatch (1 CP): Termagants snap shoot", "Heroic Intervention, Into the Fray (2 CP):
                // Termagants charge", "Counteroffensive (2 CP): Termagants fight next".
                switch (x.stratagem) {
                    case core::Stratagem::FireOverwatch:
                        return head + ": " + unit_name(state, x.unit) + " snap shoot";
                    case core::Stratagem::HeroicIntervention:
                        return std::string(core::stratagem_name(x.stratagem)) +
                               (x.mode ? ", " + std::string(core::stratagem_mode_name(*x.mode)) : std::string()) + " (" +
                               std::to_string(cost) + " CP" + changed + "): " + unit_name(state, x.unit) + " charge";
                    case core::Stratagem::Counteroffensive:
                        return head + ": " + unit_name(state, x.unit) + " fight next";
                    case core::Stratagem::RapidIngress:  // M110 (D-112): "Rapid Ingress (1 CP): Termagants 2 (5) arrive"
                        return head + ": " + unit_name(state, x.unit) + " arrive";
                    case core::Stratagem::EpicChallenge:  // M112 (D-114): "Epic Challenge (1 CP): Chaos Lord (3), model 3"
                        return head + ": " + unit_name(state, x.unit) +
                               (x.model ? ", model " + std::to_string(x.model->v) : std::string()) +
                               " gains [PRECISION] in melee";
                    case core::Stratagem::Smokescreen:  // M112 (D-114): "Smokescreen (1 CP): Rhino (4)"
                        return head + ": " + unit_name(state, x.unit) + " lays smoke";
                    case core::Stratagem::Explosives:      // D-099 (M97): "Explosives (1 CP): Intercessor Squad (1)"
                    case core::Stratagem::CrushingImpact:  // "Crushing Impact (1 CP): Hive Tyrant (4)"
                        return head + ": " + unit_name(state, x.unit);
                    default:
                        break;
                }
                if (x.stratagem == core::Stratagem::InsaneBravery) {
                    return head + ": " + unit_name(state, x.unit) + " passes its battle-shock roll";
                }
                if (!x.die) return head + ": re-roll the whole roll";
                const auto& w = state.flow.window;
                const bool known = w && *x.die < w->faces.size();
                return head + ": re-roll die " + std::to_string(*x.die + 1) +
                       (known ? " (a " + std::to_string(w->faces[*x.die]) + ")" : "");
            } else if constexpr (std::is_same_v<T, a::DeclineStratagems>) {
                // D-096: no stratagem; before a battle-shock roll, the roll is then made as usual.
                const auto& w = state.flow.window;
                if (w && w->timing == core::WindowTiming::BeforeRoll) return "Roll normally";
                if (w && !w->roll) {  // D-097: a window that follows no roll
                    const std::optional<core::WindowInfo> info = core::window_info(state);
                    return info ? window_decline_label(*info) : std::string("No stratagem");
                }
                return "Keep the roll";
            } else if constexpr (std::is_same_v<T, a::SelectModelAndEnemy>) {
                // D-099 (M97): "Model 3 at Termagants (2)"; Crushing Impact's model with its T, its dice.
                std::string s = "Model " + std::to_string(x.model.v);
                const auto& e = state.flow.effect;
                if (e && e->stratagem == core::Stratagem::CrushingImpact) {
                    if (const core::Unit* u = state.find_unit(e->unit)) {
                        for (const core::Model& m : u->models) {
                            if (m.id == x.model) s += " (T" + std::to_string(m.characteristics.toughness) + ")";
                        }
                    }
                }
                return s + " at " + unit_name(state, x.enemy);
            } else if constexpr (std::is_same_v<T, a::SelectPrecisionGroup>) {
                // 24.28 (M101, D-103): "Precision: model 12 (3 wounds left)" / "No Precision target".
                if (!x.character) return "No Precision target";
                std::string s = "Precision: model " + std::to_string(x.character->v);
                if (const core::Model* m = core::find_model(state, *x.character)) {
                    s += " (" + std::to_string(m->wounds_remaining) + (m->wounds_remaining == 1 ? " wound" : " wounds") +
                         " left)";
                }
                return s;
            } else if constexpr (std::is_same_v<T, a::ChooseAutomaticWounds>) {
                // 24.23 (M102, D-104): "Lethal hits: 2 wound automatically" / "Lethal hits: roll to wound for all".
                if (x.automatic == 0) return "Lethal hits: roll to wound for all";
                return "Lethal hits: " + std::to_string(x.automatic) + " wound" + (x.automatic == 1 ? "s" : "") +
                       " automatically";
            } else if constexpr (std::is_same_v<T, a::SelectRandomAttackWeapons>) {
                // 04.01 (M102, D-104): "Roll attacks: Hideous mutations (D6+2) x3".
                std::vector<std::pair<std::string, int>> names;
                for (const core::MeleeWeaponChoice& c : x.weapons) {
                    const core::Model* m = core::find_model(state, c.model);
                    if (m == nullptr || c.weapon_index >= m->weapons.size() ||
                        c.profile_index >= m->weapons[c.weapon_index].profiles.size()) {
                        continue;
                    }
                    const core::WeaponProfile& p = m->weapons[c.weapon_index].profiles[c.profile_index];
                    const std::string name = p.name + " (" + core::to_string(p.attacks) + ")";
                    auto it = std::find_if(names.begin(), names.end(), [&](const auto& n) { return n.first == name; });
                    if (it == names.end()) {
                        names.emplace_back(name, 1);
                    } else {
                        ++it->second;
                    }
                }
                std::string s = "Roll attacks:";
                for (std::size_t i = 0; i < names.size(); ++i) {
                    s += (i == 0 ? " " : ", ") + names[i].first;
                    if (names[i].second > 1) s += " x" + std::to_string(names[i].second);
                }
                return s;
            } else if constexpr (std::is_same_v<T, a::SelectDeadlyDemise>) {
                // 24.02 for 24.08 (M104, D-106): "Deadly Demise D6 applies".
                const std::vector<core::DiceExpr> choices = core::deadly_demise_choices(state);
                if (x.instance < choices.size()) return "Deadly Demise " + core::to_string(choices[x.instance]) + " applies";
                return "Deadly Demise instance " + std::to_string(x.instance + 1);
            } else if constexpr (std::is_same_v<T, a::StartScoutMove>) {
                // 24.32 (M106, D-108): "Scout move: Genestealers (7) (up to 8")".
                std::string s = "Scout move: " + unit_name(state, x.unit);
                if (const core::Unit* u = state.find_unit(x.unit)) {
                    // M111 (D-113): a DEDICATED TRANSPORT's distance is its embarked units' (24.31).
                    if (const std::optional<float> mm = core::scout_move_distance_mm(state, *u)) {
                        s += " (up to " + core::format_inches(*mm) + ")";
                    }
                }
                return s;
            } else if constexpr (std::is_same_v<T, a::SkipScoutMove>) {
                return "No scout move: " + unit_name(state, x.unit);  // 24.31 (M106, D-108)
            } else if constexpr (std::is_same_v<T, a::StartAction>) {
                // 16.01 (M108, D-110): "Start action Test Beacon: Intercessor Squad (1)".
                const std::string name = x.action < state.actions.size() ? state.actions[x.action].name
                                                                           : "action " + std::to_string(x.action + 1);
                // M120 (D-122): "... at objective 1 (Centre)" for an action with a subject.
                return "Start action " + name + ": " + unit_name(state, x.unit) +
                       (x.subject ? " at " + core::subject_label(state, *x.subject) : std::string());
            } else if constexpr (std::is_same_v<T, a::Embark>) {
                return "Embark within " + unit_name(state, x.transport) + ": " + unit_name(state, x.unit);  // 18.02
            } else if constexpr (std::is_same_v<T, a::DeclineEmbark>) {
                return "Don't embark: " + unit_name(state, x.unit);
            } else if constexpr (std::is_same_v<T, a::StartDisembark>) {
                // 18.04 (M111, D-113): "Disembark (Rapid): Intercessor Squad 2 (2)".
                return "Disembark (" + std::string(core::disembark_mode_name(x.mode)) + "): " + unit_name(state, x.unit);
            } else if constexpr (std::is_same_v<T, a::CancelDisembark>) {
                return "Cancel the disembark: " + unit_name(state, x.unit) + " stays embarked";  // 03.02.01
            } else if constexpr (std::is_same_v<T, a::TakeToTheSkies>) {
                // 21.03 / 24.17 (M113, D-115): "Take to the skies: Stand-in Jump Squad (3) (2" less; through models and
                // terrain)", or "Stay on the ground: ...".
                if (!x.take) return "Stay on the ground: " + unit_name(state, x.unit);
                const core::Unit* u = state.find_unit(x.unit);
                const bool hover = u != nullptr && core::has_hover(*u);
                return "Take to the skies: " + unit_name(state, x.unit) +
                       (hover ? " (Hover: no distance lost; through models and terrain)"
                              : " (2\" less; through models and terrain)");
            } else if constexpr (std::is_same_v<T, a::StartSurgeMove>) {
                // 21.02 (M113, D-115): "Surge move at Termagants (2): Legionaries (1) (up to D6")".
                // M174b (D-189): or toward the closest objective instead of a surge target.
                std::string s = x.instead ? "Surge move to objective " + std::to_string(x.objective.value_or(0) + 1) +
                                                " instead of a surge target: " + unit_name(state, x.unit)
                                          : "Surge move at " + unit_name(state, x.target) + ": " + unit_name(state, x.unit);
                // M160 (D-166): a record's surge too.
                if (!state.flow.surges.empty() && (state.flow.surges.front().record ||
                                                   state.flow.surges.front().rule < state.surge_rules.size())) {
                    const core::SurgeOffer& offer = state.flow.surges.front();
                    s += offer.distance_in ? " (up to " + std::to_string(*offer.distance_in) + "\", rolled)"
                                           : " (up to " + core::to_string(core::surge_offer_distance(state, offer)) + "\")";
                }
                // M168b (D-175): Synaptic Goading's "closer to the closest objective marker" instead.
                if (x.objective && !x.instead) s += ", ending closer to objective " + std::to_string(*x.objective + 1);
                return s;
            } else if constexpr (std::is_same_v<T, a::DeclineSurgeMove>) {
                return "No surge move: " + unit_name(state, x.unit);  // 21.01 "can"
            } else if constexpr (std::is_same_v<T, a::GainMobile>) {
                // 24.35 (M115, D-117): "Gain MOBILE: Stand-in Walker (1) (through dense terrain; a D6 after, on a 1
                // battle-shocked)", or "Don't gain MOBILE: ...".
                if (!x.gain) return "Don't gain MOBILE: " + unit_name(state, x.unit);
                return "Gain MOBILE: " + unit_name(state, x.unit) +
                       " (through dense terrain; a D6 after the move, on a 1 battle-shocked)";
            } else if constexpr (std::is_same_v<T, a::RemoveOperationMarker>) {
                // 16.01 (M120, D-122): "Remove Side B's operation marker at objective 1 (Centre): Legionaries (1)".
                const core::MissionState* ms = state.mission && state.mission->state ? &*state.mission->state : nullptr;
                if (ms == nullptr || x.marker >= ms->markers.size()) {
                    return "Remove operation marker " + std::to_string(x.marker + 1) + ": " + unit_name(state, x.unit);
                }
                const core::OperationMarker& m = ms->markers[x.marker];
                return std::string("Remove Side ") + (m.owner == core::Side::A ? "A" : "B") + "'s operation marker at " +
                       core::subject_label(state, m.place) + ": " + unit_name(state, x.unit);
            } else if constexpr (std::is_same_v<T, a::ChooseSecondaryMissions>) {
                // M127 (D-129): "Use Tactical secondary missions" or "Use Fixed secondary missions: X and Y".
                if (x.mode == core::SecondaryMode::Tactical) return std::string("Use Tactical secondary missions");
                std::string s = "Use Fixed secondary missions:";
                for (std::size_t i = 0; i < x.fixed.size(); ++i) s += (i == 0 ? " " : " and ") + x.fixed[i];
                return s;
            } else if constexpr (std::is_same_v<T, a::ResolveSecondary>) {
                // M127 (D-129): the answer, by the decision's step.
                switch (x.step) {
                    case core::SecondaryStep::WhenDrawn:
                        return x.card ? "Redraw " + *x.card + " (WHEN DRAWN)" : std::string("Keep the card drawn");
                    case core::SecondaryStep::Swap:
                        return x.card ? "Spend 1 CP: discard " + *x.card + " and draw a new card" : std::string("No swap");
                    case core::SecondaryStep::Achieve:
                        return x.card ? "Achieve " + *x.card + ": gain its VP and discard it"
                                      : std::string("Keep the card, without its VP");
                    case core::SecondaryStep::Discard:
                        return x.card ? "Discard " + *x.card : std::string("Discard no more cards");
                    case core::SecondaryStep::Draw:
                        break;
                }
                return std::string("Draw a secondary mission");
            } else if constexpr (std::is_same_v<T, a::ChooseAttacker>) {
                // M126 (D-128), D-281: "Attacker: Space Marines (Side A); Defender: Tyranids (Side B)", the armies by
                // name ("Side A is the Attacker" before).
                const core::Side def = x.attacker == core::Side::A ? core::Side::B : core::Side::A;
                const auto army = [&](core::Side s) {
                    const char* side = s == core::Side::A ? "Side A" : "Side B";
                    const std::string& name = state.side(s).name;
                    return name.empty() ? std::string(side) : name + " (" + side + ")";
                };
                return "Attacker: " + army(x.attacker) + "; Defender: " + army(def);
            } else if constexpr (std::is_same_v<T, a::SelectCardItems>) {
                // M122 (D-124): "Punishment: select Termagants (3), Hive Tyrant (7)", or "Consecrate: select nothing
                // (Legionaries (1))".
                const bool known = state.mission && x.card < state.mission->cards.size();
                std::string s = (known ? state.mission->cards[x.card].name : "Card " + std::to_string(x.card)) + ": select ";
                const auto sel = core::card_selection(state, core::SelectionDue{x.card, x.rule, x.unit, x.objective});
                if (x.items.empty()) s += "nothing";
                for (std::size_t i = 0; i < x.items.size(); ++i) {
                    if (i > 0) s += ", ";
                    const core::ItemKind kind = sel ? sel->kind : core::ItemKind::Unit;
                    if (kind == core::ItemKind::Objective) {
                        s += core::subject_label(state, core::objective_subject(x.items[i]));
                    } else if (kind == core::ItemKind::TerrainArea) {
                        s += core::subject_label(state, core::area_subject(x.items[i]));
                    } else {
                        s += unit_name(state, core::UnitId{x.items[i]});
                    }
                }
                if (x.unit) s += " (" + unit_name(state, *x.unit) + ")";
                // M128 (D-130): a selection for each objective names its objective.
                if (x.objective) s += " (" + core::subject_label(state, core::objective_subject(*x.objective)) + ")";
                return s;
            } else if constexpr (std::is_same_v<T, a::UseRule>) {
                // M147 (D-149): "Mark of Legend: re-roll die 2 (a 1)", "Vanguard Predator: re-roll dice 1, 3",
                // "Stand-in: set die 1 (a 3) to 6".
                const bool known = state.army_rules && x.record < state.army_rules->records.size();
                std::string s = known ? core::record_name(state, x.record) : std::string("Rule");
                if (x.dice.empty()) {
                    // M148 (D-150): a triggered rule: "Use Dark Pacts (Legionaries (3))".
                    return "Use " + s + (x.unit ? " (" + unit_name(state, *x.unit) + ")" : std::string());
                }
                const auto& w = state.flow.window;
                bool set = false;
                int value = 0;
                if (known && x.effect < state.army_rules->records[x.record].effects.size() &&
                    x.block < state.army_rules->records[x.record].effects[x.effect].blocks.size()) {
                    const auto& b = state.army_rules->records[x.record].effects[x.effect].blocks[x.block];
                    if (const auto* sr = std::get_if<core::RecordSetRoll>(&b)) {
                        set = true;
                        value = sr->value;
                    }
                }
                s += set ? ": set die " : (x.dice.size() == 1 ? ": re-roll die " : ": re-roll dice ");
                for (std::size_t i = 0; i < x.dice.size(); ++i) {
                    s += (i == 0 ? "" : ", ") + std::to_string(x.dice[i] + 1);
                    if (x.dice.size() == 1 && w && x.dice[i] < w->faces.size()) {
                        s += " (a " + std::to_string(w->faces[x.dice[i]]) + ")";
                    }
                }
                if (set) s += " to " + std::to_string(value);
                return s;
            } else if constexpr (std::is_same_v<T, a::ChooseRuleOption>) {
                // M148 (D-150): "Dark Pacts: [LETHAL HITS]".
                if (const auto* d = state.pending ? std::get_if<core::decision::ChooseRuleOption>(&state.pending->kind)
                                                  : nullptr) {
                    // M182a (D-201): the option in the client's words (a set of options too, D-199 F5).
                    return core::record_name(state, d->record) + ": " +
                           rule_option_words(state, d->record, d->effect, x.option);
                }
                return "Option " + std::to_string(x.option + 1);
            } else if constexpr (std::is_same_v<T, a::SelectRuleTargets>) {
                // M148 (D-150): "Focus of Hatred: select Termagants (7)".
                const auto* d = state.pending ? std::get_if<core::decision::SelectRuleTargets>(&state.pending->kind)
                                              : nullptr;
                if (x.units.empty()) {  // M202 (D-232, OR3): an Order issued to no other unit
                    return (d != nullptr ? core::record_name(state, d->record) + ": " : std::string()) + "select no units";
                }
                return (d != nullptr ? core::record_name(state, d->record) + ": select " : std::string("Select ")) +
                       units(state, x.units);
            } else if constexpr (std::is_same_v<T, a::HealWound>) {
                // M149 (D-151): "INFERNAL VIGOUR: heal 1 wound of model 4" (app 02.02.04).
                return running_rule(state) + "heal 1 wound of model " + std::to_string(x.model.v);
            } else if constexpr (std::is_same_v<T, a::ReturnModel>) {
                // M149 (D-151): "ENDLESS SWARM: set up model 9 at (21.3", 28.0")" (app 01.02.03).
                return running_rule(state) + "set up model " + std::to_string(x.model.v) + " at " + at_inches(x.position);
            } else if constexpr (std::is_same_v<T, a::StopReturningModels>) {
                return running_rule(state) + "return no more models";  // M149 (D-151): "up to"
            } else if constexpr (std::is_same_v<T, a::Redeploy>) {
                // M150 (D-152): "ALIEN CUNNING: redeploy Termagants (7)" / "... into strategic reserves" / "redeploy no
                // more units" (app 03.02.03).
                if (!x.unit) return running_rule(state) + "redeploy no more units";
                return running_rule(state) + "redeploy " + unit_name(state, *x.unit) +
                       (x.reserves ? " into strategic reserves" : std::string());
            } else if constexpr (std::is_same_v<T, a::PlaceMarker>) {
                // M168b (D-175): "SURPRISE ASSAULT: place the marker at (21.3", 28.0")".
                const auto* d = state.pending ? std::get_if<core::decision::PlaceMarker>(&state.pending->kind) : nullptr;
                // M211b (D-244): the panel's headline names the Deathstrike and its rule already.
                if (placing_warhead(state)) return "Place the marker at " + at_inches(x.position);
                return (d != nullptr ? core::record_name(state, d->record) + ": " : running_rule(state)) +
                       "place the marker at " + at_inches(x.position);
            } else if constexpr (std::is_same_v<T, a::DeclineRuleShooting>) {
                // M168b (D-175): the rule's "can": "GUNS BLAZING: don't shoot with Chaos Rhino (4)".
                const auto* d = state.pending ? std::get_if<core::decision::RuleShoot>(&state.pending->kind) : nullptr;
                return (d != nullptr ? core::record_name(state, d->record) + ": " : running_rule(state)) +
                       "don't shoot with " + unit_name(state, x.unit);
            } else {
                static_assert(sizeof(T) == 0, "unhandled action");
            }
        },
        action);
}

std::optional<std::string> decision_hint(const core::GameState& state) {
    if (!state.pending) return std::nullopt;
    if (const auto* d = std::get_if<core::decision::TakeToTheSkies>(&state.pending->kind)) {
        // 21.03 / 24.17 / FAQ Q57 (M113, D-115).
        const core::Unit* u = state.find_unit(d->unit);
        const bool hover = u != nullptr && core::has_hover(*u);
        std::string s = "Taking to the skies (21.03): ";
        s += hover ? "with Hover (24.17) the move's maximum distance stays the same; "
                   : "the move's maximum distance is 2\" less; ";
        s += "each FLY model can move through every model (enemy MONSTERS and VEHICLES too) and every terrain feature, "
             "but still can't end its move on one. Declared now, before any ";
        s += d->move_type == core::MoveType::Charge ? std::string("charge roll (FAQ Q57, Q59: the charge targets are "
                                                                  "those within the reduced distance).")
                                                    : std::string("roll and before any model moves (FAQ Q57).");
        return s;
    }
    if (const auto* d = std::get_if<core::decision::GainMobile>(&state.pending->kind)) {
        // 24.35 (M115, D-117).
        (void)d;
        return std::string("Super-Heavy Walker (24.35): in this move the unit's models already move through every model "
                           "but TITANIC ones and every terrain feature 4\" or less in height. Gaining MOBILE until the "
                           "move ends also lets them through dense terrain features (13.06); when the move ends, roll a "
                           "D6: on a 1 the unit is battle-shocked.");
    }
    // M148 (D-150): a triggered rule's choice or selection: its answers are the buttons; how long it holds (app
    // 01.02.02).
    const auto lasts = [&state](std::uint32_t record, std::uint32_t effect) -> std::string {
        if (!state.army_rules || record >= state.army_rules->records.size() ||
            effect >= state.army_rules->records[record].effects.size()) {
            return "";
        }
        switch (state.army_rules->records[record].effects[effect].lifetime) {
            case core::RuleLifetime::Phase: return "until the end of the phase";
            case core::RuleLifetime::Turn: return "until the end of the turn";
            case core::RuleLifetime::BattleRound: return "until the end of the battle round";
            case core::RuleLifetime::UntilYourNextCommandPhase: return "until the start of your next Command phase";
            case core::RuleLifetime::Battle: return "for the rest of the battle";
            case core::RuleLifetime::Attacks: return "until the attacking unit has finished making its attacks";
            // M158 (D-164)
            case core::RuleLifetime::UntilYourNextTurn: return "until the start of your next turn";
            case core::RuleLifetime::UntilYourNextMovementPhase: return "until the start of your next Movement phase";
            case core::RuleLifetime::UntilYourNextShootingPhase: return "until the start of your next Shooting phase";
            case core::RuleLifetime::UntilEndOfYourNextFightPhase: return "until the end of your next Fight phase";
            case core::RuleLifetime::UntilEndOfOpponentsNextTurn: return "until the end of your opponent's next turn";
            case core::RuleLifetime::UntilHasShot: return "until this unit has shot";
            case core::RuleLifetime::UntilEndOfOpponentsNextMovementPhase:  // M174 (D-187, DU1)
                return "until the end of your opponent's next Movement phase";
            case core::RuleLifetime::FightMove: return "until it has made that move";  // M181 (D-198, F1)
        }
        return "";
    };
    if (const std::optional<OrderChoice> orders = order_choice(state)) return orders->rule + ": " + orders->help;  // M211b
    if (const auto* d = std::get_if<core::decision::ChooseRuleOption>(&state.pending->kind)) {
        std::string s = core::record_name(state, d->record);
        if (d->unit) s += " (" + unit_name(state, *d->unit) + ")";
        const std::string until = lasts(d->record, d->effect);
        // M151 (D-153): a restriction that excludes the option already selected (Predatory Imperative) leaves one fewer.
        const std::size_t offered = core::legal_actions(state, state.pending->side).size();
        const std::string excluded =
            offered < d->options ? "; its restriction excludes the one already selected (D-153)" : std::string();
        // M182a (D-201): a choice of up to N options (D-199 F5) says so.
        const int up_to = rule_choice_up_to(state, d->record, d->effect);
        const std::string how = up_to > 1 ? "choose up to " + std::to_string(up_to) + " of its " : "choose one of its ";
        return s + ": " + how + std::to_string(d->options) + " options" + excluded +
               (until.empty() ? std::string() : "; it holds " + until) + " (app 01.02.02).";
    }
    if (const auto* d = std::get_if<core::decision::SelectRuleTargets>(&state.pending->kind)) {
        std::string s = core::record_name(state, d->record) + ": select " + std::to_string(d->count) + " of the " +
                        std::to_string(d->candidates.size()) + " units listed";
        bool named = false;
        if (state.army_rules && d->record < state.army_rules->records.size() &&
            d->effect < state.army_rules->records[d->record].effects.size()) {
            for (const core::RecordStep& st : state.army_rules->records[d->record].effects[d->effect].steps) {
                const auto* sel = std::get_if<core::RecordSelect>(&st);
                if (sel != nullptr && !sel->as.empty()) named = true;
            }
        }
        if (d->or_none) s += " (or none)";  // M202 (D-232, OR3): the other units an Order is also issued to
        const std::string until = lasts(d->record, d->effect);
        return s + (named && !until.empty() ? "; the selection holds " + until + " (app 01.02.02)." : std::string("."));
    }
    // M149 (D-151): a heal's steps (app 02.02.04, 01.02.03), with the wounds or models still to come.
    const int left = state.flow.rule_running ? state.flow.rule_running->heal_left : 0;
    if (const auto* d = std::get_if<core::decision::HealWound>(&state.pending->kind)) {
        return running_rule(state) + "pick the model of " + unit_name(state, d->unit) + " that heals 1 wound (" +
               std::to_string(left) + " to heal). Each wound heals a model that has lost wounds; once none has, a " +
               "destroyed model (not a CHARACTER) can be revived with 1 wound (app 02.02.04).";
    }
    if (const auto* d = std::get_if<core::decision::ReturnModel>(&state.pending->kind)) {
        if (d->revive) {
            return running_rule(state) + "set up a revived model of " + unit_name(state, d->unit) +
                   " with 1 wound: wholly on the battlefield, in coherency with the unit's models that started the " +
                   "phase there, and engaged only with enemy units already engaged with it (app 02.02.04, 01.02.03).";
        }
        return running_rule(state) + "set up a destroyed model of " + unit_name(state, d->unit) + " (up to " +
               std::to_string(left) + " more, never beyond its Starting Strength) with its full wounds: wholly on the " +
               "battlefield, in coherency with the unit's models that started the phase there, and engaged only " +
               "with enemy units already engaged with it; or return no more (app 01.02.03).";
    }
    if (const auto* d = std::get_if<core::decision::Redeploy>(&state.pending->kind)) {
        // M150 (D-152): app 03.02.03, the Companion's step 9.
        return core::record_name(state, d->record) + ": redeploy up to " + counted(d->left, "more unit") +
               ", one at a time: each is removed from the battlefield and deployed again with every " +
               "normal rule (app 03.02.03)" +
               (d->reserves ? ", or set up in strategic reserves however many units are already there" : "") +
               "; or redeploy no more.";
    }
    if (const auto* d = std::get_if<core::decision::SetUpByRule>(&state.pending->kind)) {
        // M168b (D-175): a rule's place_unit step.
        return core::record_name(state, d->record) + ": set up " + unit_name(state, d->unit) +
               " where the rule says (the checks beside the board tell when it can stand there), or it can't be set "
               "up: a unit the rule added is then not added, and a unit from strategic reserves stays there.";
    }
    if (const auto* d = std::get_if<core::decision::PlaceMarker>(&state.pending->kind)) {
        // M211b (D-244): the Deathstrike's marker goes anywhere (D-240), and so does a token (D-187): the hint said "near the
        // unit" of them too, and nothing of what the missile does there.
        if (placing_warhead(state)) {
            return core::record_name(state, d->record) + ": click the battlefield where the missile of " +
                   unit_name(state, d->unit) + " will land. When it is fired, it hits every unit within 6\" of the marker, "
                   "your own too. It can't be fired this phase.";
        }
        const core::RecordPlaceMarker* step = placing_step(state);
        const bool anywhere = step != nullptr && step->anywhere;
        return core::record_name(state, d->record) + ": place a marker for " + unit_name(state, d->unit) +
               (anywhere ? std::string(" anywhere wholly on the battlefield") +
                               (step->outside_opponent_zone ? ", not in your opponent's deployment zone" : "")
                         : std::string(" wholly on the battlefield, near the unit and away from the enemy, as the rule says")) +
               ": click the board where it goes, or take the engine's spot.";
    }
    if (const auto* d = std::get_if<core::decision::RuleShoot>(&state.pending->kind)) {
        // M203 (D-233, ST3): a rule's shooting at any target names its own unit.
        const std::string at = d->target == d->unit ? "at any eligible target" : "every attack at " + unit_name(state, d->target);
        return core::record_name(state, d->record) + ": " + unit_name(state, d->unit) +
               " can shoot as if it were its Shooting phase, " + at + "; or not shoot.";
    }
    if (state.flow.stage == core::Stage::Redeploy &&
        std::holds_alternative<core::decision::DeployUnits>(state.pending->kind)) {
        return running_rule(state) + "deploy the unit again with every normal rule (app 03.02.03).";
    }
    if (const auto* d = std::get_if<core::decision::SurgeMove>(&state.pending->kind)) {
        // 21.01 / 21.02 (M113, D-115).
        std::string s;
        if (!state.flow.surges.empty() && state.flow.surges.front().record) {
            // M160 (D-166): a record's surge: its name and distance.
            const core::SurgeOffer& offer = state.flow.surges.front();
            s = core::surge_offer_name(state, offer) + ": this unit can make a surge move of up to " +
                core::to_string(core::surge_offer_distance(state, offer)) + "\". ";
        } else if (!state.flow.surges.empty() && state.flow.surges.front().rule < state.surge_rules.size()) {
            const core::SurgeRule& r = state.surge_rules[state.flow.surges.front().rule];
            s = r.name + ": " + (r.text.empty() ? core::surge_rule_text(r) : r.text) + " ";
        }
        s += "A surge move (21.02) is made towards the closest enemy unit, the surge target: each model must end it "
             "engaged with that unit if possible, otherwise as close as possible to it, and the unit can't end engaged "
             "with any other enemy unit. It can't move again this phase.";
        (void)d;
        return s;
    }
    return mission_hint(state);  // M133 (D-135)
}

std::optional<std::string> mission_hint(const core::GameState& state) {
    if (!state.pending) return std::nullopt;
    if (std::holds_alternative<core::decision::ChooseAttacker>(state.pending->kind)) {
        // The Tournament Companion's step 5 (M126, D-128).
        return std::string("You won the roll-off: decide who is the Attacker and who is the Defender. The Attacker's "
                           "edge is the layout's top edge; the Defender sets up first and the Attacker redeploys "
                           "first. Then a second roll-off decides who takes the first turn.");
    }
    if (const auto* d = std::get_if<core::decision::ResolveSecondary>(&state.pending->kind)) {
        // M127 (D-129): the card in words (card_text.hpp).
        std::string s;
        switch (d->step) {
            case core::SecondaryStep::WhenDrawn:
                s = d->card + "'s WHEN DRAWN lets you discard it and draw a new card instead. ";
                break;
            case core::SecondaryStep::Swap:
                s = "Once per battle, at the end of your Command phase, you can spend 1 CP to discard one of your active "
                    "secondary missions and draw a new one. ";
                break;
            case core::SecondaryStep::Achieve:
                s = d->card + ": its conditions are met. Achieve it to gain its VP now and discard it, or keep it "
                              "(without the VP) to try again later. ";
                break;
            case core::SecondaryStep::Discard:
                s = "At the end of your turn you can discard any of your active secondary missions; discarding gains "
                    "1 CP once this turn. ";
                break;
            case core::SecondaryStep::Draw:
                break;
        }
        if (!d->card.empty()) {
            if (const core::SecondaryCard* card = core::find_secondary_card(state, d->card)) {
                const std::vector<std::string> lines =
                    secondary_card_lines(*card, core::SecondaryMode::Tactical, state.battle_rounds);
                // D-282: the card one line per row, as the Mission panel shows it (" | " between them before).
                for (const std::string& line : lines) s += "\n" + line;
            }
        }
        return s;
    }
    if (std::holds_alternative<core::decision::RemoveOperationMarker>(state.pending->kind)) {
        // M120 (D-122): an action's effect at completion.
        return std::string("The action completed: pick the operation marker it removes (16.01).");
    }
    return std::nullopt;
}

std::optional<std::string> move_note(const core::GameState& state) {
    if (!state.flow.move) return std::nullopt;
    const core::MoveInProgress& mv = *state.flow.move;
    if (mv.type == core::MoveType::Surge && !mv.targets.empty()) {
        return "Surge move (21.02): end each moved model closer to the surge target, " + unit_name(state, mv.targets.front()) +
               " (engaged with it if you can), and engaged with no other enemy unit.";
    }
    if (mv.rule_fall_back) {
        // M160 (D-166, M4): a rule's Fall Back move.
        return std::string("A rule's Fall Back move of up to M (09.07)") +
               (mv.mode == core::FallBackMode::DesperateEscape ? ", a Desperate Escape" : ", an Ordered Retreat") +
               ": the unit must end it unengaged.";
    }
    if (mv.rule_normal) {
        // M175 (D-191, F1): a rule's Normal move of up to M.
        return std::string("A rule's Normal move of up to M (09.05): the unit must end it unengaged, and it makes one "
                           "Normal move a phase (app 09.05.01).");
    }
    if (mv.rule_move_in) {
        // M150 (D-152): a rule's Normal move (Skulking Horrors, Millennia of Experience, Overrun).
        return "A rule's Normal move of up to " + std::to_string(*mv.rule_move_in) + "\" (app 03.01.04)" +
               (mv.instead_of_consolidation ? ", instead of the consolidation move" : "") +
               ": the unit must end it unengaged (09.05), and it makes one Normal move a phase (app 09.05.01)" +
               (mv.toward ? "; each model must end it closer to " + unit_name(state, *mv.toward) + " (D-166)." : ".");
    }
    if (mv.take_to_the_skies.value_or(false)) {
        return std::string("Taking to the skies (21.03): FLY models move through models and terrain features, but "
                           "can't end on one.");
    }
    if (const core::Unit* u = state.find_unit(mv.unit); u != nullptr && core::walks_super_heavy(mv, *u)) {
        // 24.35 (M115, D-117).
        return std::string("Super-Heavy Walker (24.35): models move through every model but TITANIC ones and terrain "
                           "features 4\" or less in height") +
               (mv.mobile.value_or(false) ? ", and (MOBILE) every dense terrain feature" : "") + "; none ends on one.";
    }
    return std::nullopt;
}

std::optional<std::string> performing_text(const core::GameState& state, const core::Unit& unit) {
    if (!unit.performing || unit.performing->action >= state.actions.size()) return std::nullopt;
    const core::ActionDefinition& a = state.actions[unit.performing->action];
    return "Performing the action " + a.name + " (completes at the " +
           (a.completes == core::ActionCompletes::EndOfTurn ? std::string("end of the turn") : std::string("start")) +
           "; a move other than a pile-in or consolidation ends it, 16.01)";
}

// M153 (D-155): the headline with a record's name, never its index.
std::string decision_headline(const core::GameState& state, const core::PendingDecision& pending) {
    const std::string side = pending.side == core::Side::A ? "Side A: " : "Side B: ";
    const std::string rule = " (" + std::string(core::decision_rule(state, pending)) + ")";
    const auto possessive = [](const std::string& name) {
        return name + (!name.empty() && name.back() == 's' ? "'" : "'s");
    };
    if (const auto* c = std::get_if<core::decision::ChooseRuleOption>(&pending.kind)) {
        // M211b (D-244): an Order to issue, never "choose one of Voice Of Command's 7 options".
        if (state.pending == pending) {
            if (const std::optional<OrderChoice> orders = order_choice(state)) {
                std::string what = orders->question;
                what.front() = static_cast<char>(std::tolower(static_cast<unsigned char>(what.front())));
                return side + what + " (" + orders->rule + ")";
            }
        }
        const int up_to = rule_choice_up_to(state, c->record, c->effect);  // M182a (D-201): D-199 F5's "up to N"
        return side + (up_to > 1 ? "choose up to " + std::to_string(up_to) + " of " : std::string("choose one of ")) +
               possessive(core::record_name(state, c->record)) + " " + std::to_string(c->options) + " options" + rule;
    }
    if (const auto* t = std::get_if<core::decision::SelectRuleTargets>(&pending.kind)) {
        return side + "select " + std::to_string(t->count) + (t->count == 1 ? " unit" : " units") + " for " +
               core::record_name(state, t->record) + rule;
    }
    // The record-driven set-ups, markers and shooting by the rule's name too ("place record 6's marker" before).
    if (const auto* d = std::get_if<core::decision::SetUpByRule>(&pending.kind)) {
        return side + "set up " + unit_display_name(state, d->unit) + " by " + core::record_name(state, d->record) +
               rule;
    }
    if (const auto* d = std::get_if<core::decision::PlaceMarker>(&pending.kind)) {
        if (placing_warhead(state)) {  // M211b (D-244)
            const core::Unit* u = state.find_unit(d->unit);
            const bool stands = u != nullptr && core::target_marker(state, *u) != nullptr;
            return side + (stands ? "move " : "place ") + possessive(unit_display_name(state, d->unit)) + " target marker" + rule;
        }
        return side + "place " + possessive(core::record_name(state, d->record)) + " marker for " +
               unit_display_name(state, d->unit) + rule;
    }
    if (const auto* d = std::get_if<core::decision::RuleShoot>(&pending.kind)) {
        const std::string at = d->target == d->unit ? "" : " at " + unit_display_name(state, d->target);  // M203 (D-233)
        return side + "shoot with " + unit_display_name(state, d->unit) + at + " (" + core::record_name(state, d->record) +
               "), or not" + rule;
    }
    // D-185: discarding gains CP, so the headline says so ("for 1CP" read like a price).
    if (const auto* r = std::get_if<core::decision::ResolveSecondary>(&pending.kind);
        r != nullptr && r->step == core::SecondaryStep::Discard) {
        return side + "discard any of your active secondary missions (the first discard this turn gains 1 CP), or stop" +
               rule;
    }
    // D-185: a mission card's selection by the card's name, not its index ("mission card 2's selection (rule 0)").
    if (const auto* c = std::get_if<core::decision::SelectCardItems>(&pending.kind);
        c != nullptr && state.mission && c->card < state.mission->cards.size()) {
        return side + "make " + possessive(state.mission->cards[c->card].name) + " selection" +
               (c->unit ? " for " + unit_display_name(state, *c->unit) : std::string()) + rule;
    }
    if (std::holds_alternative<core::decision::ChooseSecondaryMissions>(pending.kind)) {
        return side + "choose your secondary missions" + rule;
    }
    return core::describe(state, pending);
}

}  // namespace wh40k::client
