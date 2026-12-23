// App's fixed layout (D-028): the click menu, the phase bar, the sidebar and its panels. D-024: the client reads core
// and changes the game only through GameSession.

#include "app.hpp"

namespace wh40k::client::app {

bool App::menu_entry(const MenuEntry& e) {
    const std::string forecast = e.forecast ? (e.best ? "Best here. " : "") + forecast_text(*e.forecast) : std::string();
    if (e.detail.empty() && e.effects.empty() && forecast.empty()) {
        const bool clicked = ImGui::Selectable(e.label.c_str());
        help_tooltip_for_last_item(e.help);
        return clicked;
    }
    const float spacing = ImGui::GetTextLineHeightWithSpacing();
    const std::size_t lines = 1 + (e.detail.empty() ? 0 : 1) + (forecast.empty() ? 0 : 1) + e.effects.size();
    float width = ImGui::CalcTextSize(e.label.c_str()).x;
    width = std::max(width, ImGui::CalcTextSize(e.detail.c_str()).x);
    width = std::max(width, ImGui::CalcTextSize(forecast.c_str()).x);
    for (const EffectLine& l : e.effects) width = std::max(width, ImGui::CalcTextSize(("+ " + l.text).c_str()).x);
    const ImVec2 start = ImGui::GetCursorPos();
    const float height = spacing * static_cast<float>(lines) - ImGui::GetStyle().ItemSpacing.y;
    const bool clicked = ImGui::Selectable("##entry", false, ImGuiSelectableFlags_None, ImVec2(width, height));
    help_tooltip_for_last_item(e.help);
    const ImVec2 end = ImGui::GetCursorPos();
    ImGui::SetCursorPos(start);
    ImGui::TextUnformatted(e.label.c_str());
    if (!e.detail.empty()) ImGui::TextDisabled("%s", e.detail.c_str());
    if (!forecast.empty()) {  // D-160: the expected outcome at the target, green on the best choice
        ImGui::TextColored(e.best ? ImVec4(0.45f, 0.95f, 0.45f, 1.0f) : ImVec4(0.8f, 0.8f, 0.6f, 1.0f), "%s",
                           forecast.c_str());
    }
    draw_effect_lines(e.effects);
    ImGui::SetCursorPos(end);
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    return clicked;
}

void App::draw_unit_menu() {
    if (cli_menu_frames_ > 0 && --cli_menu_frames_ == 0 && !menu_.empty()) open_menu_ = true;  // --click-units
    if (open_menu_) {
        ImGui::OpenPopup("##unit_menu");
        open_menu_ = false;
    }
    if (cli_menu_at_anchor_ && menu_anchor_) {  // --click-units (M63): at the unit, as a click there would
        const Vector2 at = camera_.to_screen(*menu_anchor_);
        ImGui::SetNextWindowPos(ImVec2(at.x, at.y));
    }
    if (!ImGui::BeginPopup("##unit_menu")) {
        if (!menu_.empty() && cli_menu_frames_ == 0) {
            menu_.clear();  // closed by a click off it, or Esc
            menu_anchor_.reset();
            cli_menu_at_anchor_ = false;
            menu_unit_.reset();
            tidy_selection();  // D-043
        }
        return;
    }
    std::optional<MenuEntry> picked;
    for (std::size_t i = 0; i < menu_.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (menu_[i].custom || menu_[i].cancel) ImGui::Separator();
        if (menu_entry(menu_[i])) picked = menu_[i];
        ImGui::PopID();
    }
    ImGui::EndPopup();
    if (picked) {
        menu_.clear();
        menu_anchor_.reset();
        cli_menu_at_anchor_ = false;
        if (picked->cancel) clear_selection();  // D-041: as before the click
        menu_unit_.reset();
        apply(board_.choose(state(), *picked));
        tidy_selection();  // D-043
    }
}

void App::draw_ui() {
    const float w = static_cast<float>(GetScreenWidth());
    const float h = static_cast<float>(GetScreenHeight());
    if (has_view()) draw_unit_menu();
    if (has_view()) {
        draw_phase_window(w);
        draw_action_window(w, h);
        if (!reasons_.empty()) draw_reasons(w - panel_width());
    }
    ImGui::SetNextWindowPos(ImVec2(w - panel_width(), 0.0f));
    ImGui::SetNextWindowSize(ImVec2(panel_width(), h));
    ImGui::Begin("##sidebar", nullptr, kFixed);
    draw_sidebar();
    ImGui::End();
    if (has_view()) draw_datasheets();  // D-034
    if (has_view() && log_window_) draw_log_window();  // D-185 (item 3)
    if (controls_open_) draw_controls_window();       // D-185 (item 9)
    if (mode_ == Mode::Play && notice_open_) draw_notice();  // M145 (D-147)
    if (has_view() && !notice_open_) draw_decision_cards();  // M153 (D-155)
    // D-181 (item 4): the roll box goes beside the board.
    if (has_view()) {
        const Vector2 a = camera_.to_screen(0.0f, 0.0f);
        const Vector2 b = camera_.to_screen(state().battlefield.width_mm, state().battlefield.depth_mm);
        dice_.set_board(Rectangle{std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)});
    }
    set_up_hover();
    // D-183: while "Leave this game?" asks, nothing else pops up: a dice card, a notice or the round summary takes the
    // focus when it is drawn, which would close the question, and Enter or Space would answer it behind.
    const bool asking = leaving_.has_value();
    draw_dice_popups(asking);
    draw_window_prompts(asking);
    draw_twin_linked_popup(asking);
    if (mode_ == Mode::Play && !asking) {
        draw_end_warning();  // D-038
        draw_victory();
        if (!dice_.active() && round_summary_) {
            draw_round_summary();  // D-181 (item 9): before the next round's first notice
        } else if (!dice_.active()) {
            draw_phase_notice();  // D-181 (item 5): after the last card of the phase before
        }
    }
    draw_leave_warning();  // D-183: from a replay too, while a game waits behind it
}

