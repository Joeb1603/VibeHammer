// App's fixed layout (D-028): the click menu, the phase bar, the sidebar and its panels. D-024: the client reads core
// and changes the game only through GameSession.

#include "app.hpp"
#include "board_font.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace wh40k::client::app {

std::string fit_one_line(const std::string& text, float width, bool* cut) {
    if (cut != nullptr) *cut = false;
    if (ImGui::CalcTextSize(text.c_str()).x <= width) return text;
    if (cut != nullptr) *cut = true;
    const float dots = ImGui::CalcTextSize("...").x;
    std::size_t n = text.size();
    while (n > 0 && ImGui::CalcTextSize(text.c_str(), text.c_str() + n).x + dots > width) {
        --n;
        while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;  // back to the character's start
    }
    return text.substr(0, n) + "...";
}

std::vector<std::string> wrap_lines(const std::string& text, float width, std::size_t most) {
    std::vector<std::string> lines;
    std::string rest = text;
    while (!rest.empty() && lines.size() + 1 < most && ImGui::CalcTextSize(rest.c_str()).x > width) {
        std::size_t cut = 0;  // the last space the line can end at
        for (std::size_t i = rest.find(' '); i != std::string::npos; i = rest.find(' ', i + 1)) {
            if (ImGui::CalcTextSize(rest.c_str(), rest.c_str() + i).x > width) break;
            cut = i;
        }
        if (cut == 0) break;
        lines.push_back(rest.substr(0, cut));
        rest.erase(0, cut + 1);
    }
    if (!rest.empty()) lines.push_back(fit_one_line(rest, width));
    return lines;
}

bool App::menu_entry(const MenuEntry& e, bool* hovered) const {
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
    // Look A (D-190, the layout pass): a weapon as the mockups draw it, two lines: its name (and models) with what it is
    // expected to do on the right ("3.2 wnd", bone on the best), then its profile small and dim; the whole label, what
    // its abilities do to this volley and their help on hover.
    const float em = ImGui::GetFontSize();
    const float right = ImGui::GetContentRegionMax().x;
    const ImVec2 start = ImGui::GetCursorPos();
    const float line = ImGui::GetTextLineHeight();
    const std::string& title = e.short_label.empty() ? e.label : e.short_label;
    const float lines = (e.detail.empty() ? 1.0f : 1.95f) + (e.with.empty() ? 0.0f : 0.95f);
    const float height = line * lines + em * 0.35f;
    const bool clicked = ImGui::Selectable("##entry", false, ImGuiSelectableFlags_None, ImVec2(0.0f, height));
    const bool over = ImGui::IsItemHovered();
    if (hovered != nullptr) *hovered = over;
    if (over && theme::begin_tooltip()) {
        ImGui::PushTextWrapPos(em * 26.0f);
        ImGui::TextUnformatted(e.label.c_str());
        if (!e.detail.empty()) ImGui::TextDisabled("%s", e.detail.c_str());
        if (!forecast.empty()) ImGui::TextColored(e.best ? theme::kBone : theme::kText, "%s", forecast.c_str());
        draw_effect_lines(e.effects);
        if (!e.help.empty()) {
            ImGui::Separator();
            draw_help(e.help);
        }
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    const ImVec2 end = ImGui::GetCursorPos();
    std::string side;  // what it is expected to do; beside the profile line when the target's chip takes the first
    if (e.forecast) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%s%.1f wnd", e.best ? "best  " : "", static_cast<double>(e.forecast->damage));
        side = buf;
    } else if (!e.effects.empty()) {
        side = "+" + std::to_string(e.effects.size());
    }
    // D-190 part 26: the mockups' "Tyrannofex 6" at the end of the weapon's line, in the target's colour.
    const core::Unit* target = e.target && !e.detail.empty() ? state().find_unit(*e.target) : nullptr;
    float chip_w = 0.0f;
    std::string chip;
    if (target != nullptr) {
        const theme::FontScope text(theme::fonts().text, 0.9f);
        chip = fit_one_line(unit_player_name(state(), *e.target), (right - start.x) * 0.45f);
        chip_w = ImGui::CalcTextSize(chip.c_str()).x + em * 1.5f;
    }
    float side_w = 0.0f;
    if (!side.empty()) {
        const theme::FontScope mono(theme::fonts().mono, 0.9f);
        side_w = ImGui::CalcTextSize(side.c_str()).x;
    }
    ImGui::SetCursorPos(ImVec2(start.x, start.y + em * 0.15f));
    {
        const theme::FontScope bold(theme::fonts().bold);
        bool cut = false;
        const std::string label = fit_one_line(title, right - start.x - (target != nullptr ? chip_w : side_w) - em * 0.8f, &cut);
        ImGui::TextUnformatted(label.c_str());
    }
    if (target != nullptr) {
        const theme::FontScope text(theme::fonts().text, 0.9f);
        ImGui::SetCursorPos(ImVec2(right - chip_w, start.y + em * 0.1f));
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const ImVec2 b(a.x + chip_w, a.y + line * 1.05f);
        const ImVec4 colour = target->side == core::Side::A ? theme::kSideA : theme::kSideB;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(colour.x, colour.y, colour.z, 0.12f)));
        dl->AddRect(a, b, ImGui::GetColorU32(ImVec4(colour.x, colour.y, colour.z, 0.7f)));
        const float mid = (a.y + b.y) * 0.5f;
        dl->AddCircleFilled(ImVec2(a.x + em * 0.55f, mid), em * 0.17f, ImGui::GetColorU32(colour));
        dl->AddText(ImVec2(a.x + em * 1.0f, mid - ImGui::GetTextLineHeight() * 0.5f), ImGui::GetColorU32(theme::kText),
                    chip.c_str());
    }
    if (!side.empty()) {
        const theme::FontScope mono(theme::fonts().mono, target != nullptr ? 0.85f : 0.9f);
        const float w = ImGui::CalcTextSize(side.c_str()).x;
        side_w = w;
        ImGui::SetCursorPos(ImVec2(right - w, start.y + (target != nullptr ? line * 1.05f + em * 0.15f : em * 0.2f)));
        ImGui::TextColored(e.best ? theme::kBone : theme::kTextDim, "%s", side.c_str());
    }
    if (!e.detail.empty()) {
        const theme::FontScope mono(theme::fonts().mono, 0.85f);
        ImGui::SetCursorPos(ImVec2(start.x, start.y + line * 1.05f + em * 0.15f));
        const float room = right - start.x - (target != nullptr ? side_w + em * 0.6f : 0.0f);
        ImGui::TextColored(theme::kTextDim, "%s", fit_one_line(e.detail, room).c_str());  // whole on the hover
    }
    if (!e.with.empty()) {
        // Where the unit's other weapons go, one dim line (the whole of it on hover).
        const theme::FontScope small(theme::fonts().text, 0.85f);
        ImGui::SetCursorPos(ImVec2(start.x, start.y + line * (e.detail.empty() ? 1.05f : 2.0f) + em * 0.15f));
        bool cut = false;
        const std::string with = fit_one_line("With it: " + e.with, right - start.x, &cut);
        ImGui::TextColored(theme::kTextDim, "%s", with.c_str());
    }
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
    // D-190 part 26: what the rolls need, as the mockups' chips, going onto a second row when they don't fit.
    if (!e.chips.empty()) {
        const theme::FontScope text(theme::fonts().text, 0.9f);
        const float em = ImGui::GetFontSize();
        const float end = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        for (std::size_t i = 0; i < e.chips.size(); ++i) {
            const RollChip& c = e.chips[i];
            const ImVec2 size(ImGui::CalcTextSize(c.text.c_str()).x + em * 0.9f, ImGui::GetTextLineHeight() * 1.35f);
            if (i > 0) {
                ImGui::SameLine(0.0f, em * 0.45f);
                if (ImGui::GetCursorScreenPos().x + size.x > end) ImGui::NewLine();
            }
            const ImVec2 a = ImGui::GetCursorScreenPos();
            const ImVec2 b(a.x + size.x, a.y + size.y);
            const ImVec4 ink = c.tone == ChipTone::Worse ? theme::kSideB : c.tone == ChipTone::Better ? theme::kGood
                                                                                                     : theme::kText;
            ImDrawList* chips = ImGui::GetWindowDrawList();
            chips->AddRect(a, b, ImGui::GetColorU32(c.tone == ChipTone::Plain ? theme::kLine : ink));
            chips->AddText(ImVec2(a.x + em * 0.45f, a.y + (size.y - ImGui::GetTextLineHeight()) * 0.5f),
                           ImGui::GetColorU32(ink), c.text.c_str());
            ImGui::Dummy(size);
            if (!c.why.empty()) theme::item_tooltip("%s", c.why.c_str());
        }
        ImGui::Spacing();
    }
    // Four tiles in a row, the damage in rust.
    const float avail = ImGui::GetContentRegionAvail().x;
    const float tile_w = avail / 4.0f;
    const float tile_h = ImGui::GetFrameHeight() * 3.1f;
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
            const theme::FontScope mono(theme::fonts().mono, 1.75f);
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
        ImGui::TextColored(theme::kTextDim, "%s", left);
        if (t->models > 1 || t->wounds_left <= 1) {  // one model with several wounds: the wounds say it all
            char right[64];
            std::snprintf(right, sizeof(right), "%.1f of %d model%s", f.models_destroyed, t->models, t->models == 1 ? "" : "s");
            ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(right).x);
            ImGui::TextColored(theme::kTextDim, "%s", right);
        }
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
    draw_missile_hits(e.missile, {f.target});  // M211b (D-244)
}

// M211b (D-244): a unit the missile would hit, one row: its name, and on the right the wounds expected (or "yours"). Its
// own side's in red: a loss, not a target.
void App::missile_row(core::UnitId unit, bool own, const AttackForecast* f) {
    const float em = ImGui::GetFontSize();
    const float end = ImGui::GetContentRegionMax().x;
    const ImVec2 at = ImGui::GetCursorPos();
    const std::string right = f != nullptr ? (own ? "loses \u2248 " : "\u2248 ") + one_decimal(f->damage) + (own ? " wounds" : " dmg")
                                           : std::string(own ? "your own" : "");
    float w = 0.0f;
    if (!right.empty()) {
        const theme::FontScope mono(theme::fonts().mono, 0.9f);
        w = ImGui::CalcTextSize(right.c_str()).x;
        ImGui::SetCursorPos(ImVec2(end - w, at.y));
        ImGui::TextColored(own ? theme::kBad : theme::kTextDim, "%s", right.c_str());
    }
    ImGui::SetCursorPos(at);
    ImGui::TextColored(own ? theme::kBad : theme::kText, "%s",
                       fit_one_line(unit_player_name(state(), unit), end - at.x - w - em * 0.8f).c_str());
    if (ImGui::IsItemHovered()) list_hovered_unit_ = unit;  // ringed on the board
    if (f != nullptr) theme::item_tooltip("%s", forecast_text(*f).c_str());
}

