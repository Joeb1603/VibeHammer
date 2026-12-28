// App's input: submitting actions, undo, the mouse and keys on the board. D-024: the client reads core and changes the
// game only through GameSession.

#include "app.hpp"
#include "board_font.hpp"

namespace wh40k::client::app {

void App::apply(const ClickResult& r) {
    if (r.submit) submit(*r.submit);
    if (r.menu.size() == 2) {
        // D-190 part 25: a unit with one way to charge is picked in the panel, whose main action rolls (D-045: still asked).
        if (const auto* d = std::get_if<core::action::DeclareCharge>(&r.menu.front().action);
            d != nullptr && !d->harpooned && panel_.pick_charger(d->unit)) {
            return;
        }
    }
    if (!r.menu.empty()) {
        menu_ = r.menu;
        annotate_forecasts(menu_, state(), forecaster());  // D-160
        open_menu_ = true;
        menu_anchor_ = camera_.to_world(GetMousePosition());
    }
}

void App::clear_selection() {
    selected_unit_.reset();
    selected_model_.reset();
}

bool App::submit(const core::GameAction& action) {
    undo_groups_.begin(session_->history().size());
    const bool ok = submit_one(action);
    if (ok) run_auto_actions_now();
    undo_groups_.end(session_->history().size());
    return ok;
}

void App::submit_group(const std::vector<core::GameAction>& actions, bool stop_at_rejection) {
    undo_groups_.begin(session_->history().size());
    std::vector<std::string> all;
    bool any = false;
    for (const core::GameAction& a : actions) {
        const bool ok = submit_one(a);
        all.insert(all.end(), reasons_.begin(), reasons_.end());
        any = any || ok;
        if (!ok && stop_at_rejection) break;
    }
    if (any) run_auto_actions_now();
    reasons_ = std::move(all);
    undo_groups_.end(session_->history().size());
}

void App::auto_actions_as_group() {
    if (!session_) return;
    undo_groups_.begin(session_->history().size());
    run_auto_actions_now();
    undo_groups_.end(session_->history().size());
}

void App::undo_last() {
    if (!session_) return;
    const std::vector<core::ReplayStep> before = session_->history();  // M76: what this undo takes back
    // D-054: against the bot, Undo goes back to the human's last input (the bot's moves after it go too).
    if (bot_sides_[0] || bot_sides_[1]) {
        undo_groups_.undo_human(*session_);
    } else {
        undo_groups_.undo(*session_);
    }
    // M76 (D-082 part 2): Undo stops "Auto-place the rest"; a unit set up by the deciding side that it took back comes
    // back as the placement in progress, to adjust it.
    reset_deployment_editor();
    // D-282: an Undo back before "Not again this phase" takes it back too.
    const std::size_t undone_to = session_->history().size();
    std::erase_if(quiet_windows_, [&](const auto& q) { return undone_to <= q.second; });
    if (session_->pending() && std::holds_alternative<core::decision::DeployUnits>(session_->pending()->kind)) {
        for (std::size_t i = session_->history().size(); i < before.size(); ++i) {
            const auto* d = std::get_if<core::action::DeployUnit>(&before[i].action);
            if (d != nullptr && before[i].side == session_->pending()->side &&
                core::find_undeployed(session_->state(), d->unit) != nullptr) {
                resume_deploy_ = *d;
                break;
            }
        }
    }
    driver_.invalidate();
    bot_log_.truncate(session_->log().size());  // M45: the undone actions' notes go too
    panel_.reset();  // the rebuilt state may have the same step count as the editors' old one
    ++generation_;
    reasons_.clear();
    drag_.reset();
    scroll_log_ = true;
    dice_.clear();  // D-033: no pop-ups for the replayed rolls
    before_dice_.reset();
    dice_seen_ = session_->log().size();
    victory_pending_ = false;
}

void App::run_auto_actions_now() {
    if (mode_ != Mode::Play || !session_) return;
    AutoSettings settings{settings_.skip_empty_steps, settings_.auto_allocate, bot_sides_};
    settings.auto_deploy = auto_deploy_;  // M76: "Auto-place the rest", each set-up its own Undo group
    for (const auto& q : quiet_windows_) settings.quiet.push_back(q.first);  // D-282
    const std::vector<core::GameAction> done = run_auto_actions_grouped(
        *session_, settings, undo_groups_, [this](const core::GameAction& a) { return submit_one(a); });
    std::string text;
    for (const core::GameAction& a : done) {
        if (!is_skip(a)) continue;  // allocation shows in the dice pop-ups and the log
        text += (text.empty() ? "Skipped (nothing to do): " : ", ") + action_label(session_->state(), a);
    }
    if (!text.empty()) status_ = std::move(text);
    // M76: "Auto-place the rest" leaves a unit with no legal spot to the player (D-081: Can't be set up).
    if (session_->pending() && std::holds_alternative<core::decision::DeployUnits>(session_->pending()->kind) &&
        auto_deploy_[core::side_index(session_->pending()->side)] && !bot_sides_[core::side_index(session_->pending()->side)]) {
        status_ = "Auto-place the rest stopped: no legal spot is left for the units still to place. Place them by "
                  "hand, or declare them as not set up (D-081).";
    }
}

bool App::submit_one(const core::GameAction& action) {
    core::GameState before = session_->state();
    const std::size_t log_before = session_->log().size();
    const core::ValidationResult r = session_->submit(action);
    reasons_ = r.reasons;
    if (r.ok()) {
        scroll_log_ = true;
        if (session_->state().result && !before.result) victory_pending_ = true;  // D-038
        // D-033: a pop-up for each roll the action made. While they show, the screen stays at the
        // moment of the roll (an earlier roll's moment if pop-ups were already showing).
        // D-158: with the pop-ups off, a bot's cards still show while its dice are waited on.
        const bool bot_cards_waited = settings_.wait_on_bot_dice && !watching();
        // D-181 (item 6): an attack that scored nothing has no wound or save cards. D-181 (item 21): a human's test
        // (pass or fail) shows even with the pop-ups off.
        std::vector<DiceCard> cards = drop_empty_steps(dice_cards(session_->state(), session_->log(), dice_seen_));
        std::erase_if(cards, [&](const DiceCard& card) {
            const bool bot = bot_sides_[core::side_index(card.roller)];
            return !dice_card_shown(settings_.show_dice, bot, bot_cards_waited) && !(card.verdict && !bot);
        });
        // D-159: the attack this action started, drawn while its dice show (it may be over already).
        const core::GameState& shown = dice_.active() && before_dice_ ? *before_dice_ : before;
        attack_hold_.capture(shown, attack_view_of_events(shown, session_->log(), log_before));
        if (!cards.empty() && !dice_.active()) {
            before_dice_ = std::move(before);
            log_before_dice_ = log_before;
        }
        dice_.push(std::move(cards));
        dice_seen_ = session_->log().size();
    }
    return r.ok();
}

std::optional<ReachRegion> App::reach_region() const {
    if (!overlays_.move_range) return std::nullopt;
    const auto unit = moving_unit();
    if (!unit) return std::nullopt;
    if (drag_ && drag_->whole_unit) return unit_region(state(), *unit, drag_->grab);
    std::optional<core::ModelId> model;
    if (drag_) {
        model = drag_->model;
    } else if (const core::Unit* u = state().find_unit(*unit); u != nullptr && selected_model_) {
        for (const core::Model& m : u->models) {
            if (m.id == *selected_model_) model = m.id;
        }
    }
    if (!model) return std::nullopt;
    // D-074 part 3: at the facing it is dragged at.
    const std::optional<core::MoveReach> reach =
        drag_ ? core::move_reach(state(), *model, drag_->facing) : core::move_reach(state(), *model);
    if (!reach) return std::nullopt;
    return model_region(*reach);
}

void App::draw_reach() {
    const std::optional<core::UnitId> unit = overlays_.move_range ? moving_unit() : std::nullopt;
    const float px = camera_.px_per_mm();
    if (!unit || !(px > 0.0f)) {
        reach_cache_.reset();
        return;
    }
    // D-074 part 3, D-190 part 27: the area costs core's move_reach and its spans, so both are kept while the move,
    // the model, the facing, the zoom and (for the whole unit) the grab point are unchanged; the cursor doesn't
    // change it.
    ReachCache key;
    key.generation = generation_;
    key.step = session_ ? session_->history().size() : 0;
    key.unit = *unit;
    key.whole_unit = drag_ && drag_->whole_unit;
    if (drag_ && !drag_->whole_unit) key.model = drag_->model;
    if (!drag_) key.model = selected_model_;
    if (drag_) {
        if (drag_->whole_unit) key.grab = drag_->grab;
        key.facing = drag_->facing;
    }
    key.step_mm = 1.0f / px;  // one screen pixel
    if (!reach_cache_ || !reach_cache_->same_area(key)) {
        if (const std::optional<ReachRegion> region = reach_region()) {
            key.spans = reach_spans(*region, key.step_mm);
            // D-053: where it may go but can't end (within Engagement Range).
            key.engaged = engaged_spans(*region, key.step_mm);
        }
        reach_cache_ = std::move(key);
    }
    const auto draw_spans = [&](const std::vector<ReachSpan>& spans, Color colour) {
        for (const ReachSpan& s : spans) {
            const Vector2 a = camera_.to_screen(s.x0, s.y);
            const Vector2 b = camera_.to_screen(s.x1, s.y);
            DrawRectangleRec(Rectangle{std::min(a.x, b.x), std::min(a.y, b.y), std::fabs(b.x - a.x), 1.0f}, colour);
        }
    };
    Color fill = ring_color(RingKind::MoveRange);
    fill.a = 46;
    draw_spans(reach_cache_->spans, fill);
    Color engaged = ring_color(RingKind::Engagement);  // faintly, in the engagement colour
    engaged.a = 40;
    draw_spans(reach_cache_->engaged, engaged);
}

std::optional<core::UnitId> App::moving_unit() const {
    if (mode_ != Mode::Play || !session_->pending() || board_waits()) return std::nullopt;  // D-033, D-054
    if (const auto* d = std::get_if<core::decision::MoveModels>(&session_->pending()->kind)) return d->unit;
    return std::nullopt;
}

std::optional<Vector2> App::unit_handle_screen() const {
    const auto unit = moving_unit();
    if (!unit) return std::nullopt;
    const core::Unit* u = state().find_unit(*unit);
    if (u == nullptr || u->models.empty()) return std::nullopt;
    float x = 0, y = 0;
    for (const core::Model& m : u->models) {
        x += m.position.x;
        y += m.position.y;
    }
    const float n = static_cast<float>(u->models.size());
    return camera_.to_screen(x / n, y / n);
}

void App::handle_mouse() {
    const Vector2 mouse = GetMousePosition();
    const float wheel = GetMouseWheelMove();
    const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    if (wheel != 0.0f && deploy_drag_ && deploy_drag_->can_turn && shift) {
        turn_deploy_drag(wheel * kFineTurnStepDeg);  // M76: a placement's dragged oval or block
    } else if (wheel != 0.0f && drag_ && drag_->can_turn && shift) {
        turn_drag(wheel * kFineTurnStepDeg);  // D-074 part 3: Shift+wheel turns the dragged oval
    } else if (wheel != 0.0f) {
        camera_.zoom_by(std::pow(1.15f, wheel), mouse);  // zoom to cursor
    }
    if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) camera_.pan(GetMouseDelta());