void App::draw_phase_window(float w) {
    const ImGuiStyle& style = ImGui::GetStyle();
    const float bar = ImGui::GetFrameHeightWithSpacing() * 2.0f + style.WindowPadding.y * 2.0f;
    if (bar != bar_height_) {
        bar_height_ = bar;
        fit_pending_ = true;
    }
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(w - panel_width(), bar_height_));
    ImGui::Begin("##phasebar", nullptr, kFixed | ImGuiWindowFlags_NoScrollbar);
    draw_phase_bar();
    ImGui::End();
}

void App::draw_action_window(float w, float h) {
    const ImGuiStyle& style = ImGui::GetStyle();
    // D-030: the action bar under the phase bar. A fixed height (long content goes in popups and
    // tooltips) so the board never refits while a decision is made. M70: four rows (three and a half
    // before), measured to hold the casualty decision at the default window size: the 1.25x headline, a
    // three-line hint and the "Damage left to allocate" box.
    const float action = ImGui::GetFrameHeightWithSpacing() * 4.0f + style.WindowPadding.y * 2.0f;
    if (action != action_height_) {
        action_height_ = action;
        fit_pending_ = true;
    }
    ImGui::SetNextWindowPos(ImVec2(0.0f, bar_height_));
    const bool grows = mode_ == Mode::Play && board_.custom_editor();
    ImGuiWindowFlags action_flags = kFixed;
    if (grows) {
        // D-031, D-032: a custom shot or fight may need more rows; the bar then overlays the board's top
        // instead of resizing it, so the board doesn't refit.
        ImGui::SetNextWindowSizeConstraints(ImVec2(w - panel_width(), action_height_),
                                            ImVec2(w - panel_width(), h * 0.45f));
        action_flags |= ImGuiWindowFlags_AlwaysAutoResize;
    } else {
        ImGui::SetNextWindowSize(ImVec2(w - panel_width(), action_height_));
    }
    // D-030: outlined and tinted in the colour of the side that must act now (01.03), so it is
    // obvious whose input the game is waiting for.
    ImVec4 bg(0.13f, 0.14f, 0.17f, 1.0f);
    const std::optional<core::Side> acting = action_side();
    const bool deciding = acting.has_value();
    if (deciding) {
        const ImVec4 c = to_imvec(side_color(*acting));
        constexpr float kTint = 0.22f;
        bg = ImVec4(bg.x + (c.x - bg.x) * kTint, bg.y + (c.y - bg.y) * kTint, bg.z + (c.z - bg.z) * kTint, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Border, c);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 3.0f * ui_scale());
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, bg);
    ImGui::Begin("##actionbar", nullptr, action_flags);
    ImGui::PopStyleColor();
    if (deciding) {
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
    draw_action_content();
    action_drawn_height_ = ImGui::GetWindowHeight();
    ImGui::End();
}

std::optional<core::Side> App::action_side() const {
    std::optional<core::Side> acting;
    if (mode_ == Mode::Play) {
        if (const DiceCard* card = dice_.current()) {
            acting = card->roller;
        } else if (state().pending) {
            acting = state().pending->side;  // D-095: a pre-roll card's roller is the pending side
        }
    }
    return acting;
}

void App::draw_action_content() {
    if (mode_ == Mode::Play) {
        if (watching()) draw_watch_bar();  // M45: always there in bot vs bot
        if (const DiceCard* card = dice_.current()) {
            // D-033: the next decision waits for the dice pop-ups. D-096: the last card may carry a window.
            draw_rolling(*card, card_has_window(*card)
                                    ? "Keep the roll, or pick a die and use Command Re-roll, in the pop-up."
                                    : nullptr);
        } else if (const std::optional<DiceCard> prompt = roll_prompt_card()) {
            draw_rolling(*prompt);  // D-095: the roll waits for the Roll button on its card
        } else if (const std::optional<DiceCard> before = window_prompt_card()) {
            draw_rolling(*before, "Roll, or use Insane Bravery, in the pop-up.");  // D-096
        } else if (bot_deciding()) {
            draw_bot_thinking();  // D-054
        } else {
            draw_decision();
        }
    } else {
        draw_replay_controls();
    }
}

