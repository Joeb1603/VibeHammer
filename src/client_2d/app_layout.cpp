// App's fixed layout (D-028): the click menu, the phase bar, the sidebar and its panels. D-024: the client reads core
// and changes the game only through GameSession.

#include "app.hpp"
#include "board_font.hpp"

#include <array>
#include <cstdio>

namespace wh40k::client::app {

bool App::menu_entry(const MenuEntry& e, bool* hovered) {
    // Look A part 10 (D-190): the "AGAINST" block below the entries has the forecast's four numbers, so an entry says it
    // in short.
    const std::string forecast =
        e.forecast ? (e.best ? "Best here \u00b7 " : "Expected: ") + forecast_short(*e.forecast) : std::string();
    if (e.detail.empty() && e.effects.empty() && forecast.empty()) {
        const bool clicked = ImGui::Selectable(e.label.c_str());
        if (hovered != nullptr) *hovered = ImGui::IsItemHovered();
        help_tooltip_for_last_item(e.help);
        return clicked;
    }
    // Look A part 9 (D-190): in the action panel the lines wrap at its width, and the entry is as tall as they are.
    const float avail = ImGui::GetContentRegionAvail().x;
    const float gap = ImGui::GetStyle().ItemSpacing.y;
    float width = 0.0f;
    float text_height = 0.0f;
    const auto add = [&](const std::string& text) {
        const ImVec2 size = ImGui::CalcTextSize(text.c_str(), nullptr, false, avail);
        width = std::max(width, size.x);
        text_height += size.y + gap;
    };
    add(e.label);
    if (!e.detail.empty()) add(e.detail);
    if (!forecast.empty()) add(forecast);
    for (const EffectLine& l : e.effects) add("+ " + plain_text(l.text));
    width = std::min(std::max(width, avail), avail);
    const ImVec2 start = ImGui::GetCursorPos();
    const float height = text_height - gap;
    const bool clicked = ImGui::Selectable("##entry", false, ImGuiSelectableFlags_None, ImVec2(width, height));
    if (hovered != nullptr) *hovered = ImGui::IsItemHovered();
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

// Look A part 10 (D-190, the mockups' "AGAINST TYRANNOFEX"): the target's T, Sv and W, the forecast of the focused
// weapon choice as four tiles (hits, wounds, unsaved, damage), a bar of the wounds it is expected to take, and the VP
// destroying it now would add (core's destroy_value), as the mockups draw them. The mockups' "kill chance" is not
// shown: the forecast is an expectation, not a probability; the models it expects to destroy stand in its place.
void App::draw_target_block(std::optional<std::size_t> focus) {
    if (!focus || *focus >= menu_.size() || !menu_[*focus].forecast) return;
    const MenuEntry& e = menu_[*focus];
    const AttackForecast& f = *e.forecast;
    std::optional<core::UnitId> attacker;
    std::optional<core::WeaponKind> kind;
    if (const auto* shoot = std::get_if<core::action::Shoot>(&e.action)) {
        attacker = shoot->unit;
        kind = core::WeaponKind::Ranged;
    }
    if (const auto* fight = std::get_if<core::action::Fight>(&e.action)) {
        attacker = fight->unit;
        kind = core::WeaponKind::Melee;
    }
    const std::optional<TargetPanelView> t = target_panel_view(state(), f.target, attacker, kind);
    if (!t) return;
    ImGui::Spacing();
    theme::section(("AGAINST " + theme::upper(t->name)).c_str());
    {
        std::string stats = "T" + std::to_string(t->toughness) + "  SV" +
                            (t->save > 0 ? std::to_string(t->save) + "+" : std::string("-"));
        if (t->invulnerable) stats += "  INV" + std::to_string(*t->invulnerable) + "+";
        stats += "  W" + std::to_string(t->wounds);
        const theme::FontScope mono(theme::fonts().mono, 0.85f);
        ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(stats.c_str()).x);
        ImGui::TextColored(theme::kTextDim, "%s", stats.c_str());
    }
    // Four tiles in a row, the damage in rust.
    const float avail = ImGui::GetContentRegionAvail().x;
    const float tile_w = avail / 4.0f;
    const float tile_h = ImGui::GetFrameHeight() * 2.6f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const std::array<std::pair<double, const char*>, 4> tiles{{{f.hits, "hits"}, {f.wounds, "wounds"},
                                                               {f.unsaved, "unsaved"}, {f.damage, "damage"}}};
    for (std::size_t i = 0; i < tiles.size(); ++i) {
        const ImVec2 a(origin.x + tile_w * static_cast<float>(i), origin.y);
        const ImVec2 b(a.x + tile_w, a.y + tile_h);
        dl->AddRectFilled(a, b, ImGui::ColorConvertFloat4ToU32(theme::kRaised));
        dl->AddRect(a, b, ImGui::ColorConvertFloat4ToU32(theme::kLine));
        char number[16];
        std::snprintf(number, sizeof(number), "%.1f", tiles[i].first);
        {
            const theme::FontScope mono(theme::fonts().mono, 1.35f);
            const ImVec2 size = ImGui::CalcTextSize(number);
            dl->AddText(ImVec2(a.x + (tile_w - size.x) / 2.0f, a.y + tile_h * 0.14f),
                        ImGui::ColorConvertFloat4ToU32(i == 3 ? theme::kSideB : theme::kText), number);
        }
        const ImVec2 size = ImGui::CalcTextSize(tiles[i].second);
        dl->AddText(ImVec2(a.x + (tile_w - size.x) / 2.0f, b.y - size.y - tile_h * 0.12f),
                    ImGui::ColorConvertFloat4ToU32(theme::kTextDim), tiles[i].second);
    }
    ImGui::Dummy(ImVec2(avail, tile_h));
    // The bar: the wounds it is expected to take of those it has left.
    {
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const float bar_h = 4.0f * ui_scale();
        const float share = t->wounds_left > 0 ? static_cast<float>(std::min(1.0, f.damage / t->wounds_left)) : 0.0f;
        dl->AddRectFilled(a, ImVec2(a.x + avail, a.y + bar_h), ImGui::ColorConvertFloat4ToU32(theme::kLine));
        dl->AddRectFilled(a, ImVec2(a.x + avail * share, a.y + bar_h), ImGui::ColorConvertFloat4ToU32(theme::kSideB));
        ImGui::Dummy(ImVec2(avail, bar_h));
        char left[64];
        std::snprintf(left, sizeof(left), "~%.1f of %d wounds", f.damage, t->wounds_left);
        char right[64];
        std::snprintf(right, sizeof(right), "%.1f of %d model%s", f.models_destroyed, t->models, t->models == 1 ? "" : "s");
        ImGui::TextColored(theme::kTextDim, "%s", left);
        ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(right).x);
        ImGui::TextColored(theme::kTextDim, "%s", right);
    }
    if (t->vp_if_destroyed > 0) {
        // The mockups' bone-edged box: "+4 VP  if it dies this turn".
        ImGui::Spacing();
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const float h = ImGui::GetFrameHeight() * 1.5f;
        dl->AddRectFilled(a, ImVec2(a.x + avail, a.y + h), ImGui::ColorConvertFloat4ToU32(theme::kRaised));
        dl->AddRectFilled(a, ImVec2(a.x + 3.0f * ui_scale(), a.y + h), ImGui::ColorConvertFloat4ToU32(theme::kBone));
        const std::string vp = "+" + std::to_string(t->vp_if_destroyed) + " VP";
        const float pad = 10.0f * ui_scale();
        const ImVec2 size = ImGui::CalcTextSize(vp.c_str());
        const float y = a.y + (h - size.y) / 2.0f;
        dl->AddRect(ImVec2(a.x + pad, y - 3.0f), ImVec2(a.x + pad + size.x + 10.0f, y + size.y + 3.0f),
                    ImGui::ColorConvertFloat4ToU32(theme::kBone));
        dl->AddText(ImVec2(a.x + pad + 5.0f, y), ImGui::ColorConvertFloat4ToU32(theme::kBone), vp.c_str());
        dl->AddText(ImVec2(a.x + pad + size.x + 22.0f, y), ImGui::ColorConvertFloat4ToU32(theme::kText),
                    "if it dies this turn");
        ImGui::Dummy(ImVec2(avail, h));
    }
}

