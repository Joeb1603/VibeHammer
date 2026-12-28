// App's frame loop: the bot, the phase and round notices and the board sync. D-024: the client reads core and changes
// the game only through GameSession.

#include "app.hpp"
#include "board_font.hpp"

namespace wh40k::client::app {

void App::frame() {
    // D-185: plain_text names "unit 11" and "model 58" as the board names them, from the game shown and its start
    // (read as each text is named: a game can be loaded or replaced during the frame).
    const PlayerNames names([this]() -> const core::GameState* { return has_view() ? &state() : nullptr; },
                            [this]() -> const core::GameState* { return shown_start(); });
    if (menu_requested_) {  // M38: asked for while the last frame was drawn
        menu_requested_ = false;
        open_menu();
    }
    apply_scale();
    esc_used_ = false;
    if (mode_ == Mode::Menu) {
        ClearBackground(Color{theme::kBgRgb.r, theme::kBgRgb.g, theme::kBgRgb.b, 255});
        draw_menu();
        save_settings_if_changed();
        return;
    }
    if (mode_ == Mode::Builder) {  // M75
        ClearBackground(Color{theme::kBgRgb.r, theme::kBgRgb.g, theme::kBgRgb.b, 255});
        draw_builder();
        save_settings_if_changed();
        return;
    }
    if (!dice_.active() && before_dice_) {
        before_dice_.reset();  // D-033: the last pop-up closed: show the game as it is now
        scroll_log_ = true;
    }
    watch_round();  // D-181 (item 9)
    watch_phase();  // D-181 (item 5)
    bot_tick();  // M39 (D-054)
    ClearBackground(Color{theme::kBgRgb.r, theme::kBgRgb.g, theme::kBgRgb.b, 255});
    if (!has_view()) {
        // No game and no replay (e.g. the scenario could not be loaded): show why, and the panel can
        // still load a save or a replay.
        const int size = static_cast<int>(kRulerText * ui_scale());
        board_text(status_.c_str(), size, size, size, RAYWHITE);
        draw_ui();
        save_settings_if_changed();
        return;
    }
    if (fit_pending_ || IsWindowResized()) {
        camera_.fit(state().battlefield.width_mm, state().battlefield.depth_mm, board_area());
        fit_pending_ = false;
    }
    sync_board();
    // D-035: a ruler whose release happened over a window (and so was not seen) ends here.
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) measure_.reset();
    const ImGuiIO& io = ImGui::GetIO();
    if (!io.WantCaptureMouse) handle_mouse();
    if (!io.WantCaptureKeyboard) handle_keys();