void App::set_up_hover() {
    if (!hover_set_) {  // D-181 section 10: one-sentence summaries on hover
        auto hover = [this](std::string_view text) {
            return session_ ? summaries_.for_name(state(), text) : std::string();
        };
        dice_.set_hover(hover);
        panel_.set_hover(hover);
        hover_set_ = true;
    }
}

void App::draw_dice_popups(bool asking) {
    // D-033: the dice pop-up, over everything else.
    if (has_view() && mode_ == Mode::Play && !asking) {
        // D-096 (M95): the rolled card of a roll a human's window waits after carries the window's buttons.
        StratagemPicks* picks = card_window_picks();
        if (const auto answer = dice_.draw(board_area(), ui_scale(), bot_dice_pace(), picks)) submit_window_answer(*answer);
    }
    // D-095 (M94): a human's roll before it is made: its card face down, with the Roll button.
    if (has_view() && !end_warning_ && !asking) {
        if (const std::optional<DiceCard> prompt = roll_prompt_card()) {
            if (dice_.draw_prompt(board_area(), ui_scale(), *prompt)) {
                const auto& d = std::get<core::decision::RollDice>(session_->pending()->kind);
                submit_roll(core::action::RollDice{d.roll, d.unit});
            }
        }
    }
}

void App::draw_window_prompts(bool asking) {
    // D-096 (M95): a human's window. Before a roll (Insane Bravery), on the roll's face-down card; after a roll whose
    // card isn't showing, in the window's pop-up.
    if (has_view() && mode_ == Mode::Play && session_ && !end_warning_ && !asking && !bot_deciding()) {
        if (const std::optional<DiceCard> before = window_prompt_card()) {
            if (StratagemPicks* picks = panel_.stratagem_picks(*session_)) {
                const WindowPromptChoice choice = dice_.draw_window_prompt(board_area(), ui_scale(), *before, *picks);
                if (choice == WindowPromptChoice::Stratagem) {
                    if (const auto bravery = picks->insane_bravery()) submit(*bravery);
                } else if (choice == WindowPromptChoice::Roll && submit_one(core::action::DeclineStratagems{})) {
                    // Roll: the window declined, then the roll made, as the pre-roll card's Roll makes it.
                    if (core::roll_pending(session_->state()) && !session_->auto_roll(session_->pending()->side)) {
                        const auto& d = std::get<core::decision::RollDice>(session_->pending()->kind);
                        submit_roll(core::action::RollDice{d.roll, d.unit});
                    } else {
                        run_auto_actions_now();
                    }
                }
            }
        } else if (const DiceCard* card = window_popup_card()) {
            if (StratagemPicks* picks = take_cli_picks(panel_.stratagem_picks(*session_))) {
                if (const auto answer = dice_.draw_window(board_area(), ui_scale(), *card, *picks)) {
                    submit_window_answer(*answer);
                }
            }
        }
    }
}

void App::draw_twin_linked_popup(bool asking) {
    // M61 (D-072): the [TWIN-LINKED] re-roll pop-up, once the dice have been shown, for a human's decision.
    if (has_view() && mode_ == Mode::Play && session_ && !dice_.active() && !bot_deciding() && !end_warning_ && !asking) {
        if (RerollPicks* picks = panel_.reroll_picks(*session_)) {
            for (const std::size_t i : cli_dice_picks_) picks->toggle(i);  // --pick-dice: once, as clicks
            cli_dice_picks_.clear();
            if (const auto chosen = draw_reroll_popup(board_area(), ui_scale(), state(), *picks)) submit(*chosen);
        }
    }
}

ImVec4 App::to_imvec(Color c, float alpha) {
    return ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, alpha);
}

void App::unit_swatch(core::UnitId id) {
    const auto style = unit_style(state(), id);
    if (!style || style->label.empty()) return;
    const float em = ImGui::GetTextLineHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + em, p.y + em), ImGui::GetColorU32(to_imvec(to_color(style->tint))), 2.0f);
    const ImVec2 t = ImGui::CalcTextSize(style->label.c_str());
    const ImVec2 at(p.x + (em - t.x) * 0.5f, p.y + (em - t.y) * 0.5f);
    dl->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 255), style->label.c_str());
    dl->AddText(at, IM_COL32(255, 255, 255, 255), style->label.c_str());
    ImGui::Dummy(ImVec2(em, em));
    ImGui::SameLine();
}

void App::chip(const char* label, ImVec4 colour) {
    ImGui::PushStyleColor(ImGuiCol_Button, colour);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colour);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, colour);
    ImGui::Button(label);
    ImGui::PopStyleColor(3);
}

