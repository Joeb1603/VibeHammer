#pragma once

// The ImGui decision panel, generated from the pending decision and legal_actions (no phase-specific
// buttons): one button per fully specified action, and an editor per template (shooting, melee,
// casualties; moves are made on the board). Returns the action the player chose; the caller submits it
// through GameSession, which validates it first. It is laid out for the wide, short action bar under the
// phase bar (D-030): the decision on the left, its buttons on the right, per-model editors in popups.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "board_interaction.hpp"
#include "casualty_plan.hpp"
#include "decision_view.hpp"
#include "deploy_plan.hpp"
#include "core/engine/actions.hpp"
#include "melee_plan.hpp"
#include "mission_picks.hpp"
#include "move_card.hpp"
#include "order_choice.hpp"
#include "panel_cards.hpp"
#include "reroll_picks.hpp"
#include "retarget_picks.hpp"
#include "stratagem_picks.hpp"
#include "session.hpp"
#include "shot_plan.hpp"

namespace wh40k::client {

class DecisionPanel {
public:
    // Draws inside the current ImGui window. `selected_model`: the model selected on the board, whose row
    // is highlighted (its override is what the player edits, D-001). When `board` handles the decision
    // (D-029), units are picked on the board: the panel shows the hint, the step buttons and, after
    // "Custom..." on a target, the custom-shot editor (D-031) instead of a button per unit.
    // Returns the actions the player chose, to submit in order (the end-phase button can be several).
    // D-185 (item 9): whether Enter or Space presses the bar's main button this frame (off while another window answers
    // them).
    void set_keys(bool on) noexcept { keys_ = on; }
    // D-190 part 25: at the Charge step, the unit whose charge the panel's main action declares (a click on the board or on
    // its row); false when it isn't one of those listed.
    bool pick_charger(core::UnitId unit);
    void set_esc(bool on) noexcept { esc_ = on; }  // Esc declines a reaction (off while a menu's window answers it)
    // D-190 part 25: the human's side ("you pick next"); nullopt in hotseat.
    void set_you(std::optional<core::Side> you) {
        if (you_ == you) return;
        you_ = you;
        synced_step_.reset();
    }
    // What a reaction's answer would change (wh40k_ai's forecast_reaction).
    void set_reaction_forecaster(ReactionForecaster f) { forecaster_ = std::move(f); }
    // Look A part 7 (D-190): the headline the panel drew last ("Pick a target for the Havocs 3"), for the bar under the
    // board; cleared before each frame's panel.
    [[nodiscard]] static const std::string& last_headline();
    static void clear_headline();
    static void set_headline(std::string text);
    // D-190 part 25: the headline goes to the bar under the board only (the Command phase has its own heading).
    static void set_quiet_headline(bool on);
    // Look A (D-190, the layout pass): the amber main action the panel named this frame, drawn at the action panel's
    // foot (a click is answered the next frame, by the decision that named the same label); whether there was one last
    // frame (the panel keeps room for it).
    static void draw_pinned_main();
    // The keys of the actions pinned this frame, each with what it does in lower case ("Space", "confirm move").
    [[nodiscard]] static std::vector<std::pair<std::string, std::string>> pinned_keys();
    [[nodiscard]] static bool pinned_last_frame();
    std::vector<core::GameAction> draw(const GameSession& session, std::optional<core::ModelId> selected_model,
                                       BoardInteraction* board = nullptr);
    // Forget the editors: call when the session is replaced (new game, load) or rebuilt (undo), so the next
    // draw builds them for the new state even if its step count is the same.
    void reset() { synced_step_.reset(); }
    // D-039: offer "Undo last step" next to Commit / Reset in the next draw; whether it was clicked (once).
    void set_undo_step_available(bool available) noexcept { undo_step_available_ = available; }
    // D-190 part 30: the move's card were the models dragged now let go; nullopt while none is.
    void set_dragged_card(std::optional<MoveCard> card) { dragged_card_ = std::move(card); }
    // D-181 section 10: where a button's hover summary comes from (a stratagem's, a rule's).
    void set_hover(std::function<std::string(std::string_view)> hover) { hover_ = std::move(hover); }
    // D-041: the Cancel button for picking a shooting target was clicked (once); the app clears its selection.
    [[nodiscard]] bool take_cancel_request() noexcept {
        const bool requested = cancel_requested_;
        cancel_requested_ = false;
        return requested;
    }
    // D-282: "Not again this phase" was clicked with the window's decline (once); the app quiets such windows.
    [[nodiscard]] bool take_quiet_request() noexcept {
        const bool requested = quiet_requested_;
        quiet_requested_ = false;
        return requested;
    }
    // D-190 part 38: a right-click on a unit's row in the panel (once): its datasheet.
    [[nodiscard]] std::optional<core::UnitId> take_sheet_request() noexcept {
        return std::exchange(sheet_requested_, std::nullopt);
    }
    [[nodiscard]] bool take_undo_step_request() noexcept {
        const bool requested = undo_step_requested_;
        undo_step_requested_ = false;
        return requested;
    }
    // M61 (D-072): the [TWIN-LINKED] re-roll picks for the session's current decision (the pop-up toggles them), or
    // nullptr when that is not the decision or the panel hasn't been drawn for it yet.
    [[nodiscard]] RerollPicks* reroll_picks(const GameSession& session) noexcept {
        if (synced_step_ != session.history().size() || !rerolls_.active()) return nullptr;
        return &rerolls_;
    }
    // D-096 (M95): the picks for the session's pending reaction window (the rolled card, the window's pop-up and the
    // action bar share them), or nullptr when no window is pending. Synced here, as the card shows before the bar is
    // drawn.
    [[nodiscard]] StratagemPicks* stratagem_picks(const GameSession& session) {
        if (!session.pending()) return nullptr;
        sync(session);
        return stratagems_.active() ? &stratagems_ : nullptr;
    }
    // The terrain areas the session's decision offers by name (named_terrain_areas), for the board's labels; none once the
    // game has moved on from the decision the panel was last drawn for (the bot's decisions aren't drawn).
    [[nodiscard]] std::vector<std::size_t> named_areas(const GameSession& session) const {
        return synced_step_ == session.history().size() ? named_areas_ : std::vector<std::size_t>{};
    }
    // M96 (D-097): the unit of the window's stratagem button under the mouse (last frame), for the board's outline.
    // D-099 (M97): also an Explosives button's unit at the Shoot step.
    // D-190 part 26: the unit picked in "Who can charge", with the enemies it could reach (their rings on the board).
    [[nodiscard]] const ChargeCard* picked_charge() const noexcept {
        for (const ChargeCard& c : charges_) {
            if (charger_ && c.unit == *charger_) return &c;
        }
        return nullptr;
    }
    [[nodiscard]] std::optional<core::UnitId> hovered_reaction_unit() const noexcept { return hovered_reaction_unit_; }
    // D-190 part 27: the units the action button under the mouse names (last frame), for the board's rings.
    [[nodiscard]] const std::vector<core::UnitId>& hovered_units() const noexcept { return hovered_units_; }
    // Once the board has drawn them: a panel that isn't drawn (a dice card in its place) leaves no ring behind.
    void clear_hovered_units() noexcept { hovered_units_.clear(); }
    // D-099 (M97): the enemy unit and the model of the selection button under the mouse (last frame), for the board.
    [[nodiscard]] const std::optional<EffectChoice>& hovered_effect() const noexcept { return hovered_effect_; }

