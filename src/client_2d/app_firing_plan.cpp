// D-190 part 29, the mockups' "FIRING PLAN - BEFORE YOU FIRE": App's panel, keys and board lines for a unit whose weapons
// the player looks over before it shoots (D-031's per-model editor). What each weapon can do and why comes from
// firing_plan.hpp; the shot is the plan's, submitted as any other (D-024).

#include "app.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "board_font.hpp"
#include "dice_cards.hpp"
#include "reaction_card.hpp"
#include "unit_status.hpp"

namespace wh40k::client::app {

namespace {

constexpr Color kAimed{227, 166, 60, 235};   // amber: at the unit the player picked
constexpr Color kElsewhere{236, 232, 222, 230};  // white: at another one
constexpr Color kBlocked{222, 98, 85, 235};  // red: the line terrain hides

// "4", "1-5", "1-3, 6": the models of a row.
std::string numbers_text(const std::vector<int>& numbers) {
    std::string out;
    for (std::size_t i = 0; i < numbers.size();) {
        std::size_t last = i;
        while (last + 1 < numbers.size() && numbers[last + 1] == numbers[last] + 1) ++last;
        out += (out.empty() ? "" : ", ") + std::to_string(numbers[i]);
        if (last > i) out += "-" + std::to_string(numbers[last]);
        i = last + 1;
    }
    return out;
}

// The models' numbers in their side's colour: a disc for one, a rounded plate for several.
void number_badge(const std::string& text, bool dim, const ImVec4& colour, float height) {
    const theme::FontScope font(theme::fonts().bold, 0.85f);
    const ImVec2 t = ImGui::CalcTextSize(text.c_str());
    const ImVec2 size(std::max(height, t.x + height * 0.6f), height);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(dim ? theme::kRaised : colour), height * 0.5f);
    dl->AddText(ImVec2(p.x + (size.x - t.x) * 0.5f, p.y + (size.y - t.y) * 0.5f),
                ImGui::GetColorU32(dim ? theme::kTextDim : theme::kBg), text.c_str());
    ImGui::Dummy(size);
}

// One of the two tabs: the active one brighter, with the amber line under it.
bool plan_tab(const char* label, bool active) {
    const float em = ImGui::GetFontSize();
    const ImVec2 size(ImGui::CalcTextSize(label).x + em * 1.6f, std::round(ImGui::GetFrameHeight() * 1.3f));
    ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::kRaised : theme::kPanel);
    ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::kText : theme::kTextDim);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(2);
    if (active) {
        const ImVec2 a = ImGui::GetItemRectMin();
        const ImVec2 b = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(a.x, b.y - std::max(2.0f, em * 0.12f)), b,
                                                  ImGui::GetColorU32(theme::kAmber));
    }
    return pressed;
}

}  // namespace

App::FiringPanel* App::firing_panel() {
    ShotPlan* plan = mode_ == Mode::Play && session_ && board_.custom_shot() && board_current() ? board_.shot_plan() : nullptr;
    if (plan == nullptr) {
        firing_.reset();
        return nullptr;
    }
    const bool opened = !firing_;
    if (opened) firing_.emplace();
    FiringPanel& f = *firing_;
    core::action::Shoot shot = plan->expand();
    const std::pair<std::size_t, std::uint64_t> at{session_->history().size(), generation_};
    if (!opened && f.at == at && f.shot == shot && f.seen_whole_unit == f.whole_unit) return &f;
    std::optional<FiringWeapon> picked;  // the picked row's, which can stand elsewhere in the view made now
    if (!opened && f.row < f.view.rows.size()) picked = f.view.rows[f.row].weapons.front();
    f.view = firing_plan_view(state(), *plan, f.whole_unit);
    if (opened) {
        // A small unit model by model, a big one by weapon: whichever fits the panel.
        const FiringPlanView each = firing_plan_view(state(), *plan, false);
        f.whole_unit = each.rows.size() > 6;
        if (!f.whole_unit) f.view = each;
    }
    if (opened || f.seen_whole_unit != f.whole_unit) {
        f.row = first_firing_row(f.view);
    } else {
        f.row = picked ? firing_row_of(f.view, *picked) : 0;
    }
    f.at = at;
    f.shot = std::move(shot);
    f.seen_whole_unit = f.whole_unit;
    f.forecasts = f.shot.shots.empty() ? std::vector<AttackForecast>{} : forecaster()(state(), f.shot);
    f.blocked.clear();
    std::vector<core::ModelId> looked;
    for (const FiringRow& r : f.view.rows) {
        if (!f.view.aimed || !r.why.starts_with("can't see")) continue;  // not one it needs no line of sight to (10.07)
        for (const FiringWeapon& w : r.weapons) {
            if (std::find(looked.begin(), looked.end(), w.model) != looked.end()) continue;
            looked.push_back(w.model);
            if (const auto line = blocked_sight(state(), w.model, *f.view.aimed)) f.blocked.push_back(*line);
        }
    }
    return &f;
}