void App::draw_phase_bar() {
    const core::GameState& s = state();
    const PhaseTrack t = phase_track(s);
    const float gap = ImGui::GetFontSize() * 1.5f;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(round_text(t).c_str());  // D-081, D-108
    if (t.result) {
        ImGui::SameLine(0.0f, gap);
        ImGui::TextColored(ImVec4(0.5f, 1, 0.5f, 1), "Game over: %s", t.result->c_str());
        return;
    }
    if (t.turn) {
        ImGui::SameLine(0.0f, gap);
        const std::string turn = side_name(*t.turn) + "'s turn: " + s.side(*t.turn).name;
        chip(turn.c_str(), to_imvec(side_color(*t.turn)));
    }
    // The phase track: done phases dimmed, the current one highlighted in the turn side's colour.
    ImGui::SameLine(0.0f, gap);
    for (std::size_t i = 0; i < kTurnPhases.size(); ++i) {
        if (i > 0) {
            ImGui::SameLine();
            ImGui::TextDisabled(">");
            ImGui::SameLine();
        }
        const std::string name(core::phase_name(kTurnPhases[i]));
        if (t.phase_index && i == *t.phase_index) {
            chip(name.c_str(), to_imvec(side_color(t.turn.value_or(core::Side::A))));
        } else if (t.phase_index && i < *t.phase_index) {
            ImGui::TextDisabled("%s", name.c_str());
        } else {
            ImGui::TextUnformatted(name.c_str());
        }
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Step:");
    ImGui::SameLine();
    ImGui::TextUnformatted(plain_text(t.step).c_str());  // D-181: no rule code
    if (t.waiting_for) {
        ImGui::SameLine(0.0f, gap);
        const std::string waiting = "Waiting for " + side_name(*t.waiting_for);
        chip(waiting.c_str(), to_imvec(side_color(*t.waiting_for), 0.85f));
    }
    ImGui::SameLine(0.0f, gap);
    ImGui::TextDisabled("CP: Side A %d, Side B %d", s.command_points[0], s.command_points[1]);
}

void App::draw_log_window() {
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 42.0f, em * 26.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 20.0f, em * 10.0f), ImVec2(FLT_MAX, FLT_MAX));
    if (ImGui::Begin("Log", &log_window_)) draw_logs();
    ImGui::End();
}

void App::draw_sidebar() {
    draw_toolbar();
    if (!has_view()) {
        draw_files();
        return;
    }
    const float frame = ImGui::GetFrameHeightWithSpacing();
    // D-030: the decision (or the replay controls) is in the action bar over the board.
    // M133 (D-135): the Mission panel, first in a mission-pack game (its cards are the game's VP), else after Game.
    const std::optional<MissionPanelView> mission = mission_panel_view(state());
    const bool pack = core::is_mission_pack(state());
    const auto draw_mission = [&mission] {
        if (mission && ImGui::CollapsingHeader("Mission", ImGuiTreeNodeFlags_DefaultOpen)) draw_mission_panel(*mission);
    };
    if (pack) draw_mission();
    if (stratagems_open_) ImGui::SetNextItemOpen(false, ImGuiCond_Once);  // M153: --open-stratagems shows the list
    if (ImGui::CollapsingHeader("Game", ImGuiTreeNodeFlags_DefaultOpen)) draw_game_info();
    if (!pack) draw_mission();
    // M153 (D-155): each side's stratagems (15.01), with army rules on.
    if (state().army_rules) {
        if (stratagems_open_) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        if (ImGui::CollapsingHeader("Stratagems")) draw_stratagem_list();
    }
    ImGui::SeparatorText("Log");
    // D-185 (the playability review's item 3): the log can be read in a window of its own, moved and resized.
    if (log_window_) {
        ImGui::TextDisabled("The log is in its own window.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Back here")) log_window_ = false;
    } else {
        if (ImGui::SmallButton("Open in a window")) log_window_ = true;
        ImGui::SetItemTooltip("Read the log in a window you can move and resize.");
        const float files_h = files_open_ ? frame * 6.0f : frame;
        const float log_h = std::max(frame * 8.0f, ImGui::GetContentRegionAvail().y - files_h);
        ImGui::BeginChild("##log", ImVec2(0.0f, log_h));
        draw_logs();
        ImGui::EndChild();
    }
    draw_files();
}

void App::draw_stratagem_list() {
    if (ImGui::RadioButton("Side A", stratagems_side_ == core::Side::A)) stratagems_side_ = core::Side::A;
    ImGui::SameLine();
    if (ImGui::RadioButton("Side B", stratagems_side_ == core::Side::B)) stratagems_side_ = core::Side::B;
    ImGui::SameLine();
    ImGui::TextDisabled("%d CP", state().command_points[core::side_index(stratagems_side_)]);
    ImGui::PushTextWrapPos(0.0f);
    bool core_heading = false;
    for (const StratagemRow& row : stratagem_list(state(), stratagems_side_)) {
        if (!row.faction && !core_heading) {
            ImGui::SeparatorText("Core stratagems");
            core_heading = true;
        }
        const ImVec4 colour = row.usable ? ImVec4(0.45f, 0.95f, 0.45f, 1.0f) : ImVec4(0.75f, 0.75f, 0.75f, 1.0f);
        ImGui::TextColored(colour, "%s (%dCP)", row.card.name.c_str(), row.card.cp);
        if (ImGui::IsItemHovered()) draw_card_tooltip(row.card, summaries_.for_name(state(), row.card.name));
        ImGui::Indent();
        ImGui::TextDisabled("%s", row.why.c_str());
        ImGui::Unindent();
    }
    ImGui::PopTextWrapPos();
}

