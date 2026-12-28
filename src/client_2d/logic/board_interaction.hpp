#pragma once

// Click-on-the-board interaction (M16, D-029): for the pending decision, which units can be clicked, what
// clicking one does (submit an action, or offer a menu of them), and the step-level actions that stay as
// sidebar buttons. Everything offered is one of legal_actions (D-024): the board only groups the legal
// actions by unit. No rendering; the client draws the result and submits through GameSession.

#include <optional>
#include <string>
#include <vector>

#include "attack_forecast.hpp"
#include "casualty_picks.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "melee_plan.hpp"
#include "roll_chips.hpp"
#include "rules_help.hpp"
#include "shot_plan.hpp"
#include "stratagem_picks.hpp"

namespace wh40k::client {

struct MenuEntry {
    std::string label;
    core::GameAction action;
    // The target menu's "Custom..." entry (D-031): opens the per-model shot editor instead of submitting;
    // `action` is the Shoot it starts from (the first weapon choice at that target).
    bool custom = false;
    // D-037 / M24: what the choice means. A weapon choice has its stats, what its abilities do to this volley and
    // their help; a shooting type has its help.
    std::string detail{};               // "24\"  A2  BS3+  S4  AP-1  D1"
    std::vector<EffectLine> effects{};
    std::vector<HelpEntry> help{};
    // D-038: "Cancel" at the end of a move-type menu: picks nothing and drops the unit.
    bool cancel = false;
    // D-160 (playtest item 7): a weapon choice's target, and the expected outcome there (set by the client through
    // annotate_forecasts; `best` on the entry that does the most to it).
    std::optional<core::UnitId> target{};
    std::optional<AttackForecast> forecast{};
    bool best = false;
    MissileHits missile{};  // M211b (D-244): every unit the Deathstrike's missile hits with it (missile_hits); empty for others
    // Look A (D-190, layout pass 2): a weapon choice in the mockups' words, "Plasma gun - standard \u00d71" (the weapon and
    // the models firing it at the target), and where the unit's other weapons go, "+3 Havoc lascannon at the same unit";
    // `label` keeps the whole sentence (the tooltip, the tests). Empty for other entries.
    std::string short_label{};
    std::string with{};
    // D-190 part 26: what the hit, wound and save rolls need, over the forecast of the choice in focus (roll_chips).
    std::vector<RollChip> chips{};
    // D-190 part 31: the weapon, profile and target a target's menu entry stands for. Set on "Custom..." by the panel, for
    // the choice in focus: the per-model plan then starts from what Fire would do, [HAZARDOUS] and [ONE SHOT] included.
    std::optional<ShotChoice> choice{};
};

// D-190 part 26 (the mockups' prompt bar, "Havocs: 4 lascannons at Tyrannofex."): the choice in focus in a sentence, its
// lead ("Havocs 3: ") and the choice itself ("Havoc lascannon \u00d74 at Tyrannofex 9."). Empty for an entry that is no
// weapon choice.
struct AttackPrompt {
    std::string lead;
    std::string choice;
    friend bool operator==(const AttackPrompt&, const AttackPrompt&) = default;
};
[[nodiscard]] AttackPrompt attack_prompt(const core::GameState& state, const MenuEntry& entry);

// D-160: each weapon entry's expected outcome at its target from `forecaster` (nothing without one), and `best` on the
// entry expected to destroy the most models there (then the most damage), when there are two or more. M211b (D-244): a
// missile that hits its own side's units too is never the best one: the player picks it.
void annotate_forecasts(std::vector<MenuEntry>& menu, const core::GameState& state, const AttackForecaster& forecaster);
// The entry the panel's Fire (Space) makes with none under the mouse: the best one, else the first with a forecast. M211b
// (D-244): never a missile that hits its own side's units too, even when it is the only weapon that reaches: nullopt then.
[[nodiscard]] std::optional<std::size_t> default_entry(const std::vector<MenuEntry>& menu);
// What Fire (Space) makes while `focus` is the entry the panel previews (under the mouse, else default_entry): that entry,
// or nothing when it is a missile that hits its own side's units too. Previewing one never arms it: only its click does.
[[nodiscard]] std::optional<std::size_t> fire_entry(const std::vector<MenuEntry>& menu, std::optional<std::size_t> focus);

// The panel's "End ... phase" button: the actions to submit, in order (D-029).
struct EndPhase {
    std::string label;
    std::vector<core::GameAction> actions;
};

// What a click led to: an action to submit now, a menu to choose from, or neither (the selection changed).
struct ClickResult {
    std::optional<core::GameAction> submit;
    std::vector<MenuEntry> menu;
};

// D-185: why a unit offered at the Fight step has nothing to attack (BoardInteraction::idle_fighter), else nullopt.
[[nodiscard]] std::optional<std::string> idle_fighter_reason(const core::GameState& state, core::UnitId unit);

class BoardInteraction {
public:
    BoardInteraction() = default;  // inactive (e.g. replay mode)
    BoardInteraction(const core::GameState& state, std::vector<core::GameAction> legal);