    const auto hovered = model_at(state(), camera_, mouse);
    // M76: the ghost of a unit being placed is drawn over the battlefield's models, so it is hovered first.
    const std::optional<core::ModelId> ghost = deploy_drag_ ? std::nullopt : ghost_model_at(mouse);
    // M211b (D-244): while a target marker is placed at the mouse the panel lists the units it would hit, and no hover card
    // covers its circle.
    const bool placing_marker = !warheads_.empty() && warheads_.front().placing;
    if (ghost && !measuring()) {
        draw_ghost_tooltip(*ghost);
    } else if (hovered && !drag_ && !deploy_drag_ && !measuring() && !placing_marker) {
        draw_tooltip(*hovered);
    }
    // D-034: a right-click (not a right-drag, which pans) on a model opens its unit's datasheet.
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        std::optional<core::UnitId> unit = hovered ? std::optional(hovered->unit->id) : std::nullopt;
        if (ghost) unit = deploy_plan_->unit();  // M76: a unit not set up yet has its datasheet too
        right_press_ = RightPress{mouse, unit};
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT) && right_press_) {
        const RightPress p = *right_press_;
        right_press_.reset();
        if (p.unit && distance_px(p.screen, mouse) < kDragThresholdPx * ui_scale()) open_sheet(*p.unit);
    }
    if (distance_px(mouse, rest_mouse_) > 2.0f * ui_scale()) {
        rest_mouse_ = mouse;
        rest_since_ = GetTime();
    }
    const bool rested = GetTime() - rest_since_ >= 0.6;
    if (!hovered && !ghost && !drag_ && !deploy_drag_ && !measuring() && rested && !board_.picking_target() &&
        menu_.empty()) {
        draw_ring_tooltip(camera_.to_world(mouse));
    }

    // D-035: the measuring ruler ends on release; a short press is an ordinary click on empty board.
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && measure_) {
        const Measure m = *measure_;
        measure_.reset();
        if (distance_px(m.grab_screen, mouse) < kDragThresholdPx * ui_scale() && !board_waits()) {
            // M168b (D-175): a rule's marker is placed where the board is clicked (the engine checks the spot).
            if (const std::optional<core::GameAction> marker = marker_click(state(), m.start)) {
                submit(*marker);
            } else {
                empty_click();
            }
        }
    }

    if (board_waits()) {  // D-033 / D-054: the board waits for the dice or the bot (zoom, pan, measuring still work)
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !hovered) measure_ = Measure{camera_.to_world(mouse), mouse};
        return;
    }
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) press(mouse, hovered);
    if (drag_ && !drag_->scripted) {
        drag_->current = camera_.to_world(mouse);
        update_drop(*drag_);
    }
    if (deploy_drag_ && !deploy_drag_->scripted) deploy_drag_->current = camera_.to_world(mouse);  // M76
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && drag_) release(mouse);
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && deploy_drag_) deploy_release(mouse);  // M76
}