// Look A part 11 (D-190, the mockups' Command phase): at the start of a human player's turn, what scores as the phase
// ends and a numbered plan for the turn from their mission (command_plan), above the Command phase's own decision.
void App::draw_command_plan() {
    const core::GameState& gs = state();
    const std::optional<CommandPlan>& made = command_plan_now();
    if (!made) return;
    const CommandPlan& plan = *made;
    const core::Side side = core::turn_side(gs);
    const float avail = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Two tiles: CP now, and the VP as this phase ends.
    {
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const float gap = 8.0f * ui_scale();
        const float w = (avail - gap) / 2.0f;
        const float h = ImGui::GetFrameHeight() * 2.4f;
        const float pad = 10.0f * ui_scale();
        const auto tile = [&](float x, const char* label, const std::string& big, const std::string& small, bool bone) {
            const ImVec2 p(a.x + x, a.y);
            dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::ColorConvertFloat4ToU32(theme::kRaised));
            dl->AddRect(p, ImVec2(p.x + w, p.y + h),
                        ImGui::ColorConvertFloat4ToU32(bone ? theme::kBone : theme::kLine));
            {
                const theme::FontScope mono(theme::fonts().mono, 0.8f);
                dl->AddText(ImVec2(p.x + pad, p.y + pad * 0.7f), ImGui::ColorConvertFloat4ToU32(theme::kTextDim), label);
            }
            float x2 = p.x + pad;
            {
                const theme::FontScope mono(theme::fonts().mono, 1.3f);
                const ImVec2 size = ImGui::CalcTextSize(big.c_str());
                dl->AddText(ImVec2(x2, p.y + h - size.y - pad * 0.6f),
                            ImGui::ColorConvertFloat4ToU32(bone ? theme::kBone : theme::kText), big.c_str());
                x2 += size.x + pad;
            }
            const theme::FontScope mono(theme::fonts().mono, 0.85f);
            const ImVec2 size = ImGui::CalcTextSize(small.c_str());
            dl->PushClipRect(p, ImVec2(p.x + w - pad * 0.5f, p.y + h), true);
            dl->AddText(ImVec2(x2, p.y + h - size.y - pad * 0.8f), ImGui::ColorConvertFloat4ToU32(theme::kTextDim),
                        small.c_str());
            dl->PopClipRect();
        };
        tile(0.0f, "CP", std::to_string(gs.command_points[core::side_index(side)]), "now", false);
        tile(w + gap, "AS THIS PHASE ENDS", "+" + std::to_string(plan.phase_end_vp) + " VP", plan.phase_end_names,
             plan.phase_end_vp > 0);
        ImGui::Dummy(ImVec2(avail, h));
    }
    if (plan.plan.empty()) return;
    ImGui::Spacing();
    theme::section("PLAN FOR THIS TURN");
    int n = 0;
    for (const PlanItem& item : plan.plan) {
        ImGui::PushID(n);
        const float s = ui_scale();
        const float box = ImGui::GetFrameHeight() * 0.9f;
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const ImVec4 fill = item.warning ? theme::kSideB : item.keep ? theme::kRaised : theme::kBone;
        dl->AddRectFilled(a, ImVec2(a.x + box, a.y + box), ImGui::ColorConvertFloat4ToU32(fill));
        if (item.keep) dl->AddRect(a, ImVec2(a.x + box, a.y + box), ImGui::ColorConvertFloat4ToU32(theme::kBone));
        const std::string mark = item.warning ? "!" : std::to_string(++n);
        {
            const theme::FontScope mono(theme::fonts().mono, 0.9f);
            const ImVec2 size = ImGui::CalcTextSize(mark.c_str());
            dl->AddText(ImVec2(a.x + (box - size.x) / 2.0f, a.y + (box - size.y) / 2.0f),
                        ImGui::ColorConvertFloat4ToU32(item.keep ? theme::kBone : theme::kBg), mark.c_str());
        }
        ImGui::Indent(box + 10.0f * s);
        ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x);
        {
            const theme::FontScope bold(theme::fonts().bold);
            ImGui::TextUnformatted(((item.keep ? "Keep: " : "") + item.text).c_str());
        }
        if (!item.vp.empty()) {
            const theme::FontScope mono(theme::fonts().mono, 0.85f);
            ImGui::TextColored(item.warning ? theme::kSideB : theme::kBone, "%s", item.vp.c_str());
            ImGui::SameLine();
        }
        ImGui::TextColored(theme::kTextDim, "%s", item.note.c_str());
        if (!item.closest.empty()) ImGui::TextColored(theme::kTextDim, "%s", item.closest.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Unindent(box + 10.0f * s);
        ImGui::Spacing();
        ImGui::PopID();
    }
    ImGui::Separator();
    ImGui::Spacing();
}

void App::draw_unit_menu() {
    // Look A part 9 (D-190): nothing floats over the board: the menu is drawn in the action panel (draw_panel_menu), and
    // a click on the board or Esc closes it as a click off the popup did.
    if (cli_menu_frames_ > 0) --cli_menu_frames_;  // --click-units: the menu opens with the click, as before
    open_menu_ = false;
    menu_hovered_.reset();
}