void App::draw_missile_hits(const MissileHits& hits, const std::vector<core::UnitId>& listed) {
    const auto is_listed = [&](const AttackForecast& f) {
        return std::find(listed.begin(), listed.end(), f.target) != listed.end();
    };
    if (std::any_of(hits.enemies.begin(), hits.enemies.end(), [&](const AttackForecast& f) { return !is_listed(f); })) {
        ImGui::Spacing();
        theme::section("THE MISSILE ALSO HITS");
        for (const AttackForecast& f : hits.enemies) {
            if (!is_listed(f)) missile_row(f.target, false, &f);
        }
    }
    if (hits.own.empty()) return;
    ImGui::Spacing();
    theme::section("YOUR OWN UNITS IT HITS");
    for (const AttackForecast& f : hits.own) missile_row(f.target, true, &f);
}

// M211b (D-244): while the Deathstrike's marker is placed or moved: the units within 6" of the spot under the mouse.
void App::draw_missile_spot() {
    if (mode_ != Mode::Play || !session_ || bot_deciding() || !placing_warhead(state())) return;
    ImGui::Spacing();
    theme::section("WITHIN 6\" OF THIS SPOT");
    const auto view = std::find_if(warheads_.begin(), warheads_.end(), [](const WarheadView& v) { return v.placing; });
    if (view == warheads_.end()) {
        ImGui::TextDisabled("Point at the board.");
        return;
    }
    if (view->enemies.empty() && view->own.empty()) ImGui::TextDisabled("No unit.");
    for (const core::UnitId id : view->enemies) missile_row(id, false, nullptr);
    for (const core::UnitId id : view->own) missile_row(id, true, nullptr);
}

// D-190 part 25, the mockups' Command phase: "START OF YOUR TURN", the phase large, the CP and what scores as it ends, and
// the battle-shock tests, over the phase's own decision and the plan.
void App::draw_command_head() {
    const core::GameState& gs = state();
    const std::optional<CommandPlan>& made = command_plan_now();
    if (!made) return;
    const CommandPlan& plan = *made;
    const core::Side side = core::turn_side(gs);
    theme::section(human_side() ? "START OF YOUR TURN"
                                : theme::upper("Start of " + gs.side(side).name + "'s turn").c_str());
    {
        const theme::FontScope font(theme::fonts().heading, 1.85f);
        ImGui::TextUnformatted("Command phase");
    }
    ImGui::Spacing();
    const float avail = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Two tiles: the CP gained and held, and the VP as this phase ends.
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
        const std::string now = std::to_string(gs.command_points[core::side_index(side)]);
        if (command_start_.cp_gained > 0) {
            tile(0.0f, "CP", "+" + std::to_string(command_start_.cp_gained), "now " + now, false);
        } else {
            tile(0.0f, "CP", now, "now", false);
        }
        tile(w + gap, "AS THIS PHASE ENDS", "+" + std::to_string(plan.phase_end_vp) + " VP", plan.phase_end_names,
             plan.phase_end_vp > 0);
        ImGui::Dummy(ImVec2(avail, h));
    }
    if (!command_start_.battle_shock.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(theme::kTextDim, "%s", command_start_.battle_shock.c_str());
    }
    ImGui::Spacing();
}

// Look A part 11 (D-190, the mockups' Command phase): at the start of a human player's turn, what scores as the phase
// ends and a numbered plan for the turn from their mission (command_plan), above the Command phase's own decision.
void App::draw_command_plan() {
    const std::optional<CommandPlan>& made = command_plan_now();
    if (!made) return;
    const CommandPlan& plan = *made;
    ImDrawList* dl = ImGui::GetWindowDrawList();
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
        ImGui::BeginGroup();
        {
            const theme::FontScope bold(theme::fonts().bold);
            ImGui::TextUnformatted(((item.keep ? "Keep: " : "") + item.text).c_str());
        }
        if (!item.vp.empty()) {
            // The VP in a bone chip after the words, or under them where there is no room.
            const theme::FontScope mono(theme::fonts().mono, 0.85f);
            const ImVec2 t = ImGui::CalcTextSize(item.vp.c_str());
            const float chip = t.x + 10.0f * s;
            const ImVec2 last = ImGui::GetItemRectMax();
            const bool one_line = ImGui::GetItemRectSize().y < ImGui::GetTextLineHeight() * 2.0f;
            const float edge = ImGui::GetWindowPos().x + ImGui::GetContentRegionMax().x;
            if (one_line && last.x + 10.0f * s + chip < edge) ImGui::SameLine(0.0f, 10.0f * s);
            const ImVec2 c = ImGui::GetCursorScreenPos();
            dl->AddRect(c, ImVec2(c.x + chip, c.y + t.y + 3.0f * s),
                        ImGui::GetColorU32(item.warning ? theme::kSideB : theme::kBone));
            dl->AddText(ImVec2(c.x + 5.0f * s, c.y + 1.5f * s), ImGui::GetColorU32(item.warning ? theme::kSideB : theme::kBone),
                        item.vp.c_str());
            ImGui::Dummy(ImVec2(chip, t.y + 3.0f * s));
        }
        ImGui::EndGroup();
        if (!item.note.empty()) theme::item_tooltip("%s", item.note.c_str());  // when it scores, and what it counts now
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
    menu_focus_.reset();
    menu_anchor_.reset();
    cli_menu_at_anchor_ = false;
    menu_unit_.reset();
    tidy_selection();  // D-043
}

void App::draw_panel_menu() {
    if (menu_.empty()) {
        menu_focus_.reset();
        return;
    }
    theme::section("CHOOSE");
    std::optional<MenuEntry> picked;
    // Look A part 10 (D-190): the "AGAINST" block reads the entry under the mouse, else the best one, else the first
    // with a forecast (default_entry).
    std::optional<std::size_t> focus;
    // Look A (D-190, layout pass 2): with a weapon choice in the list, "Custom..." and "Cancel" are the footer's
    // buttons beside the amber Fire (draw_menu_footer), as the mockups draw them.
    const bool footer = menu_footer_shown();
    for (std::size_t i = 0; i < menu_.size(); ++i) {
        if (footer && (menu_[i].custom || menu_[i].cancel)) continue;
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
    if (!focus) focus = default_entry(menu_);
    menu_focus_ = focus;
    if (footer && !fire_entry(menu_, focus)) {  // M211b (D-244): a missile that hits its own side is fired by its click only
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kBad);
        ImGui::TextWrapped("The missile would hit your own units too: click it above to fire it all the same.");
        ImGui::PopStyleColor();
    }
    draw_target_block(focus);
    ImGui::Spacing();
    ImGui::Separator();
    if (picked) choose_menu_entry(*picked);
}

void App::choose_menu_entry(MenuEntry picked) {
    // Look A part 9: a menu the pick opens keeps the board click's anchor (the mouse is over the panel now).
    const std::optional<core::Position> anchor = menu_anchor_;
    menu_.clear();
    menu_focus_.reset();
    menu_anchor_.reset();
    cli_menu_at_anchor_ = false;
    if (picked.cancel) clear_selection();  // D-041: as before the click
    menu_unit_.reset();
    apply(board_.choose(state(), picked));
    if (!menu_.empty() && anchor) menu_anchor_ = anchor;
    tidy_selection();  // D-043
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
    // A dice card fills the action panel: the card of an offer goes beside it, while the mouse rests on the offer (D-190
    // part 23: it used to cover the board's corner for as long as the window was open).
    if (has_view() && !notice_open_ && dice_cover_panel() && dice_offer_hovered()) draw_decision_cards(true);
    if (open_sheet_) esc_used_ = true;  // the datasheet's (it closes on it below), not the dice card's behind it
    if (has_view()) draw_datasheets();  // D-034
    if (has_view() && log_window_) draw_log_window();  // D-185 (item 3)
    if (has_view() && stratagems_open_) draw_stratagem_drawer();
    if (controls_open_) draw_controls_window();       // D-185 (item 9)
    const bool begun = mode_ == Mode::Play && notice_open_;  // the Space that closes the notice isn't the dice card's too
    if (begun) draw_notice();  // M145 (D-147)
    // D-181 (item 4): the roll box goes beside the board.
    if (has_view()) {
        const Vector2 a = camera_.to_screen(0.0f, 0.0f);
        const Vector2 b = camera_.to_screen(state().battlefield.width_mm, state().battlefield.depth_mm);
        dice_.set_board(Rectangle{std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)});
        dice_.set_panel(action_area());  // Look A (D-190): the cards fill the action panel
    }
    set_up_hover();
    // D-281: an Esc that closes the Menu or Settings is theirs (settings_open_ is off already in the frame it closes).
    dice_.set_window_esc(!menu_open_ && !settings_focused_ && !esc_used_);
    // D-183: while "Leave this game?" asks, nothing else pops up: a dice card, a notice or the round summary takes the
    // focus when it is drawn, which would close the question, and Enter or Space would answer it behind.
    // D-190 part 28: the stratagem drawer lies over the action panel, where a dice card, prompt or notice would answer
    // Space unseen: they wait until it is closed.
    const bool asking = leaving_.has_value() || stratagems_open_ || begun;
    draw_dice_popups(asking);
    draw_window_prompts(asking);
    draw_twin_linked_popup(asking);
    if (mode_ == Mode::Play && !asking) {
        draw_end_warning();  // D-038
        draw_victory();
        if (!dice_.active() && round_summary_) {
            draw_round_summary();  // D-181 (item 9): before the next round's first notice
        } else if (!dice_.active()) {
            // D-181 (item 5): after the last card of the phase before; it is the action panel's (draw_action_window).
            if (phase_notice_ && !open_sheet_ && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                                                  ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
                phase_notice_.reset();
            }
        }
    }
    draw_leave_warning();  // D-183: from a replay too, while a game waits behind it
}

std::optional<core::Side> App::human_side() const {
    // Against the bot, the human's side ("your turn", "your mission"); none in hotseat or bot against bot.
    if (mode_ != Mode::Play || bot_sides_[0] == bot_sides_[1]) return std::nullopt;
    return bot_sides_[0] ? core::Side::B : core::Side::A;
}