void App::draw_card_tooltip(const StratagemCard& card, const std::string& summary) {
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
    if (!summary.empty()) {  // D-181 section 10: the sentence first
        ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", summary.c_str());
        ImGui::Separator();
    }
    draw_stratagem_card(card, {});
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void App::draw_stratagem_card(const StratagemCard& card, const std::string& discount) {
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.4f, 1.0f), "%s", card.name.c_str());
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.55f, 0.8f, 1.0f, 1.0f), "%dCP", card.cp);
    if (!discount.empty()) ImGui::TextColored(ImVec4(0.55f, 0.8f, 1.0f, 1.0f), "%s", discount.c_str());
    for (const auto& [label, text] : {std::pair<const char*, const std::string*>{"WHEN:", &card.when},
                                      {"TARGET:", &card.target}, {"EFFECT:", &card.effect}}) {
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine();
        ImGui::TextWrapped("%s", text->c_str());
    }
}

void App::draw_rule_card(const RuleCard& card) {
    ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.85f, 1.0f), "%s", card.name.c_str());
    std::string notes = card.optional ? "optional" : "";
    if (!card.limit.empty()) notes += (notes.empty() ? "" : ", ") + card.limit;
    if (!notes.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("(%s)", notes.c_str());
    }
    for (const auto& [label, text] : {std::pair<const char*, const std::string*>{"WHEN:", &card.when},
                                      {"FOR:", &card.who}, {"EFFECT:", &card.effect}}) {
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine();
        ImGui::TextWrapped("%s", text->c_str());
    }
}