    // Whether the board handles this decision (otherwise the sidebar works as before and nothing is grey).
    [[nodiscard]] bool active() const noexcept { return mode_ != Mode::Inactive; }
    [[nodiscard]] std::optional<core::UnitId> actor() const noexcept { return actor_; }
    [[nodiscard]] const std::vector<core::UnitId>& chosen_targets() const noexcept { return targets_; }
    // D-042: removing a model to restore coherency: models are clicked one at a time, then confirmed.
    // D-051: picking casualties: the models that take the damage are clicked one at a time, then confirmed.
    // D-100 (M98): 15.05 / 15.06's selection: a model of the stratagem's unit may be clicked before the enemy unit.
    [[nodiscard]] bool picking_model() const noexcept {
        return mode_ == Mode::RemoveModel || mode_ == Mode::PickCasualties || mode_ == Mode::PickEffect;
    }
    // D-100 (M98): 15.05 Explosives' or 15.06 Crushing Impact's selection (SelectModelAndEnemy): click an enemy unit,
    // optionally after a model of the stratagem's unit (the actor).
    [[nodiscard]] bool picking_effect() const noexcept { return mode_ == Mode::PickEffect; }
    // The model of the actor chosen for the selection (a gold ring), if any.
    [[nodiscard]] std::optional<core::ModelId> effect_model() const noexcept {
        return mode_ == Mode::PickEffect ? effect_model_ : std::nullopt;
    }
    // The selection's bar buttons: one per enemy unit, the chosen model's answers once one is chosen (effect_choices).
    [[nodiscard]] std::vector<EffectChoice> effect_buttons(const core::GameState& state) const;
    // Why a hovered enemy unit can't be picked at the selection (the engine's reason; effect_refusal_text), else
    // nullopt.
    [[nodiscard]] std::optional<std::string> effect_refusal(const core::GameState& state, core::UnitId unit) const;
    [[nodiscard]] std::optional<core::ModelId> chosen_model() const noexcept { return chosen_model_; }
    // D-051: the casualty picks so far (nullptr unless picking casualties).
    [[nodiscard]] const CasualtyPicks* casualty_picks() const noexcept { return picks_ ? &*picks_ : nullptr; }
    // D-051: a model of a clickable unit that can't be picked now is drawn grey too. D-185: so is every model of a unit
    // that can be selected to fight but has nothing to attack (idle_fighter).
    [[nodiscard]] bool model_dimmed(core::UnitId unit, core::ModelId model) const;
    // D-185 (Joe's playtest of 2026-12-22): at the Fight step, a unit eligible to fight (12.04) that has nothing to
    // attack: not engaged, and no enemy unit within 5" for an overrun pile-in (12.03, 12.06). It stays a choice
    // (12.04's alternation; the Appendix's pass), drawn dim, with why.
    [[nodiscard]] bool idle_fighter(core::UnitId unit) const;
    // D-051: "Undo pick" takes back the last casualty pick (board-local, not a game action).
    [[nodiscard]] bool can_undo_pick() const noexcept { return picks_ && !picks_->picks().empty(); }
    void undo_pick(const core::GameState& state);
    // D-190 part 30: the shooter whose target is being picked (or whose weapons are being looked over) and its shooting
    // type; and the same pick made again on a board made anew (a stratagem used with a target picked): the target's
    // weapon choices, or nothing when that unit can't shoot that way any more.
    [[nodiscard]] std::optional<core::action::Shoot> shooter() const;
    // M211b (D-244): the picked shooter may shoot with no weapon, only for its target marker (D-240): step_buttons has it.
    [[nodiscard]] bool marker_only() const noexcept { return mode_ == Mode::Shoot && no_shots_ && !actor_fixed_; }
    ClickResult aim_again(const core::GameState& state, const core::action::Shoot& shooter, core::UnitId target);
    // D-041: a Cancel button while a shooter is picked and its target is being chosen.
    [[nodiscard]] bool can_cancel() const noexcept { return mode_ == Mode::Shoot && !actor_fixed_; }  // D-159
    [[nodiscard]] bool clickable(core::UnitId unit) const;
    // Whether the board is waiting for a click now: only then is what can't be clicked drawn grey.
    [[nodiscard]] bool waiting_for_click() const;
    // Whether `unit` is drawn grey: while waiting for a click, every unit that can't be clicked; when no
    // unit is left to act (only the end-phase button), every unit (D-029).
    [[nodiscard]] bool greyed(core::UnitId unit) const;
    // Picking targets (shooting, charge, pile-in; D-100: the selection's enemy unit): a line follows the cursor from
    // the actor.
    [[nodiscard]] bool picking_target() const noexcept {
        return mode_ == Mode::Shoot || mode_ == Mode::Targets || mode_ == Mode::Melee || mode_ == Mode::PickEffect;
    }
    [[nodiscard]] std::string hint(const core::GameState& state) const;
    // The panel's headline while picking a target ("Pick a target for the Intercessor Squad"), else empty.
    [[nodiscard]] std::string prompt(const core::GameState& state) const;