void App::draw_top_bar(float w) {
    // Look A (D-190, the layout pass): two lines on the left (the round small, whose turn large, after a stripe in the
    // turn side's colour), the numbered phases in the middle, and on the right CP and VP for both sides and two icon
    // buttons (undo, the menu).
    const ImGuiStyle& style = ImGui::GetStyle();
    const float em = ImGui::GetFontSize();
    const float bar = std::round(em * 3.3f);
    if (bar != bar_height_) {
        bar_height_ = bar;
        fit_pending_ = true;
    }
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(w, bar_height_));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 1.1f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::kBg);
    ImGui::Begin("##topbar", nullptr, kFixed | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    const ImVec2 origin = ImGui::GetWindowPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(origin.x, origin.y + bar_height_ - 1.0f), ImVec2(origin.x + w, origin.y + bar_height_ - 1.0f),
                ImGui::GetColorU32(theme::kLine));
    const float controls_x = ImGui::GetWindowWidth() - style.WindowPadding.x - top_bar_controls_width();
    if (has_view()) {
        draw_phase_bar(controls_x);
    } else {
        ImGui::SetCursorPos(ImVec2(style.WindowPadding.x, (bar_height_ - em * 1.3f) * 0.5f));
        const theme::FontScope font(theme::fonts().heading, 1.3f);
        ImGui::TextColored(theme::kAmber, "VIBEHAMMER");
    }
    draw_top_bar_end(controls_x);
    ImGui::End();
}

float App::top_bar_controls_width() const {
    const float em = ImGui::GetFontSize();
    float scores = 0.0f;
    if (has_view()) {
        const theme::FontScope mono(theme::fonts().mono, 1.25f);
        scores = ImGui::CalcTextSize("CP 99 / 99   VP 99 : 99").x + em * 1.5f;
    }
    const bool playing = mode_ == Mode::Play && session_.has_value();
    const float icon = std::round(em * 2.2f);
    return scores + (playing ? icon + em * 0.5f : 0.0f) + icon;
}

namespace {

// The top bar's icon buttons: a square with a line icon drawn in it (no icon font).
enum class BarIcon { Undo, Menu };

bool icon_button(const char* id, BarIcon icon, float size, bool enabled) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
    ImGui::EndDisabled();
    const bool hovered = enabled && ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 line = ImGui::GetColorU32(hovered ? theme::kTextDim : theme::kLine);
    if (hovered) dl->AddRectFilled(p, ImVec2(p.x + size, p.y + size), ImGui::GetColorU32(theme::kHover));
    dl->AddRect(p, ImVec2(p.x + size, p.y + size), line);
    const ImU32 ink = ImGui::GetColorU32(enabled ? theme::kText : theme::kTextDim);
    const float c = size * 0.5f;
    const float t = std::max(1.5f, size * 0.06f);
    if (icon == BarIcon::Menu) {
        for (int i = -1; i <= 1; ++i) {
            const float y = p.y + c + static_cast<float>(i) * size * 0.16f;
            dl->AddLine(ImVec2(p.x + size * 0.3f, y), ImVec2(p.x + size * 0.7f, y), ink, t);
        }
    } else {
        // An arc most of the way round, its arrowhead at the top left: "go back".
        const ImVec2 centre(p.x + c, p.y + c + size * 0.02f);
        const float r = size * 0.22f;
        dl->PathArcTo(centre, r, -3.14159f * 0.95f, 3.14159f * 0.75f, 18);
        dl->PathStroke(ink, ImDrawFlags_None, t);
        const ImVec2 tip(centre.x - r * 0.95f, centre.y - r * 0.31f);
        dl->AddTriangleFilled(ImVec2(tip.x - size * 0.09f, tip.y - size * 0.1f), ImVec2(tip.x + size * 0.1f, tip.y - size * 0.04f),
                              ImVec2(tip.x - size * 0.02f, tip.y + size * 0.1f), ink);
    }
    return pressed;
}

}  // namespace