    // M76 (D-082 part 2): the action bar while a human sets a unit up by hand (D-081): the decision, the unit being placed
    // (`plan`) with core's verdict on it (`problems`, empty when it can be set up there), and the buttons. Returns what
    // was clicked; the app acts on it (every game change still through GameSession::submit).
    // D-181 (item 2): Ranks: set the unit out in deploy_ranks() ranks.
    enum class DeployRequest { None, Place, AutoPlace, AutoPlaceRest, CannotSetUp, Reset, Back, Ranks };
    [[nodiscard]] int deploy_ranks() const noexcept { return deploy_ranks_; }
    DeployRequest draw_deploy(const GameSession& session, const DeployPlan& plan,
                              const std::vector<core::SetUpProblem>& problems);
    // D-190 part 31 (Joe's playtest of 2026-12-26): before a unit is placed, which one: the unit clicked (`sheet`:
    // right-clicked), or the rest left to the engine.
    struct DeployPick {
        std::optional<core::UnitId> unit;
        std::optional<core::UnitId> sheet;
        bool auto_rest = false;
    };
    DeployPick draw_deploy_chooser(const GameSession& session);

private:
    bool keys_ = true;  // D-185 (item 9)
    std::function<std::string(std::string_view)> hover_;  // D-181 section 10
    int deploy_ranks_ = 1;  // D-181 (item 2): the ranks the last Ranks request asked for
    std::optional<core::GameAction> draw_shot_editor(const GameSession& session, const core::action::Shoot& tmpl,
                                                     std::optional<core::ModelId> selected_model);
    std::optional<core::GameAction> draw_shot_plan(const core::GameState& gs, ShotPlan& plan, const std::string& title,
                                                   std::optional<core::ModelId> selected_model);
    void draw_shot_grid(const core::GameState& gs, ShotPlan& plan, std::optional<core::ModelId> selected_model);
    std::vector<core::GameAction> draw_board_mode(const GameSession& session, BoardInteraction& board,
                                                  std::optional<core::ModelId> selected_model);
    std::optional<core::GameAction> draw_sidebar_mode(const GameSession& session,
                                                      std::optional<core::ModelId> selected_model);
    std::optional<core::GameAction> draw_melee_editor(const GameSession& session, const core::action::Fight& tmpl,
                                                      std::optional<core::ModelId> selected_model);
    void draw_melee_grid(const core::GameState& gs, MeleePlan& plan, std::optional<core::ModelId> selected_model);
    // D-190 part 23: a move in progress: its checks, and Reset / Auto-place / Confirm at the panel's foot.
    std::vector<core::GameAction> draw_move(const GameSession& session, const MoveCard& card);
    std::optional<core::GameAction> draw_reaction(const GameSession& session);  // D-190 part 25
    std::optional<core::GameAction> draw_secondary();                           // D-190 part 26
    std::optional<core::GameAction> draw_orders();  // M211b (D-244)
    // The last button drawn is `action`'s: while the mouse is on it, the units it names are ringed on the board.
    void note_hover(const core::GameState& gs, const core::GameAction& action);
    // D-190 part 38: the units `offered` lets the side set up by hand from off the board, as rows; the clicked one's action.
    [[nodiscard]] std::optional<core::GameAction> draw_arrivals(const core::GameState& gs,
                                                                const std::vector<core::GameAction>& offered);
    void sync_cards(const GameSession& session);
    void sync(const GameSession& session);  // rebuild the editors when the game moves on
    std::optional<core::GameAction> draw_mission_picks(const GameSession& session);  // M133 (D-135)
    std::optional<core::GameAction> draw_mission_type_choice(const core::GameState& gs);  // D-190 part 39

