// App's action bar and logs: the bot, decisions, the end of the game, replay controls. D-024: the client reads core
// and changes the game only through GameSession.

#include "app.hpp"

namespace wh40k::client::app {

std::optional<DicePace> App::bot_dice_pace() const {
    const DiceCard* card = dice_.current();
    if (card == nullptr ||
        !watch_.card_paced(bot_sides_[core::side_index(card->roller)])) {
        return std::nullopt;
    }
    return DicePace{ai::bot_dice_roll_pause_seconds(settings_.bot_speed),
                    ai::bot_dice_dwell_seconds(settings_.bot_speed),
                    bot_dice_wait_for_continue(settings_.wait_on_bot_dice, watching())};  // D-158
}

void App::bar_tooltip(const char* text) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_Stationary | ImGuiHoveredFlags_DelayNormal |
                              ImGuiHoveredFlags_NoSharedDelay | ImGuiHoveredFlags_AllowWhenDisabled)) {
        return;
    }
    // Beside the panel, over the board: the panel reaches the window's foot, so there is no room below it (ImGui keeps a
    // tooltip on the screen only where it places it itself).
    const ImGuiStyle& style = ImGui::GetStyle();
    const float right = ImGui::GetWindowPos().x - style.ItemSpacing.x;
    ImGui::SetNextWindowPos(ImVec2(right, ImGui::GetItemRectMin().y), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    if (ImGui::BeginTooltip()) {
        ImGui::PushTextWrapPos(std::min(ImGui::GetFontSize() * 30.0f, right - style.WindowPadding.x * 2.0f));
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void App::draw_watch_buttons() {
    BotSpeed& speed = settings_.bot_speed;
    // Look A (D-190 part 37): the speeds as on the Settings page, and Step with its key.
    constexpr BotSpeed kSpeeds[] = {BotSpeed::Slow, BotSpeed::Normal, BotSpeed::Fast, BotSpeed::Instant};
    const float em = ImGui::GetFontSize();
    const float room = ImGui::GetContentRegionAvail().x;
    if (theme::quiet_button(std::string("Step"), "N", ImVec2(em * 7.0f, em * 2.1f))) watch_.apply(WatchCommand::Step, speed);
    bar_tooltip("The bot's next action now, also while paused; with the bot's dice showing, its next roll "
                "(key N). Pause the bots in the sidebar (key P).");
    float width = 0.0f;
    for (const BotSpeed v : kSpeeds) width += theme::segment_width(bot_speed_name(v));
    ImGui::SameLine(0.0f, em * 0.6f);
    if (width > ImGui::GetContentRegionAvail().x) ImGui::NewLine();
    // At a large UI scale in a small window the speeds can be wider than the panel: smaller, so all four show (as on the
    // Settings page).
    const theme::FontScope font(theme::fonts().text, std::clamp(room / width * 0.98f, 0.4f, 1.0f));
    for (const BotSpeed v : kSpeeds) {
        if (theme::segment(bot_speed_name(v), speed == v, v == kSpeeds[0])) speed = v;
        bar_tooltip("The bot's pace, changed at once (keys + and -). Slow is three times as long as Normal.");
    }
}

void App::draw_watch_bar() {
    theme::section("WATCHING BOT VS BOT");
    draw_watch_buttons();
    // Look A (D-190, part 4): the status on its own line, so the column doesn't cut it off.
    const std::string status =
        session_->state().result ? std::string("Game over") : watch_status(watch_, settings_.bot_speed);
    // Paused at a bot's decision, the panel below says so (part 37): not twice. While dice show, the panel is the roll's.
    const bool said_below = watch_.paused() && !session_->state().result && bot_deciding() && !waiting_for_dice();
    if (!said_below) ImGui::TextDisabled("%s", status.c_str());
    ImGui::Separator();
}

void App::bot_reason_text(const char* prefix, const std::string& reason) {
    // D-185: the bot's reasons without their codes ("D-081 (M77): ..."), its units named as on the board.
    const std::string words = plain_text(reason);
    const std::string text = std::string(prefix) + ai::short_reason(words);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
    bar_tooltip(words.c_str());  // M48: after a longer rest, beside the panel
}

void App::draw_bot_thinking() {
    // Look A (D-190 part 37): headed as the player's own decisions, in the bot's colour: whose turn it is, then what it
    // is doing.
    const core::Side side = session_->pending()->side;
    {
        const theme::FontScope font(theme::fonts().heading, 0.95f);
        ImGui::TextColored(to_imvec(side_color(side)), "%s",
                           theme::upper(std::string(side_name(side)) + " \u00b7 " + state().side(side).name + " (bot)").c_str());
    }
    // In the deployment, the unit it sets up; why it stands there is on the hover (planning words, not for the panel).
    const bool deploying = std::holds_alternative<core::decision::DeployUnits>(session_->pending()->kind);
    std::string setting_up;
    if (const std::optional<core::GameAction> a = driver_.pending_action()) {
        if (const auto* d = std::get_if<core::action::DeployUnit>(&*a); d != nullptr && deploying) {
            setting_up = "Setting up " + unit_player_name(state(), d->unit);
        }
    }
    {
        const theme::FontScope font(theme::fonts().heading, 1.3f);
        const std::string doing = driver_.stopped()     ? "Stopped"
                                  : !setting_up.empty() ? setting_up
                                  : watch_.paused()     ? "Paused"
                                                        : "Thinking...";
        ImGui::PushStyleColor(ImGuiCol_Text, driver_.stopped() ? theme::kBad : theme::kText);
        ImGui::TextWrapped("%s", doing.c_str());
        ImGui::PopStyleColor();
    }
    const std::optional<std::string> next = driver_.pending_reason();
    if (driver_.stopped()) {
        std::string text;
        for (const std::string& r : driver_.stop_reasons()) text += (text.empty() ? "" : "; ") + r;
        if (!text.empty()) ImGui::TextWrapped("%s", text.c_str());
    } else if (deploying) {
        if (next) bar_tooltip(plain_text(*next).c_str());  // the heading's; no "Last: " between two set-ups either
        if (watch_.paused() && !setting_up.empty()) ImGui::TextColored(theme::kTextDim, "Paused: press Step, or P to go on.");
    } else if (next) {
        bot_reason_text("Next: ", *next);  // M45: short, the full reason as a tooltip
    } else if (!bot_reason_.empty()) {
        bot_reason_text("Last: ", bot_reason_);
    }
    if (!watching()) {  // in bot vs bot they are on the watch bar
        ImGui::Spacing();
        draw_watch_buttons();
    }
}

void App::draw_rolling(const DiceCard& card, const char* window_hint) {
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    const std::string tag =
        side_name(card.roller) + (card.card_draw ? " draws: " : " rolls: ") + state().side(card.roller).name;
    chip(tag.c_str(), to_imvec(side_color(card.roller)));
    ImGui::SameLine(0.0f, ImGui::GetFontSize() * 0.6f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", plain_text(card.title).c_str());  // D-181: no rule code
    ImGui::PopFont();
    // M48 (D-059): against one bot, its Step / speed row stays while its dice show (the same row as in
    // draw_bot_thinking), so it doesn't vanish and come back. In bot vs bot it is on the watch bar.
    if (!watching() && shown_card() == ShownCard::Bots) draw_watch_buttons();
    // M49 (D-060): a bot's card that rolls by itself has no Roll button to point at.
    const char* how = window_hint != nullptr ? window_hint
                      : bot_dice_pace()      ? (bot_dice_pace()->wait_for_continue
                                                    ? "The bot rolls its own dice; press Continue once you've seen them."
                                                    : "The bot rolls its own dice.")
                      : card.card_draw       ? "Draw the card in the pop-up."  // D-158
                                             : "Roll the dice in the pop-up.";
    const std::string hint = plain_text((card.purpose.empty() ? std::string() : card.purpose + ". ") + how);
    ImGui::TextWrapped("%s", hint.c_str());
}

void App::sync_dragged_card() {
    // D-190 part 30: the move's checks as they would be were the models let go here, made again when they have moved on,
    // at most every 0.1 s (they forecast the VP twice).
    // A press that hasn't moved or turned the model is still a click (release): it changes nothing.
    const bool moved = drag_ && (drag_->scripted ||
                                 distance_px(drag_->grab_screen, GetMousePosition()) >= kDragThresholdPx * ui_scale());
    if (!drag_ || !(moved || drag_->turned()) || !state().flow.move) {
        dragged_to_.reset();
        panel_.set_dragged_card(std::nullopt);
        return;
    }
    std::pair<PositionOverrides, FacingOverrides> to{drag_overrides(), drag_facings()};
    if (!moved) {  // turned only: let go now, it is a turn in place (release), not a move to the cursor
        for (auto& [id, place] : to.first) {
            if (const core::Model* m = core::find_model(state(), id)) place = m->position;
        }
    }
    const double now = GetTime();
    if (dragged_to_ == to || (dragged_to_ && now - dragged_at_ < 0.1)) return;
    dragged_to_ = to;
    dragged_at_ = now;
    panel_.set_dragged_card(move_card(state(), to.first, to.second));
}

void App::draw_decision() {
    // D-039: "Undo last step" in a move, while the last input moved this unit's models.
    panel_.set_undo_step_available(undo_groups_.last_group_is_move_step(*session_));
    // D-185 (item 9): Enter and Space press the bar's main button, unless a card, notice or question answers them.
    panel_.set_keys(!waiting_for_dice() && !phase_notice_ && !round_summary_ && !notice_open_ && !open_sheet_ && !leaving_ && !stratagems_open_ &&
                    !end_warning_ &&
                    !menu_footer_shown() &&  // D-190 layout pass 2: Space fires the weapon choice
                    !drag_ && !deploy_drag_);  // part 23: Space, Z and A don't end or change a move while a model is held
    panel_.set_esc(!menu_open_ && !settings_focused_ && !esc_used_);
    panel_.set_you(human_side());
    if (deploying_human() && deploy_plan_) {  // M76 (D-082 part 2): placing a unit by hand
        draw_deploy_decision();
        return;
    }
    if (deploying_human()) {  // D-190 part 31: which unit first
        const DecisionPanel::DeployPick pick = panel_.draw_deploy_chooser(*session_);
        if (pick.sheet) open_sheet(*pick.sheet);
        if (pick.unit) choose_deploy_unit(*pick.unit);
        if (pick.auto_rest) auto_place_rest();
        return;
    }
    sync_dragged_card();
    const std::vector<core::GameAction> actions = panel_.draw(*session_, selected_model_, &board_);
    if (panel_.take_undo_step_request()) {
        undo_last();
        return;
    }
    if (const std::optional<core::UnitId> sheet = panel_.take_sheet_request()) open_sheet(*sheet);
    if (start_reserves_placement(actions)) return;  // M110 (D-112): an ingress move by hand
    if (panel_.take_cancel_request()) clear_selection();  // D-041
    if (panel_.take_quiet_request()) {  // D-282
        if (std::optional<QuietWindows> q = quiet_windows_for(session_->state(), session_->legal_offered())) {
            quiet_windows_.emplace_back(std::move(*q), session_->history().size());
        }
    }
    // D-038: ending the Shooting phase while a unit can still shoot asks first.
    const bool ends_shooting = std::any_of(actions.begin(), actions.end(), [](const core::GameAction& a) {
        return std::holds_alternative<core::action::EndShootStep>(a);
    });
    if (ends_shooting && settings_.warn_end_shooting && !units_that_can_still_shoot(session_->legal()).empty()) {
        end_warning_ = actions;
        open_end_warning_ = true;
        return;
    }
    submit_all(actions);
}

void App::auto_place_rest() {
    // Each of this side's set-ups from now on, at core's proposals, while it is its turn (one Undo group each); the other
    // side still decides its own.
    auto_deploy_[core::side_index(session_->pending()->side)] = true;
    auto_actions_as_group();
}

void App::draw_deploy_decision() {
    const std::optional<DeployPlan> shown = deploy_preview();  // the drag in progress, if any, is what is judged
    if (!shown) return;
    const std::vector<core::SetUpProblem> problems = deploy_check(*shown).problems;
    const core::UnitId unit = shown->unit();
    switch (panel_.draw_deploy(*session_, *shown, problems)) {
        case DecisionPanel::DeployRequest::None: break;
        case DecisionPanel::DeployRequest::Place: place_deploy(); break;
        case DecisionPanel::DeployRequest::AutoPlace:
            if (const auto a = deploy_choices(session_->legal(), unit).auto_place) submit(*a);
            break;
        case DecisionPanel::DeployRequest::CannotSetUp:
            if (const auto c = deploy_choices(session_->legal(), unit).cannot_set_up) submit(*c);
            break;
        case DecisionPanel::DeployRequest::AutoPlaceRest:
            auto_place_rest();
            break;
        case DecisionPanel::DeployRequest::Reset:
            deploy_drag_.reset();
            if (std::optional<DeployPlan> p = DeployPlan::start(session_->state(), unit)) deploy_plan_ = std::move(p);
            reasons_.clear();
            break;
        case DecisionPanel::DeployRequest::Ranks:  // D-181 (item 2)
            if (deploy_plan_) {
                deploy_drag_.reset();
                deploy_plan_->arrange_in_ranks(panel_.deploy_ranks(), 0.25f * core::MM_PER_INCH,
                                               deploy_plan_->ranks_home(state()));
            }
            break;
        case DecisionPanel::DeployRequest::Back:  // M110 (D-112): back to the decision (the unit stays in reserves)
            deploy_drag_.reset();
            deploy_plan_.reset();
            reasons_.clear();
            break;
    }
}

void App::submit_all(const std::vector<core::GameAction>& actions) {
    if (actions.size() == 1) {
        submit(actions.front());
        return;
    }
    if (!actions.empty()) submit_group(actions, true);
}

void App::draw_end_warning() {
    if (open_end_warning_) {
        ImGui::OpenPopup("Units can still shoot");
        open_end_warning_ = false;
    }
    const ImVec2 centre(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Units can still shoot", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        return;
    }
    std::string names;
    if (session_) {
        for (const core::UnitId id : units_that_can_still_shoot(session_->legal())) {
            const core::Unit* u = session_->state().find_unit(id);
            names += (names.empty() ? "" : ", ") + (u != nullptr ? u->name : "unit " + std::to_string(id.v));
        }
    }
    // Keeping the shots is the amber action, with Space: ending the phase is the one that can't be taken back.
    const float em = ImGui::GetFontSize();
    {
        const theme::FontScope font(theme::fonts().heading, 1.7f);
        ImGui::TextUnformatted("End the Shooting phase?");
    }
    ImGui::PushTextWrapPos(em * 24.0f);
    ImGui::Text("%s can still shoot at a target.", names.empty() ? "A unit" : names.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
    bool close = false;
    const ImVec2 size(std::round(em * 11.75f), std::round(ImGui::GetFrameHeight() * 1.6f));
    if (theme::quiet_button("End phase", size)) {
        const std::vector<core::GameAction> actions = end_warning_.value_or(std::vector<core::GameAction>{});
        end_warning_.reset();
        close = true;
        if (session_) submit_all(actions);
    }
    ImGui::SameLine(0.0f, std::round(em * 0.5f));
    if (theme::main_button("Keep shooting", "Space", size) || ImGui::IsKeyPressed(ImGuiKey_Escape) ||
        (!ImGui::IsWindowAppearing() && ImGui::IsKeyPressed(ImGuiKey_Space, false))) {
        end_warning_.reset();
        close = true;
    }
    ImGui::Checkbox("Warn me about this", &settings_.warn_end_shooting);
    if (close || !end_warning_) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::leave_game(Leave to) {
    if (session_ && would_lose_play(*session_, kept_steps_)) {
        leaving_ = to;
        open_leave_warning_ = true;
    } else {
        leave_now(to);
    }
}

void App::leave_now(Leave to) {
    leaving_.reset();
    if (to == Leave::MainMenu) menu_requested_ = true;
    else new_game();
}

void App::draw_leave_warning() {
    if (open_leave_warning_) {
        ImGui::OpenPopup("Leave this game?");
        open_leave_warning_ = false;
    }
    if (leaving_ && !ImGui::IsPopupOpen("Leave this game?")) leaving_.reset();  // closed unanswered: keep playing
    const ImVec2 centre(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Leave this game?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextUnformatted("What you played since the last save will be lost.");
    ImGui::Spacing();
    const std::optional<Leave> to = leaving_;
    bool leave = false;
    if (ImGui::Button("Save and leave")) {
        save_game();
        leave = session_ && !would_lose_play(*session_, kept_steps_);  // a failed save stays (the status says why)
        leaving_.reset();
    }
    theme::item_tooltip("Saves to %s first.", save_path_);
    ImGui::SameLine();
    if (ImGui::Button("Leave without saving")) leave = true;
    ImGui::SameLine();
    if (ImGui::Button("Keep playing") || ImGui::IsKeyPressed(ImGuiKey_Escape)) leaving_.reset();
    if (leave || !leaving_) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    if (leave && to) leave_now(*to);
}

void App::draw_victory() {
    if (victory_pending_ && !dice_.active() && session_ && session_->state().result) {
        ImGui::OpenPopup("##victory");
        victory_pending_ = false;
    }
    const ImVec2 centre(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("##victory", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        return;
    }
    const std::optional<GameOverText> text = session_ ? game_over_text(session_->state()) : std::nullopt;
    if (text) {
        const ImVec4 colour = text->winner ? to_imvec(side_color(*text->winner)) : theme::kText;
        theme::section("END OF THE BATTLE");  // look A (D-190, part 4)
        theme::heading(text->title.c_str(), 2.2f, colour);
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
        if (text->vp) ImGui::TextUnformatted(text->vp->c_str());          // D-084 (M86): both sides' VP
        if (text->points) ImGui::TextUnformatted(text->points->c_str());  // D-076 (M67): both totals
        ImGui::TextDisabled("%s", sentence(plain_text(text->reason)).c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();
    bool new_one = false;
    ImGui::PushStyleColor(ImGuiCol_Button, theme::kAmber);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.96f, 0.74f, 0.34f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kAmberDark);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kBg);
    if (ImGui::Button("New game")) new_one = true;
    ImGui::PopStyleColor(4);
    ImGui::SameLine();
    bool to_menu = false;
    if (ImGui::Button("Main menu")) to_menu = true;  // M38
    ImGui::SameLine();
    if (ImGui::Button("Close") || !text) ImGui::CloseCurrentPopup();
    if (new_one || to_menu) ImGui::CloseCurrentPopup();
    if (to_menu) menu_requested_ = true;
    ImGui::EndPopup();
    if (new_one) new_game();
}

void App::draw_reasons(float width) {
    ImGui::SetNextWindowPos(ImVec2(panel_width(), bar_height_));  // look A (D-190): over the board's top
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, ImGui::GetIO().DisplaySize.y * 0.4f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.32f, 0.08f, 0.08f, 0.94f));
    ImGui::Begin("##reasons", nullptr,
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar |
                     ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor();
    ImGui::TextColored(ImVec4(1, 0.6f, 0.6f, 1), "Not allowed:");
    ImGui::SameLine();
    if (ImGui::SmallButton("Dismiss")) reasons_.clear();
    // D-282: each reason wraps (BulletText doesn't), without its rule codes and with its units and models named as
    // the board names them ("model 13" before); the rule's own words stay in a tooltip.
    ImGui::PushTextWrapPos(width - ImGui::GetStyle().WindowPadding.x);
    for (const std::string& r : reasons_) {
        ImGui::Bullet();
        ImGui::SameLine();
        ImGui::TextUnformatted(sentence(plain_text(r)).c_str());
        if (ImGui::IsItemHovered()) theme::tooltip("%s", r.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
}

void App::draw_replay_controls() {
    // D-190 part 39: a replay's panel as the game's: what the step was in the player's words (as the log's headings), then
    // the controls: play, a step or a turn either way, and the slider.
    const std::size_t last = timeline_.size() - 1;
    const Frame& f = timeline_.frame(frame_);
    if (replay_playing_ && GetTime() >= replay_step_at_) {
        if (frame_ >= last) {
            replay_playing_ = false;
        } else {
            go_to(frame_ + 1);
            replay_step_at_ = GetTime() + kReplayStepSeconds;
        }
    }
    const float em = ImGui::GetFontSize();
    theme::section("REPLAY");
    {
        const theme::FontScope font(theme::fonts().heading, 1.6f);
        const std::string words = frame_ == 0 ? std::string("Start of the battle") : f.heading.empty() ? f.label : f.heading;
        ImGui::TextWrapped("%s", words.c_str());
    }
    if (state().pending) ImGui::TextDisabled("Next: %s", plain_text(decision_headline(state(), *state().pending)).c_str());
    ImGui::Spacing();
    const float gap = std::round(em * 0.5f);
    const float width = ImGui::GetContentRegionAvail().x;
    const float h = std::round(ImGui::GetFrameHeight() * 1.6f);
    const float half = std::floor((width - gap) * 0.5f);
    if (theme::main_button(replay_playing_ ? "Pause" : "Play", "Space", ImVec2(width, h))) toggle_replay();
    if (theme::quiet_button(std::string("Step back"), "\u2190", ImVec2(half, h)) && frame_ > 0) go_to(frame_ - 1);
    ImGui::SameLine(0.0f, gap);
    if (theme::quiet_button(std::string("Step on"), "\u2192", ImVec2(half, h))) go_to(frame_ + 1);
    if (theme::quiet_button(std::string("Previous turn"), "PgUp", ImVec2(half, h))) go_to(timeline_.previous_turn(frame_));
    ImGui::SameLine(0.0f, gap);
    if (theme::quiet_button(std::string("Next turn"), "PgDn", ImVec2(half, h))) go_to(timeline_.next_turn(frame_));
    ImGui::Spacing();
    int slider = static_cast<int>(frame_);
    const std::string format = "Step %d of " + std::to_string(last);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::SliderInt("##frame", &slider, 0, static_cast<int>(last), format.c_str())) go_to(static_cast<std::size_t>(slider));
    ImGui::TextDisabled("Home and End go to the start and the end, L opens the log.");
    ImGui::Spacing();
    if (theme::quiet_button(std::string("\u2190 Main menu"), "", ImVec2(width, h))) leave_game(Leave::MainMenu);
    ImGui::Spacing();
    ImGui::TextDisabled("%s", timeline_.source().c_str());
    if (!timeline_.error().empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kBad);
        ImGui::TextWrapped("The replay stops here: %s", plain_text(timeline_.error()).c_str());
        ImGui::PopStyleColor();
        theme::item_tooltip("%s", timeline_.error().c_str());
    }
}

void App::toggle_replay() {
    replay_playing_ = !replay_playing_;
    if (replay_playing_ && frame_ + 1 >= timeline_.size()) go_to(0);  // from the end: again from the start
    replay_step_at_ = GetTime() + kReplayStepSeconds;
}

std::size_t App::log_line_chars() const {
    const float avg = ImGui::CalcTextSize("abcdefghijklmnopqrstuvwxyz").x / 26.0f;
    const float width =
        log_drawer_width() - 3.0f * ImGui::GetStyle().WindowPadding.x - ImGui::GetStyle().ScrollbarSize;
    return static_cast<std::size_t>(std::max(20.0f, width / std::max(1.0f, avg)));
}

void App::refresh_log_cache() {
    // D-033: while dice show, the log stops before the roll's action, so it doesn't give the results away.
    std::size_t count = frame_ + 1;
    if (mode_ == Mode::Play) count = before_dice_ && dice_.active() ? log_before_dice_ : session_->log().size();
    const LogKey key{generation_, mode_, count, bot_log_.notes().size(), log_line_chars()};
    if (log_key_ == key) return;
    log_key_ = key;
    log_lines_.clear();
    // D-185 (the playability review's item 3): the log in the player's words: each step headed by its side and its
    // action as the button read, and each event without its rule code, with units and models named as on the board
    // (the frame's PlayerNames scope).
    const auto heading = [](const std::string& words, const std::string& label) {
        return "-- " + (words.empty() ? label : words);
    };
    const std::size_t chars = log_line_chars();
    const auto add_event = [&](const core::GameEvent& e) {
        bool first = true;
        for (std::string& part : ai::wrap_words(plain_text(format_event(e)), chars)) {
            log_lines_.push_back(LogLine{(first ? "" : "    ") + part});
            first = false;
        }
    };
    auto add_entry = [&](const std::string& label, const std::string& words, bool first,
                         const std::vector<core::GameEvent>& events) {
        if (!first) log_lines_.push_back(LogLine{heading(words, label), true});
        for (const auto& e : events) add_event(e);
    };
    if (mode_ == Mode::Play) {
        for (std::size_t i = 0; i < count; ++i) {
            log_lines_.push_back(LogLine{heading(session_->log()[i].heading, session_->log()[i].label), true});
            // M45: the bot's note for this action (a move's placements and commit share its start's note).
            if (const ai::BotLogNote* note = bot_log_.at(i)) {
                bool first = true;
                for (std::string& part : ai::wrap_words(plain_text(note->line), chars)) {
                    log_lines_.push_back(LogLine{(first ? "" : "    ") + part, false, note});
                    first = false;
                }
            }
            for (const auto& e : session_->log()[i].events) add_event(e);
        }
    } else {
        for (std::size_t f = 0; f <= frame_; ++f) {
            add_entry(timeline_.frame(f).label, timeline_.frame(f).heading, f == 0, timeline_.frame(f).events);
        }
    }
}

void App::draw_log_lines() {
    const int n = static_cast<int>(log_lines_.size());
    ImGuiListClipper clipper;  // only the visible lines are drawn
    clipper.Begin(n);
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const LogLine& line = log_lines_[static_cast<std::size_t>(i)];
            if (line.label) {
                ImGui::TextDisabled("%s", line.text.c_str());
            } else if (line.bot != nullptr) {
                draw_bot_log_line(line);
            } else {
                ImGui::TextUnformatted(line.text.c_str());
            }
        }
    }
}

void App::draw_bot_log_line(const LogLine& line) {
    const ai::BotLogNote& note = *line.bot;
    ImGui::TextColored(to_imvec(side_color(note.side)), "%s", line.text.c_str());
    if (theme::begin_item_tooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(plain_text(note.reason).c_str());  // D-185: no codes
        if (note.entries.size() > 1) ImGui::TextDisabled("%zu actions of one plan.", note.entries.size());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

const std::vector<StoryLine>& App::battle_log_now() {
    std::size_t count = frame_ + 1;
    if (mode_ == Mode::Play) count = before_dice_ && dice_.active() ? log_before_dice_ : session_->log().size();
    const std::pair<std::uint64_t, std::size_t> key{generation_, count};
    if (battle_log_key_ == key) return battle_log_;
    if (!battle_log_key_ || battle_log_key_->first != generation_) log_dice_open_.clear();
    battle_log_key_ = key;
    if (mode_ == Mode::Play) {
        battle_log_ = turn_story(state(), session_->log(), count, true);
        stationary_ = stationary_this_turn(session_->log(), count);
    } else {
        std::vector<LogEntry> entries;
        for (std::size_t f = 0; f < count; ++f) entries.push_back(LogEntry{timeline_.frame(f).label, timeline_.frame(f).events});
        battle_log_ = turn_story(state(), entries, count, true);
        stationary_ = stationary_this_turn(entries, count);
    }
    return battle_log_;
}

void App::draw_log_line(const StoryLine& line, std::size_t index, bool open_dice) {
    const float em = ImGui::GetFontSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float right = start.x + ImGui::GetContentRegionAvail().x;
    const float line_h = ImGui::GetTextLineHeight() * 1.2f;
    const float badge = em * 1.35f;
    // The square badge: the unit's number in its side's colour, or what the line is about.
    std::string mark;
    ImVec4 fill = theme::kLine;
    bool outline = false;
    const auto side_colour = [](std::optional<core::Side> side) {
        return !side ? theme::kLine : *side == core::Side::B ? theme::kSideB : theme::kSideA;
    };
    switch (line.kind) {
        case StoryKind::Unit: {
            const auto style = line.unit ? unit_style(state(), *line.unit) : std::nullopt;
            mark = style ? style->label : "";
            fill = side_colour(line.side);
            break;
        }
        case StoryKind::Stratagem: mark = "S"; fill = theme::kAmber; outline = true; break;
        case StoryKind::Rule: mark = "R"; fill = side_colour(line.side); outline = true; break;
        case StoryKind::Scoring: mark = "VP"; fill = theme::kBone; break;
        case StoryKind::CommandPoints: mark = "+"; fill = side_colour(line.side); break;
        case StoryKind::Dice: outline = true; break;
    }
    const ImVec2 b0(start.x, start.y);
    const ImVec2 b1(start.x + badge, start.y + badge);
    if (outline) {
        dl->AddRect(b0, b1, ImGui::GetColorU32(fill), 0.0f, 0, std::max(1.0f, em * 0.09f));
    } else {
        dl->AddRectFilled(b0, b1, ImGui::GetColorU32(fill));
    }
    {
        const theme::FontScope mono(theme::fonts().mono, mark.size() > 1 ? 0.72f : 0.85f);
        const ImVec2 size = ImGui::CalcTextSize(mark.c_str());
        dl->AddText(ImVec2(b0.x + (badge - size.x) * 0.5f, b0.y + (badge - size.y) * 0.5f),
                    ImGui::GetColorU32(outline ? fill : theme::kBg), mark.c_str());
    }
    // The sentence, wrapped by hand: its first part is bold, and "dice" ends it.
    const float left = start.x + em * 2.1f;
    float x = left;
    float y = start.y + (badge - ImGui::GetTextLineHeight()) * 0.5f;
    const float space = ImGui::CalcTextSize(" ").x;
    for (std::size_t i = 0; i < line.text.size();) {
        const std::size_t end = std::min(line.text.find(' ', i), line.text.size());
        const std::string word = line.text.substr(i, end - i);
        const theme::FontScope font(i < line.bold ? theme::fonts().bold : theme::fonts().text);
        const float width = ImGui::CalcTextSize(word.c_str()).x;
        if (x > left && x + width > right) {
            x = left;
            y += line_h;
        }
        const ImVec4 colour = line.open ? theme::kAmber : line.kind == StoryKind::Scoring && i < line.bold ? theme::kBone : theme::kText;
        dl->AddText(ImVec2(x, y), ImGui::GetColorU32(colour), word.c_str());
        x += width + space;
        i = end + 1;
    }
    const bool shown = !line.dice.empty() && open_dice;
    if (!line.dice.empty()) {
        const float width = ImGui::CalcTextSize("dice").x + em * 0.7f;
        if (x + width > right) {
            x = left;
            y += line_h;
        }
        const float s = em * 0.26f;
        const ImVec2 c(x + s, y + ImGui::GetTextLineHeight() * 0.55f);
        const ImU32 dim = ImGui::GetColorU32(theme::kTextDim);
        if (shown) {
            dl->AddTriangleFilled(ImVec2(c.x - s, c.y - s * 0.6f), ImVec2(c.x + s, c.y - s * 0.6f), ImVec2(c.x, c.y + s), dim);
        } else {
            dl->AddTriangleFilled(ImVec2(c.x - s * 0.6f, c.y - s), ImVec2(c.x + s, c.y), ImVec2(c.x - s * 0.6f, c.y + s), dim);
        }
        dl->AddText(ImVec2(x + em * 0.7f, y), dim, "dice");
    }
    const float bottom = std::max(b1.y, y + line_h);
    ImGui::PushID(static_cast<int>(index));
    if (ImGui::InvisibleButton("##line", ImVec2(std::max(1.0f, right - start.x), bottom - start.y)) && !line.dice.empty()) {
        log_dice_open_[index] = !open_dice;
    }
    ImGui::PopID();
    if (ImGui::IsItemHovered()) {
        if (!line.dice.empty()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        // M45: why the bot did it.
        const ai::BotLogNote* note = mode_ == Mode::Play ? bot_log_.at(line.entry) : nullptr;
        if (note != nullptr && theme::begin_tooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
            ImGui::TextDisabled("Why the bot did it");
            ImGui::TextUnformatted(plain_text(note->reason).c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    if (shown) {
        const theme::FontScope mono(theme::fonts().mono, 0.85f);
        const float pad = em * 0.6f;
        const float gap = em * 0.25f;
        const float wrap = std::max(1.0f, right - left - 2.0f * pad);
        float height = 2.0f * pad - gap;
        float width = 0.0f;
        for (const std::string& d : line.dice) {
            const ImVec2 size = ImGui::CalcTextSize(d.c_str(), nullptr, false, wrap);
            height += size.y + gap;
            width = std::max(width, size.x);
        }
        const ImVec2 box(left, ImGui::GetCursorScreenPos().y);
        dl->AddRectFilled(box, ImVec2(box.x + width + 2.0f * pad, box.y + height), ImGui::GetColorU32(theme::kRaised));
        float at = box.y + pad;
        for (const std::string& d : line.dice) {
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(left + pad, at), ImGui::GetColorU32(theme::kText),
                        d.c_str(), nullptr, wrap);
            at += ImGui::CalcTextSize(d.c_str(), nullptr, false, wrap).y + gap;
        }
        ImGui::Dummy(ImVec2(1.0f, height));
    }
    const ImVec2 rule = ImGui::GetCursorScreenPos();
    dl->AddLine(rule, ImVec2(right, rule.y), ImGui::GetColorU32(theme::kLine));
    ImGui::Dummy(ImVec2(1.0f, em * 0.25f));
}

void App::draw_log_story(StoryFilter filter) {
    const std::vector<StoryLine>& lines = battle_log_now();
    const core::Side them = core::opponent(human_side().value_or(core::Side::A));
    std::string heading;
    bool first_dice = true;
    bool any = false;
    for (std::size_t i = lines.size(); i-- > 0;) {
        const StoryLine& line = lines[i];
        if (!story_shows(line, filter, them)) continue;
        any = true;
        std::string now = story_heading(line, human_side());
        if (now != heading) {
            heading = std::move(now);
            ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.3f));
            theme::section(heading.c_str());
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y),
                                                ImGui::GetColorU32(theme::kLine));
            ImGui::Dummy(ImVec2(1.0f, ImGui::GetFontSize() * 0.25f));
        }
        // The newest rolls are open, every roll under "Dice"; a click opens or closes one.
        const bool open = filter == StoryFilter::Dice || (first_dice && !line.dice.empty());
        if (!line.dice.empty()) first_dice = false;
        const auto clicked = log_dice_open_.find(i);
        draw_log_line(line, i, clicked != log_dice_open_.end() ? clicked->second : open);
    }
    if (!any) ImGui::TextDisabled("Nothing yet.");
}

void App::draw_logs() {
    const float em = ImGui::GetFontSize();
    ImGui::AlignTextToFramePadding();
    {
        const theme::FontScope font(theme::fonts().heading, 1.1f);
        ImGui::TextUnformatted("BATTLE LOG");
    }
    ImGui::SameLine(ImGui::GetContentRegionMax().x - em * 5.6f);
    if (theme::quiet_button("Close", "L", ImVec2(em * 5.6f, std::round(ImGui::GetFrameHeight() * 1.1f)))) log_window_ = false;
    // The filters, wrapped where they don't fit.
    const std::string theirs = human_side() ? "Their turns" : side_name(core::Side::B) + "'s turns";
    const std::array<std::pair<std::string, std::optional<StoryFilter>>, 6> filters{{{"All", StoryFilter::All},
                                                                                    {"Dice", StoryFilter::Dice},
                                                                                    {"Stratagems & rules", StoryFilter::Rules},
                                                                                    {"Scoring", StoryFilter::Scoring},
                                                                                    {theirs, StoryFilter::TheirTurns},
                                                                                    {"Every step", std::nullopt}}};
    const float gap = std::round(em * 0.35f);
    for (std::size_t i = 0; i < filters.size(); ++i) {
        const auto& [label, filter] = filters[i];
        const bool on = log_filter_ == filter;
        const float width = std::round(ImGui::CalcTextSize(label.c_str()).x + em * 1.2f);
        if (i > 0) {
            ImGui::SameLine(0.0f, gap);
            if (ImGui::GetCursorPosX() + width > ImGui::GetContentRegionMax().x) ImGui::NewLine();
        }
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, on ? theme::kText : theme::kLine);
        ImGui::PushStyleColor(ImGuiCol_Text, on ? theme::kText : theme::kTextDim);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        if (ImGui::Button(label.c_str(), ImVec2(width, 0.0f))) {
            log_filter_ = filter;
            scroll_log_ = true;
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        if (!filter) theme::item_tooltip("Every step the game took, with the bot's notes, oldest first.");
    }
    ImGui::BeginChild("##log_lines");
    if (log_filter_) {
        draw_log_story(*log_filter_);
        if (scroll_log_) ImGui::SetScrollY(0.0f);  // the newest is at the top
    } else {
        refresh_log_cache();
        draw_log_lines();
        if (scroll_log_) ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    scroll_log_ = false;
}

}  // namespace wh40k::client::app