bool App::board_current() const {
    return session_ && board_key_ == BoardKey{generation_, mode_, session_->history().size()};
}

bool App::firing_keys() const {
    // As the weapon menu's Space (draw_menu_footer): not while a card, a notice, a window or a list answers the keys.
    return !waiting_for_dice() && !phase_notice_ && !round_summary_ && !notice_open_ && !open_sheet_ && !leaving_ &&
           !stratagems_open_ && !end_warning_ && !menu_open_ && !settings_focused_ && !ImGui::GetIO().WantTextInput &&
           !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
}

void App::draw_firing_deck(ShotPlan& plan) {
    // M111 (D-113): 24.14 Firing Deck: the embarked models' weapons the TRANSPORT can take, up to X (one per model).
    const core::Unit* transport = state().find_unit(plan.unit());
    const std::optional<int> deck = transport != nullptr ? core::firing_deck_x(*transport) : std::nullopt;
    if (!deck || plan.type() == core::ShootingType::Snap) return;
    const std::vector<core::FiringDeckWeapon> options = core::firing_deck_options(state(), plan.unit());
    if (options.empty()) return;
    ImGui::Spacing();
    theme::section(("FIRING DECK " + std::to_string(*deck)).c_str());
    ImGui::TextDisabled("Up to %d embarked models lend a ranged weapon; their units can't shoot this turn.", *deck);
    std::optional<std::vector<core::FiringDeckWeapon>> changed;
    for (std::size_t i = 0; i < options.size(); ++i) {
        const std::vector<core::FiringDeckWeapon>& lent = plan.firing_deck();
        bool on = std::find(lent.begin(), lent.end(), options[i]) != lent.end();
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Checkbox(firing_deck_label(state(), options[i]).c_str(), &on)) {
            changed = toggle_firing_deck(state(), plan.unit(), lent, options[i], *deck);
        }
        ImGui::PopID();
    }
    if (changed) plan.set_firing_deck(state(), std::move(*changed));
}

