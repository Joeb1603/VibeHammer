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
    const float bar_bottom = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, bar_bottom + ImGui::GetStyle().ItemSpacing.y));
    if (ImGui::BeginTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void App::draw_watch_buttons() {
    BotSpeed& speed = settings_.bot_speed;
    if (ImGui::Button("Step")) watch_.apply(WatchCommand::Step, speed);
    bar_tooltip("The bot's next action now, also while paused; with the bot's dice showing, its next roll "
                "(key N). Pause the bots in the sidebar (key P).");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
    int index = static_cast<int>(speed);
    if (ImGui::Combo("Bot speed", &index, "Slow\0Normal\0Fast\0Instant\0")) speed = static_cast<BotSpeed>(index);
    bar_tooltip("Changes the bot's pace at once (keys + and -). Slow is three times as long as Normal.");
}

void App::draw_watch_bar() {
    draw_watch_buttons();
    ImGui::SameLine();
    chip("Watching bot vs bot", ImVec4(0.30f, 0.33f, 0.40f, 1.0f));
    // Look A (D-190, part 4): the status on its own line, so the column doesn't cut it off.
    const std::string status =
        session_->state().result ? std::string("Game over") : watch_status(watch_, settings_.bot_speed);
    if (watch_.paused()) {
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", status.c_str());
    } else {
        ImGui::TextDisabled("%s", status.c_str());
    }
    ImGui::Separator();
}

void App::bot_reason_text(const char* prefix, const std::string& reason) {
    // D-185: the bot's reasons without their codes ("D-081 (M77): ..."), its units named as on the board.
    const std::string words = plain_text(reason);
    const std::string text = std::string(prefix) + ai::short_reason(words);
    ImGui::TextWrapped("%s", text.c_str());
    bar_tooltip(words.c_str());  // M48: after a longer rest, below the bar
}

void App::draw_bot_thinking() {
    const core::Side side = session_->pending()->side;
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    const std::string tag = "Bot (" + session_->state().side(side).name + ")";
    chip(tag.c_str(), to_imvec(side_color(side)));
    ImGui::SameLine(0.0f, ImGui::GetFontSize() * 0.6f);
    ImGui::AlignTextToFramePadding();
    if (driver_.stopped()) {
        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.5f, 1.0f), "has stopped");
    } else {
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", watch_.paused() ? "is paused" : "is thinking...");
    }
    ImGui::PopFont();
    if (!watching()) draw_watch_buttons();  // in bot vs bot they are on the watch bar
    const std::optional<std::string> next = driver_.pending_reason();
    if (driver_.stopped()) {
        std::string text;
        for (const std::string& r : driver_.stop_reasons()) text += (text.empty() ? "" : "; ") + r;
        if (!text.empty()) ImGui::TextWrapped("%s", text.c_str());
    } else if (next) {
        bot_reason_text("Next: ", *next);  // M45: short, the full reason as a tooltip
    } else if (!bot_reason_.empty()) {
        bot_reason_text("Last: ", bot_reason_);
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

void App::draw_decision() {
    if (deploying_human() && deploy_plan_) {  // M76 (D-082 part 2): placing a unit by hand
        draw_deploy_decision();
        return;
    }
    // D-039: "Undo last step" in a move, while the last input moved this unit's models.
    panel_.set_undo_step_available(undo_groups_.last_group_is_move_step(*session_));
    // D-185 (item 9): Enter and Space press the bar's main button, unless a card, notice or question answers them.
    panel_.set_keys(!waiting_for_dice() && !phase_notice_ && !round_summary_ && !notice_open_ && !leaving_ &&
                    !menu_footer_shown() &&  // D-190 layout pass 2: Space fires the weapon choice
                    !drag_);  // part 23: Space, Z and A don't end or change a move while a model is held
    panel_.set_esc(!menu_open_ && !settings_focused_);
    panel_.set_you(human_side());
    const std::vector<core::GameAction> actions = panel_.draw(*session_, selected_model_, &board_);
    if (panel_.take_undo_step_request()) {
        undo_last();
        return;
    }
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

void App::draw_deploy_decision() {
    const std::optional<DeployPlan> shown = deploy_preview();  // the drag in progress, if any, is what is judged
    if (!shown) return;
    const std::vector<core::SetUpProblem> problems = deploy_check(*shown).problems;
    const core::UnitId unit = shown->unit();
    const core::Side side = session_->pending()->side;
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
            // Each of this side's set-ups from now on, at core's proposals, while it is its turn (one Undo group
            // each); the other side still decides its own.
            auto_deploy_[core::side_index(side)] = true;
            auto_actions_as_group();
            break;
        case DecisionPanel::DeployRequest::Reset:
            deploy_drag_.reset();
            if (std::optional<DeployPlan> p = DeployPlan::start(session_->state(), unit)) deploy_plan_ = std::move(p);
            reasons_.clear();
            break;
        case DecisionPanel::DeployRequest::Ranks:  // D-181 (item 2)
            if (deploy_plan_) {
                deploy_drag_.reset();
                // The front towards the battlefield's centre: north or south, or east or west on a map whose
                // zones are on the short edges.
                const core::Position middle{state().battlefield.width_mm * 0.5f, state().battlefield.depth_mm * 0.5f,
                                            0.0f};
                deploy_plan_->arrange_in_ranks(panel_.deploy_ranks(), 0.25f * core::MM_PER_INCH, middle);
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
    if (!ImGui::BeginPopupModal("Units can still shoot", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    std::string names;
    if (session_) {
        for (const core::UnitId id : units_that_can_still_shoot(session_->legal())) {
            const core::Unit* u = session_->state().find_unit(id);
            names += (names.empty() ? "" : ", ") + (u != nullptr ? u->name : "unit " + std::to_string(id.v));
        }
    }
    ImGui::Text("%s can still shoot at a target.", names.empty() ? "A unit" : names.c_str());
    ImGui::TextUnformatted("End the Shooting phase anyway?");
    ImGui::Spacing();
    bool close = false;
    if (ImGui::Button("End phase")) {
        const std::vector<core::GameAction> actions = end_warning_.value_or(std::vector<core::GameAction>{});
        end_warning_.reset();
        close = true;
        if (session_) submit_all(actions);
    }
    ImGui::SameLine();
    if (ImGui::Button("Keep shooting") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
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
    ImGui::SetItemTooltip("Saves to %s first.", save_path_);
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
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", r.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
}

void App::draw_replay_controls() {
    const std::size_t last = timeline_.size() - 1;
    if (ImGui::Button("|<")) go_to(0);
    ImGui::SameLine();
    if (ImGui::Button("<") && frame_ > 0) go_to(frame_ - 1);
    ImGui::SameLine();
    if (ImGui::Button(">")) go_to(frame_ + 1);
    ImGui::SameLine();
    if (ImGui::Button(">|")) go_to(last);
    ImGui::SameLine();
    ImGui::Text("%zu / %zu", frame_, last);
    ImGui::SameLine();
    int slider = static_cast<int>(frame_);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::SliderInt("##frame", &slider, 0, static_cast<int>(last))) go_to(static_cast<std::size_t>(slider));
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", timeline_.frame(frame_).label.c_str());
    ImGui::PopFont();
    std::string info = timeline_.source();
    if (state().pending) info += "  |  Waiting for: " + core::describe(state(), *state().pending);  // M61
    ImGui::TextDisabled("%s", info.c_str());
    if (!timeline_.error().empty()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", timeline_.error().c_str());
    }
}

std::size_t App::log_line_chars() const {
    const float avg = ImGui::CalcTextSize("abcdefghijklmnopqrstuvwxyz").x / 26.0f;
    const float width =
        panel_width() - 3.0f * ImGui::GetStyle().WindowPadding.x - ImGui::GetStyle().ScrollbarSize;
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
    const auto event_line = [](const core::GameEvent& e) {
        return LogLine{plain_text(format_event(e)), false, is_roll_event(e)};
    };
    auto add_entry = [&](const std::string& label, const std::string& words, bool first,
                         const std::vector<core::GameEvent>& events) {
        if (!first) log_lines_.push_back(LogLine{heading(words, label), true, false});
        for (const auto& e : events) log_lines_.push_back(event_line(e));
    };
    if (mode_ == Mode::Play) {
        const std::size_t chars = log_line_chars();
        for (std::size_t i = 0; i < count; ++i) {
            log_lines_.push_back(LogLine{heading(session_->log()[i].heading, session_->log()[i].label), true, false});
            // M45: the bot's note for this action (a move's placements and commit share its start's note).
            if (const ai::BotLogNote* note = bot_log_.at(i)) {
                bool first = true;
                for (std::string& part : ai::wrap_words(plain_text(note->line), chars)) {
                    log_lines_.push_back(LogLine{(first ? "" : "    ") + part, false, false, note});
                    first = false;
                }
            }
            for (const auto& e : session_->log()[i].events) log_lines_.push_back(event_line(e));
        }
    } else {
        for (std::size_t f = 0; f <= frame_; ++f) {
            add_entry(timeline_.frame(f).label, timeline_.frame(f).heading, f == 0, timeline_.frame(f).events);
        }
    }
    dice_lines_.clear();
    for (std::size_t i = 0; i < log_lines_.size(); ++i) {
        if (log_lines_[i].roll) dice_lines_.push_back(i);
    }
}

void App::draw_log_lines(bool dice_only) {
    const int n = static_cast<int>(dice_only ? dice_lines_.size() : log_lines_.size());
    ImGuiListClipper clipper;  // only the visible lines are drawn
    clipper.Begin(n);
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const LogLine& line = log_lines_[dice_only ? dice_lines_[static_cast<std::size_t>(i)]
                                                       : static_cast<std::size_t>(i)];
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
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(plain_text(note.reason).c_str());  // D-185: no codes
        if (note.entries.size() > 1) ImGui::TextDisabled("%zu actions of one plan.", note.entries.size());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void App::draw_logs() {
    refresh_log_cache();
    if (ImGui::BeginTabBar("logs")) {
        for (const bool dice : {false, true}) {
            if (ImGui::BeginTabItem(dice ? "Dice" : "Events")) {
                ImGui::BeginChild(dice ? "dice" : "events");
                draw_log_lines(dice);
                if (scroll_log_) ImGui::SetScrollHereY(1.0f);
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }
    scroll_log_ = false;
}

}  // namespace wh40k::client::app