void App::close_unit_menu() {
    menu_.clear();
    menu_anchor_.reset();
    cli_menu_at_anchor_ = false;
    menu_unit_.reset();
    tidy_selection();  // D-043
}

void App::draw_panel_menu() {
    if (menu_.empty()) return;
    theme::section("CHOOSE");
    std::optional<MenuEntry> picked;
    // Look A part 10 (D-190): the "AGAINST" block reads the entry under the mouse, else the best one, else the first
    // with a forecast.
    std::optional<std::size_t> focus;
    for (std::size_t i = 0; i < menu_.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (menu_[i].custom || menu_[i].cancel) ImGui::Separator();
        bool hovered = false;
        if (menu_entry(menu_[i], &hovered)) picked = menu_[i];
        if (hovered) {
            menu_hovered_ = i;
            if (menu_[i].forecast) focus = i;
        }
        ImGui::PopID();
    }
    for (std::size_t i = 0; i < menu_.size() && !focus; ++i) {
        if (menu_[i].forecast && menu_[i].best) focus = i;
    }
    for (std::size_t i = 0; i < menu_.size() && !focus; ++i) {
        if (menu_[i].forecast) focus = i;
    }
    draw_target_block(focus);
    ImGui::Spacing();
    ImGui::Separator();
    if (picked) {
        // Look A part 9: a menu the pick opens keeps the board click's anchor (the mouse is over the panel now).
        const std::optional<core::Position> anchor = menu_anchor_;
        menu_.clear();
        menu_anchor_.reset();
        cli_menu_at_anchor_ = false;
        if (picked->cancel) clear_selection();  // D-041: as before the click
        menu_unit_.reset();
        apply(board_.choose(state(), *picked));
        if (!menu_.empty() && anchor) menu_anchor_ = anchor;
        tidy_selection();  // D-043
    }
}