    // A click on one of `unit`'s models. Units that aren't clickable do nothing.
    ClickResult click(const core::GameState& state, core::UnitId unit);
    // A click on one model (D-042: picking the model to remove for coherency); otherwise as click().
    ClickResult click_model(const core::GameState& state, core::UnitId unit, core::ModelId model);
    // A menu entry was picked (a Shoot template selects that shooter; anything else is submitted).
    ClickResult choose(const core::GameState& state, const core::GameAction& action);
    // The same for a whole entry: "Custom..." opens the custom shot or fight editor (D-031, D-032).
    ClickResult choose(const core::GameState& state, const MenuEntry& entry);
    // Esc or a click on empty board: forget the selection (a fixed actor stays). In a custom editor: back
    // to picking a target for the same unit.
    void cancel();
    // Editing a custom shot or fight (D-031, D-032): each model's weapon and target are set in the panel,
    // on shot_plan() or melee_plan(). A click on empty board doesn't cancel it.
    [[nodiscard]] bool custom_editor() const noexcept {
        return mode_ == Mode::CustomShot || mode_ == Mode::CustomMelee;
    }
    [[nodiscard]] bool custom_shot() const noexcept { return mode_ == Mode::CustomShot; }
    [[nodiscard]] bool custom_melee() const noexcept { return mode_ == Mode::CustomMelee; }

    // Ending the phase (or step): every remaining unit remains stationary, End Shooting phase, Pass, ...
    [[nodiscard]] std::optional<EndPhase> end_phase() const;
    // The other legal actions that don't belong to a unit on the board: Commit move, Make no charge move, ...
    // Picking casualties (D-051, D-058): "Use default order", which finishes from the picks so far (the picks,
    // then the default order for the rest); none once every casualty is picked (Confirm covers it).
    // D-100: none at the selection (its buttons are effect_buttons, with their own labels).
    [[nodiscard]] std::vector<core::GameAction> step_buttons() const;
    // D-058 (M47): the label of the casualty step button: "Use default order", or "Default order for the rest"
    // once a model is picked.
    [[nodiscard]] std::string default_order_label() const;
    // In target selection: the option whose targets are exactly the chosen ones, if any. Removing a model
    // for coherency (D-042): the chosen model's removal.
    [[nodiscard]] std::optional<core::GameAction> confirm() const;
    // Look A (D-190): in target selection with some chosen, the other enemy units that can still be added (each in an
    // option that has every chosen unit and more), in GameState order.
    [[nodiscard]] std::vector<core::UnitId> addable_targets() const;
    // Whether target selection has a choice to confirm: the panel then shows its button as the main action.
    [[nodiscard]] bool target_choice_ready() const { return mode_ == Mode::Targets && confirm().has_value(); }
    // While shooting: the shooter's plan (in the custom-shot editor the panel edits per-model choices on it).
    [[nodiscard]] ShotPlan* shot_plan() {
        if (mode_ == Mode::CustomShot) return custom_ ? &*custom_ : nullptr;
        return shot_ ? &*shot_ : nullptr;
    }
    // While declaring melee attacks: the fighter's plan (edited per model in the custom fight editor).
    [[nodiscard]] MeleePlan* melee_plan() {
        if (mode_ == Mode::CustomMelee) return custom_melee_ ? &*custom_melee_ : nullptr;
        return melee_ ? &*melee_ : nullptr;
    }

private:
    std::vector<core::UnitId> idle_fighters_;  // D-185
    enum class Mode {
        Inactive,   // the sidebar handles the decision
        PickActor,  // click a friendly unit; its actions are submitted or offered as a menu
        Shoot,      // the shooter is picked: click a target, then a weapon from the menu
        CustomShot, // "Custom..." was picked on a target: each model's choice is edited in the panel (D-031)
        Targets,    // the actor is picked: click enemy units to choose targets (charge, pile-in, consolidate)
        Moving,     // MoveModels: the moving unit is dragged on the board
        Melee,      // DeclareMeleeAttacks: click an engaged enemy unit, then a melee weapon (D-032)
        CustomMelee, // "Custom..." was picked on a fight target: each model's choice is edited in the panel
        RemoveModel, // RestoreCoherency: click a model of the unit, then confirm its removal (D-042)
        PickCasualties, // OrderCasualties: click the models that take the damage, then confirm (D-051)
        PickEffect,     // SelectModelAndEnemy: click an enemy unit, optionally a model of the actor first (D-100)
    };