void App::draw_top_bar_end(float controls_x) {
    // Right-aligned: CP and VP for both sides, then Undo and the menu (files, seed, settings, the bots' pause).
    const float em = ImGui::GetFontSize();
    const bool playing = mode_ == Mode::Play && session_.has_value();
    const float icon = std::round(em * 2.2f);
    if (has_view()) {
        const core::GameState& s = state();
        const theme::FontScope mono(theme::fonts().mono, 1.25f);
        const float h = ImGui::GetTextLineHeight();
        float x = controls_x;
        const float y = (bar_height_ - h) * 0.5f;
        const auto put = [&](const std::string& text, ImVec4 colour) {
            ImGui::SetCursorPos(ImVec2(x, y));
            ImGui::TextColored(colour, "%s", text.c_str());
            x += ImGui::CalcTextSize(text.c_str()).x;
        };
        const auto label = [&](const char* text) {
            const theme::FontScope small(theme::fonts().mono, 0.95f);
            const float sh = ImGui::GetTextLineHeight();
            ImGui::SetCursorPos(ImVec2(x, y + (h - sh) * 0.6f));
            ImGui::TextColored(theme::kTextDim, "%s", text);
            x += ImGui::CalcTextSize(text).x + em * 0.4f;
        };
        const ImVec4 a = to_imvec(side_color(core::Side::A));
        const ImVec4 b = to_imvec(side_color(core::Side::B));
        const float cp_start = x;
        label("CP");
        put(std::to_string(s.command_points[0]), a);
        put(" / ", theme::kTextDim);
        put(std::to_string(s.command_points[1]), b);
        ImGui::SetCursorPos(ImVec2(cp_start, y));
        // D-190 part 28: a click opens the stratagem drawer, as S does.
        if (ImGui::InvisibleButton("##cp", ImVec2(x - cp_start, h))) toggle_stratagems();
        theme::item_tooltip("Command points: %s %d, %s %d.%s", side_name(core::Side::A).c_str(), s.command_points[0],
                              side_name(core::Side::B).c_str(), s.command_points[1],
                              s.army_rules ? " Click for the stratagems (S)." : "");
        if (s.army_rules && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (const std::optional<std::array<int, 2>> vp = victory_point_totals(s)) {
            x += em * 1.1f;
            const float vp_start = x;
            label("VP");
            put(std::to_string((*vp)[0]), a);
            put(" : ", theme::kTextDim);
            put(std::to_string((*vp)[1]), b);
            ImGui::SetCursorPos(ImVec2(vp_start, y));
            ImGui::InvisibleButton("##vp", ImVec2(x - vp_start, h));
            if (theme::begin_item_tooltip()) {  // D-190: the Battle section's lines, on hover
                ImGui::PushTextWrapPos(em * 30.0f);
                draw_mission_info(s, true);
                draw_points_and_terrain(s, true);
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
    }
    const float right = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
    const float iy = (bar_height_ - icon) * 0.5f;
    if (playing) {
        ImGui::SetCursorPos(ImVec2(right - icon * 2.0f - em * 0.5f, iy));
        if (icon_button("##undo", BarIcon::Undo, icon, can_undo_now())) undo_last();  // D-039
        theme::item_tooltip("Undo your last action (a whole drag or button), and anything done automatically after "
                              "it (Ctrl+Z).");
    }
    ImGui::SetCursorPos(ImVec2(right - icon, iy));
    if (icon_button("##menubutton", BarIcon::Menu, icon, true)) ImGui::OpenPopup("##menu");
    theme::item_tooltip("Menu: settings, pause the bots, new game, save and load, replays.");
    menu_open_ = ImGui::BeginPopup("##menu");  // D-281: read by handle_keys next frame
    if (menu_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();  // D-281: Esc closes the Menu
        ImGui::PushTextWrapPos(em * 24.0f);
        draw_menu_items();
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
    // D-030, look A (D-190, the layout pass): the action panel, the window's right column: a stripe across its top in
    // the colour of the side that must act now (01.03), the decision's heading names that side, and the amber main
    // action pinned at its foot; long content scrolls above it.
    const float top = bar_height_;
    ImGui::SetNextWindowPos(ImVec2(w - right_width(), top));
    ImGui::SetNextWindowSize(ImVec2(right_width(), h - top));
    const std::optional<core::Side> acting = action_side();
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::kPanel);
    ImGui::Begin("##actionbar", nullptr, kFixed | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    const ImVec2 origin = ImGui::GetWindowPos();
    ImDrawList* wdl = ImGui::GetWindowDrawList();
    wdl->AddLine(origin, ImVec2(origin.x, origin.y + h - top), ImGui::GetColorU32(theme::kLine));
    if (acting) {
        wdl->AddRectFilled(origin, ImVec2(origin.x + right_width(), origin.y + std::max(3.0f, 3.0f * ui_scale())),
                           ImGui::GetColorU32(to_imvec(side_color(*acting))));
    }
    const float em = ImGui::GetFontSize();
    const bool menu_foot = menu_footer_shown();
    const bool notice = phase_notice_shown();
    const bool plan_foot = !notice && !menu_foot && firing_plan_shown();
    const float foot = notice || menu_foot || plan_foot || DecisionPanel::pinned_last_frame()
                           ? std::round(ImGui::GetFrameHeight() * 1.6f + em * 1.2f)
                           : 0.0f;
    ImGui::BeginChild("##actioncontent", ImVec2(0.0f, -foot), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    draw_step_line();  // in a replay too (the phase bar's second row showed it in both)
    ImGui::PushTextWrapPos(0.0f);
    if (notice) {
        draw_phase_notice();
    } else {
        if (!dice_cover_panel() && !move_panel_shown() && !firing_plan_shown() && !command_plan_now()) {
            draw_selected_unit();
        }
        draw_action_content();
    }
    if (!notice && !notice_open_ && !dice_cover_panel()) draw_decision_cards(false);  // M153 (D-155); look A (D-190, part 3)
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    if (foot > 0.0f) {
        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - foot + em * 0.5f);
        if (notice) {
            const ImVec2 size(ImGui::GetContentRegionAvail().x, std::round(ImGui::GetFrameHeight() * 1.6f));
            if (theme::main_button("Continue", "Enter", size)) phase_notice_.reset();
        } else if (menu_foot) {
            draw_menu_footer();
        } else if (plan_foot) {
            draw_firing_foot();
        } else {
            DecisionPanel::draw_pinned_main();
        }
    }
    ImGui::End();
}

bool App::phase_notice_shown() const {
    return phase_notice_ && mode_ == Mode::Play && !dice_.active() && !round_summary_ && !leaving_;
}

bool App::move_panel_shown() const {
    // The move's own panel (DecisionPanel::draw_move) names the unit: the selected unit isn't shown over it. D-190 part
    // 25: nor over a charge's, a reaction's or the fight order.
    if (mode_ != Mode::Play || !session_ || !session_->pending() || !menu_.empty() || bot_deciding()) return false;
    const auto& kind = session_->pending()->kind;
    return std::holds_alternative<core::decision::MoveModels>(kind) ||
           std::holds_alternative<core::decision::SelectChargeTargets>(kind) ||
           std::holds_alternative<core::decision::UseStratagems>(kind) || session_->state().flow.fight_sequence.has_value();
}

bool App::firing_plan_shown() const {
    return mode_ == Mode::Play && session_ && menu_.empty() && board_.custom_shot() && board_current() && !bot_deciding() &&
           !dice_.current() && !roll_prompt_card() && !window_prompt_card();
}

bool App::menu_footer_shown() const {
    return std::any_of(menu_.begin(), menu_.end(), [](const MenuEntry& e) { return e.forecast.has_value(); });
}

bool App::menu_is_melee() const {
    return std::any_of(menu_.begin(), menu_.end(),
                       [](const MenuEntry& e) { return std::holds_alternative<core::action::Fight>(e.action); });
}

void App::draw_menu_footer() {
    // Look A (D-190, layout pass 2): the mockups' foot of the shooting panel: "Split fire..." (the per-model editor,
    // D-031) and the amber "Fire" for the choice in focus (under the mouse, else the best), Space too; "Cancel" small
    // beside them (Esc too). A melee weapon choice (D-032) reads "Fight" and "Split attacks...".
    const float em = ImGui::GetFontSize();
    const float gap = std::round(em * 0.5f);  // whole pixels: see draw_pinned_main
    const float height = std::round(ImGui::GetFrameHeight() * 1.6f);
    const float width = ImGui::GetContentRegionAvail().x;
    const bool melee = menu_is_melee();
    std::optional<std::size_t> custom;
    std::optional<std::size_t> cancel;
    for (std::size_t i = 0; i < menu_.size(); ++i) {
        if (menu_[i].custom) custom = i;
        if (menu_[i].cancel) cancel = i;
    }
    std::optional<MenuEntry> picked;
    const float cancel_w = cancel ? std::round(width * 0.22f) : 0.0f;
    const float split_w = custom ? std::round(width * 0.33f) : 0.0f;
    const float fire_w = width - cancel_w - split_w - gap * ((cancel ? 1.0f : 0.0f) + (custom ? 1.0f : 0.0f));
    if (cancel) {
        if (theme::quiet_button("Cancel", ImVec2(cancel_w, height))) picked = menu_[*cancel];
        ImGui::SameLine(0.0f, gap);
    }
    if (custom) {
        if (theme::quiet_button(melee ? "Split attacks..." : "Split fire...", ImVec2(split_w, height))) {
            picked = menu_[*custom];
            if (const auto fires = fire_entry(menu_, menu_focus_)) picked->choice = menu_[*fires].choice;  // what Fire says
        }
        if (ImGui::IsItemHovered()) theme::tooltip("Choose each model's weapon and target.");
        ImGui::SameLine(0.0f, gap);
    }
    const std::optional<std::size_t> fires = fire_entry(menu_, menu_focus_);  // never a missile only previewed (D-244)
    const bool can_fire = fires.has_value();
    ImGui::BeginDisabled(!can_fire);
    const bool pressed = theme::main_button(melee ? "Fight" : "Fire", "Space", ImVec2(fire_w, height));
    ImGui::EndDisabled();
    if (can_fire && ImGui::IsItemHovered()) {
        const MenuEntry& e = menu_[*fires];
        theme::tooltip("%s", (e.short_label.empty() ? e.label : e.short_label).c_str());
    }
    // D-185 (item 9): Space is the panel's, unless a card, notice or question answers it (as DecisionPanel::set_keys).
    const bool keys = !waiting_for_dice() && !phase_notice_ && !round_summary_ && !notice_open_ && !open_sheet_ && !leaving_ &&
                      !stratagems_open_ &&  // D-190 part 28: the drawer lies over the button
                      !ImGui::GetIO().WantTextInput;
    const bool key = can_fire && keys && ImGui::IsKeyPressed(ImGuiKey_Space, false);
    if (!picked && can_fire && (pressed || key)) picked = menu_[*fires];
    if (picked) choose_menu_entry(std::move(*picked));
}

void App::draw_selected_unit() {
    // Look A (D-190, the layout pass): the selected unit at the panel's top, as the mockups draw it: "SELECTED", its
    // number and name large, one dim line (models, wounds, what it did this turn), in combat or how far the nearest
    // enemy is; its profile on the name's hover, its datasheet a click on the name away.
    // The unit acting on the board (the shooter while its target is picked), else the one clicked last.
    const std::optional<core::UnitId> shown = mode_ == Mode::Play && board_.actor() ? board_.actor() : selected_unit_;
    if (!shown) return;
    const core::Unit* u = state().find_unit(*shown);
    if (u == nullptr || u->models.empty()) return;
    const float em = ImGui::GetFontSize();
    theme::section("SELECTED");
    {
        const theme::FontScope font(theme::fonts().heading, 1.85f);
        unit_swatch(u->id);
        ImGui::TextColored(theme::kText, "%s", unit_display_name(state(), u->id).c_str());
    }
    if (ImGui::IsItemClicked()) open_sheet(u->id);
    const DatasheetView v = datasheet_view(*u, state().army_rules ? &*state().army_rules : nullptr);
    if (theme::begin_item_tooltip()) {
        constexpr ImGuiTableFlags kTable = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
        if (!v.stats.empty() && ImGui::BeginTable("##selected_stats", 8, kTable)) {
            ImGui::TableSetupColumn("Model");
            for (const char* h : {"M", "T", "Sv", "InSv", "W", "Ld", "OC"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            for (const DatasheetStatRow& r : v.stats) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%s x%d", r.model_type.c_str(), r.count);
                const theme::FontScope mono(theme::fonts().mono);
                for (const std::string* stat : {&r.move, &r.toughness, &r.save, &r.invuln_save, &r.wounds,
                                                &r.leadership, &r.objective_control}) {
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(stat->c_str());
                }
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("Click for its datasheet (also: right-click the unit on the board).");
        ImGui::EndTooltip();
    }
    int wounds = 0;
    int max_wounds = 0;
    for (const core::Model& m : u->models) {
        wounds += m.wounds_remaining;
        max_wounds += m.characteristics.wounds;
    }
    std::string line = std::to_string(u->models.size()) + " of " + std::to_string(u->starting_strength) + " models";
    if (max_wounds > static_cast<int>(u->models.size())) {
        line += " \u00b7 " + std::to_string(wounds) + " of " + std::to_string(max_wounds) + " wounds";
    }
    if (const std::string word = activity_word(u->id); !word.empty()) line += " \u00b7 " + word;
    ImGui::TextDisabled("%s", line.c_str());
    if (u->battle_shocked) ImGui::TextColored(theme::kBad, "Battle-shocked");
    if (const std::optional<UnitStatus> status = unit_status(state(), u->id)) {
        // In combat amber; otherwise how far the nearest enemy is, dim.
        if (status->engaged()) {
            ImGui::TextColored(theme::kAmber, "%s", unit_status_text(state(), *status).c_str());
        } else {
            ImGui::TextDisabled("%s", unit_status_text(state(), *status).c_str());
        }
    }
    // M182a (D-201): its Combat Doctrines and psyker level, by name (what each does is on its datasheet).
    if (const std::vector<std::string> tags = unit_rule_tags(state(), *u); !tags.empty()) {
        std::string t;
        for (const std::string& tag : tags) t += (t.empty() ? "" : "  \u00b7  ") + tag;
        ImGui::TextColored(theme::kBone, "%s", t.c_str());
        if (theme::begin_item_tooltip()) {
            ImGui::PushTextWrapPos(em * 28.0f);
            for (const std::string& l : unit_rule_state_lines(state(), *u)) ImGui::BulletText("%s", l.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    ImGui::Dummy(ImVec2(0.0f, em * 0.4f));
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
            if (firing_plan_shown()) {
                draw_firing_plan();
            } else if (menu_.empty()) {
                draw_command_head();
                // A choice of the phase's (a rule's) stands over the plan; its lone "go on" is the panel's foot.
                const bool lone = command_plan_now() && session_->legal_offered().size() == 1;
                if (lone) draw_command_plan();
                DecisionPanel::set_quiet_headline(lone);
                draw_decision();
                DecisionPanel::set_quiet_headline(false);
                draw_missile_spot();  // M211b (D-244)
                if (!lone) draw_command_plan();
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
        panel_.set_reaction_forecaster([](const core::GameState& gs, const core::GameAction& a) {
            return ai::forecast_reaction(gs, a);  // D-190 part 25: on a scratch copy
        });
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
    // Look A (D-190, layout pass 2): a round badge in the unit's colour with its number, as the mockups' lists draw it.
    dl->AddCircleFilled(ImVec2(p.x + em * 0.5f, p.y + em * 0.5f), em * 0.5f,
                        ImGui::GetColorU32(to_imvec(unit_color(state(), id))), 24);
    const float scale = style->label.size() > 1 ? 0.72f : 0.85f;
    ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize() * scale;
    const ImVec2 t = font->CalcTextSizeA(size, FLT_MAX, 0.0f, style->label.c_str());
    dl->AddText(font, size, ImVec2(p.x + (em - t.x) * 0.5f, p.y + (em - t.y) * 0.5f), ImGui::GetColorU32(theme::kBg),
                style->label.c_str());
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

void App::draw_phase_bar(float controls_x) {
    // Look A (D-190): the round small over whose turn it is, large; the numbered phases centred in the room left.
    const core::GameState& s = state();
    const PhaseTrack t = phase_track(s);
    const float em = ImGui::GetFontSize();
    const ImVec2 origin = ImGui::GetWindowPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float pad = ImGui::GetStyle().WindowPadding.x;
    const ImVec4 turn_colour = t.turn ? to_imvec(side_color(*t.turn)) : theme::kAmber;
    dl->AddRectFilled(ImVec2(origin.x + pad * 0.55f, origin.y + bar_height_ * 0.22f),
                      ImVec2(origin.x + pad * 0.55f + std::max(2.0f, em * 0.18f), origin.y + bar_height_ * 0.78f),
                      ImGui::GetColorU32(turn_colour));
    std::string small;
    std::string large;
    std::optional<GameOverText> over;
    if (t.result) {
        over = game_over_text(s);
        small = "GAME OVER";
        large = over ? over->title : "Game over";
    } else if (t.turn) {
        small = theme::upper("Round " + std::to_string(t.round) + " of " + std::to_string(t.rounds));
        const std::optional<core::Side> mine = human_side();
        const std::string whose = !mine ? side_name(*t.turn) + "'s turn" : (*t.turn == *mine ? "Your turn" : "Their turn");
        large = whose + " \u00b7 " + s.side(*t.turn).name;
    } else {
        small = theme::upper("Round 1 of " + std::to_string(t.rounds));
        large = t.deploying ? "Deployment" : t.pre_battle ? "Pre-battle abilities" : "Before the battle";
    }
    float left_end = 0.0f;
    {
        const theme::FontScope mono(theme::fonts().mono, 0.9f);
        ImGui::SetCursorPos(ImVec2(pad + em * 0.3f, bar_height_ * 0.17f));
        ImGui::TextColored(theme::kTextDim, "%s", small.c_str());
    }
    {
        const theme::FontScope font(theme::fonts().heading, 1.35f);
        ImGui::SetCursorPos(ImVec2(pad + em * 0.3f, bar_height_ * 0.42f));
        ImGui::TextColored(t.result ? theme::kGood : theme::kText, "%s", large.c_str());
        left_end = ImGui::GetItemRectMax().x - origin.x;
        if (over && ImGui::IsItemHovered()) {
            // D-283: the whole result (the engine's reason, the VP) on hover.
            theme::begin_tooltip();
            ImGui::PushTextWrapPos(em * 32.0f);
            if (over->vp) ImGui::TextUnformatted(over->vp->c_str());
            if (over->points) ImGui::TextUnformatted(over->points->c_str());
            if (!over->vp || !s.result->vp) ImGui::TextUnformatted(sentence(over->reason).c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    if (t.result) return;
    // The phases: "1 COMMAND" ... centred between the left block and the scores, numbers dim; done phases dimmed, the
    // current one underlined in the turn side's colour across the bar's foot.
    const std::optional<core::Side> player = human_side();
    const bool mine_now = !player || !t.turn || *player == *t.turn;  // amber in your turn, their colour in theirs
    const theme::FontScope font(theme::fonts().heading, 1.1f);
    const float gap = em * 2.0f;
    float total = 0.0f;
    std::vector<std::string> names;
    for (std::size_t i = 0; i < kTurnPhases.size(); ++i) {
        names.push_back(theme::upper(std::string(core::phase_name(kTurnPhases[i]))));
        total += ImGui::CalcTextSize((std::to_string(i + 1) + "  " + names.back()).c_str()).x + (i > 0 ? gap : 0.0f);
    }
    const float room_lo = left_end + em * 2.0f;
    const float room_hi = controls_x - em * 1.5f;
    if (room_hi - room_lo < total) return;  // a narrow window: the heading says whose turn it is
    const float centre = static_cast<float>(GetScreenWidth()) * 0.5f;
    float x = std::clamp(centre - total * 0.5f, room_lo, room_hi - total);
    const float y = (bar_height_ - ImGui::GetTextLineHeight()) * 0.5f;
    for (std::size_t i = 0; i < kTurnPhases.size(); ++i) {
        const bool now = t.phase_index && i == *t.phase_index;
        const bool done = t.phase_index && i < *t.phase_index;
        const ImVec4 ink = now ? theme::kText : done ? ImVec4(theme::kTextDim.x, theme::kTextDim.y, theme::kTextDim.z, 0.6f)
                                                    : theme::kTextDim;
        const std::string num = std::to_string(i + 1) + "  ";
        ImGui::SetCursorPos(ImVec2(x, y));
        ImGui::TextColored(ImVec4(theme::kTextDim.x, theme::kTextDim.y, theme::kTextDim.z, now ? 1.0f : 0.6f), "%s",
                           num.c_str());
        const float nx = x + ImGui::CalcTextSize(num.c_str()).x;
        ImGui::SetCursorPos(ImVec2(nx, y));
        ImGui::TextColored(ink, "%s", names[i].c_str());
        const float end = nx + ImGui::CalcTextSize(names[i].c_str()).x;
        if (now) {
            dl->AddRectFilled(ImVec2(origin.x + x - em * 0.3f, origin.y + bar_height_ - std::max(2.0f, em * 0.16f)),
                              ImVec2(origin.x + end + em * 0.3f, origin.y + bar_height_),
                              ImGui::GetColorU32(mine_now ? theme::kAmber : turn_colour));
        }
        x = end + gap;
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
    if (t.waiting_for && (mode_ != Mode::Play || waiting_for_dice())) {
        const theme::FontScope font(theme::fonts().heading, 1.05f);
        ImGui::TextColored(to_imvec(side_color(*t.waiting_for)), "WAITING FOR %s",
                           theme::upper(side_name(*t.waiting_for)).c_str());
    }
    if (mode_ != Mode::Play || (t.waiting_for && waiting_for_dice())) ImGui::Separator();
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
    std::string lead;  // "Havocs 3: ", the choice in bold after it; `what` is then the sentence's end
    std::string bold;
    if (t.result) {
        what = plain_text(state().result->reason);
    } else if (shown_card() == ShownCard::Bots) {
        what = "Dice: the bot's roll, on the dice card.";  // not the human's to answer
    } else if (dice_.current() || roll_prompt_card() || window_prompt_card()) {
        what = "Dice: press Roll on the dice card, or answer it.";
    } else if (phase_notice_shown()) {
        what = "Press Enter to let the bot go on.";
    } else if (bot_deciding()) {
        what = "The bot is deciding for " + side_name(state().pending->side) + ".";
    } else if (firing_plan_shown()) {
        step = "FIRING PLAN";
        bold = "Check each weapon's target,";
        what = "then fire.";
    } else if (!menu_.empty()) {
        what = !menu_footer_shown() ? "Pick one in the panel on the right, or press Esc to close it."
               : menu_is_melee()    ? "Press Fight, or click another target."
               : !fire_entry(menu_, menu_focus_) ? "The missile would hit your own units too: click it in the panel to fire it."
                                    : "Press Fire, or click another target.";
        if (menu_footer_shown() && menu_focus_ && *menu_focus_ < menu_.size()) {
            const AttackPrompt p = attack_prompt(state(), menu_[*menu_focus_]);
            lead = p.lead;
            bold = p.choice;
        }
    } else if (!DecisionPanel::last_headline().empty()) {
        what = DecisionPanel::last_headline();
    } else if (state().pending) {
        what = plain_text(decision_headline(state(), *state().pending));
    }
    ImGui::SetCursorPosY((h - ImGui::GetFrameHeight()) * 0.5f);
    {
        const theme::FontScope font(theme::fonts().heading, 1.2f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::kAmber, "%s", step.c_str());
    }
    // The keys on the right; the sentence takes what is left and is cut with "..." (its full text on the hover).
    // D-190 part 23: the keys that do something now, by what they do ("Z reset", "Space confirm move"), not "main action".
    std::vector<std::pair<std::string, std::string>> keys;
    if (!t.result && dice_.current() != nullptr && !dice_.revealed() && shown_card() != ShownCard::Bots) {
        keys = {{"Space", "roll"}};  // a window's re-rolled dice wait for their Roll too
    } else if (!t.result && (window_popup_card() != nullptr || card_window_picks() != nullptr)) {
        if (const StratagemPicks* picks = panel_.stratagem_picks(*session_)) {
            bool any = false;  // a charge roll is re-rolled whole: no die to pick
            for (std::size_t i = 0; i < picks->info().faces.size(); ++i) any = any || picks->pickable(i);
            if (any) keys.push_back({"1-9", "pick a die"});
        }
        const StratagemPicks* offered = panel_.stratagem_picks(*session_);
        if (offered != nullptr && offered->space_uses()) {
            keys.push_back({"Space", "use it"});
            keys.push_back({"Esc", "keep the roll"});
        } else {
            keys.push_back({"Space", "keep the roll"});
        }
    } else if (!t.result && (roll_prompt_card() || window_prompt_card())) {
        keys = {{"Space", "roll"}};
    } else if (!t.result && phase_notice_shown()) {
        keys = {{"Enter", "go on"}};
    } else if (!t.result) {
        if (state().army_rules) keys.push_back({"S", "stratagems"});
        if (drag_ && drag_->can_turn) keys.push_back({"Q E", "turn"});
        for (const auto& k : DecisionPanel::pinned_keys()) keys.push_back(k);
        if (firing_plan_shown()) {
            keys = {{"Tab", "next weapon"}, {"H", "hold fire"}, {"Space", "fire"}, {"Esc", "back"}};
        }
        if (!menu_.empty()) keys.push_back({"Esc", "back"});
    }
    if (stratagems_open_) keys = {{"S", "close"}};
    keys.push_back({"L", "log"});
    float keys_w = 0.0f;
    const ImGuiStyle& style = ImGui::GetStyle();
    for (const auto& k : keys) {
        keys_w += ImGui::CalcTextSize(k.first.c_str()).x + style.FramePadding.x * 2.0f + style.ItemSpacing.x * 0.5f +
                  ImGui::CalcTextSize(k.second.c_str()).x + style.ItemSpacing.x * 2.0f;
    }
    ImGui::SameLine(0.0f, ImGui::GetFontSize());
    const float room = ImGui::GetWindowWidth() - ImGui::GetCursorPosX() - keys_w - style.WindowPadding.x;
    // D-190 part 26: the sentence in the mockups' larger type; where it doesn't fit, smaller, then without its end ("Press
    // Fire, ..."; the button says it), then on two lines. Only what two lines can't hold is cut, whole on the hover.
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float middle = ImGui::GetWindowPos().y + h * 0.5f;
    if (room > 0.0f) {
        const auto width_of = [&](float scale, bool end) {
            float w = 0.0f;
            {
                const theme::FontScope text(theme::fonts().text, scale);
                w += ImGui::CalcTextSize(lead.c_str()).x;
                if (end) w += ImGui::CalcTextSize((bold.empty() ? what : " " + what).c_str()).x;
            }
            const theme::FontScope heavy(theme::fonts().bold, scale);
            return w + ImGui::CalcTextSize(bold.c_str()).x;
        };
        float scale = 1.1f;
        bool end = true;
        if (width_of(scale, true) > room) scale = 1.0f;
        const std::string whole_line = lead + bold + (bold.empty() ? "" : " ") + what;
        if (width_of(scale, true) > room && !bold.empty()) {
            end = false;
            if (bold.back() == ',') bold.back() = '.';  // "Check each weapon's target, then fire."
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 ink = ImGui::GetColorU32(theme::kText);
        if (width_of(scale, end) <= room) {
            float x = at.x;
            const auto put = [&](ImFont* font, const std::string& text) {
                if (text.empty()) return;
                const theme::FontScope f(font, scale);
                dl->AddText(ImVec2(x, middle - ImGui::GetTextLineHeight() * 0.5f), ink, text.c_str());
                x += ImGui::CalcTextSize(text.c_str()).x;
            };
            put(theme::fonts().text, lead);
            put(theme::fonts().bold, bold);
            if (end) put(theme::fonts().text, bold.empty() ? what : " " + what);
        } else {
            const theme::FontScope text(theme::fonts().text, 0.92f);
            const std::string whole = lead + bold + (end ? (bold.empty() ? "" : " ") + what : std::string());
            const std::vector<std::string> lines = wrap_lines(whole, room, 2);
            float y = middle - ImGui::GetTextLineHeight() * 0.5f * static_cast<float>(lines.size());
            for (const std::string& each : lines) {
                dl->AddText(ImVec2(at.x, y), ink, each.c_str());
                y += ImGui::GetTextLineHeight();
            }
            ImGui::Dummy(ImVec2(room, ImGui::GetFrameHeight()));
            theme::item_tooltip("%s", whole_line.c_str());
            ImGui::SameLine();
        }
    }
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - keys_w - style.WindowPadding.x));
    for (const auto& k : keys) {
        ImGui::PushStyleColor(ImGuiCol_Button, theme::kRaised);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::kRaised);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kRaised);
        {
            const theme::FontScope mono(theme::fonts().mono, 0.85f);
            ImGui::SmallButton(k.first.c_str());
        }
        ImGui::PopStyleColor(3);
        ImGui::SameLine(0.0f, style.ItemSpacing.x * 0.5f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", k.second.c_str());
        ImGui::SameLine(0.0f, style.ItemSpacing.x * 2.0f);
    }
    ImGui::End();
}

float App::log_drawer_width() const {
    const float w = static_cast<float>(GetScreenWidth());
    return std::min(w * 0.9f, std::max(ImGui::GetFontSize() * 28.0f, w * 0.35f));
}

void App::draw_log_window() {
    // D-190 part 26: the mockups' drawer, from the top bar to the foot over the left column and a part of the board.
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(0.0f, bar_height_));
    ImGui::SetNextWindowSize(ImVec2(log_drawer_width(), static_cast<float>(GetScreenHeight()) - bar_height_));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 1.1f, em * 0.9f));
    ImGui::Begin("##log", nullptr, kFixed & ~ImGuiWindowFlags_NoBringToFrontOnFocus);  // over the column and the board
    ImGui::PopStyleVar();
    draw_logs();
    ImGui::End();
}

void App::draw_sidebar() {
    // Look A (D-190, the layout pass): the mission first, then the armies, then (with army rules) the stratagems, in a
    // column that scrolls only when it must; the log is one line at the foot (L opens it whole). A new status message
    // stands on the foot for a few seconds in its place.
    if (!has_view()) {
        if (!status_.empty()) ImGui::TextWrapped("%s", status_.c_str());
        return;
    }
    const float em = ImGui::GetFontSize();
    const float footer = std::round(em * 3.0f);
    const core::GameState& s = state();
    // D-190 part 24: the armies keep their place at the column's foot (up to 45% of it, or what the mission leaves free),
    // and the mission above scrolls when it needs more than the rest: the army list was pushed off the screen by a hand
    // of cards.
    const float column = ImGui::GetContentRegionAvail().y - footer - ImGui::GetStyle().ItemSpacing.y;
    const float most = mission_height_ > 0.0f ? std::max(column * 0.45f, column - mission_height_) : column * 0.45f;
    const float armies = std::min(armies_height_ > 0.0f ? armies_height_ : column * 0.3f, most);
    const std::optional<MissionPanelView>& mission = mission_view_now();
    // D-190 part 26: with the mission too tall for its place, what they want keeps one line under it.
    const std::optional<core::Side> you = human_side();
    const bool short_of_room = mission && you && mission_height_ > column - armies + 1.0f;
    const float theirs = short_of_room ? ImGui::GetTextLineHeight() + ImGui::GetStyle().ItemSpacing.y * 2.0f : 0.0f;
    ImGui::BeginChild("##column", ImVec2(0.0f, std::max(1.0f, column - armies - theirs)), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    if (mission) {
        // What they want is said once: as the line under the mission when it has one.
        if (const float box = draw_mission_panel(*mission, card_forecasts_now(), human_side(), !short_of_room); box > 0.0f) {
            they_want_height_ = box;
        }
    } else {
        // A scenario without mission cards: the battle's own lines (VP, points destroyed) in their place.
        draw_mission_info(s);
        draw_points_and_terrain(s);
    }
    // For the next frame: the height with the box of what they want, drawn or not, so that leaving it out can't make room
    // for it again.
    mission_height_ = ImGui::GetCursorPosY() + ImGui::GetStyle().ItemSpacing.y + (short_of_room ? they_want_height_ : 0.0f);
    ImGui::EndChild();
    if (short_of_room) {
        const float before = ImGui::GetCursorPosY();
        ImGui::Spacing();
        draw_they_want_line(*mission, card_forecasts_now(), *you);
        ImGui::SetCursorPosY(before + theirs);
    }
    ImGui::BeginChild("##armies", ImVec2(0.0f, armies), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    draw_turn_story();
    draw_unit_list(s);
    armies_height_ = ImGui::GetCursorPosY() + ImGui::GetStyle().ItemSpacing.y;  // for the next frame
    ImGui::EndChild();
    // The foot: a rule, then "LOG", the last line (or a new status message) and the L key.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    dl->AddLine(ImVec2(ImGui::GetWindowPos().x, at.y), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), at.y),
                ImGui::GetColorU32(theme::kLine));
    if (status_ != status_seen_) {
        status_seen_ = status_;
        status_since_ = GetTime();
    }
    std::string last;
    const std::vector<StoryLine>& told = battle_log_now();
    for (auto it = told.rbegin(); it != told.rend() && last.empty(); ++it) {
        if (it->kind != StoryKind::Dice) last = it->text;
    }
    if (!status_.empty() && GetTime() - status_since_ >= 8.0 && !last.empty()) {
        // Its 8 seconds are over: forgotten, so the same message set again (a second save, say) shows again.
        status_.clear();
        status_seen_.clear();
    }
    const bool show_status = !status_.empty();
    const std::string line = show_status ? status_ : last;
    const float y = ImGui::GetCursorPosY() + (footer - ImGui::GetTextLineHeight()) * 0.5f;
    ImGui::SetCursorPosY(y);
    {
        const theme::FontScope mono(theme::fonts().mono, 0.85f);
        ImGui::TextColored(theme::kTextDim, "LOG");
    }
    ImGui::SameLine(0.0f, em * 0.7f);
    ImGui::SetCursorPosY(y);
    const float key_w = std::round(em * 1.6f);
    const float right = ImGui::GetContentRegionMax().x - key_w - em * 0.5f;
    {
        bool cut = false;
        const std::string shown = fit_one_line(line, std::max(10.0f, right - ImGui::GetCursorPosX()), &cut);
        ImGui::TextColored(show_status ? theme::kAmber : theme::kText, "%s", shown.c_str());
        if (cut) theme::item_tooltip("%s", line.c_str());
    }
    ImGui::SetCursorPos(ImVec2(ImGui::GetContentRegionMax().x - key_w, y - em * 0.15f));
    if (ImGui::Button("L", ImVec2(key_w, 0.0f))) log_window_ = !log_window_;
    theme::item_tooltip("The battle log (L).");
}

void App::draw_turn_story() {
    // D-190 part 25, the mockups' left column in the bot's turn: what it has done so far, the newest last.
    if (mode_ != Mode::Play || !session_ || !human_side() || state().flow.battle_round < 1 || state().result) return;
    if (core::turn_side(state()) == *human_side()) return;
    const std::size_t count = before_dice_ && dice_.active() ? log_before_dice_ : session_->log().size();
    const std::pair<std::uint64_t, std::size_t> key{generation_, count};
    if (story_key_ != key) {
        story_key_ = key;
        story_ = turn_story(state(), session_->log(), count);
    }
    theme::section("THEIR TURN SO FAR");
    if (story_.empty()) ImGui::TextDisabled("Nothing yet.");
    constexpr std::size_t kLines = 4;
    const std::size_t from = story_.size() > kLines ? story_.size() - kLines : 0;
    for (std::size_t i = from; i < story_.size(); ++i) {
        const StoryLine& l = story_[i];
        const ImVec4 mark = l.side == core::Side::B ? theme::kSideB : theme::kSideA;
        const float em = ImGui::GetFontSize();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::Indent(em * 0.8f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(l.open ? theme::kAmber : i + 1 == story_.size() ? theme::kText : theme::kTextDim, "%s",
                           l.text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Unindent(em * 0.8f);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + em * 0.15f),
                                                  ImVec2(p.x + em * 0.2f, ImGui::GetItemRectMax().y),
                                                  ImGui::GetColorU32(mark));
    }
    if (from > 0) ImGui::TextDisabled("%zu more in the log (L)", from);
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.4f));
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
                command_start_ = command_start(
                    gs, session_->log(), before_dice_ && dice_.active() ? log_before_dice_ : session_->log().size(),
                    core::turn_side(gs));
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

void App::draw_card_tooltip(const StratagemCard& card, const std::string& summary) {
    theme::begin_tooltip(28.0f);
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
    // Look A (D-190, the layout pass): one line per card (its name, its cost), the whole card on hover.
    ImGui::Spacing();
    theme::section(cards.size() == 1 ? "CARD" : "CARDS");
    ImGui::PushID("cards");
    for (std::size_t i = 0; i < cards.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const std::string name = cards[i].stratagem ? cards[i].stratagem->name : cards[i].rule ? cards[i].rule->name
                                                                                              : std::string("Card");
        const std::string cost = cards[i].stratagem ? std::to_string(cards[i].stratagem->cp) + " CP" : std::string();
        const ImVec2 at = ImGui::GetCursorPos();
        ImGui::Selectable("##card", false, ImGuiSelectableFlags_None, ImVec2(0.0f, ImGui::GetTextLineHeight()));
        const bool hovered = ImGui::IsItemHovered();
        float cost_w = 0.0f;
        if (!cost.empty()) {
            const theme::FontScope mono(theme::fonts().mono, 0.9f);
            cost_w = ImGui::CalcTextSize(cost.c_str()).x + ImGui::GetFontSize() * 0.6f;
        }
        ImGui::SetCursorPos(at);
        {
            // One line: the name cut short of its cost (the whole card is the hover).
            bool cut = false;
            const std::string shown = fit_one_line(name, ImGui::GetContentRegionMax().x - at.x - cost_w, &cut);
            ImGui::TextColored(theme::kBone, "%s", shown.c_str());
        }
        if (!cost.empty()) {
            const theme::FontScope mono(theme::fonts().mono, 0.9f);
            ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(cost.c_str()).x);
            ImGui::TextDisabled("%s", cost.c_str());
        }
        ImGui::SetCursorPos(at);
        ImGui::Dummy(ImVec2(1.0f, ImGui::GetTextLineHeight()));
        if (hovered && theme::begin_tooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
            if (cards[i].stratagem) draw_stratagem_card(*cards[i].stratagem, cards[i].discount);
            if (cards[i].rule) draw_rule_card(*cards[i].rule);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }
    ImGui::PopID();
}

bool App::menu_item(const char* name, const char* key, const char* help, bool enabled) {
    const float em = ImGui::GetFontSize();
    const float w = em * 24.0f;
    const float h = std::round(em * 2.2f);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::Selectable((std::string("##") + name).c_str(), false, ImGuiSelectableFlags_NoAutoClosePopups,
                                           ImVec2(w, h));
    ImGui::EndDisabled();
    theme::item_tooltip("%s", help);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = at.y + (h - em) * 0.5f;
    dl->AddText(ImVec2(at.x + em * 0.4f, y), theme::ink(enabled ? theme::kText : theme::kTextDim), name);
    if (*key != '\0') theme::text_right(key, at.x + w - em * 0.4f, y, theme::kTextDim);
    return pressed;
}

void App::draw_menu_items() {
    // D-190 part 39: the Menu as a plain list: this game, its files, then leaving it. Each says on its hover what it does;
    // what it did is said under the list, so an export shows where its file went.
    const bool playing = mode_ == Mode::Play && session_.has_value();
    const float em = ImGui::GetFontSize();
    theme::section("THIS GAME");
    if (menu_item("Settings", "", "The rings on the board, the dice pop-ups, stratagems, automatic answers and the UI scale.")) {
        settings_open_ = !settings_open_;
        ImGui::CloseCurrentPopup();
    }
    if (menu_item("Controls", "F1", "The mouse and the keys.")) {
        controls_open_ = !controls_open_;
        ImGui::CloseCurrentPopup();
    }
    draw_bot_pause();
    ImGui::Spacing();
    theme::section("SAVE AND SHARE");
    if (menu_item("Save", "Ctrl+S", "Save this game, to continue it later from the start screen.", playing)) save_game();
    if (menu_item("Load the saved game", "", "Go back to the last save. What you have played since then is lost.")) load_game();
    if (menu_item("Export a replay", "", "Write this game so far, step by step, to a new file in the replays folder: to watch "
                  "it again from the start screen, or to send to someone.", playing)) {
        export_replay();
    }
    if (!status_.empty() && GetTime() - status_since_ < 30.0) {
        ImGui::TextColored(theme::kBone, "%s", status_.c_str());
    }
    if (ImGui::TreeNodeEx("Choose the files", ImGuiTreeNodeFlags_NoTreePushOnOpen)) draw_files();
    ImGui::Spacing();
    theme::section("LEAVE");
    if (menu_item("New game", "", "Start this battle again. Asks first if you have played since the last save.")) {
        ImGui::CloseCurrentPopup();
        leave_game(Leave::NewGame);
    }
    if (menu_item("Main menu", "", "Back to the start screen. Asks first if you have played since the last save.")) {
        ImGui::CloseCurrentPopup();
        leave_game(Leave::MainMenu);  // M38: this game is discarded
    }
    ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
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
        {"L", "the battle log"},
        {"S", "the stratagems (with army rules on)"},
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

void App::draw_mission_info(const core::GameState& s, bool in_tooltip) {
    // `in_tooltip`: drawn inside a tooltip (the top bar's VP), where nothing can be hovered: the rules' lists are drawn
    // whole instead of behind a "(hover)" line.
    const auto rule_list = [in_tooltip](const char* heading, std::size_t count, const auto& draw_entries) {
        if (in_tooltip) {
            ImGui::TextDisabled("%s:", heading);
            draw_entries();
            return;
        }
        ImGui::TextDisabled("%s: %zu (hover)", heading, count);
        if (theme::begin_item_tooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
            draw_entries();
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    };
    // A line's explanation: its hover in the sidebar; in a tooltip (where nothing can be hovered) a dim line under it.
    const auto explain = [in_tooltip](const std::string& text) {
        if (in_tooltip) {
            ImGui::TextDisabled("%s", text.c_str());
        } else {
            theme::item_tooltip("%s", text.c_str());
        }
    };
    if (const std::optional<std::string> dep = deployment_text(s)) {  // M118 (D-120): the deployment map
        ImGui::TextWrapped("%s", dep->c_str());
        explain("D-120: the deployment map's zones are drawn in each side's colour, the dashed line splits the "
                "battlefield into the two territories, and each objective shows its kind (H home, ringed in its "
                "owner's colour; C central; E expansion).");
    }
    if (const std::optional<std::string> vp = victory_points_text(s)) {  // D-084 (M86): VP so far
        ImGui::TextWrapped("%s", vp->c_str());
        char help[512];
        std::snprintf(help, sizeof help,
                      "D-084: in your own Command phase from battle round %d, you score each objective you control "
                      "(the area's VP for your side, shown on the board as A/B). After battle round %d you also get "
                      "%d VP per full %d points destroyed (the kills shown are what the points destroyed give now). "
                      "Unless a side is wiped out, the most VP wins; equal VP is decided on points destroyed.",
                      s.mission->first_scoring_round, s.battle_rounds, s.mission->kill_vp, s.mission->kill_points);
        explain(help);
    }
    if (const std::optional<std::string> secured = secured_objectives_text(s)) {  // M109 (D-111): 14.03
        ImGui::TextWrapped("%s", secured->c_str());
        const HelpEntry help = secured_objective_help();
        explain(help.summary + " (" + help.rule + ")");
    }
    if (!s.secure_rules.empty()) {  // M109 (D-111): the rules that secure objectives
        rule_list("Rules that secure objectives", s.secure_rules.size(), [&s] {
            for (const core::SecureRule& r : s.secure_rules) {
                const HelpEntry help = secure_rule_help(r);
                ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "%s", help.title.c_str());
                ImGui::TextUnformatted(help.summary.c_str());
            }
        });
    }
    if (!s.surge_rules.empty()) {  // M113 (D-115): the rules that allow a surge move
        rule_list("Rules that allow a surge move", s.surge_rules.size(), [&s] {
            for (const core::SurgeRule& r : s.surge_rules) {
                const HelpEntry help = surge_rule_help(r);
                ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "%s", help.title.c_str());
                ImGui::TextUnformatted(help.summary.c_str());
            }
        });
    }
}

void App::draw_points_and_terrain(const core::GameState& s, bool in_tooltip) {
    if (const std::optional<std::string> points = points_destroyed_text(s)) {  // D-076 (M67): the running totals
        ImGui::TextUnformatted(points->c_str());
        char help[320];
        std::snprintf(help, sizeof help,
                      "D-076: unless a side is wiped out, the side that has destroyed more points wins after battle "
                      "round %d; equal points is a draw. A destroyed unit counts its full points, a damaged one its "
                      "points x wounds lost / starting wounds.",
                      s.battle_rounds);
        if (in_tooltip) {  // nothing in a tooltip can be hovered: the explanation a dim line under it
            ImGui::TextDisabled("%s", help);
        } else {
            theme::item_tooltip("%s", help);
        }
        ImGui::Spacing();
    }
    // M88 (D-087): the terrain areas are described on the board's hover (look A, D-190: the list here was dropped by
    // Joe's decision of 2026-12-22).
}

void App::draw_unit_list(const core::GameState& s) {
    // Look A (D-190): each side's army on its own tab: its units on the battlefield (a click opens the datasheet), then
    // those in strategic reserves and embarked.
    if (!ImGui::BeginTabBar("##armies")) return;
    const std::optional<core::Side> mine = human_side();
    const std::array<core::Side, 2> order = mine ? std::array<core::Side, 2>{*mine, core::opponent(*mine)}
                                                 : std::array<core::Side, 2>{core::Side::A, core::Side::B};
    for (const core::Side side : order) {
        // Look A (D-190): "Yours" and "Theirs" against the bot; each side's army by name otherwise.
        std::string tab = mine ? (side == *mine ? "YOURS" : "THEIRS") : theme::upper(s.side(side).name);
        if (!mine && mode_ == Mode::Play && bot_sides_[core::side_index(side)]) tab += " (BOT)";  // M38
        ImGui::PushStyleColor(ImGuiCol_TabSelectedOverline, to_imvec(side_color(side)));
        const bool open = ImGui::BeginTabItem((tab + "##army" + side_name(side)).c_str());
        ImGui::PopStyleColor();
        if (!open) continue;
        draw_army(s, side);
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

std::string App::activity_word(core::UnitId unit) {
    battle_log_now();  // keeps stationary_ up to date with the log shown
    return unit_activity_word(state(), unit, std::find(stationary_.begin(), stationary_.end(), unit) != stationary_.end());
}

void App::draw_army(const core::GameState& s, core::Side side) {
    list_hovered_unit_.reset();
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
        if (ImGui::IsItemHovered()) list_hovered_unit_ = u.id;  // D-190 part 27: ringed on the board
        if (theme::begin_item_tooltip()) {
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
        // Look A (D-190): the count, then one word: battle-shocked, in combat, or what it did this turn.
        std::string word;
        ImVec4 word_colour = theme::kTextDim;
        if (u.battle_shocked) {
            word = "Shocked";
            word_colour = theme::kBad;
        } else if (!gone && core::is_engaged(s, u)) {
            word = "In combat";
            word_colour = theme::kAmber;
        } else if (!gone) {
            word = activity_word(u.id);
        }
        const std::string count = std::to_string(u.models.size()) + "/" + std::to_string(u.starting_strength);
        const float word_col = ImGui::GetFontSize() * 5.2f;
        float count_w = 0.0f;
        {
            const theme::FontScope mono(theme::fonts().mono, 0.9f);
            count_w = ImGui::CalcTextSize(count.c_str()).x;
        }
        ImGui::SameLine();  // the name's end (after an item the cursor is at the next line's start)
        const float name_end = ImGui::GetCursorPosX();
        ImGui::SameLine(std::max(name_end, right - word_col - count_w - ImGui::GetStyle().ItemSpacing.x));
        {
            const theme::FontScope mono(theme::fonts().mono, 0.9f);
            ImGui::TextColored(gone ? theme::kTextDim : theme::kText, "%s", count.c_str());
        }
        if (!word.empty()) {
            ImGui::SameLine();  // the count's end: a long name pushes the word along, never under it
            const float count_end = ImGui::GetCursorPosX();
            ImGui::SameLine(std::max(count_end, right - word_col + ImGui::GetStyle().ItemSpacing.x));
            ImGui::TextColored(word_colour, "%s", word.c_str());
        }
        ImGui::PopID();
    }
    // M76 (D-082 part 2): the units not set up yet, dim: a click places one of the side setting up now, or opens another's
    // datasheet (D-190 part 31: in the army's list, as the panel on the right asks which is next).
    const bool placing = deploying_human() && s.pending && s.pending->side == side &&
                         std::holds_alternative<core::decision::DeployUnits>(s.pending->kind);
    for (const core::Unit& u : s.undeployed) {
        if (u.side != side) continue;
        ImGui::PushID(static_cast<int>(u.id.v));
        const ImVec2 start = ImGui::GetCursorPos();
        if (ImGui::Selectable("##unplaced", deploy_plan_ && deploy_plan_->unit() == u.id, ImGuiSelectableFlags_AllowOverlap,
                              ImVec2(0.0f, ImGui::GetTextLineHeight()))) {
            if (placing) {
                choose_deploy_unit(u.id);
            } else {
                open_sheet(u.id);
            }
        }
        theme::item_tooltip("%s: %s, not set up yet. Click %s.", unit_display_name(s, u.id).c_str(),
                            models_and_points_text(u).c_str(), placing ? "to place it" : "for its datasheet");
        ImGui::SetCursorPos(start);
        unit_swatch(u.id);
        ImGui::TextDisabled("%s", unit_display_name(s, u.id).c_str());
        const std::string points = u.points > 0 ? std::to_string(u.points) + " pts" : std::string();
        ImGui::SameLine();
        const float name_end = ImGui::GetCursorPosX();
        const theme::FontScope mono(theme::fonts().mono, 0.9f);
        ImGui::SameLine(std::max(name_end, right - ImGui::CalcTextSize(points.c_str()).x));
        ImGui::TextDisabled("%s", points.c_str());
        ImGui::PopID();
    }
    // M110 (D-112): the units in strategic reserves (20.01), not on the battlefield.
    // D-190 part 38: rows as the units not set up yet; when and where they arrive is on the hover.
    if (const std::vector<ReserveLine> lines = reserves_lines(s, side); !lines.empty()) {
        const std::string note = plain_text(reserves_note(s));
        ImGui::Spacing();
        theme::section(reserves_heading(s, side).c_str());
        theme::item_tooltip("%s", note.c_str());
        for (const ReserveLine& line : lines) off_board_row(line, note);
    }
    // M111 (D-113): the units embarked within a TRANSPORT (18.01, 18.02), not on the battlefield.
    if (const std::vector<ReserveLine> lines = embarked_lines(s, side); !lines.empty()) {
        const std::string note = transports_help().summary;
        ImGui::Spacing();
        theme::section("IN A TRANSPORT");
        theme::item_tooltip("%s", note.c_str());
        for (const ReserveLine& line : lines) off_board_row(line, note);
    }
}

void App::off_board_row(const ReserveLine& line, const std::string& note) {
    const core::Unit* u = core::find_unit_anywhere(state(), line.unit);
    if (u == nullptr) return;
    const float right = ImGui::GetContentRegionMax().x;
    ImGui::PushID(static_cast<int>(line.unit.v));
    const ImVec2 start = ImGui::GetCursorPos();
    if (ImGui::Selectable("##offboard", deploy_plan_ && deploy_plan_->unit() == line.unit,
                          ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, ImGui::GetTextLineHeight()))) {
        open_sheet(line.unit);
    }
    theme::item_tooltip("%s.\n%s\nClick for its datasheet.", line.text.c_str(), note.c_str());
    ImGui::SetCursorPos(start);
    unit_swatch(line.unit);
    ImGui::TextDisabled("%s", unit_display_name(state(), line.unit).c_str());
    const std::string points = u->points > 0 ? std::to_string(u->points) + " pts" : std::string();
    ImGui::SameLine();
    const float name_end = ImGui::GetCursorPosX();
    const theme::FontScope mono(theme::fonts().mono, 0.9f);
    ImGui::SameLine(std::max(name_end, right - ImGui::CalcTextSize(points.c_str()).x));
    ImGui::TextDisabled("%s", points.c_str());
    ImGui::PopID();
}

void App::draw_bot_pause() {
    if (mode_ == Mode::Play && (bot_sides_[0] || bot_sides_[1])) {  // M48 (D-059): the bot block, near the top
        bool paused = watch_.paused();
        if (ImGui::Checkbox("Pause the bots (P)", &paused)) watch_.set_paused(paused);  // client state, not saved
        theme::item_tooltip("The bots stop before their next action; their dice wait for a click. Unpaused, "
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
    theme::item_tooltip("Show each dice roll in a pop-up. On: you make your own rolls with its Roll button. "
                          "Off: your rolls are made for you, as the bot's always are.");
    if (ImGui::Checkbox("Wait for me on the bot's dice", &settings_.wait_on_bot_dice) &&
        !settings_.wait_on_bot_dice && !settings_.show_dice) {
        dice_.clear();  // D-158: nothing else shows a card now
    }
    theme::item_tooltip("Against the bot, each of its rolls stays on screen until you press Continue (Enter or "
                          "Space), so you can see what it rolled; also with the dice pop-ups off. Off: its dice go "
                          "on by themselves at the bot's speed.");
    if (ImGui::Checkbox("Offer stratagems", &settings_.offer_stratagems)) sync_auto_answers();  // D-096
    // M182a (D-201, M183's check): every core stratagem the setting covers, and the army rules' own uses.
    theme::item_tooltip("Ask you whenever you can use a stratagem: Command Re-roll just after one of your rolls, "
                          "Insane Bravery just before a battle-shock roll (15.02, 15.04); in your turn, Explosives "
                          "when you pick a unit to shoot, Crushing Impact just after a charge move (15.05, 15.06) and "
                          "Epic Challenge just after one of your CHARACTER units is selected to fight (15.03); in your "
                          "opponent's turn, Fire Overwatch and Rapid Ingress at the end of their Movement phase, "
                          "Heroic Intervention at the end of their Charge phase, Counteroffensive just after one of "
                          "their units has fought and Smokescreen at the start of their Shooting phase (15.08, 15.07, "
                          "15.11, 15.12, 15.10). With army rules on, also your army's own stratagems and the rules "
                          "you can choose to use, Orders among them. Off: you are never asked, those rules aren't used "
                          "(your OFFICERs issue no Orders), and you keep your CP.");
    if (ImGui::Checkbox("Skip steps with nothing to do", &settings_.skip_empty_steps) && settings_.skip_empty_steps) auto_actions_as_group();
    theme::item_tooltip("When ending the step or passing is the only thing a side can do, do it for them.");
    ImGui::Checkbox("Fix illegal moves", &settings_.fix_moves);  // D-052
    theme::item_tooltip("A model dropped where it can't go (too far, off the battlefield, on a model, into an "
                          "enemy model, not closer) goes to the nearest spot it can, shown while dragging. "
                          "Ending within Engagement Range is left for Commit to check.");
    if (ImGui::Checkbox("Allocate damage automatically", &settings_.auto_allocate) && settings_.auto_allocate) auto_actions_as_group();
    // M47: on its own checkbox (it followed the bot block, so with a bot it was on the last bot checkbox).
    theme::item_tooltip("The defending side's allocation order and casualty order take their defaults (05.03, "
                          "05.04) instead of asking. The default casualty order: %s",
                          kDefaultCasualtyOrderText);
    ImGui::Checkbox("Warn before ending shooting with shots left", &settings_.warn_end_shooting);
    theme::item_tooltip("Ask before ending the Shooting phase while a unit still has a target it can shoot.");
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
    theme::item_tooltip("Off: each new game gets a random seed. On: new games use the seed in the box.");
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
    if (theme::begin_item_tooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
        ImGui::TextColored(to_imvec(ring_color(kind)), "%s", label.c_str());
        ImGui::TextUnformatted(std::string(ring_meaning(kind)).c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    ImGui::PopID();
}

void App::draw_files() {
    // The files by name, for a save or a replay kept elsewhere.
    const bool playing = mode_ == Mode::Play && session_.has_value();
    const float em = ImGui::GetFontSize();
    const auto field = [&](const char* label, const char* id, char* path, std::size_t size, const char* hint) {
        ImGui::TextDisabled("%s", label);
        ImGui::SetNextItemWidth(em * 16.0f);
        ImGui::InputTextWithHint(id, hint, path, size);
        if (*path != '\0') theme::item_tooltip("%s", path);
        ImGui::SameLine();
    };
    field("Save file", "##save", save_path_, sizeof(save_path_), "");
    ImGui::BeginDisabled(!playing);
    if (ImGui::Button("Save##file")) save_game();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Load")) load_game();
    field("Export a replay to", "##export", export_path_, sizeof(export_path_), "a new file in replays/");
    ImGui::BeginDisabled(!playing);
    if (ImGui::Button("Export")) export_replay();
    ImGui::EndDisabled();
    field("Watch a replay", "##path", path_, sizeof(path_), "");
    if (ImGui::Button("Watch")) load_replay(path_);
    if (fs::is_directory(kReplayDir)) {
        ImGui::SetNextItemWidth(em * 16.0f);
        if (ImGui::BeginCombo("##replays", "Example replays")) {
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
}

}  // namespace wh40k::client::app