void App::draw_ui() {
    const float w = static_cast<float>(GetScreenWidth());
    const float h = static_cast<float>(GetScreenHeight());
    if (has_view()) draw_unit_menu();
    // Look A (D-190): a top bar across the window, the battle's column on the left (mission, army, stratagems, log),
    // the board in the middle and the action panel on the right (the decision, the dice, the bot, the replay).
    draw_top_bar(w);
    const float top = bar_height_;
    ImGui::SetNextWindowPos(ImVec2(0.0f, top));
    ImGui::SetNextWindowSize(ImVec2(panel_width(), h - top));
    ImGui::Begin("##sidebar", nullptr, kFixed);
    draw_sidebar();
    ImGui::End();
    if (has_view()) {
        DecisionPanel::clear_headline();
        draw_action_window(w, h);
        draw_next_bar();
        if (!reasons_.empty()) draw_reasons(board_area().width);
    }
    draw_menu_popups();
    // Look A (D-190, part 3): a dice card fills the action panel, so the cards go beside it, as before.
    if (has_view() && !notice_open_ && dice_cover_panel()) draw_decision_cards(true);
    if (has_view()) draw_datasheets();  // D-034
    if (has_view() && log_window_) draw_log_window();  // D-185 (item 3)
    if (controls_open_) draw_controls_window();       // D-185 (item 9)
    if (mode_ == Mode::Play && notice_open_) draw_notice();  // M145 (D-147)
    // D-181 (item 4): the roll box goes beside the board.
    if (has_view()) {
        const Vector2 a = camera_.to_screen(0.0f, 0.0f);
        const Vector2 b = camera_.to_screen(state().battlefield.width_mm, state().battlefield.depth_mm);
        dice_.set_board(Rectangle{std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)});
        dice_.set_panel(action_area());  // Look A (D-190): the cards fill the action panel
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

void App::draw_top_bar(float w) {
    const ImGuiStyle& style = ImGui::GetStyle();
    const float bar = ImGui::GetFrameHeight() + style.WindowPadding.y * 1.2f * 2.0f;
    if (bar != bar_height_) {
        bar_height_ = bar;
        fit_pending_ = true;
    }
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(w, bar_height_));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(style.WindowPadding.x, style.WindowPadding.y * 1.2f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::kBg);
    ImGui::Begin("##topbar", nullptr, kFixed | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    {
        const theme::FontScope font(theme::fonts().heading, 1.2f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::kAmber, "VIBEHAMMER");
    }
    ImGui::SameLine(0.0f, ImGui::GetFontSize() * 1.5f);
    // The controls on the right keep their room: the phase track is clipped short of them in a narrow window, so
    // Settings and Menu stay reachable (D-190).
    const float controls_x = ImGui::GetWindowWidth() - style.WindowPadding.x - top_bar_controls_width();
    if (has_view()) {
        const ImVec2 origin = ImGui::GetWindowPos();
        ImGui::PushClipRect(origin, ImVec2(origin.x + controls_x - style.ItemSpacing.x, origin.y + bar_height_), true);
        draw_phase_bar();
        ImGui::PopClipRect();
    }
    draw_top_bar_end(controls_x);
    ImGui::End();
}

std::string App::top_bar_cp() const {
    if (!has_view()) return {};
    return "CP  A " + std::to_string(state().command_points[0]) + "   B " + std::to_string(state().command_points[1]);
}

float App::top_bar_controls_width() const {
    const bool playing = mode_ == Mode::Play && session_.has_value();
    const ImGuiStyle& style = ImGui::GetStyle();
    float cp_w = 0.0f;
    if (const std::string cp = top_bar_cp(); !cp.empty()) {
        const theme::FontScope mono(theme::fonts().mono);
        cp_w = ImGui::CalcTextSize(cp.c_str()).x + style.ItemSpacing.x * 3.0f;
    }
    const float undo_w = playing ? ImGui::CalcTextSize("Undo").x + style.FramePadding.x * 2.0f + style.ItemSpacing.x : 0.0f;
    const float menu_w = ImGui::CalcTextSize("Menu").x + style.FramePadding.x * 2.0f;
    const float settings_w = ImGui::CalcTextSize("Settings").x + style.FramePadding.x * 2.0f + style.ItemSpacing.x;
    return cp_w + undo_w + settings_w + menu_w;
}

void App::draw_top_bar_end(float controls_x) {
    // Right-aligned: CP and Undo, then the menu (files, seed, settings), at the room draw_top_bar kept for them.
    const bool playing = mode_ == Mode::Play && session_.has_value();
    const ImGuiStyle& style = ImGui::GetStyle();
    const std::string cp = top_bar_cp();
    ImGui::SameLine(controls_x);
    if (!cp.empty()) {
        const theme::FontScope mono(theme::fonts().mono);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::kText, "%s", cp.c_str());
        ImGui::SetItemTooltip("Command points: Side A's and Side B's.");
        ImGui::SameLine(0.0f, style.ItemSpacing.x * 3.0f);
    }
    if (playing) {
        ImGui::BeginDisabled(!can_undo_now());
        if (ImGui::Button("Undo")) undo_last();  // D-039: the last input, with what followed it (D-054)
        ImGui::SetItemTooltip("Undo your last action (a whole drag or button), and anything done "
                              "automatically after it (Ctrl+Z).");
        ImGui::EndDisabled();
        ImGui::SameLine();
    }
    if (ImGui::Button("Settings")) settings_open_ = !settings_open_;
    ImGui::SetItemTooltip("The rings on the board, the dice pop-ups, stratagems, automatic answers and the UI scale.");
    ImGui::SameLine();
    if (ImGui::Button("Menu")) ImGui::OpenPopup("##menu");
    ImGui::SetItemTooltip("Main menu, new game, the seed, save and load, replays.");
    menu_open_ = ImGui::BeginPopup("##menu");  // D-281: read by handle_keys next frame
    if (menu_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();  // D-281: Esc closes the Menu
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
        draw_toolbar();
        ImGui::Separator();
        draw_files();
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
}

void App::draw_menu_popups() {
    if (!settings_open_) {
        settings_focused_ = false;
        return;
    }
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(GetScreenWidth()) - em * 0.5f, bar_height_ + em * 0.25f),
                            ImGuiCond_Appearing, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 22.0f, 0.0f), ImVec2(em * 26.0f, GetScreenHeight() * 0.85f));
    if (ImGui::Begin("Settings##settings", &settings_open_,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoCollapse)) {
        settings_focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        if (settings_focused_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            settings_open_ = false;  // D-281: Esc closes Settings while it has the focus
        }
        ImGui::PushTextWrapPos(em * 25.0f);
        if (has_view()) {
            theme::section("RINGS ON THE BOARD");
            draw_rings();
            ImGui::Spacing();
            theme::section("PLAY");
            draw_play_options();
            ImGui::Spacing();
        }
        theme::section("VIEW");
        draw_view_controls();
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

void App::draw_action_window(float w, float h) {
    // D-030, look A (D-190): the action panel, the window's right column, tinted and outlined in the colour of the side
    // that must act now (01.03), so it is obvious whose input the game is waiting for. Long content scrolls.
    const float top = bar_height_;
    ImGui::SetNextWindowPos(ImVec2(w - right_width(), top));
    ImGui::SetNextWindowSize(ImVec2(right_width(), h - top));
    ImVec4 bg = theme::kPanel;
    const std::optional<core::Side> acting = action_side();
    const bool deciding = acting.has_value();
    if (deciding) {
        const ImVec4 c = to_imvec(side_color(*acting));
        constexpr float kTint = 0.10f;
        bg = ImVec4(bg.x + (c.x - bg.x) * kTint, bg.y + (c.y - bg.y) * kTint, bg.z + (c.z - bg.z) * kTint, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Border, c);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f * ui_scale());
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, bg);
    ImGui::Begin("##actionbar", nullptr, kFixed);
    ImGui::PopStyleColor();
    if (deciding) {
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
    draw_step_line();  // in a replay too (the phase bar's second row showed it in both)
    ImGui::PushTextWrapPos(0.0f);
    draw_action_content();
    if (!notice_open_ && !dice_cover_panel()) draw_decision_cards(false);  // M153 (D-155); look A (D-190, part 3)
    draw_selected_unit();
    ImGui::PopTextWrapPos();
    ImGui::End();
}

void App::draw_selected_unit() {
    // Look A (D-190): the selected unit under the decision: its name, models and wounds, in combat or how far the
    // nearest enemy is, its profile, and its datasheet a click away.
    if (!selected_unit_) return;
    const core::Unit* u = state().find_unit(*selected_unit_);
    if (u == nullptr || u->models.empty()) return;
    ImGui::Spacing();
    ImGui::Separator();
    theme::section("SELECTED UNIT");
    {
        const theme::FontScope font(theme::fonts().heading, 1.2f);
        ImGui::TextColored(to_imvec(side_color(u->side)), "%s", unit_display_name(state(), u->id).c_str());
    }
    int wounds = 0;
    int max_wounds = 0;
    for (const core::Model& m : u->models) {
        wounds += m.wounds_remaining;
        max_wounds += m.characteristics.wounds;
    }
    ImGui::TextDisabled("%s  \u00b7  %zu of %d models  \u00b7  %d of %d wounds", side_name(u->side).c_str(),
                        u->models.size(), u->starting_strength, wounds, max_wounds);
    if (u->battle_shocked) ImGui::TextColored(theme::kBad, "Battle-shocked");
    if (const std::optional<UnitStatus> status = unit_status(state(), u->id)) {
        ImGui::TextColored(status->engaged() ? theme::kAmber : theme::kText, "%s",
                           unit_status_text(state(), *status).c_str());
    }
    // M182a (D-201): its Combat Doctrines and psyker level, by name (what each does is on its datasheet).
    if (const std::vector<std::string> tags = unit_rule_tags(state(), *u); !tags.empty()) {
        std::string line;
        for (const std::string& t : tags) line += (line.empty() ? "" : "  \u00b7  ") + t;
        ImGui::TextColored(theme::kBone, "%s", line.c_str());
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
            for (const std::string& l : unit_rule_state_lines(state(), *u)) ImGui::BulletText("%s", l.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    const DatasheetView v = datasheet_view(*u, state().army_rules ? &*state().army_rules : nullptr);
    constexpr ImGuiTableFlags kTable = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit |
                                       ImGuiTableFlags_BordersInnerH;
    ImGui::PushTextWrapPos(-1.0f);  // the stats never wrap; the model's name does (TextWrapped)
    if (!v.stats.empty() && ImGui::BeginTable("##selected_stats", 8, kTable)) {
        ImGui::TableSetupColumn("Model", ImGuiTableColumnFlags_WidthStretch);
        for (const char* h : {"M", "T", "Sv", "InSv", "W", "Ld", "OC"}) ImGui::TableSetupColumn(h);
        ImGui::TableHeadersRow();
        for (const DatasheetStatRow& r : v.stats) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s x%d", r.model_type.c_str(), r.count);
            const theme::FontScope mono(theme::fonts().mono);
            for (const std::string* stat : {&r.move, &r.toughness, &r.save, &r.invuln_save, &r.wounds, &r.leadership,
                                            &r.objective_control}) {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(stat->c_str());
            }
        }
        ImGui::EndTable();
    }
    ImGui::PopTextWrapPos();
    if (ImGui::Button("Datasheet")) open_sheet(u->id);
    ImGui::SetItemTooltip("Its weapons, abilities and keywords (also: right-click the unit on the board).");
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
            // Look A part 9: the choice the board's click asked for takes the panel until it is made or closed (so Space
            // never answers the decision behind it).
            if (menu_.empty()) {
                draw_command_plan();
                draw_decision();
            } else {
                draw_panel_menu();
            }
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
            if (const auto chosen = draw_reroll_popup(action_area(), ui_scale(), state(), *picks)) submit(*chosen);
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
    dl->AddRectFilled(p, ImVec2(p.x + em, p.y + em), ImGui::GetColorU32(to_imvec(unit_color(state(), id))), 0.0f);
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
    const float gap = ImGui::GetFontSize() * 1.25f;
    const theme::FontScope font(theme::fonts().heading, 1.1f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(round_text(t).c_str());  // D-081, D-108
    if (t.result) {
        ImGui::SameLine(0.0f, gap);
        // D-283: the winner in a few words; the whole result (the engine's reason, the VP) on hover.
        const std::optional<GameOverText> over = game_over_text(s);
        ImGui::TextColored(theme::kGood, "Game over: %s", over ? over->title.c_str() : "");
        if (over && ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
            // The VP line says what the reason says, by army, when the result was decided on VP; otherwise (no VP, or a
            // wipe-out, D-007, decided without them) the reason too, so the VP never seem to contradict the title.
            if (over->vp) ImGui::TextUnformatted(over->vp->c_str());
            if (over->points) ImGui::TextUnformatted(over->points->c_str());
            if (!over->vp || !s.result->vp) ImGui::TextUnformatted(sentence(over->reason).c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        return;
    }
    if (t.turn) {
        ImGui::SameLine(0.0f, gap);
        const std::string turn = side_name(*t.turn) + "'s turn: " + s.side(*t.turn).name;
        ImGui::TextColored(to_imvec(side_color(*t.turn)), "%s", turn.c_str());
    }
    // The phase track: done phases dimmed, the current one underlined in the turn side's colour.
    ImGui::SameLine(0.0f, gap * 1.5f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (std::size_t i = 0; i < kTurnPhases.size(); ++i) {
        if (i > 0) ImGui::SameLine(0.0f, gap);
        const std::string name = theme::upper(std::string(core::phase_name(kTurnPhases[i])));
                if (t.phase_index && i == *t.phase_index) {
            const ImVec4 colour = to_imvec(side_color(t.turn.value_or(core::Side::A)));
            ImGui::TextColored(theme::kText, "%s", name.c_str());
            const ImVec2 lo = ImGui::GetItemRectMin();
            const ImVec2 hi = ImGui::GetItemRectMax();
            dl->AddRectFilled(ImVec2(lo.x, hi.y + 1.0f), ImVec2(hi.x, hi.y + 3.0f * ui_scale()),
                              ImGui::GetColorU32(colour));
        } else if (t.phase_index && i < *t.phase_index) {
            ImGui::TextColored(ImVec4(theme::kTextDim.x, theme::kTextDim.y, theme::kTextDim.z, 0.6f), "%s",
                               name.c_str());
        } else {
            ImGui::TextDisabled("%s", name.c_str());
        }
    }
}

void App::draw_step_line() {
    // The step and whose input the game waits for, at the top of the action panel (the phase bar's second row before).
    const PhaseTrack t = phase_track(state());
    if (t.result) return;
    // Look A part 7 (D-190): the step is in the bar under the board in a game; a replay keeps it here.
    if (mode_ != Mode::Play) {
        ImGui::TextDisabled("Step");
        ImGui::SameLine();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(plain_text(t.step).c_str());  // D-181: no rule code
        ImGui::PopTextWrapPos();
    }
    // In a game the decision's heading names the side; the line stays for a replay and while the panel shows no decision.
    if (t.waiting_for && (mode_ != Mode::Play || bot_deciding() || waiting_for_dice())) {
        const theme::FontScope font(theme::fonts().heading, 1.05f);
        ImGui::TextColored(to_imvec(side_color(*t.waiting_for)), "WAITING FOR %s",
                           theme::upper(side_name(*t.waiting_for)).c_str());
    }
    if (mode_ != Mode::Play || (t.waiting_for && (bot_deciding() || waiting_for_dice()))) ImGui::Separator();
}

float App::next_bar_height() const {
    if (!has_view() || mode_ != Mode::Play) return 0.0f;
    return std::round(ImGui::GetFrameHeight() * 2.0f);
}

void App::draw_next_bar() {
    // Look A part 7 (D-190): under the board, one line: the step in amber capitals, what to do now, and on the right the
    // keys (the mockups' "SHOOT  Havocs: 4 lascannons at Tyrannofex. Press Fire...   Space fire  Esc back  L log").
    const float h = next_bar_height();
    if (h <= 0.0f) return;
    const Rectangle board = board_area();
    ImGui::SetNextWindowPos(ImVec2(board.x, board.y + board.height));
    ImGui::SetNextWindowSize(ImVec2(board.width, h));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::kPanel);
    ImGui::Begin("##nextbar", nullptr, kFixed | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    const PhaseTrack t = phase_track(state());
    std::string step = t.result ? std::string("GAME OVER") : theme::upper(plain_text(t.step));
    std::string what;
    if (t.result) {
        what = plain_text(state().result->reason);
    } else if (shown_card() == ShownCard::Bots) {
        what = "Dice: the bot's roll, on the dice card.";  // not the human's to answer
    } else if (dice_.current() || roll_prompt_card() || window_prompt_card()) {
        what = "Dice: press Roll on the dice card, or answer it.";
    } else if (bot_deciding()) {
        what = "The bot is deciding for " + side_name(state().pending->side) + ".";
    } else if (!menu_.empty()) {
        what = "Pick one in the panel on the right, or press Esc to close it.";
    } else if (!DecisionPanel::last_headline().empty()) {
        what = DecisionPanel::last_headline();
    } else if (state().pending) {
        what = plain_text(decision_headline(state(), *state().pending));
    }
    ImGui::SetCursorPosY((h - ImGui::GetFrameHeight()) * 0.5f);
    {
        const theme::FontScope font(theme::fonts().heading, 1.05f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::kAmber, "%s", step.c_str());
    }
    // The keys on the right; the sentence takes what is left and is cut with "..." (its full text on the hover).
    const char* keys[][2] = {{"Space", "main action"}, {"Esc", "back"}, {"L", "log"}};
    float keys_w = 0.0f;
    const ImGuiStyle& style = ImGui::GetStyle();
    for (const auto& k : keys) {
        keys_w += ImGui::CalcTextSize(k[0]).x + style.FramePadding.x * 2.0f + style.ItemSpacing.x * 0.5f +
                  ImGui::CalcTextSize(k[1]).x + style.ItemSpacing.x * 2.0f;
    }
    ImGui::SameLine(0.0f, ImGui::GetFontSize());
    const float room = ImGui::GetWindowWidth() - ImGui::GetCursorPosX() - keys_w - style.WindowPadding.x;
    std::string shown = what;
    if (room > 0.0f && ImGui::CalcTextSize(shown.c_str()).x > room) {
        // Cut whole UTF-8 code points (the names' accents, "·"), never half of one.
        const auto pop_code_point = [](std::string& s) {
            while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0u) == 0x80u) s.pop_back();
            if (!s.empty()) s.pop_back();
        };
        while (!shown.empty() && ImGui::CalcTextSize((shown + "...").c_str()).x > room) pop_code_point(shown);
        shown += "...";
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(room > 0.0f ? shown.c_str() : "");
    if (shown != what) ImGui::SetItemTooltip("%s", what.c_str());
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - keys_w - style.WindowPadding.x));
    for (const auto& k : keys) {
        ImGui::PushStyleColor(ImGuiCol_Button, theme::kRaised);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::kRaised);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kRaised);
        {
            const theme::FontScope mono(theme::fonts().mono, 0.85f);
            ImGui::SmallButton(k[0]);
        }
        ImGui::PopStyleColor(3);
        ImGui::SameLine(0.0f, style.ItemSpacing.x * 0.5f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", k[1]);
        ImGui::SameLine(0.0f, style.ItemSpacing.x * 2.0f);
    }
    ImGui::End();
}

void App::draw_log_window() {
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 42.0f, em * 26.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 20.0f, em * 10.0f), ImVec2(FLT_MAX, FLT_MAX));
    if (ImGui::Begin("Log", &log_window_)) draw_logs();
    ImGui::End();
}