void App::draw_firing_row(FiringPanel& f, std::size_t i, ShotPlan& plan) {
    const FiringRow& r = f.view.rows[i];
    const float em = ImGui::GetFontSize();
    const float line = ImGui::GetTextLineHeight();
    const float height = std::round(line * 2.0f + em * 0.8f);
    const float width = ImGui::GetContentRegionAvail().x;
    const float combo_w = f.list_w;
    const bool dim = !r.target;
    const ImVec2 top = ImGui::GetCursorPos();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 end(p.x + width, p.y + height);
    if (r.switched) {
        ImVec4 tint = theme::kAmber;
        tint.w = 0.10f;
        dl->AddRectFilled(p, end, ImGui::GetColorU32(tint));
    }
    if (i == f.row) dl->AddRectFilled(p, ImVec2(p.x + std::max(2.0f, em * 0.15f), end.y), ImGui::GetColorU32(theme::kAmber));
    dl->AddLine(ImVec2(p.x, end.y), end, ImGui::GetColorU32(theme::kLine));
    // The row itself: a click picks it (Tab's and H's), the whole reason on its hover.
    if (ImGui::InvisibleButton("##row", ImVec2(width - combo_w - em * 0.5f, height))) f.row = i;
    if (ImGui::IsItemHovered() && theme::begin_tooltip()) {
        ImGui::PushTextWrapPos(em * 26.0f);
        ImGui::Text("%s: %s", numbers_text(r.numbers).c_str(), r.name.c_str());
        if (!r.stats.empty()) ImGui::TextDisabled("%s", r.stats.c_str());
        if (!r.why.empty()) ImGui::TextColored(theme::kAmber, "%s", r.why.c_str());
        if (!r.reason.empty()) ImGui::TextUnformatted(r.reason.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    const float badge = std::round(line * 1.35f);
    ImGui::SetCursorPos(ImVec2(top.x + em * 0.45f, top.y + (height - badge) * 0.5f));
    const core::Unit* shooter = state().find_unit(plan.unit());
    number_badge(numbers_text(r.numbers), dim, to_imvec(side_color(shooter != nullptr ? shooter->side : core::Side::A)), badge);
    const float x = ImGui::GetItemRectMax().x + em * 0.55f;
    const float room = p.x + width - combo_w - em * 0.6f - x;
    const std::string name = r.weapons.size() > 1 ? r.name + " \u00d7" + std::to_string(r.weapons.size()) : r.name;
    dl->AddText(ImVec2(x, p.y + em * 0.35f), ImGui::GetColorU32(dim ? theme::kTextDim : theme::kText),
                fit_one_line(name, room).c_str());
    {
        const theme::FontScope smaller(theme::fonts().text, 0.85f);
        const bool why = !r.why.empty();
        dl->AddText(ImVec2(x, p.y + em * 0.35f + line), ImGui::GetColorU32(why && !r.options.empty() ? theme::kAmber : theme::kTextDim),
                    fit_one_line(why ? r.why : r.stats, room).c_str());
    }
    // Its target: a list of the units it can shoot, and Hold fire.
    ImGui::SetCursorPos(ImVec2(top.x + width - combo_w, top.y + (height - ImGui::GetFrameHeight()) * 0.5f));
    const float dot = em * 0.22f;
    const auto dot_colour = [&](core::UnitId unit) {
        const core::Unit* u = state().find_unit(unit);
        const bool aimed = !f.view.aimed || unit == *f.view.aimed;
        return ImGui::GetColorU32(aimed && u != nullptr ? to_imvec(side_color(u->side)) : theme::kText);
    };
    ImGui::SetNextItemWidth(combo_w);
    if (r.options.empty()) {
        ImGui::BeginDisabled();
        const bool range = r.why.empty() || r.why.starts_with("out of range");
        if (ImGui::BeginCombo("##target", range ? "Nothing in range" : "No target")) ImGui::EndCombo();
        ImGui::EndDisabled();
    } else {
        std::string now = "Hold fire";
        if (r.target) now = "    " + unit_player_name(state(), *r.target);
        ImGui::PushStyleColor(ImGuiCol_Border, r.switched ? theme::kAmber : theme::kLine);
        const ImVec2 box = ImGui::GetCursorScreenPos();
        const bool open = ImGui::BeginCombo("##target", now.c_str());
        ImGui::PopStyleColor();
        if (open) {
            f.row = i;
            f.list_open = true;
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();  // as the Menu's (D-281)
            std::optional<std::optional<FiringOption>> pick;
            for (std::size_t o = 0; o < r.options.size(); ++o) {
                const FiringOption& option = r.options[o];
                ImGui::PushID(static_cast<int>(o));
                const ImVec2 at = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable(("    " + option.label).c_str(), option.chosen)) pick = option;
                ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(at.x + em * 0.3f, at.y + line * 0.5f), dot,
                                                            dot_colour(option.target));
                ImGui::PopID();
            }
            if (ImGui::Selectable("    Hold fire", !r.target)) pick.emplace(std::nullopt);
            ImGui::EndCombo();
            if (pick) set_firing_row(plan, r, *pick);
        }
        if (r.target) {
            dl->AddCircleFilled(ImVec2(box.x + ImGui::GetStyle().FramePadding.x + em * 0.3f,
                                       box.y + ImGui::GetFrameHeight() * 0.5f),
                                dot, dot_colour(*r.target));
        }
    }
    ImGui::SetCursorPos(ImVec2(top.x, top.y + height));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

void App::draw_firing_plan() {
    FiringPanel* f = firing_panel();
    ShotPlan* plan = board_.shot_plan();
    if (f == nullptr || plan == nullptr) return;
    const float em = ImGui::GetFontSize();
    theme::section("FIRING PLAN \u00b7 BEFORE YOU FIRE");
    {
        const theme::FontScope font(theme::fonts().heading, 1.85f);
        unit_swatch(plan->unit());
        ImGui::TextColored(theme::kText, "%s", unit_display_name(state(), plan->unit()).c_str());
    }
    if (ImGui::IsItemClicked()) open_sheet(plan->unit());
    if (plan_tab("Whole unit", f->whole_unit)) f->whole_unit = true;
    ImGui::SameLine(0.0f, 0.0f);
    if (plan_tab("Model by model", !f->whole_unit)) f->whole_unit = false;
    ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
    f->list_open = false;
    {
        const float row_w = ImGui::GetContentRegionAvail().x;
        float name_w = 0.0f;
        for (const FiringRow& r : f->view.rows) {
            if (!r.target) continue;
            name_w = std::max(name_w, ImGui::CalcTextSize(("    " + unit_player_name(state(), *r.target)).c_str()).x);
        }
        const float list_w = name_w + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetFrameHeight();
        f->list_w = std::round(std::clamp(list_w, row_w * 0.42f, row_w * 0.56f));
    }
    for (std::size_t i = 0; i < f->view.rows.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        draw_firing_row(*f, i, *plan);
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    if (f->view.rows.empty()) ImGui::TextDisabled("It has no ranged weapon.");
    if (!f->view.note_title.empty()) {
        // The note: tinted, an amber edge on its left.
        ImGui::Dummy(ImVec2(0.0f, em * 0.5f));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const float pad = em * 0.7f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);
        ImGui::Dummy(ImVec2(0.0f, pad * 0.6f));
        ImGui::Indent(pad);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - pad * 2.0f);
        {
            const theme::FontScope bold(theme::fonts().bold);
            ImGui::TextWrapped("%s", f->view.note_title.c_str());
        }
        ImGui::TextWrapped("%s", f->view.note.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Unindent(pad);
        const float bottom = ImGui::GetItemRectMax().y + pad * 0.6f;
        dl->ChannelsSetCurrent(0);
        ImVec4 tint = theme::kAmber;
        tint.w = 0.12f;
        dl->AddRectFilled(p, ImVec2(p.x + width, bottom), ImGui::GetColorU32(tint));
        dl->AddRectFilled(p, ImVec2(p.x + std::max(2.0f, em * 0.18f), bottom), ImGui::GetColorU32(theme::kAmber));
        dl->ChannelsMerge();
        ImGui::Dummy(ImVec2(0.0f, pad * 0.6f));
    }
    ImGui::Dummy(ImVec2(0.0f, em * 0.4f));
    theme::section("EXPECTED");
    if (f->view.targets.empty()) ImGui::TextDisabled("Every weapon holds fire.");
    for (const FiringTarget& t : f->view.targets) {
        const auto cast = std::find_if(f->forecasts.begin(), f->forecasts.end(),
                                       [&](const AttackForecast& a) { return a.target == t.unit; });
        const std::string damage =
            cast != f->forecasts.end() ? "\u2248 " + one_decimal(cast->damage) + " dmg" : std::string();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        float damage_w = 0.0f;
        {
            const theme::FontScope mono(theme::fonts().mono, 0.9f);
            damage_w = ImGui::CalcTextSize(damage.c_str()).x;
            ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + width - damage_w, p.y),
                                                ImGui::GetColorU32(theme::kTextDim), damage.c_str());
        }
        const core::Unit* u = state().find_unit(t.unit);
        ImGui::GetWindowDrawList()->AddCircleFilled(
            ImVec2(p.x + em * 0.3f, p.y + ImGui::GetTextLineHeight() * 0.5f), em * 0.22f,
            ImGui::GetColorU32(t.aimed && u != nullptr ? to_imvec(side_color(u->side)) : theme::kText));
        ImGui::BeginGroup();
        ImGui::Indent(em * 0.8f);
        for (const std::string& text : wrap_lines(unit_player_name(state(), t.unit) + " \u00b7 " + t.what,
                                                  width - em * 1.4f - damage_w, 3)) {
            ImGui::TextUnformatted(text.c_str());
        }
        ImGui::Unindent(em * 0.8f);
        ImGui::EndGroup();
        if (cast != f->forecasts.end()) theme::item_tooltip("%s", forecast_text(*cast).c_str());
        ImGui::Separator();
    }
    {
        // M211b (D-244): the units its missile hits beside the ones listed.
        std::vector<core::UnitId> listed;
        for (const FiringTarget& t : f->view.targets) listed.push_back(t.unit);
        draw_missile_hits(missile_hits(state(), f->shot, f->forecasts), listed);
    }
    draw_firing_deck(*plan);
}