void App::draw_decision_cards() {
    if (mode_ != Mode::Play || !state().pending || bot_sides_[core::side_index(state().pending->side)]) return;
    const std::vector<DecisionCard> cards = decision_cards(state());
    if (cards.empty()) return;
    const Rectangle area = board_area();
    const float em = ImGui::GetFontSize();
    const float width = em * 22.0f;
    ImGui::SetNextWindowPos(ImVec2(area.x + area.width - width - em * 0.5f, area.y + em * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, area.height * 0.8f));
    ImGui::SetNextWindowBgAlpha(0.92f);
    if (ImGui::Begin("Cards (hover a button for its words)##cards", nullptr,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse)) {
        ImGui::PushTextWrapPos(0.0f);
        for (std::size_t i = 0; i < cards.size(); ++i) {
            if (i > 0) ImGui::Separator();
            if (cards[i].stratagem) draw_stratagem_card(*cards[i].stratagem, cards[i].discount);
            if (cards[i].rule) draw_rule_card(*cards[i].rule);
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

void App::draw_toolbar() {
    if (ImGui::Button("Main menu")) leave_game(Leave::MainMenu);  // M38: this game is discarded
    ImGui::SetItemTooltip("Back to the start screen. Asks first if you have played since the game was last saved.");
    ImGui::SameLine();
    if (ImGui::Button("New game")) leave_game(Leave::NewGame);
    // D-185 (the playability review's items 2, 9 and 13): one row that fits the sidebar: Undo and Save beside the game
    // buttons, with their keys, and the controls; the seed moved to the Game section.
    const bool playing = mode_ == Mode::Play && session_.has_value();
    if (playing) {
        ImGui::SameLine();
        ImGui::BeginDisabled(!can_undo_now());
        if (ImGui::Button("Undo")) undo_last();  // D-039: the last input, with what followed it (D-054)
        ImGui::SetItemTooltip("Undo your last action (a whole drag or button), and anything done automatically after "
                              "it (Ctrl+Z).");
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Save")) save_game();
        ImGui::SetItemTooltip("Save this game (Ctrl+S). Files has more.");
    }
    ImGui::SameLine();
    if (ImGui::Button("?")) controls_open_ = !controls_open_;
    ImGui::SetItemTooltip("Controls: the mouse and the keys (F1).");
    if (!status_.empty()) ImGui::TextWrapped("%s", status_.c_str());
}

bool App::can_undo_now() const {
    if (mode_ != Mode::Play || !session_.has_value()) return false;
    const bool vs_bot = bot_sides_[0] || bot_sides_[1];
    return session_->can_undo() && (!vs_bot || undo_groups_.has_human_group(*session_));
}

void App::draw_controls_window() {
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 30.0f, 0.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Controls", &controls_open_, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    constexpr std::pair<const char*, const char*> kRows[] = {
        {"Left-click a unit", "act with it: its menu of what it can do now"},
        {"Left-drag a model", "move its unit (the whole unit moves with it)"},
        {"Shift + left-drag", "move one model on its own"},
        {"Left-drag on the board", "measure a distance"},
        {"Right-click a unit", "its datasheet"},
        {"Right-drag", "pan the board"},
        {"Mouse wheel", "zoom"},
        {"Q / E", "turn a dragged oval base 15 degrees (Shift + wheel: 5)"},
        {"Enter or Space", "press the action bar's first button; roll or continue a dice card"},
        {"Esc", "cancel the selection or the drag"},
        {"Ctrl+Z", "undo your last action"},
        {"Ctrl+S", "save the game"},
        {"L", "the log in a window of its own"},
        {"F", "fit the board to the window"},
        {"P / N / + / -", "against the bot: pause, one step, faster, slower"},
        {"Left / Right, Home / End", "in a replay: step back and forward, first and last"},
        {"F1", "this window"},
    };
    if (ImGui::BeginTable("controls", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        for (const auto& [keys, what] : kRows) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(keys);
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(what);
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

void App::draw_game_info() {
    const core::GameState& s = state();
    draw_mission_info(s);
    draw_points_and_terrain(s);
    draw_unit_list(s);
    draw_bot_pause();
    draw_play_options();
    draw_view_controls();
}

void App::draw_mission_info(const core::GameState& s) {
    if (const std::optional<std::string> dep = deployment_text(s)) {  // M118 (D-120): the deployment map
        ImGui::TextWrapped("%s", dep->c_str());
        ImGui::SetItemTooltip("D-120: the deployment map's zones are drawn in each side's colour, the dashed line "
                              "splits the battlefield into the two territories, and each objective shows its kind "
                              "(H home, ringed in its owner's colour; C central; E expansion).");
    }
    if (const std::optional<std::string> vp = victory_points_text(s)) {  // D-084 (M86): VP so far
        ImGui::TextWrapped("%s", vp->c_str());
        ImGui::SetItemTooltip("D-084: in your own Command phase from battle round %d, you score each objective "
                              "you control (the area's VP for your side, shown on the board as A/B). After "
                              "battle round %d you also get %d VP per full %d points destroyed (the kills shown "
                              "are what the points destroyed give now). Unless a side is wiped out, the most VP "
                              "wins; equal VP is decided on points destroyed.",
                              s.mission->first_scoring_round, s.battle_rounds, s.mission->kill_vp,
                              s.mission->kill_points);
    }
    if (const std::optional<std::string> secured = secured_objectives_text(s)) {  // M109 (D-111): 14.03
        ImGui::TextWrapped("%s", secured->c_str());
        const HelpEntry help = secured_objective_help();
        ImGui::SetItemTooltip("%s (%s)", help.summary.c_str(), help.rule.c_str());
    }
    if (!s.secure_rules.empty()) {  // M109 (D-111): the rules that secure objectives
        ImGui::TextDisabled("Rules that secure objectives: %zu (hover)", s.secure_rules.size());
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
            for (const core::SecureRule& r : s.secure_rules) {
                const HelpEntry help = secure_rule_help(r);
                ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "%s", help.title.c_str());
                ImGui::TextUnformatted(help.summary.c_str());
            }
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    if (!s.surge_rules.empty()) {  // M113 (D-115): the rules that allow a surge move
        ImGui::TextDisabled("Rules that allow a surge move: %zu (hover)", s.surge_rules.size());
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
            for (const core::SurgeRule& r : s.surge_rules) {
                const HelpEntry help = surge_rule_help(r);
                ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "%s", help.title.c_str());
                ImGui::TextUnformatted(help.summary.c_str());
            }
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
}

void App::draw_points_and_terrain(const core::GameState& s) {
    if (const std::optional<std::string> points = points_destroyed_text(s)) {  // D-076 (M67): the running totals
        ImGui::TextUnformatted(points->c_str());
        ImGui::SetItemTooltip("D-076: unless a side is wiped out, the side that has destroyed more points wins "
                              "after battle round %d; equal points is a draw. A destroyed unit counts its full "
                              "points, a damaged one its points x wounds lost / starting wounds.",
                              s.battle_rounds);
        ImGui::Spacing();
    }
    // M88 (D-087): the terrain areas (hover the board for each one's rules).
    if (const std::vector<std::string> terrain = terrain_summary(s); !terrain.empty()) {
        ImGui::TextUnformatted("Terrain");
        ImGui::SetItemTooltip("D-087 / 13: areas with light or dense features are obscuring (13.10); dense walls "
                              "block sight (13.11) and stop all but INFANTRY/BEASTS/SWARM/MOBILE (13.06 over 2\"); "
                              "no model ends a move on a light or dense feature. INFANTRY/BEASTS/SWARM within an "
                              "area have the benefit of cover (13.08) and in a dense one are hidden beyond 15\" "
                              "unless they shot this turn or last (13.09). Hover an area on the board for details.");
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        for (const std::string& line : terrain) ImGui::TextWrapped("%s", line.c_str());
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }
}

void App::draw_unit_list(const core::GameState& s) {
    // D-081: the units set up so far (in id order, as before; a unit that couldn't be set up is among them, with no
    // models).
    for (const core::Unit& u : s.units) {
        ImGui::TextColored(to_imvec(side_color(u.side)), "%s", side_name(u.side).c_str());
        if (mode_ == Mode::Play && bot_sides_[static_cast<std::size_t>(u.side)]) {  // M38
            ImGui::SameLine();
            ImGui::TextDisabled("(bot)");
            ImGui::SetItemTooltip("The bot plays this side (D-054).");
        }
        ImGui::SameLine();
        unit_swatch(u.id);  // D-065: the board's shade and number
        ImGui::Text("%s (unit %u): %zu/%d models%s", unit_display_name(s, u.id).c_str(), u.id.v, u.models.size(),
                    u.starting_strength, u.battle_shocked ? ", battle-shocked" : "");
    }
    // M76 (D-082 part 2): the units not set up yet are listed, never left out: the side setting one up now first (a
    // click on one starts placing it, for a human), then the other side's, greyed.
    if (!s.undeployed.empty()) draw_not_set_up(s);
    if (!s.reserves.empty()) {
        // M110 (D-112): the units in strategic reserves (20.01), not on the battlefield, each side's.
        ImGui::Spacing();
        for (const core::Side side : {core::Side::A, core::Side::B}) {
            const std::vector<std::string> lines = reserves_lines(s, side);
            if (lines.empty()) continue;
            ImGui::TextColored(to_imvec(side_color(side), 0.8f), "%s in strategic reserves:", side_name(side).c_str());
            ImGui::SetItemTooltip("%s (%s)", strategic_reserves_help().summary.c_str(),
                                  strategic_reserves_help().rule.c_str());
            for (const std::string& line : lines) ImGui::BulletText("%s", line.c_str());
        }
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", reserves_note(s).c_str());
        ImGui::PopStyleColor();
    }
    if (!s.embarked.empty()) {
        // M111 (D-113): the units embarked within a TRANSPORT (18.01, 18.02), not on the battlefield, each side's.
        ImGui::Spacing();
        for (const core::Side side : {core::Side::A, core::Side::B}) {
            const std::vector<std::string> lines = embarked_lines(s, side);
            if (lines.empty()) continue;
            ImGui::TextColored(to_imvec(side_color(side), 0.8f), "%s embarked:", side_name(side).c_str());
            ImGui::SetItemTooltip("%s (%s)", transports_help().summary.c_str(), transports_help().rule.c_str());
            for (const std::string& line : lines) {
                ImGui::Bullet();
                ImGui::TextWrapped("%s", line.c_str());  // a long line wraps at the panel's width
            }
        }
    }
}

void App::draw_bot_pause() {
    if (mode_ == Mode::Play && (bot_sides_[0] || bot_sides_[1])) {  // M48 (D-059): the bot block, near the top
        ImGui::Spacing();
        bool paused = watch_.paused();
        if (ImGui::Checkbox("Pause the bots (P)", &paused)) watch_.set_paused(paused);  // client state, not saved
        ImGui::SetItemTooltip("The bots stop before their next action; their dice wait for a click. Unpaused, "
                              "the bot's dice pop-ups roll and continue by themselves (a click on the pop-up or "
                              "the board skips the wait). Step (in the bar above the board, key N) still does "
                              "one action. Not kept between games.");
    }
}

void App::draw_play_options() {
    ImGui::Spacing();
    ImGui::TextDisabled("Rings, shown when relevant (hover for details):");
    overlay_toggle(RingKind::MoveRange, &overlays_.move_range);
    overlay_toggle(RingKind::Engagement, &overlays_.engagement);
    overlay_toggle(RingKind::Coherency, &overlays_.coherency);
    overlay_toggle(RingKind::WeaponRange, &overlays_.ranges);
    overlay_toggle(RingKind::ChargeDistance, &overlays_.charge);
    if (state().army_rules) overlay_toggle(RingKind::Aura, &overlays_.auras);  // M153 (D-155)
    ImGui::Spacing();
    if (ImGui::Checkbox("Show dice pop-ups", &settings_.show_dice)) {
        if (!settings_.show_dice) dice_.clear();  // D-033
        sync_auto_answers();                      // D-095: with them off, your rolls are made for you
    }
    ImGui::SetItemTooltip("Show each dice roll in a pop-up. On: you make your own rolls with its Roll button. "
                          "Off: your rolls are made for you, as the bot's always are.");
    if (ImGui::Checkbox("Wait for me on the bot's dice", &settings_.wait_on_bot_dice) &&
        !settings_.wait_on_bot_dice && !settings_.show_dice) {
        dice_.clear();  // D-158: nothing else shows a card now
    }
    ImGui::SetItemTooltip("Against the bot, each of its rolls stays on screen until you press Continue (Enter or "
                          "Space), so you can see what it rolled; also with the dice pop-ups off. Off: its dice go "
                          "on by themselves at the bot's speed.");
    if (ImGui::Checkbox("Offer stratagems", &settings_.offer_stratagems)) sync_auto_answers();  // D-096
    ImGui::SetItemTooltip("Ask you whenever you can use a stratagem: Command Re-roll just after one of your rolls, "
                          "Insane Bravery just before a battle-shock roll (15.02, 15.04); in your opponent's turn, "
                          "Fire Overwatch at the end of their Movement phase, Heroic Intervention at the end of their "
                          "Charge phase, Counteroffensive just after one of their units has fought and Smokescreen "
                          "at the start of their Shooting phase (15.08, 15.11, 15.12, 15.10); Epic Challenge just "
                          "after one of your CHARACTER units is selected to fight (15.03). Off: you are never asked, "
                          "and keep your CP.");
    if (ImGui::Checkbox("Skip steps with nothing to do", &settings_.skip_empty_steps) && settings_.skip_empty_steps) auto_actions_as_group();
    ImGui::SetItemTooltip("When ending the step or passing is the only thing a side can do, do it for them.");
    ImGui::Checkbox("Fix illegal moves", &settings_.fix_moves);  // D-052
    ImGui::SetItemTooltip("A model dropped where it can't go (too far, off the battlefield, on a model, into an "
                          "enemy model, not closer) goes to the nearest spot it can, shown while dragging. "
                          "Ending within Engagement Range is left for Commit to check.");
    if (ImGui::Checkbox("Allocate damage automatically", &settings_.auto_allocate) && settings_.auto_allocate) auto_actions_as_group();
    // M47: on its own checkbox (it followed the bot block, so with a bot it was on the last bot checkbox).
    ImGui::SetItemTooltip("The defending side's allocation order and casualty order take their defaults (05.03, "
                          "05.04) instead of asking. The default casualty order: %s",
                          kDefaultCasualtyOrderText);
    ImGui::Checkbox("Warn before ending shooting with shots left", &settings_.warn_end_shooting);
    ImGui::SetItemTooltip("Ask before ending the Shooting phase while a unit still has a target it can shoot.");
}

void App::draw_view_controls() {
    ImGui::Spacing();
    if (ImGui::Button("Fit board")) fit_pending_ = true;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
    // D-038: the scale changes only when the slider is let go. Changing it while dragging resized the
    // slider under the mouse, so the value ran away.
    if (!scale_slider_active_) scale_percent_ = static_cast<int>(std::lround(settings_.ui_scale * 100.0f));
    ImGui::SliderInt("UI scale", &scale_percent_, static_cast<int>(kMinUiScale * 100.0f),
                     static_cast<int>(kMaxUiScale * 100.0f), "%d%%");
    scale_slider_active_ = ImGui::IsItemActive();
    if (ImGui::IsItemDeactivatedAfterEdit()) settings_.ui_scale = static_cast<float>(scale_percent_) / 100.0f;
    // D-185 (item 9): the controls are in their own window (? or F1).
    if (ImGui::SmallButton("Controls")) controls_open_ = true;
    // D-185 (items 2 and 13): the seed, moved from the top of the sidebar.
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
    ImGui::InputScalar("Seed of a new game", ImGuiDataType_U64, &settings_.seed);
    ImGui::Checkbox("Fixed seed", &settings_.fixed_seed);  // D-038
    ImGui::SetItemTooltip("Off: each new game gets a random seed. On: new games use the seed in the box.");
    if (mode_ == Mode::Play && session_) {
        ImGui::TextDisabled("This game's seed: %llu", static_cast<unsigned long long>(session_->seed()));
    }
}

void App::overlay_toggle(RingKind kind, bool* value) {
    const std::string label(ring_name(kind));
    ImGui::PushID(label.c_str());
    // M50 (D-061): the row (swatch, checkbox, summary) is one group, so hovering any part of it shows the
    // full meaning, wrapped like the board's ring tooltip (SetItemTooltip doesn't wrap).
    ImGui::BeginGroup();
    const float size = ImGui::GetFrameHeight();
    ImGui::ColorButton("##swatch", to_imvec(ring_color(kind)),
                       ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(size, size));
    ImGui::SameLine();
    ImGui::Checkbox(label.c_str(), value);
    ImGui::Indent(size + ImGui::GetStyle().ItemSpacing.x);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", std::string(ring_summary(kind)).c_str());
    ImGui::PopStyleColor();
    ImGui::Unindent(size + ImGui::GetStyle().ItemSpacing.x);
    ImGui::EndGroup();
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
        ImGui::TextColored(to_imvec(ring_color(kind)), "%s", label.c_str());
        ImGui::TextUnformatted(std::string(ring_meaning(kind)).c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    ImGui::PopID();
}

void App::draw_files() {
    files_open_ = ImGui::CollapsingHeader("Files: save, load, replays");
    if (!files_open_) return;
    const bool playing = mode_ == Mode::Play && session_.has_value();
    ImGui::InputText("##save", save_path_, sizeof(save_path_));
    ImGui::SameLine();
    ImGui::BeginDisabled(!playing);
    if (ImGui::Button("Save")) save_game();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Load")) load_game();
    ImGui::InputText("##export", export_path_, sizeof(export_path_));
    ImGui::SameLine();
    ImGui::BeginDisabled(!playing);
    if (ImGui::Button("Export replay")) export_replay();
    ImGui::EndDisabled();
    ImGui::InputText("##path", path_, sizeof(path_));
    if (ImGui::Button("Load replay")) load_replay(path_);
    ImGui::SameLine();
    if (fs::is_directory(kReplayDir) && ImGui::BeginCombo("##replays", "tests/replays")) {
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(kReplayDir)) {
            if (entry.path().extension() == ".json") files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        for (const auto& f : files) {
            if (ImGui::Selectable(f.filename().string().c_str())) {
                std::snprintf(path_, sizeof(path_), "%s", f.string().c_str());
                load_replay(f);
            }
        }
        ImGui::EndCombo();
    }
}

}  // namespace wh40k::client::app