    [[nodiscard]] std::vector<core::GameAction> actions_of(core::UnitId unit) const;
    // D-100: the selection's legal answers (SelectModelAndEnemy), in the engine's order (model, then unit).
    [[nodiscard]] std::vector<core::action::SelectModelAndEnemy> effect_pairs() const;
    // D-100: the answer for `enemy`: the chosen model's pair, else the first legal model's; nullopt if none.
    [[nodiscard]] std::optional<core::GameAction> effect_answer(core::UnitId enemy) const;
    [[nodiscard]] std::vector<core::UnitId> target_options() const;
    ClickResult pick_actor(const core::GameState& state, core::UnitId unit);
    ClickResult start_targets(core::UnitId unit);
    [[nodiscard]] ClickResult melee_menu(const core::GameState& state, core::UnitId unit) const;

    Mode mode_ = Mode::Inactive;
    Mode base_mode_ = Mode::Inactive;  // what cancel() returns to
    std::vector<core::GameAction> legal_;
    std::optional<core::UnitId> actor_;
    bool actor_fixed_ = false;  // given by the decision (charge targets, overrun pile-in)
    std::vector<core::UnitId> targets_;
    std::optional<core::ModelId> chosen_model_;  // RemoveModel: the model clicked
    std::optional<core::ModelId> effect_model_;  // PickEffect: the model of the actor chosen (D-100)
    std::optional<CasualtyPicks> picks_;         // PickCasualties: the models picked so far (D-051)
    std::optional<core::GameAction> default_order_;  // PickCasualties: "Use default order" (D-058's order)
    std::optional<ShotPlan> shot_;
    bool no_shots_ = false;  // M210 (D-240, LA4): the shooter may be selected to shoot with no weapons (its target marker)
    std::optional<ShotPlan> custom_;             // CustomShot: the plan being edited (a copy of shot_)
    std::optional<core::UnitId> custom_target_;  // a custom editor: the target "Custom..." was picked on
    std::optional<MeleePlan> melee_;             // Melee: the fighter's plan
    std::optional<MeleePlan> custom_melee_;      // CustomMelee: the plan being edited (a copy of melee_)
    std::string verb_;         // picking a unit: "move", "shoot with", ... (for the hint)
    std::string target_verb_;  // picking targets: "charge", "pile in towards", ...
    std::string end_label_;    // the end-phase button, if this decision has one
};

// D-043: whether the clicked unit's selection rings stay: only while it is the board's actor, the unit
// moving, or the unit whose click menu is open.
[[nodiscard]] bool keep_selection(std::optional<core::UnitId> selected, std::optional<core::UnitId> actor,
                                  std::optional<core::UnitId> moving, std::optional<core::UnitId> menu_unit);

// The unit an action is for, if it is one the board picks by clicking that unit. Remain stationary is
// not: it comes from the end-phase button.
[[nodiscard]] std::optional<core::UnitId> board_unit(const core::GameAction& action);

// M168b (D-175, Codex review): a rule's marker placed by hand (Surprise Assault's Tunnel Marker): a click on the board at
// `at` answers a PlaceMarker decision with the marker there; nullopt unless one is pending. The engine checks the spot
// (validate_action) when it is submitted, as it does the engine's own spot.
[[nodiscard]] std::optional<core::GameAction> marker_click(const core::GameState& state, core::Position at);

}  // namespace wh40k::client