    std::optional<std::size_t> synced_step_;  // the session step the editors were built for
    DecisionView view_;                        // legal actions for that step, split (not rebuilt per frame)
    std::vector<ShotPlan> shots_;
    std::optional<MeleePlan> melee_;
    std::optional<CasualtyPlan> casualties_;  // the default order, without the board (D-051)
    RerollPicks rerolls_;                     // M61: the [TWIN-LINKED] re-roll picks (D-072)
    RetargetPicks retargets_;                 // M93: the new targets per weapon (04.03.03, D-093)
    StratagemPicks stratagems_;               // M95: the reaction window's picks (D-096)
    bool quiet_offer_ = false;                // D-282: the window offers "Not again this phase"
    MissionPicks missions_;                   // M133: the secondary choice and card selections (D-135)
    std::vector<core::UnitId> hovered_units_;  // D-190 part 27
    std::optional<core::UnitId> hovered_reaction_unit_;  // M96 (D-097)
    // D-181 (item 8): per step, whether each unit asked about can shoot now (shooter_refusal_text found nothing).
    std::map<std::uint32_t, bool> can_shoot_;
    std::optional<EffectChoice> hovered_effect_;          // M97 (D-099)
    bool undo_step_available_ = false;  // D-039
    bool undo_step_requested_ = false;
    std::optional<core::UnitId> sheet_requested_;
    bool cancel_requested_ = false;  // D-041
    bool quiet_requested_ = false;   // D-282
    std::optional<MoveCard> dragged_card_;
    std::optional<MoveCard> move_card_;  // the pending move's, at the synced step
    // D-190 part 25: the charge, fight order and reaction cards, at the synced step.
    bool esc_ = true;
    std::optional<core::Side> you_;
    ReactionForecaster forecaster_;
    std::optional<ReactionCard> reaction_;
    std::optional<ReactionPick> reaction_pick_;
    std::map<std::pair<std::size_t, std::size_t>, std::optional<ReactionForecast>> reaction_forecasts_;
    double reaction_since_ = 0.0;  // when the card came into view (ImGui's clock)
    int reaction_frame_ = -2;      // the frame it was drawn last
    // D-190 part 26: a secondary mission's decision and the card picked (discard, swap).
    std::optional<SecondaryChoice> secondary_;
    std::optional<std::size_t> secondary_pick_;
    std::optional<OrderChoice> orders_;  // M211b (D-244): an Order to issue
    std::optional<FightOrder> fight_order_;
    std::vector<std::size_t> named_areas_;
    std::map<core::UnitId, core::GameAction> fighters_;
    bool one_fighter_ = false;
    std::optional<ChargeCard> charge_;
    std::optional<core::TwoD6> charge_dice_;
    std::optional<core::GameAction> charge_only_;
    std::string charge_risk_;
    bool can_move_ = false;            // Movement: a unit can still make a move, so ending the phase has no key
    std::vector<ChargeCard> charges_;  // the units that can declare a charge, the likeliest first
    std::optional<core::UnitId> charger_;  // of those, the one picked
    std::string auto_move_message_;   // D-050: why the last Auto move found nothing (until the next step)
};

}  // namespace wh40k::client