    // D-029: units that can't be clicked now are drawn slightly grey.
    std::optional<core::UnitId> emphasised;
    if (!io.WantCaptureMouse && board_.waiting_for_click()) {
        if (const auto h = model_at(state(), camera_, GetMousePosition()); h && board_.clickable(h->unit->id)) {
            emphasised = h->unit->id;
        }
    }
    // M76 (D-082 part 2): the zone of a human setting a unit up is highlighted. D-190 part 38: only where it is the zone
    // the unit goes in (the deployment, 24.31's set-up before the battle); an arrival lights up where it may stand.
    const std::optional<core::Side> zone =
        deploying_human() && state().flow.battle_round == 0 ? std::optional<core::Side>(session_->pending()->side)
                                                            : std::nullopt;
    const PlacingView placing = placing_view();
    if (!board_.custom_shot()) firing_.reset();  // D-190 part 29: the next plan opens with its own tab and row
    draw_board(
        state(), camera_, [this](core::UnitId id) { return board_.greyed(id); }, emphasised, ui_scale(),
        [this](core::UnitId unit, core::ModelId model) { return board_.model_dimmed(unit, model); }, zone,
        board_area(),
        mode_ == Mode::Play && session_ && !bot_deciding() ? panel_.named_areas(*session_) : std::vector<std::size_t>{},
        firing_plan_shown() ? firing_words() : std::vector<std::pair<core::UnitId, std::string>>{}, placing);
    draw_plan_marks();  // Look A part 11 (D-190)
    std::vector<Ring> rings = plan_overlays(state(), selected_model_, overlays_);
    // M106 (D-108): placing a unit with Infiltrators by hand: the part of the battlefield more than 8" from the
    // enemy's zone, and 8" round each enemy model (24.20).
    const std::optional<InfiltratorsView> infiltrators =
        deploying_human() && deploy_plan_ ? infiltrators_view(state(), deploy_plan_->unit()) : std::nullopt;
    if (infiltrators) {
        if (infiltrators->open) {
            DrawRectangleRec(camera_.to_screen(*infiltrators->open),
                             ColorAlpha(side_color(session_->pending()->side), 0.10f));
        }
        if (overlays_.engagement) rings.insert(rings.end(), infiltrators->rings.begin(), infiltrators->rings.end());
    }
    // M110 (D-112): an ingress move by hand: 8" round each enemy model (20.04); where it may stand is lit by draw_board.
    const std::optional<IngressView> ingress =
        deploying_human() && deploy_plan_ ? ingress_view(state(), deploy_plan_->unit()) : std::nullopt;
    if (ingress) {
        rings.insert(rings.end(), ingress->rings.begin(), ingress->rings.end());
    }
    // M111 (D-113): a disembark set up by hand: the circle its models stay wholly within (3" or 6" round the
    // TRANSPORT model, as it was for an emergency disembark), and 8" round each enemy model after an ingress move.
    const std::optional<DisembarkView> disembark =
        deploying_human() && deploy_plan_ ? disembark_view(state(), deploy_plan_->unit()) : std::nullopt;
    if (disembark) {
        DrawCircleV(camera_.to_screen(disembark->centre), camera_.to_px(disembark->radius_mm),
                    ColorAlpha(side_color(session_->pending()->side), 0.10f));
        DrawCircleLinesV(camera_.to_screen(disembark->centre), camera_.to_px(disembark->radius_mm),
                         ColorAlpha(side_color(session_->pending()->side), 0.8f));
        rings.insert(rings.end(), disembark->rings.begin(), disembark->rings.end());
    }
    ring_circles_ = ring_circles(state(), rings, drag_overrides(), drag_facings());
    // M153 (D-155): the army rules' auras (22.01), drawn with the other rings; the units in them are marked.
    // D-282: once per step in a game (core's auras_in_play reads every record of every unit); every frame in a replay.
    if (!overlays_.auras) {
        auras_.clear();
        auras_key_.reset();
    } else if (mode_ != Mode::Play || !session_) {
        auras_ = aura_views(state());
        auras_key_.reset();
    } else if (const std::tuple<std::size_t, std::uint64_t, bool> key{session_->history().size(), generation_,
                                                                       showing_held_state()};
               auras_key_ != key) {
        auras_ = aura_views(state());
        auras_key_ = key;
    }
    for (const Circle& c : aura_circles(state(), auras_)) ring_circles_.push_back(c);
    // Rings stop at the battlefield edge (no model can be beyond it).
    const Rectangle field = camera_.to_screen(core::Rect{0.0f, 0.0f, state().battlefield.width_mm,
                                                         state().battlefield.depth_mm});
    BeginScissorMode(static_cast<int>(field.x), static_cast<int>(field.y), static_cast<int>(field.width),
                     static_cast<int>(field.height));
    draw_reach();  // D-040: under the rings
    draw_overlays(camera_, outline_arcs(ring_circles_), ui_scale());
    draw_ring_paths(camera_, outline_paths(ring_circles_), ui_scale());  // D-074 part 3: oval rings
    draw_aura_marks();  // M153 (D-155)
    draw_warheads();    // M211b (D-244)
    EndScissorMode();
    draw_selection_and_moves();
    draw_deploy_ghost();  // M76: over the battlefield's models
    draw_measure();
    draw_ui();
    save_settings_if_changed();
}

bool App::has_view() const {
    if (mode_ == Mode::Menu || mode_ == Mode::Builder) return false;
    return mode_ == Mode::Play ? session_.has_value() : timeline_.size() > 0;
}

const core::GameState* App::shown_start() const {
    if (!has_view()) return nullptr;
    if (mode_ == Mode::Play) return &session_->initial();
    return &timeline_.frame(0).state;
}

const core::GameState& App::state() const {
    if (mode_ != Mode::Play) return timeline_.frame(frame_).state;
    if (showing_held_state()) return *before_dice_;
    return session_->state();
}

bool App::showing_held_state() const {
    return mode_ == Mode::Play && before_dice_ && waiting_for_dice();
}

bool App::waiting_for_dice() const {
    return mode_ == Mode::Play && (dice_.active() || human_roll_waiting() || window_prompt_up());
}