void App::draw_sidebar() {
    if (!status_.empty()) ImGui::TextWrapped("%s", status_.c_str());
    if (!has_view()) return;
    const float frame = ImGui::GetFrameHeightWithSpacing();
    draw_bot_pause();
    // M133 (D-135): the Mission panel, first in a mission-pack game (its cards are the game's VP), else after Battle.
    const std::optional<MissionPanelView>& mission = mission_view_now();
    const bool pack = core::is_mission_pack(state());
    const auto draw_mission = [this, &mission] {
        if (mission && ImGui::CollapsingHeader("Mission", ImGuiTreeNodeFlags_DefaultOpen)) {
            // Look A part 8 (D-190): against the bot, the human's side is "your mission".
            std::optional<core::Side> yours;
            if (mode_ == Mode::Play && bot_sides_[0] != bot_sides_[1]) {
                yours = bot_sides_[0] ? core::Side::B : core::Side::A;
            }
            draw_mission_panel(*mission, card_forecasts_now(), yours);
        }
    };
    if (pack) draw_mission();
    if (stratagems_open_) ImGui::SetNextItemOpen(false, ImGuiCond_Once);  // M153: --open-stratagems shows the list
    if (ImGui::CollapsingHeader("Battle", ImGuiTreeNodeFlags_DefaultOpen)) draw_game_info();
    if (!pack) draw_mission();
    // M153 (D-155): each side's stratagems (15.01), with army rules on.
    if (state().army_rules) {
        if (stratagems_open_) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        if (ImGui::CollapsingHeader("Stratagems")) draw_stratagem_list();
    }
    ImGui::Spacing();
    theme::section("LOG");
    // D-185 (the playability review's item 3): the log can be read in a window of its own, moved and resized.
    if (log_window_) {
        ImGui::TextDisabled("The log is in its own window.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Back here")) log_window_ = false;
    } else {
        if (ImGui::SmallButton("Open in a window")) log_window_ = true;
        ImGui::SetItemTooltip("Read the log in a window you can move and resize.");
        const float log_h = std::max(frame * 4.0f, ImGui::GetContentRegionAvail().y);
        ImGui::BeginChild("##log", ImVec2(0.0f, log_h));
        draw_logs();
        ImGui::EndChild();
    }
}