void App::empty_click() {
    if (board_.custom_editor()) {
        selected_model_.reset();
        return;
    }
    board_.cancel();
    clear_selection();  // D-043
}

void App::tidy_selection() {
    if (mode_ != Mode::Play) return;
    if (!keep_selection(selected_unit_, board_.actor(), moving_unit(), menu_.empty() ? std::nullopt : menu_unit_)) {
        clear_selection();
    }
}

bool App::measuring() const {
    return measure_ && distance_px(measure_->grab_screen, GetMousePosition()) >= kDragThresholdPx * ui_scale();
}

void App::draw_measure() {
    if (!measuring()) return;
    const float s = ui_scale();
    const Vector2 from = camera_.to_screen(measure_->start);
    const Vector2 to = GetMousePosition();
    const Color colour{120, 230, 255, 230};
    DrawLineEx(from, to, 2.5f * s, colour);
    DrawCircleV(from, 4.0f * s, colour);
    DrawCircleV(to, 4.0f * s, colour);
    const std::string text = measure_label(measure_->start, camera_.to_world(to));
    board_text(text.c_str(), static_cast<int>(to.x + 14.0f * s), static_cast<int>(to.y - 22.0f * s),
             static_cast<int>(kRulerText * s), colour);
}

void App::press(Vector2 mouse, const std::optional<HoveredModel>& hovered) {
    if (!menu_.empty()) {  // look A part 9: a click off the panel's menu closes it, as a click off the popup did
        close_unit_menu();
        return;
    }
    if (deploy_press(mouse)) return;  // M76: the unit being placed by hand
    const auto moving = moving_unit();
    if (const auto handle = unit_handle_screen(); handle && distance_px(*handle, mouse) <= kHandlePx * ui_scale()) {
        drag_ = Drag{true, {}, *moving, camera_.to_world(mouse), camera_.to_world(mouse), mouse};
        drag_->from = drag_->grab;
        drag_->fix = fix_region(unit_region(state(), *moving, drag_->grab));  // D-052
        update_drop(*drag_);
        return;
    }
    // M211b (D-244): a rule's marker can go anywhere on the battlefield, a model's base included: the click is its spot's
    // (marker_click on release), not the model's.
    if (!hovered || marker_click(state(), camera_.to_world(mouse))) {
        // D-035: a press on nothing clickable starts the measuring ruler; on release it is a click
        // (empty_click) unless the cursor moved past the drag threshold.
        measure_ = Measure{camera_.to_world(mouse), mouse};
        return;
    }
    const core::UnitId unit = hovered->unit->id;
    if (selected_unit_ == unit) {
        selected_model_ = hovered->model->id;  // a model in the selected unit
    } else {
        selected_unit_ = unit;
        selected_model_.reset();
    }
    if (moving && *moving == unit) {
        selected_model_ = hovered->model->id;
        start_model_drag(*hovered->unit, *hovered->model, camera_.to_world(mouse), mouse);
        return;
    }
    if (board_.picking_model()) {
        apply(board_.click_model(state(), unit, hovered->model->id));  // D-042
        tidy_selection();
        return;
    }
    if (board_.active()) {
        const ClickResult r = board_.click(state(), unit);  // D-029
        if (!r.menu.empty()) menu_unit_ = unit;
        apply(r);
    }
    tidy_selection();  // D-043: a click that started nothing leaves no rings
}