bool App::bot_deciding() const {
    return mode_ == Mode::Play && session_ && session_->pending() &&
           bot_sides_[core::side_index(session_->pending()->side)];
}

bool App::submit_bot(const ai::BotChoice& c) {
    if (c.stopped) {
        driver_.stop(c.problems);
        status_ = "The bot stopped: " + (c.problems.empty() ? c.reason : c.problems.front());
        return false;
    }
    bot_reason_ = c.reason;
    undo_groups_.begin(session_->history().size(), InputOwner::Bot);
    const std::size_t log_index = session_->log().size();  // M45: the log entry this action becomes
    const core::Side side = session_->pending()->side;
    const std::string army = session_->state().side(side).name;
    const bool ok = submit_one(c.action);
    if (ok) bot_log_.record(log_index, side, army, c);
    if (ok) run_auto_actions_now();
    undo_groups_.end(session_->history().size());
    if (!ok) {
        driver_.stop(reasons_);
        status_ = "The bot's action was refused: " + (reasons_.empty() ? std::string("?") : reasons_.front());
    }
    return ok;
}

void App::bot_tick() {
    if (mode_ != Mode::Play || !session_) return;
    driver_.set_speed(settings_.bot_speed);
    const bool instant = settings_.bot_speed == BotSpeed::Instant;
    driver_.set_threading(ai::BotDriver::Threading::Worker);
    constexpr double kInstantFrameSeconds = 0.015;
    const double frame_end = GetTime() + kInstantFrameSeconds;
    // M45: Step while a dice pop-up shows reveals or closes that card; M48: only a bot's card (D-059).
    if (watch_.step_closes_popup(shown_card())) dice_.advance();
    for (int i = 0; i < (instant ? 20 : 1) && bot_deciding(); ++i) {
        ai::DriverInputs in;
        in.state = &session_->state();
        in.step = session_->history().size();
        in.bot_sides = bot_sides_;
        // D-181 (items 5, 9): the phase notice and the round summary hold the bot too; D-190 part 28: so does the
        // stratagem drawer.
        in.popup_open = dice_.active() || end_warning_.has_value() || phase_notice_.has_value() ||
                        round_summary_.has_value() || leaving_.has_value() || stratagems_open_;
        in.paused = watch_.paused();
        in.step_once = watch_.step_requested();
        std::optional<ai::BotChoice> c = driver_.tick(GetTime(), in);
        if (!c && instant && driver_.wait_for_decision(frame_end - GetTime())) c = driver_.tick(GetTime(), in);
        if (!c) return;
        watch_.delivered();
        if (!submit_bot(*c)) return;
        // D-181 (items 5, 9): a phase or battle round the action just started holds the next decision at once,
        // not a frame later, so an Instant bot never acts past a notice it should wait at.
        watch_round();
        watch_phase();
    }
}

void App::watch_phase() {
    if (mode_ != Mode::Play || !session_ || watching() || !(bot_sides_[0] || bot_sides_[1])) return;
    const core::GameState& gs = session_->state();
    const core::Phase phase = core::phase_of(gs.flow.stage);
    const std::tuple<int, int, int> key{gs.flow.battle_round, gs.flow.turn_in_round, static_cast<int>(phase)};
    if (key == phase_seen_) return;
    phase_seen_ = key;
    if (!settings_.phase_notices || phase == core::Phase::None || gs.result) return;
    const core::Side turn = core::turn_side(gs);
    if (!bot_sides_[core::side_index(turn)]) return;
    phase_notice_ = phase_notice(gs, turn);
}

void App::watch_round() {
    if (mode_ != Mode::Play || !session_ || watching()) return;
    // A new game drops what the last one left showing (its last round's summary, a phase notice: "New game" on the
    // victory screen while the battle's summary waits), before its own battle rounds begin.
    if (round_start_generation_ != game_generation_) {
        round_summary_.reset();
        round_summary_shown_for_end_ = false;
        round_start_.reset();
        phase_notice_.reset();
        round_start_generation_ = game_generation_;
    }
    const core::GameState& gs = session_->state();
    const int round = gs.flow.battle_round;
    if (round < 1) return;
    // Only a new game starts the snapshot again: an undo keeps the round's start (the units it lost before the undo
    // still count), unless it goes back into an earlier battle round.
    if (!round_start_ || round < round_start_->battle_round) {
        round_start_ = round_snapshot(gs);
        return;
    }
    if (!gs.result) round_summary_shown_for_end_ = false;  // an undo back from the battle's end
    const bool ended = gs.result.has_value() && !round_summary_shown_for_end_;
    if (round > round_start_->battle_round || ended) {
        // The action that ended the round may have gone on into the next one's Command phase and scored there:
        // those VP are the next round's, not this summary's (and count from the next snapshot on).
        const std::array<int, 2> next_round_vp = round > round_start_->battle_round
                                                     ? vp_since_round_started(session_->log(), round)
                                                     : std::array<int, 2>{};
        round_summary_ = round_summary(*round_start_, gs, next_round_vp);
        if (ended) round_summary_shown_for_end_ = true;
        round_start_ = round_snapshot(gs);
        for (std::size_t i = 0; i < 2; ++i) round_start_->vp[i] -= next_round_vp[i];
    }
}