const std::vector<CardForecast>& App::card_forecasts_now() {
    // Look A (D-190): core's forecast copies the state once, so it is made again only when the game has moved on.
    const std::size_t step = mode_ == Mode::Play && session_ ? session_->log().size() : frame_;
    const ForecastKey key{generation_, mode_ == Mode::Play, step, showing_held_state()};
    if (forecast_key_ != key) {
        forecast_key_ = key;
        forecasts_ = card_forecasts(state());
    }
    return forecasts_;
}

const std::optional<MissionPanelView>& App::mission_view_now() {
    // Look A part 11 (D-190): the view's rows to do read core's objectives_for_row (a scratch copy of the state each),
    // so it is made again only when the game has moved on, as card_forecasts_now.
    const std::size_t step = mode_ == Mode::Play && session_ ? session_->log().size() : frame_;
    const ForecastKey key{generation_, mode_ == Mode::Play, step, showing_held_state()};
    if (mission_view_key_ != key) {
        mission_view_key_ = key;
        // The log only with the session's own state: a state held for the dice is behind the log, whose later events (a
        // new battle round's VP) would be read as the held round's.
        mission_view_ = mission_panel_view(
            state(), mode_ == Mode::Play && session_ && !showing_held_state() ? &session_->log() : nullptr);
    }
    return mission_view_;
}

const std::optional<CommandPlan>& App::command_plan_now() {
    const std::size_t step = mode_ == Mode::Play && session_ ? session_->log().size() : frame_;
    const ForecastKey key{generation_, mode_ == Mode::Play, step, showing_held_state()};
    if (plan_key_ != key) {
        plan_key_ = key;
        plan_.reset();
        const core::GameState& gs = state();
        if (mode_ == Mode::Play && core::phase_of(gs.flow.stage) == core::Phase::Command && !gs.result &&
            !bot_sides_[core::side_index(core::turn_side(gs))]) {
            if (const std::optional<MissionPanelView>& view = mission_view_now()) {
                plan_ = command_plan(gs, *view, core::turn_side(gs), card_forecasts_now());
            }
        }
    }
    return plan_;
}