void App::leave_firing_plan() {
    // D-190 part 31: back to the target it was opened on, its weapon choices in the panel again, not to picking one.
    const ShotPlan* plan = board_.shot_plan();
    const std::optional<core::UnitId> target =
        plan != nullptr && plan->unit_default() ? std::optional(plan->unit_default()->target) : std::nullopt;
    board_.cancel();
    if (!target) return;
    const ClickResult r = board_.click(state(), *target);
    if (r.menu.empty()) return;
    menu_unit_ = target;
    apply(r);
    if (const core::Unit* u = state().find_unit(*target); u != nullptr && !u->models.empty()) {
        menu_anchor_ = u->models.front().position;  // the mouse is over the panel
    }
}

void App::draw_firing_foot() {
    FiringPanel* f = firing_panel();
    ShotPlan* plan = board_.shot_plan();
    if (f == nullptr || plan == nullptr) return;
    const float em = ImGui::GetFontSize();
    const float gap = std::round(em * 0.5f);  // whole pixels: see draw_pinned_main
    const float height = std::round(ImGui::GetFrameHeight() * 1.6f);
    const float width = ImGui::GetContentRegionAvail().x;
    const float back_w = std::round(width * 0.18f);
    const float hold_w = std::round(width * 0.38f);
    const bool keys = firing_keys();
    const bool back = theme::quiet_button("Back", ImVec2(back_w, height));
    if (ImGui::IsItemHovered()) theme::tooltip("Back to the target's weapon choices (Esc). Changes made here are dropped.");
    ImGui::SameLine(0.0f, gap);
    const FiringRow* row = f->row < f->view.rows.size() ? &f->view.rows[f->row] : nullptr;
    const bool can_hold = row != nullptr && row->target.has_value();
    ImGui::BeginDisabled(!can_hold);
    const bool hold = theme::quiet_button("Hold fire", ImVec2(hold_w, height));
    // Whose: the row the panel marks, by the model's number, or by the weapon too when the model has another row.
    if (row != nullptr) {
        const auto same = std::count_if(f->view.rows.begin(), f->view.rows.end(),
                                        [&](const FiringRow& r) { return r.numbers == row->numbers; });
        theme::item_tooltip("Hold fire with %s (H).",
                            same > 1 ? row->name.c_str() : ("model " + numbers_text(row->numbers)).c_str());
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, gap);
    const bool can_fire = !f->shot.shots.empty();
    ImGui::BeginDisabled(!can_fire);
    const bool fire = theme::main_button("Fire", "Space", ImVec2(width - back_w - hold_w - 2.0f * gap, height));
    ImGui::EndDisabled();
    if (keys && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) f->row = next_firing_row(f->view, f->row);
    if (back) {
        leave_firing_plan();
        return;
    }
    if (can_hold && (hold || (keys && ImGui::IsKeyPressed(ImGuiKey_H, false)))) {
        set_firing_row(*plan, *row, std::nullopt);
        return;  // the view is made again from the plan next frame
    }
    if (can_fire && (fire || (keys && ImGui::IsKeyPressed(ImGuiKey_Space, false)))) {
        submit_all({core::GameAction{core::action::Shoot{f->shot}}});
    }
}