void App::start_model_drag(const core::Unit& unit, const core::Model& m, const core::Position& grab, Vector2 screen) {
    drag_ = Drag{false, m.id, unit.id, grab, grab, screen};
    drag_->from = m.position;
    drag_->model_at_grab = m.position;  // D-075: it keeps the grab offset
    drag_->can_turn = m.base.shape != core::BaseShape::Round;  // D-074 part 3: an oval can be turned
    drag_->facing = m.facing_deg;
    drag_->start_facing = m.facing_deg;
    refresh_fix(*drag_);
    update_drop(*drag_);
}

void App::refresh_fix(Drag& d) const {
    d.fix.reset();
    if (d.whole_unit) return;
    if (const auto reach = core::move_reach(state(), d.model, d.facing)) d.fix = fix_region(model_region(*reach));
}

void App::turn_drag(float deg) {
    if (!drag_ || !drag_->can_turn) return;
    drag_->facing = core::normalise_facing_deg(drag_->facing + deg);
    refresh_fix(*drag_);
    update_drop(*drag_);
}

void App::release(Vector2 mouse) {
    const Drag d = *drag_;
    drag_.reset();
    if (distance_px(d.grab_screen, mouse) < kDragThresholdPx * ui_scale()) {
        // D-074 part 3: a drag that turned the model without moving it is a turn in place (03.01).
        if (!d.whole_unit && d.turned()) {
            if (const core::Model* m = core::find_model(state(), d.model)) {
                submit(turned_drop(state(), d.model, m->position, d.facing).action);
            }
        }
        return;  // a click, not a drag
    }
    if (d.whole_unit) {
        // The "Move unit" handle: one ProposeModelMove per model, each validated by the engine, all one
        // Undo group (D-039). With a fixed drop (D-052), the fixed offset.
        std::vector<core::GameAction> moves;
        for (const auto& a : translate_unit(state(), d.unit, d.drop.x - d.grab.x, d.drop.y - d.grab.y)) {
            moves.push_back(a);
        }
        submit_group(moves, false);
        if (d.fixed && reasons_.empty()) status_ = fix_message(*d.fixed);
        return;
    }
    // D-052: the fixed spot, checked by the engine first. If it were refused (it shouldn't be), the drop is
    // made as it was, so the engine's reasons show as before. D-074 part 3: at the dragged facing (turn then move,
    // else move then turn, turned_drop); D-075: the model keeps the grab offset.
    if (d.fixed) {
        const core::action::ProposeModelMove fixed = turned_drop(state(), d.model, d.drop, d.facing).action;
        if (session_->check(fixed).ok()) {
            if (submit(fixed)) status_ = fix_message(*d.fixed);
            return;
        }
    }
    submit(turned_drop(state(), d.model, drag_drop(d.model_at_grab, d.grab, d.current), d.facing).action);
}