// Look A part 11 (D-190): each plan item's number beside the objectives it is about, as the mockups draw them: a bone
// square to do, outlined to keep; several on one objective side by side.
void App::draw_plan_marks() {
    const std::optional<CommandPlan>& plan = command_plan_now();
    if (!plan || !state().mission) return;
    const auto& objectives = state().mission->objectives;
    std::vector<int> placed(objectives.size(), 0);
    const float s = ui_scale();
    const float box = 18.0f * s;
    int n = 0;
    for (const PlanItem& item : plan->plan) {
        if (item.warning) continue;
        ++n;
        for (const std::size_t o : item.objectives) {
            if (o >= objectives.size()) continue;
            const core::ObjectiveArea& area = objectives[o];
            // Left of the objective's centre, clear of its plate (drawn beside the marker).
            const Vector2 c = camera_.to_screen(area.centre.x, area.centre.y);
            const Rectangle rect{c.x - box - 10.0f * s - static_cast<float>(placed[o]) * (box + 3.0f * s),
                                 c.y - box / 2.0f, box, box};
            ++placed[o];
            const Color bone{216, 200, 155, 255};
            if (item.keep) {
                DrawRectangleRec(rect, Color{32, 33, 37, 235});
                DrawRectangleLinesEx(rect, 1.5f * s, bone);
            } else {
                DrawRectangleRec(rect, bone);
            }
            const std::string text = std::to_string(n);
            const int size = static_cast<int>(13.0f * s);
            const int w = board_text_width(text.c_str(), size);
            board_text(text.c_str(), static_cast<int>(rect.x + (box - static_cast<float>(w)) / 2.0f),
                       static_cast<int>(rect.y + (box - static_cast<float>(size)) / 2.0f), size,
                       item.keep ? bone : Color{17, 18, 20, 255});
        }
    }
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
    // M182a (D-201): the side's Combat Doctrines (D-180): each once per battle, and the units it is active for now.
    if (const std::vector<DoctrineView> doctrines = side_doctrine_views(state(), stratagems_side_); !doctrines.empty()) {
        ImGui::SeparatorText("Combat Doctrines");
        for (const DoctrineView& d : doctrines) {
            ImGui::TextColored(d.active_for.empty() ? ImVec4(0.75f, 0.75f, 0.75f, 1.0f) : ImVec4(0.45f, 0.95f, 0.45f, 1.0f),
                               "%s", d.title.c_str());
            if (ImGui::BeginItemTooltip()) {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
                ImGui::TextUnformatted(d.effect.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            ImGui::Indent();
            std::string status = doctrine_status_text(d);
            if (!d.active_for.empty()) {
                status += ". Active for " + std::to_string(d.active_for.size()) +
                          (d.active_for.size() == 1 ? " unit: " : " units: ");
                for (std::size_t i = 0; i < d.active_for.size(); ++i) {
                    status += (i == 0 ? "" : ", ") + unit_display_name(state(), d.active_for[i]);
                }
            }
            ImGui::TextDisabled("%s", status.c_str());
            ImGui::Unindent();
        }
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

bool App::dice_cover_panel() {
    if (!has_view() || mode_ != Mode::Play || !session_) return false;
    return dice_.active() || roll_prompt_card().has_value() || window_prompt_card().has_value() ||
           window_popup_card() != nullptr;
}

void App::draw_decision_cards(bool floating) {
    // Look A (D-190, part 3): the cards of the stratagems and rules a decision is about, under its buttons in the action
    // panel (they were a window over the board's corner). One card is open; more are headings opened by a click. While
    // a dice card covers the panel they are a window beside it, so a rule offered after a roll can still be read.
    if (mode_ != Mode::Play || !state().pending || bot_sides_[core::side_index(state().pending->side)]) return;
    // D-282: once per step (core's legal actions and window, about 0.2 s in a Debug build), not every frame.
    const std::tuple<std::size_t, std::uint64_t, bool> key{session_->history().size(), generation_,
                                                           showing_held_state()};
    if (decision_cards_key_ != key) {
        decision_cards_key_ = key;
        decision_cards_ = decision_cards(state());
    }
    const std::vector<DecisionCard>& cards = decision_cards_;
    if (cards.empty()) return;
    if (floating) {
        const Rectangle area = board_area();
        const float em = ImGui::GetFontSize();
        const float width = em * 22.0f;
        ImGui::SetNextWindowPos(ImVec2(area.x + area.width - width - em * 0.5f, area.y + em * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, area.height * 0.8f));
        ImGui::SetNextWindowBgAlpha(0.92f);
        if (ImGui::Begin("Cards##cards", nullptr,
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
        return;
    }
    ImGui::Spacing();
    ImGui::Separator();
    theme::section(cards.size() == 1 ? "CARD" : "CARDS");
    ImGui::PushID("cards");
    for (std::size_t i = 0; i < cards.size(); ++i) {
        const std::string name =
            cards[i].stratagem ? cards[i].stratagem->name + " (" + std::to_string(cards[i].stratagem->cp) + " CP)"
                               : cards[i].rule    ? cards[i].rule->name
                                                  : std::string("Card");
        ImGui::PushID(static_cast<int>(i));
        ImGui::SetNextItemOpen(cards.size() == 1, ImGuiCond_Appearing);
        if (ImGui::TreeNodeEx(name.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth)) {
            if (cards[i].stratagem) draw_stratagem_card(*cards[i].stratagem, cards[i].discount);
            if (cards[i].rule) draw_rule_card(*cards[i].rule);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    ImGui::PopID();
}

void App::draw_toolbar() {
    if (ImGui::Button("Main menu")) leave_game(Leave::MainMenu);  // M38: this game is discarded
    ImGui::SetItemTooltip("Back to the start screen. Asks first if you have played since the game was last saved.");
    ImGui::SameLine();
    if (ImGui::Button("New game")) leave_game(Leave::NewGame);
    // D-185 (the playability review's items 2 and 9): Save beside the game buttons, with its key, and the controls.
    // Look A (D-190): Undo is on the top bar, and this row is in the Menu.
    if (mode_ == Mode::Play && session_.has_value()) {
        ImGui::SameLine();
        if (ImGui::Button("Save")) save_game();
        ImGui::SetItemTooltip("Save this game (Ctrl+S). Files has more.");
    }
    ImGui::SameLine();
    if (ImGui::Button("Controls")) controls_open_ = !controls_open_;
    ImGui::SetItemTooltip("Controls: the mouse and the keys (F1).");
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
    // M88 (D-087): the terrain areas are described on the board's hover (look A, D-190: the list here was dropped by
    // Joe's decision of 2026-12-22).
}

void App::draw_unit_list(const core::GameState& s) {
    // M76 (D-082 part 2): the units not set up yet are listed, never left out: the side setting one up now first (a
    // click on one starts placing it, for a human), then the other side's, greyed.
    if (!s.undeployed.empty()) draw_not_set_up(s);
    // Look A (D-190): each side's army on its own tab: its units on the battlefield (a click opens the datasheet), then
    // those in strategic reserves and embarked.
    ImGui::Spacing();
    if (!ImGui::BeginTabBar("##armies")) return;
    for (const core::Side side : {core::Side::A, core::Side::B}) {
        std::string tab = side_name(side) + ": " + s.side(side).name;
        if (mode_ == Mode::Play && bot_sides_[core::side_index(side)]) tab += " (bot)";  // M38
        ImGui::PushStyleColor(ImGuiCol_TabSelectedOverline, to_imvec(side_color(side)));
        const bool open = ImGui::BeginTabItem((tab + "##army" + side_name(side)).c_str());
        ImGui::PopStyleColor();
        if (!open) continue;
        draw_army(s, side);
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

void App::draw_army(const core::GameState& s, core::Side side) {
    const float right = ImGui::GetContentRegionMax().x;
    for (const core::Unit& u : s.units) {
        if (u.side != side) continue;
        ImGui::PushID(static_cast<int>(u.id.v));
        const ImVec2 start = ImGui::GetCursorPos();
        const bool selected = selected_unit_ && *selected_unit_ == u.id;
        if (ImGui::Selectable("##unit", selected, ImGuiSelectableFlags_AllowOverlap,
                              ImVec2(0.0f, ImGui::GetTextLineHeight()))) {
            open_sheet(u.id);
        }
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextUnformatted(unit_display_name(s, u.id).c_str());
            if (const std::optional<UnitStatus> status = unit_status(s, u.id)) {
                ImGui::TextUnformatted(unit_status_text(s, *status).c_str());
            }
            for (const std::string& t : unit_rule_tags(s, u)) ImGui::TextColored(theme::kBone, "%s", t.c_str());  // M182a
            ImGui::TextDisabled("Click for its datasheet.");
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::SetCursorPos(start);
        unit_swatch(u.id);  // D-065: the board's shade and number
        const bool gone = u.models.empty();
        if (gone) {
            ImGui::TextDisabled("%s", unit_display_name(s, u.id).c_str());
        } else {
            ImGui::TextUnformatted(unit_display_name(s, u.id).c_str());
        }
        std::string tags;
        if (u.battle_shocked) tags += "shocked ";
        if (!gone && core::is_engaged(s, u)) tags += "in combat ";
        const std::string count = std::to_string(u.models.size()) + "/" + std::to_string(u.starting_strength);
        const theme::FontScope mono(theme::fonts().mono, 0.9f);
        const float tags_w = tags.empty() ? 0.0f : ImGui::CalcTextSize(tags.c_str()).x;
        const float count_w = ImGui::CalcTextSize(count.c_str()).x;
        ImGui::SameLine();  // the name's end (after an item the cursor is at the next line's start)
        const float name_end = ImGui::GetCursorPosX();
        ImGui::SameLine(std::max(name_end, right - count_w - tags_w - ImGui::GetStyle().ItemSpacing.x));
        if (!tags.empty()) {
            ImGui::TextColored(u.battle_shocked ? theme::kBad : theme::kAmber, "%s", tags.c_str());
            ImGui::SameLine(0.0f, 0.0f);
        }
        ImGui::TextColored(gone ? theme::kTextDim : theme::kText, "%s", count.c_str());
        ImGui::PopID();
    }
    // M110 (D-112): the units in strategic reserves (20.01), not on the battlefield.
    if (const std::vector<std::string> lines = reserves_lines(s, side); !lines.empty()) {
        ImGui::Spacing();
        theme::section("IN STRATEGIC RESERVES");
        ImGui::SetItemTooltip("%s (%s)", strategic_reserves_help().summary.c_str(), strategic_reserves_help().rule.c_str());
        for (const std::string& line : lines) {
            ImGui::Bullet();
            ImGui::TextWrapped("%s", line.c_str());
        }
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", reserves_note(s).c_str());
        ImGui::PopStyleColor();
    }
    // M111 (D-113): the units embarked within a TRANSPORT (18.01, 18.02), not on the battlefield.
    if (const std::vector<std::string> lines = embarked_lines(s, side); !lines.empty()) {
        ImGui::Spacing();
        theme::section("EMBARKED");
        ImGui::SetItemTooltip("%s (%s)", transports_help().summary.c_str(), transports_help().rule.c_str());
        for (const std::string& line : lines) {
            ImGui::Bullet();
            ImGui::TextWrapped("%s", line.c_str());  // a long line wraps at the panel's width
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

void App::draw_rings() {
    ImGui::TextDisabled("Shown when relevant (hover for details):");
    overlay_toggle(RingKind::MoveRange, &overlays_.move_range);
    overlay_toggle(RingKind::Engagement, &overlays_.engagement);
    overlay_toggle(RingKind::Coherency, &overlays_.coherency);
    overlay_toggle(RingKind::WeaponRange, &overlays_.ranges);
    overlay_toggle(RingKind::ChargeDistance, &overlays_.charge);
    if (state().army_rules) overlay_toggle(RingKind::Aura, &overlays_.auras);  // M153 (D-155)
}

void App::draw_play_options() {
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
    // M182a (D-201, M183's check): every core stratagem the setting covers, and the army rules' own uses.
    ImGui::SetItemTooltip("Ask you whenever you can use a stratagem: Command Re-roll just after one of your rolls, "
                          "Insane Bravery just before a battle-shock roll (15.02, 15.04); in your turn, Explosives "
                          "when you pick a unit to shoot, Crushing Impact just after a charge move (15.05, 15.06) and "
                          "Epic Challenge just after one of your CHARACTER units is selected to fight (15.03); in your "
                          "opponent's turn, Fire Overwatch and Rapid Ingress at the end of their Movement phase, "
                          "Heroic Intervention at the end of their Charge phase, Counteroffensive just after one of "
                          "their units has fought and Smokescreen at the start of their Shooting phase (15.08, 15.07, "
                          "15.11, 15.12, 15.10). With army rules on, also your army's own stratagems and the rules "
                          "you can choose to use. Off: you are never asked, those rules aren't used, and you keep "
                          "your CP.");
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
    theme::section("FILES: SAVE, LOAD, REPLAYS");
    const bool playing = mode_ == Mode::Play && session_.has_value();
    ImGui::InputText("##save", save_path_, sizeof(save_path_));
    ImGui::SameLine();
    ImGui::BeginDisabled(!playing);
    if (ImGui::Button("Save##file")) save_game();  // the toolbar above has its own Save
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