std::vector<std::pair<core::UnitId, std::string>> App::firing_words() {
    std::vector<std::pair<core::UnitId, std::string>> words;
    const FiringPanel* f = firing_panel();
    if (f == nullptr) return words;
    for (const FiringTarget& t : f->view.targets) {
        const auto shots = std::count_if(f->shot.shots.begin(), f->shot.shots.end(),
                                         [&](const core::ShotDeclaration& d) { return d.target == t.unit; });
        const bool one_kind = t.what.find(", ") == std::string::npos;
        words.emplace_back(t.unit, one_kind ? t.what : std::to_string(shots) + " weapons");
    }
    return words;
}

void App::draw_firing_lines(const core::GameState& gs) {
    const FiringPanel* f = firing_panel();
    if (f == nullptr) return;
    const float s = ui_scale();
    draw_missile_aim(gs, f->shot);  // M211b (D-244)
    for (const FireLine& l : fire_lines(gs, f->shot)) {
        if (l.marker) continue;
        const bool aimed = !f->view.aimed || l.target == *f->view.aimed;
        if (const auto line = shot_line(gs, l.model, l.target, true)) {
            DrawLineEx(camera_.to_screen(line->from), camera_.to_screen(line->to), 2.0f * s, aimed ? kAimed : kElsewhere);
        }
    }
    for (const core::SightLine& b : f->blocked) {
        const Vector2 to = camera_.to_screen(b.to);
        draw_dashed(camera_.to_screen(b.from), to, 1.75f * s, 6.0f * s, 5.0f * s, kBlocked);
        const float r = 7.0f * s;
        const float d = 3.0f * s;
        DrawCircleV(to, r, Color{24, 14, 14, 255});
        DrawRing(to, r - 1.5f * s, r, 0.0f, 360.0f, 24, kBlocked);
        DrawLineEx(Vector2{to.x - d, to.y - d}, Vector2{to.x + d, to.y + d}, 1.75f * s, kBlocked);
        DrawLineEx(Vector2{to.x - d, to.y + d}, Vector2{to.x + d, to.y - d}, 1.75f * s, kBlocked);
    }
    // The units it fires at, ringed.
    for (const FiringTarget& t : f->view.targets) {
        const core::Unit* u = gs.find_unit(t.unit);
        if (u == nullptr) continue;
        for (const core::Model& m : u->models) {
            if (m.base.shape != core::BaseShape::Round) {  // D-074 part 3: round the oval at its facing
                draw_base_outline(camera_, core::pose_of(m), 3.5f * s, 1.5f * s, RAYWHITE);
                continue;
            }
            const float r = camera_.to_px(m.base.diameter_mm * 0.5f) + 3.5f * s;
            constexpr int kDashes = 24;
            for (int i = 0; i < kDashes; i += 2) {
                const float a = 360.0f * static_cast<float>(i) / kDashes;
                DrawRing(camera_.to_screen(m.position), r, r + 1.5f * s, a, a + 360.0f / kDashes, 4, RAYWHITE);
            }
        }
    }
    // The shooter's models by the numbers of the panel's rows.
    const core::Unit* shooter = gs.find_unit(f->shot.unit);
    if (shooter == nullptr) return;
    // Each under its model, as the mockup draws them; on the models when one would lie over another of them.
    const int size = static_cast<int>(std::lround(12.0f * s));
    std::vector<Rectangle> bases;
    std::vector<Rectangle> tags;
    for (const core::Model& m : shooter->models) {
        const Vector2 c = camera_.to_screen(m.position);
        const float r = camera_.to_px(std::max(m.base.diameter_mm, m.base.length_mm) * 0.5f);
        const float w = static_cast<float>(board_text_width(std::to_string(tags.size() + 1).c_str(), size)) + 6.0f * s;
        const float h = static_cast<float>(size) + 1.0f * s;
        bases.push_back(Rectangle{c.x - r, c.y - r, 2.0f * r, 2.0f * r});
        tags.push_back(Rectangle{c.x - w * 0.5f, c.y + r + 1.0f * s, w, h});
    }
    const bool on_models = std::any_of(tags.begin(), tags.end(), [&](const Rectangle& t) {
        return std::any_of(bases.begin(), bases.end(), [&](const Rectangle& each) { return CheckCollisionRecs(t, each); });
    });
    for (std::size_t i = 0; i < tags.size(); ++i) {
        const std::string text = std::to_string(i + 1);
        const float w = static_cast<float>(board_text_width(text.c_str(), size));
        Rectangle tag = tags[i];
        if (on_models) tag.y = bases[i].y + (bases[i].height - tag.height) * 0.5f;
        DrawRectangleRec(tag, side_color(shooter->side));
        board_text(text.c_str(), static_cast<int>(std::lround(tag.x + (tag.width - w) * 0.5f)), static_cast<int>(std::lround(tag.y)), size,
                   Color{17, 18, 20, 255});
    }
}

}  // namespace wh40k::client::app