void App::update_drop(Drag& d) const {
    // D-075: a single model keeps the offset from the cursor it was grabbed with (the whole unit's handle is
    // translated by the cursor's offset already).
    const core::Position target = d.whole_unit ? d.current : drag_drop(d.model_at_grab, d.grab, d.current);
    d.drop = target;
    d.fixed.reset();
    d.refused = false;
    if (!settings_.fix_moves || !d.fix) return;
    d.fixed = fix_drop(*d.fix, d.from, target);
    if (d.fixed) {
        d.drop = d.fixed->to;
    } else {
        d.refused = drop_problem(*d.fix, target).has_value();
    }
}

void App::handle_keys() {
    // D-185 (the playability review's item 9): the game's shortcuts, unless a text field has the keyboard.
    if (!ImGui::GetIO().WantTextInput) {
        const bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
        if (IsKeyPressed(KEY_F1)) controls_open_ = !controls_open_;
        if (ctrl && IsKeyPressed(KEY_Z) && !leaving_ && can_undo_now()) undo_last();
        if (ctrl && IsKeyPressed(KEY_S) && mode_ == Mode::Play && session_) save_game();
        if (!ctrl && IsKeyPressed(KEY_L) && has_view()) log_window_ = !log_window_;
        if (!ctrl && IsKeyPressed(KEY_S) && has_view()) toggle_stratagems();
        if (!ctrl && IsKeyPressed(KEY_F) && has_view() && !drag_ && !deploy_drag_) fit_pending_ = true;
    }
    // D-074 part 3 (03.01 Rotating a Model): Q and E turn the dragged oval counter-clockwise and clockwise.
    if (drag_ && drag_->can_turn) {
        if (IsKeyPressed(KEY_Q) || IsKeyPressedRepeat(KEY_Q)) turn_drag(kTurnStepDeg);
        if (IsKeyPressed(KEY_E) || IsKeyPressedRepeat(KEY_E)) turn_drag(-kTurnStepDeg);
    }
    // M76 (D-082 part 2): the same for a placement's dragged oval or block; Esc drops the drag (the ghost stays where
    // it was), Enter places the unit.
    if (deploy_drag_ && deploy_drag_->can_turn) {
        if (IsKeyPressed(KEY_Q) || IsKeyPressedRepeat(KEY_Q)) turn_deploy_drag(kTurnStepDeg);
        if (IsKeyPressed(KEY_E) || IsKeyPressedRepeat(KEY_E)) turn_deploy_drag(-kTurnStepDeg);
    }
    // D-281: an Esc that closes the Menu or the focused Settings window is theirs, not the board's; D-190 part 26: then
    // the datasheet's, then the stratagem drawer's (part 28), then the battle log's. Part 29: nor the firing plan's open
    // list of targets (read a frame later, as menu_open_).
    bool esc_for_ui = menu_open_ || (settings_open_ && settings_focused_) || (firing_ && firing_->list_open);
    if (!esc_for_ui && (open_sheet_ || stratagems_open_ || log_window_) && IsKeyPressed(KEY_ESCAPE)) {
        if (open_sheet_) {
            open_sheet_.reset();
        } else if (stratagems_open_) {
            stratagems_open_ = false;
        } else {
            log_window_ = false;
        }
        esc_for_ui = true;
        esc_used_ = true;
    }
    if (deploy_drag_ && !esc_for_ui && IsKeyPressed(KEY_ESCAPE)) {
        deploy_drag_.reset();
        esc_used_ = true;  // the drag's: the unit stays the one being placed (D-190 part 31)
    }
    if (mode_ == Mode::Play && !esc_for_ui && !menu_.empty() && IsKeyPressed(KEY_ESCAPE)) {
        close_unit_menu();  // look A part 9: Esc closes the panel's menu first, as it closed the popup
    } else if (firing_plan_shown() && !board_waits() && !esc_for_ui && IsKeyPressed(KEY_ESCAPE)) {
        leave_firing_plan();
    } else if (mode_ == Mode::Play && !board_waits() && !esc_for_ui && IsKeyPressed(KEY_ESCAPE)) {
        board_.cancel();
        if (!moving_unit()) clear_selection();  // D-041: as Cancel
    }
    if (mode_ == Mode::Play && session_ && (bot_sides_[0] || bot_sides_[1])) {  // M45: the watch keys
        BotSpeed& speed = settings_.bot_speed;
        if (IsKeyPressed(KEY_P)) watch_.apply(WatchCommand::TogglePause, speed);
        if (IsKeyPressed(KEY_N)) watch_.apply(WatchCommand::Step, speed);
        if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD)) watch_.apply(WatchCommand::Faster, speed);
        if (IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT)) watch_.apply(WatchCommand::Slower, speed);
    }
    if (mode_ != Mode::Replay || ImGui::GetIO().WantTextInput) return;
    if (IsKeyPressed(KEY_SPACE)) toggle_replay();
    if (IsKeyPressed(KEY_PAGE_UP)) go_to(timeline_.previous_turn(frame_));
    if (IsKeyPressed(KEY_PAGE_DOWN)) go_to(timeline_.next_turn(frame_));
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressedRepeat(KEY_RIGHT)) go_to(frame_ + 1);
    if ((IsKeyPressed(KEY_LEFT) || IsKeyPressedRepeat(KEY_LEFT)) && frame_ > 0) go_to(frame_ - 1);
    if (IsKeyPressed(KEY_HOME)) go_to(0);
    if (IsKeyPressed(KEY_END)) go_to(timeline_.size() - 1);
}

}  // namespace wh40k::client::app