void App::draw_round_summary() {
    if (!round_summary_) return;
    const RoundSummary& r = *round_summary_;
    // Look A part 9 (D-190): nothing floats over the board: the summary takes the top of the action panel.
    const Rectangle area = action_area();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(area.x, area.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(area.width, 0.0f));
    if (!open_sheet_) ImGui::SetNextWindowFocus();  // taking the focus would close the datasheet's popup each frame
    ImGui::Begin("##round_summary", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
    // Look A (D-190, part 4): the heading font, and the totals in the mission's bone colour.
    theme::section("BATTLE ROUND");
    theme::heading(("End of battle round " + std::to_string(r.battle_round)).c_str(), 1.6f);
    ImGui::Spacing();
    if (ImGui::BeginTable("##round", 3, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 7.0f);
        ImGui::TableSetupColumn("A");
        ImGui::TableSetupColumn("B");
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        for (const core::Side side : {core::Side::A, core::Side::B}) {
            ImGui::TableNextColumn();
            ImGui::TextColored(to_imvec(side_color(side)), "%s", state().side(side).name.c_str());
        }
        const auto list = [](const std::vector<std::string>& items) {
            std::string text;
            for (const std::string& t : items) text += (text.empty() ? "" : ", ") + t;
            return text.empty() ? std::string("none") : text;
        };
        const auto row = [&](const char* label, const auto& cell) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", label);
            for (std::size_t i = 0; i < 2; ++i) {
                ImGui::TableNextColumn();
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextUnformatted(cell(i).c_str());
                ImGui::PopTextWrapPos();
            }
        };
        if (r.has_vp) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::kBone);
            row("VP scored", [&](std::size_t i) {
                return "+" + std::to_string(r.vp_scored[i]) + " (" + std::to_string(r.vp_total[i]) + " in all)";
            });
            ImGui::PopStyleColor();
            row("Objectives held", [&](std::size_t i) { return list(r.objectives_held[i]); });
        }
        row("Units lost", [&](std::size_t i) { return list(r.units_lost[i]); });
        ImGui::EndTable();
    }
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, theme::kAmber);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.96f, 0.74f, 0.34f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kAmberDark);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kBg);
    const bool clicked = ImGui::Button("Continue  (Enter)",
                                       ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.3f));
    ImGui::PopStyleColor(4);
    const bool ok = clicked || (!open_sheet_ && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                                                 ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
    ImGui::End();
    if (ok) round_summary_.reset();
}

void App::draw_phase_notice() {
    // D-190 part 25: the notice is the action panel's whole content until Continue (its foot), instead of a window over
    // the panel's own.
    if (!phase_notice_) return;
    theme::section("THEIR TURN");
    {
        const theme::FontScope font(theme::fonts().heading, 1.7f);
        ImGui::PushStyleColor(ImGuiCol_Text, to_imvec(side_color(core::turn_side(state()))));
        ImGui::TextWrapped("%s", phase_notice_->title.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    ImGui::TextWrapped("%s", phase_notice_->body.c_str());
    ImGui::Spacing();
    ImGui::Spacing();
    bool keep = settings_.phase_notices;
    if (ImGui::Checkbox("Show this each phase", &keep)) settings_.phase_notices = keep;
    theme::item_tooltip("Show this at the start of each of the bot's phases.");
}

ShownCard App::shown_card() const {
    const DiceCard* card = dice_.current();
    if (card == nullptr) return ShownCard::None;
    return bot_sides_[core::side_index(card->roller)] ? ShownCard::Bots : ShownCard::Humans;
}

Rectangle App::board_area() const {
    // Look A (D-190): between the left column and the action panel, under the top bar.
    const float top = bar_height_;
    const float right = has_view() ? right_width() : 0.0f;
    return Rectangle{panel_width(), top, std::max(1.0f, static_cast<float>(GetScreenWidth()) - panel_width() - right),
                     std::max(1.0f, static_cast<float>(GetScreenHeight()) - top - next_bar_height())};
}

Rectangle App::action_area() const {
    // Look A (D-190): the action panel, the right column under the top bar; the dice cards fill it.
    const float top = bar_height_;
    return Rectangle{static_cast<float>(GetScreenWidth()) - right_width(), top, right_width(),
                     std::max(1.0f, static_cast<float>(GetScreenHeight()) - top)};
}

PositionOverrides App::drag_overrides() const {
    PositionOverrides out;
    if (!drag_) return out;
    const core::Unit* u = state().find_unit(drag_->unit);
    if (u == nullptr) return out;
    const float dx = drag_->drop.x - drag_->grab.x;
    const float dy = drag_->drop.y - drag_->grab.y;
    for (const core::Model& m : u->models) {
        if (drag_->whole_unit) {
            out.emplace_back(m.id, core::Position{m.position.x + dx, m.position.y + dy, m.position.z});
        } else if (m.id == drag_->model) {
            out.emplace_back(m.id, drag_->drop);
        }
    }
    return out;
}

FacingOverrides App::drag_facings() const {
    if (!drag_ || drag_->whole_unit || !drag_->can_turn) return {};
    return FacingOverrides{{drag_->model, drag_->facing}};
}

void App::draw_path_to(const core::GameState& gs, const core::Model& m, Vector2 to, Color colour) {
    std::vector<core::Position> path = model_path(gs, m.id);
    if (path.empty()) path.push_back(m.position);
    const float width = 2.0f * ui_scale();
    for (std::size_t i = 1; i < path.size(); ++i) {
        DrawLineEx(camera_.to_screen(path[i - 1]), camera_.to_screen(path[i]), width, colour);
    }
    DrawLineEx(camera_.to_screen(path.back()), to, width, colour);
}

Vector2 App::board_centre() const {
    const Rectangle a = board_area();
    return Vector2{a.x + a.width * 0.5f, a.y + a.height * 0.5f};
}

void App::sync_board() {
    if (board_waits()) {  // D-054: the bot's decision is not offered to the human either
        // D-033: the session has already moved on to the next decision; don't offer it yet.
        board_ = BoardInteraction();
        board_key_.reset();
        menu_.clear();
        open_menu_ = false;
        menu_anchor_.reset();
        deploy_drag_.reset();  // M76: the bot's set-up is not the human's to place
        deploy_plan_.reset();
        return;
    }
    const std::size_t step = mode_ == Mode::Play ? session_->history().size() : 0;
    const BoardKey key{generation_, mode_, step};
    if (board_key_ == key) return;
    const bool first = !board_key_.has_value() && !board_built_;
    board_key_ = key;
    board_built_ = true;
    menu_.clear();
    menu_unit_.reset();
    // The session's own state, so the board always matches its legal actions (even while dice show).
    // D-099 (M97): the answers the deciding side is offered (no Explosives button when it declines the stratagem).
    board_ = mode_ == Mode::Play && session_->pending() ? BoardInteraction(session_->state(), session_->legal_offered())
                                                         : BoardInteraction();
    if (keep_aim_ && !(mode_ == Mode::Play && session_ && session_->pending() && keep_aim_->generation == generation_ &&
                       keep_aim_->stage == session_->state().flow.stage)) {
        keep_aim_.reset();
    }
    // D-190 part 30: a stratagem used from the drawer with a target picked, once its own selections are made (Explosives').
    if (keep_aim_ && std::holds_alternative<core::decision::Shoot>(session_->pending()->kind)) {
        const core::action::Shoot shooter = keep_aim_->shooter;
        const core::UnitId target = keep_aim_->target;
        keep_aim_.reset();
        if (const ClickResult r = board_.aim_again(session_->state(), shooter, target); !r.menu.empty()) {
            selected_unit_ = target;  // ringed, as a click on it leaves it
            menu_unit_ = target;
            apply(r);
            if (const core::Unit* u = session_->state().find_unit(target); u != nullptr && !u->models.empty()) {
                menu_anchor_ = u->models.front().position;  // the mouse is over the drawer
            }
        }
    }
    if (!first) tidy_selection();  // D-043: a new decision (Reset move, Commit, any submit, undo)
    sync_deploy_plan();            // M76 (D-082 part 2): the unit a human places by hand
    // --pick-models (M62): the first casualty decision's picks, once, as clicks would (screenshots, D-069).
    if (const CasualtyPicks* picks = board_.casualty_picks(); picks != nullptr && !cli_model_picks_.empty()) {
        const core::UnitId target = picks->target();
        for (const unsigned id : cli_model_picks_) board_.click_model(session_->state(), target, core::ModelId{id});
        cli_model_picks_.clear();
    } else if (board_.picking_effect() && board_.actor() && !cli_model_picks_.empty()) {
        // D-100 (M98): at 15.05 / 15.06's selection, the first id chooses that model of the stratagem's unit.
        board_.click_model(session_->state(), *board_.actor(), core::ModelId{cli_model_picks_.front()});
        cli_model_picks_.clear();
    }
    // --click-units (M63): clicks, once, as a player's would (screenshots of a target menu, D-073). A click that
    // would submit an action ends them, so nothing is submitted. A menu opens next to the last unit clicked.
    if (board_.active() && !cli_unit_clicks_.empty()) {
        for (const unsigned id : cli_unit_clicks_) {
            const core::UnitId unit{id};
            const ClickResult r = board_.click(session_->state(), unit);
            if (r.submit) break;
            selected_unit_ = unit;
            if (!r.menu.empty()) {
                menu_ = r.menu;
                annotate_forecasts(menu_, session_->state(), forecaster());  // D-160
                cli_menu_frames_ = 2;  // opened a frame later: the first frames' windows would close it
                const core::Unit* u = session_->state().find_unit(unit);
                if (u != nullptr && !u->models.empty()) {
                    menu_anchor_ = u->models.front().position;
                    cli_menu_at_anchor_ = true;  // no mouse to open it at
                }
            }
        }
        cli_unit_clicks_.clear();
    }
    // --turn (M66): a scripted drag, once, in the first decision that moves the model (screenshots, D-074 part 3).
    if (cli_turn_ && !drag_) {
        const core::Model* m = core::find_model(session_->state(), core::ModelId{cli_turn_->model});
        const auto moving = moving_unit();
        const core::Unit* u = core::find_unit_of_model(session_->state(), core::ModelId{cli_turn_->model});
        if (m != nullptr && moving && u != nullptr && u->id == *moving) {
            const core::Position at{m->position.x + core::inches_to_mm(cli_turn_->dx_in),
                                    m->position.y + core::inches_to_mm(cli_turn_->dy_in), 0.0f};
            start_model_drag(*u, *m, m->position, camera_.to_screen(m->position));
            drag_->scripted = true;
            if (drag_->can_turn) turn_drag(cli_turn_->deg);
            drag_->current = at;
            update_drop(*drag_);
            selected_unit_ = u->id;
            selected_model_ = m->id;
            cli_turn_.reset();
        }
    }
    // --turn (M76): on a model being placed by hand, a scripted turned drag of it (its unit is placed first if it isn't
    // the one being placed).
    if (cli_turn_ && !deploy_drag_ && deploying_human()) {
        const core::ModelId id{cli_turn_->model};
        const core::Unit* owner = nullptr;
        for (const core::Unit& u : session_->state().undeployed) {
            for (const core::Model& m : u.models) {
                if (m.id == id) owner = &u;
            }
        }
        if (owner != nullptr && owner->side == session_->pending()->side) {
            if (!deploy_plan_ || deploy_plan_->unit() != owner->id) choose_deploy_unit(owner->id);
            if (const DeployPlan::Placed* p = deploy_plan_ ? deploy_plan_->find(id) : nullptr) {
                DeployDrag d;
                d.whole_unit = false;
                d.model = id;
                d.grab = p->position;
                d.model_at_grab = p->position;
                d.current = core::Position{p->position.x + core::inches_to_mm(cli_turn_->dx_in),
                                           p->position.y + core::inches_to_mm(cli_turn_->dy_in), 0.0f};
                d.grab_screen = camera_.to_screen(p->position);
                d.can_turn = p->base.shape != core::BaseShape::Round;
                d.turn_deg = d.can_turn ? cli_turn_->deg : 0.0f;
                d.scripted = true;
                deploy_drag_ = d;
            }
            cli_turn_.reset();
        }
    }
}

}  // namespace wh40k::client::app
