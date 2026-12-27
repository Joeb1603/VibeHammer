// App's pre-game notice and datasheet windows (D-034). D-024: the client reads core and changes the game only through
// GameSession.

#include "app.hpp"
#include "word_case.hpp"

namespace wh40k::client::app {

void App::open_sheet(core::UnitId unit) { open_sheet_ = unit; }

const core::Unit* App::sheet_unit(core::UnitId id) const {
    // D-190 part 38: also one in strategic reserves or within a TRANSPORT.
    const core::Unit* u = core::find_unit_anywhere(state(), id);
    return u != nullptr ? u : core::find_undeployed(state(), id);
}

void App::draw_notice() {
    const PregameNotice n = pregame_notice(state());
    const ImGuiIO& io = ImGui::GetIO();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.45f), ImGuiCond_Appearing,
                            ImVec2(0.5f, 0.5f));
    // D-190 part 39: as tall as what it says, the lists scrolling once they are long; Space or Enter begins.
    const float notice_w = std::min(em * 40.0f, io.DisplaySize.x * 0.9f);
    ImGui::SetNextWindowSize(ImVec2(notice_w, 0.0f));
    if (!ImGui::IsPopupOpen("Before the battle")) ImGui::OpenPopup("Before the battle");
    if (!ImGui::BeginPopupModal("Before the battle", nullptr,
                                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
        return;
    }
    theme::heading("Before the battle", 1.85f);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(n.summary.c_str());
    if (n.army_rules) {
        ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, io.DisplaySize.y * 0.55f));
        ImGui::BeginChild("##notice_rules", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY);
        const auto rule_line = [](const NoticeRule& r) {
            ImGui::Bullet();
            ImGui::TextUnformatted(r.name.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s", r.reason.c_str());
        };
        for (const core::Side side : {core::Side::A, core::Side::B}) {
            const NoticeSide& ns = n.sides[core::side_index(side)];
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec(side_color(side)));
            ImGui::Spacing();
            ImGui::TextUnformatted(ns.title.c_str());
            ImGui::PopStyleColor();
            ImGui::TextDisabled("%s", ns.applied.c_str());
            if (!ns.army.empty()) {
                ImGui::TextUnformatted("The army:");
                ImGui::Indent();
                for (const NoticeRule& r : ns.army) rule_line(r);
                ImGui::Unindent();
            }
            for (const NoticeUnit& u : ns.units) {
                ImGui::TextUnformatted((u.name + ":").c_str());
                ImGui::Indent();
                for (const NoticeRule& r : u.rules) rule_line(r);
                ImGui::Unindent();
            }
        }
        ImGui::EndChild();
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const bool key = !ImGui::IsWindowAppearing() && (ImGui::IsKeyPressed(ImGuiKey_Space, false) ||
                                                     ImGui::IsKeyPressed(ImGuiKey_Enter, false));
    if (theme::main_button("Begin", "Space", ImVec2(ImGui::GetContentRegionAvail().x, std::round(ImGui::GetFrameHeight() * 1.6f))) ||
        key) {
        notice_open_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::draw_datasheets() {
    const core::Unit* u = open_sheet_ ? sheet_unit(*open_sheet_) : nullptr;
    if (u == nullptr) {  // none open, or its unit is not in this game
        open_sheet_.reset();
        return;
    }
    const std::optional<core::Side> mine = human_side();
    SheetNotes notes;
    const auto style = unit_style(state(), u->id);
    notes.badge = style ? style->label : "";
    notes.colour = to_imvec(side_color(u->side));
    notes.army = state().side(u->side).name;
    notes.in_effect = army_rule_lines(state(), *u);  // M153 (D-155)
    notes.used = used_rules(state(), *u);
    notes.summary = [this](std::string_view name) { return summaries_.for_name(state(), name); };  // D-190
    notes.scores = scores_of(*u);
    notes.unit_rules = unit_rule_state_lines(state(), *u);  // M182a (D-201)
    for (const std::string& tag : unit_tag_lines(state(), u->id)) notes.mission.push_back("Tag: " + tag);
    // What it is worth to the other side now, made again only when the game has moved on (core copies the state once).
    const std::size_t step = mode_ == Mode::Play && session_ ? session_->log().size() : frame_;
    const std::tuple<std::uint32_t, std::uint64_t, std::size_t, bool> key{u->id.v, generation_, step, showing_held_state()};
    if (sheet_worth_key_ != key) {
        sheet_worth_key_ = key;
        const std::optional<TargetPanelView> worth = target_panel_view(state(), u->id, std::nullopt);
        sheet_worth_ = worth ? worth->vp_if_destroyed : 0;
    }
    if (sheet_worth_ > 0) {
        const core::Side other = core::opponent(u->side);
        notes.mission.push_back(std::to_string(sheet_worth_) + " VP to " +
                                (mine == other ? "you" : mine ? "them" : side_name(other)) +
                                " if it is destroyed this turn.");
    }
    if (!draw_sheet_panel(datasheet_view(*u, state().army_rules ? &*state().army_rules : nullptr), notes)) {
        open_sheet_.reset();
        // D-034: a right-click on another unit, through the dimmed board, opens its sheet instead.
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            if (const auto h = model_at(state(), camera_, GetMousePosition())) open_sheet_ = h->unit->id;
        }
    }
}

bool App::draw_sheet_panel(const DatasheetView& v, const SheetNotes& notes) {
    // The mockups' datasheet: one flat panel in the middle, the game dimmed behind it.
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float em = ImGui::GetFontSize();
    const float width = std::min(screen.x * 0.94f, std::max(em * 50.0f, screen.x * 0.56f));
    constexpr const char* kName = "##datasheet";
    if (!ImGui::IsPopupOpen(kName)) ImGui::OpenPopup(kName);
    ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, screen.y * 0.9f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 1.6f, em * 1.5f));
    const bool drawn = ImGui::BeginPopupModal(kName, nullptr, (kFixed & ~ImGuiWindowFlags_NoBringToFrontOnFocus) | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar();
    if (!drawn) return true;
    bool open = draw_datasheet(v, notes);
    const ImVec2 a = ImGui::GetWindowPos();
    const ImVec2 b(a.x + ImGui::GetWindowWidth(), a.y + ImGui::GetWindowHeight());
    const bool outside = !ImGui::IsMouseHoveringRect(a, b, false);
    // The click that opened it is not one outside it.
    if (!ImGui::IsWindowAppearing()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) open = false;
        if (outside && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))) {
            open = false;
        }
    }
    if (!open) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return open;
}

const std::optional<UnitScores>& App::scores_of(const core::Unit& unit) {
    auto it = scores_.find(unit.id.v);
    if (it == scores_.end() || !(it->second.first == unit)) {
        it = scores_.insert_or_assign(unit.id.v, std::pair{unit, ai::unit_scores(unit)}).first;
    }
    return it->second.second;
}

namespace {

// A small outlined tag, on this line while it fits. Returns the space it took to the next.
void tag(const std::string& text, const ImVec4& ink, const ImVec4& edge, bool first) {
    const float em = ImGui::GetFontSize();
    const ImVec2 pad(em * 0.45f, em * 0.12f);
    const float left = ImGui::GetCursorScreenPos().x;
    const float right = left + ImGui::GetContentRegionAvail().x;
    const theme::FontScope font(theme::fonts().text, 0.88f);
    const ImVec2 size = ImGui::CalcTextSize(text.c_str());
    const ImVec2 box(size.x + 2.0f * pad.x, size.y + 2.0f * pad.y);
    if (!first) {
        const float before = ImGui::GetItemRectMax().x;
        if (before + em * 0.3f + box.x <= right) ImGui::SameLine(0.0f, em * 0.3f);
    }
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Dummy(box);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRect(at, ImVec2(at.x + box.x, at.y + box.y), ImGui::GetColorU32(edge));
    dl->AddText(ImVec2(at.x + pad.x, at.y + pad.y), ImGui::GetColorU32(ink), text.c_str());
}

void tooltip_text(const std::string& text) {
    if (text.empty() || !theme::begin_item_tooltip()) return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// The characteristics as a row of boxes, a row per model type, the names over the first.
void stat_boxes(const std::vector<DatasheetStatRow>& rows) {
    struct Stat {
        const char* name;
        std::string DatasheetStatRow::*value;
        const char* help;
    };
    static constexpr std::array<Stat, 7> kStats{{
        {"M", &DatasheetStatRow::move, "Move: how far each model can move"},
        {"T", &DatasheetStatRow::toughness, "Toughness: compared with an attack's Strength to wound it"},
        {"SV", &DatasheetStatRow::save, "Save: the roll that stops a wound, made worse by the attack's AP"},
        {"INV", &DatasheetStatRow::invuln_save, "Invulnerable save: the roll that stops a wound whatever the AP"},
        {"W", &DatasheetStatRow::wounds, "Wounds: the damage each model takes before it is destroyed"},
        {"LD", &DatasheetStatRow::leadership, "Leadership: the 2D6 result a battle-shock test needs"},
        {"OC", &DatasheetStatRow::objective_control, "Objective Control: what each model counts for on an objective"},
    }};
    const float em = ImGui::GetFontSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 edge = ImGui::GetColorU32(theme::kLine);
    const float names_w = rows.size() > 1 ? em * 15.0f : 0.0f;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const DatasheetStatRow& r = rows[i];
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float total = ImGui::GetContentRegionAvail().x;
        const float cell = (total - names_w) / static_cast<float>(kStats.size());
        const float head = i == 0 ? em * 1.7f : em * 0.45f;
        const float height = head + em * 1.9f;
        dl->AddRect(at, ImVec2(at.x + total, at.y + height), edge);
        if (names_w > 0.0f) {
            const std::string name = fit_one_line(std::to_string(r.count) + " \u00d7 " + r.model_type, names_w - em * 1.2f, nullptr);
            dl->AddText(ImVec2(at.x + em * 0.7f, at.y + head), ImGui::GetColorU32(theme::kText), name.c_str());
        }
        for (std::size_t k = 0; k < kStats.size(); ++k) {
            const float x = at.x + names_w + cell * static_cast<float>(k);
            if (k > 0 || names_w > 0.0f) dl->AddLine(ImVec2(x, at.y), ImVec2(x, at.y + height), edge);
            if (i == 0) {
                const theme::FontScope mono(theme::fonts().mono, 0.8f);
                const ImVec2 size = ImGui::CalcTextSize(kStats[k].name);
                dl->AddText(ImVec2(x + (cell - size.x) * 0.5f, at.y + em * 0.5f), ImGui::GetColorU32(theme::kTextDim),
                            kStats[k].name);
            }
            const std::string& value = r.*(kStats[k].value);
            const theme::FontScope mono(theme::fonts().mono, 1.15f);
            const ImVec2 size = ImGui::CalcTextSize(value.c_str());
            dl->AddText(ImVec2(x + (cell - size.x) * 0.5f, at.y + head), ImGui::GetColorU32(theme::kText), value.c_str());
        }
        ImGui::PushID(static_cast<int>(i));
        ImGui::InvisibleButton("##stats", ImVec2(total, height));
        ImGui::PopID();
        if (ImGui::IsItemHovered()) {
            const float over = ImGui::GetIO().MousePos.x - at.x - names_w;
            if (over < 0.0f) {
                theme::tooltip("%d \u00d7 %s, base %s", r.count, r.model_type.c_str(), r.base.c_str());
            } else {
                const auto k = std::min(kStats.size() - 1, static_cast<std::size_t>(over / cell));
                theme::tooltip("%s", kStats[k].help);
            }
        }
        // The boxes touch: one table.
        if (i + 1 < rows.size()) ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
    }
}

}  // namespace

bool App::draw_datasheet(const DatasheetView& v, const SheetNotes& notes) {
    const float em = ImGui::GetFontSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool open = true;
    // The heading: the unit's round badge, its name, large, and its army, models and wounds, small beside it.
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float size = em * 2.0f;
        const float close_w = em * 2.8f;
        dl->AddCircleFilled(ImVec2(at.x + size * 0.5f, at.y + size * 0.5f), size * 0.5f, ImGui::GetColorU32(notes.colour), 32);
        {
            const theme::FontScope mono(theme::fonts().mono, 1.0f);
            const ImVec2 text = ImGui::CalcTextSize(notes.badge.c_str());
            dl->AddText(ImVec2(at.x + (size - text.x) * 0.5f, at.y + (size - text.y) * 0.5f), ImGui::GetColorU32(theme::kBg),
                        notes.badge.c_str());
        }
        const float right = at.x + ImGui::GetContentRegionAvail().x - close_w - em;
        float x = at.x + size + em * 0.8f;
        float bottom = at.y + size;
        float baseline = 0.0f;
        {
            const theme::FontScope heading(theme::fonts().heading, 1.9f);
            const ImVec2 text = ImGui::CalcTextSize(v.name.c_str(), nullptr, false, right - x);
            const float y = at.y + std::max(0.0f, (size - ImGui::GetTextLineHeight()) * 0.5f);
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(x, y), ImGui::GetColorU32(theme::kText),
                        v.name.c_str(), nullptr, right - x);
            baseline = y + ImGui::GetTextLineHeight() * 0.86f;
            bottom = std::max(bottom, y + text.y);
            x += text.x + em * 0.8f;
        }
        std::string about = notes.army.empty() ? v.side : notes.army;
        about += " \u00b7 " + (v.models == "1/1 models" ? std::string("1 model") : v.models);
        if (!v.wounds.empty()) about += " \u00b7 " + v.wounds;
        if (v.stats.size() == 1) about += " \u00b7 base " + v.stats.front().base;
        const float about_w = ImGui::CalcTextSize(about.c_str()).x;
        if (x + about_w <= right) {
            dl->AddText(ImVec2(x, baseline - ImGui::GetTextLineHeight() * 0.8f), ImGui::GetColorU32(theme::kTextDim), about.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(at.x + ImGui::GetContentRegionAvail().x - close_w, at.y));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        if (ImGui::Button("Esc", ImVec2(close_w, 0.0f))) open = false;
        ImGui::PopStyleVar();
        ImGui::SetCursorScreenPos(ImVec2(at.x, bottom));
        ImGui::Dummy(ImVec2(1.0f, em * 0.2f));
        if (x + about_w > right) ImGui::TextColored(theme::kTextDim, "%s", about.c_str());
    }
    ImGui::PushTextWrapPos(0.0f);
    if (v.battle_shocked) ImGui::TextColored(theme::kBad, "Battle-shocked");
    // M107 (D-109): an attached unit's parts (19.01).
    for (const std::string& p : v.parts) ImGui::TextColored(theme::kTextDim, "%s", p.c_str());
    // M182a (D-201): its Combat Doctrines and psychic levels now.
    for (const std::string& line : notes.unit_rules) ImGui::TextColored(theme::kGood, "%s", line.c_str());
    // Part 5: the rough scores, with what they measure on the hover.
    if (notes.scores) {
        ImGui::TextColored(theme::kBone, "%s", unit_scores_line(*notes.scores).c_str());
        tooltip_text(unit_scores_explained());
    }
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, em * 0.25f));
    stat_boxes(v.stats);
    ImGui::Dummy(ImVec2(0.0f, em * 0.5f));

    if (!ImGui::BeginTable("##sheet_columns", 2, ImGuiTableFlags_SizingStretchProp)) return open;
    ImGui::TableSetupColumn("left", ImGuiTableColumnFlags_WidthStretch, 0.55f);
    ImGui::TableSetupColumn("right", ImGuiTableColumnFlags_WidthStretch, 0.45f);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    weapon_table(v);
    ImGui::Dummy(ImVec2(0.0f, em * 0.5f));
    theme::section("KEYWORDS");
    bool first = true;
    for (const HelpEntry& k : v.keyword_help) {
        tag(title_words(k.title), theme::kText, theme::kLine, first);
        help_tooltip_for_last_item({k});
        first = false;
    }
    for (const HelpEntry& k : v.faction_keyword_help) {
        tag(title_words(k.title), theme::kText, notes.colour, first);
        help_tooltip_for_last_item({k});
        first = false;
    }
    ImGui::TableNextColumn();
    ImGui::Indent(em * 1.2f);
    draw_sheet_abilities(v, notes);
    ImGui::Unindent(em * 1.2f);
    ImGui::EndTable();
    return open;
}

void App::draw_sheet_abilities(const DatasheetView& v, const SheetNotes& notes) {
    const float em = ImGui::GetFontSize();
    // An entry: a bar at its left, its name in bold with its state, and what it does under it.
    const auto entry = [em](const ImVec4& bar, const std::string& name, const ImVec4& ink, const std::string& status,
                            const ImVec4& status_ink, const std::string& text, const std::string& hover,
                            const std::optional<HelpEntry>& help) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::BeginGroup();
        ImGui::Indent(em * 0.9f);
        ImGui::PushTextWrapPos(0.0f);
        {
            const theme::FontScope bold(theme::fonts().bold);
            ImGui::TextColored(ink, "%s", name.c_str());
        }
        if (!status.empty()) {
            const float end = ImGui::GetItemRectMax().x;
            const std::string said = "\u00b7 " + status;
            const float room = ImGui::GetContentRegionAvail().x + ImGui::GetCursorScreenPos().x - end;
            if (ImGui::CalcTextSize(said.c_str()).x + em * 0.4f < room) ImGui::SameLine(0.0f, em * 0.35f);
            ImGui::TextColored(status_ink, "%s", said.c_str());
        }
        if (!text.empty()) ImGui::TextColored(theme::kTextDim, "%s", text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Unindent(em * 0.9f);
        ImGui::EndGroup();
        ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + std::max(2.0f, em * 0.12f), ImGui::GetItemRectMax().y),
                                                  ImGui::GetColorU32(bar));
        if (theme::begin_item_tooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
            if (!hover.empty()) ImGui::TextUnformatted(hover.c_str());
            ImGui::PopTextWrapPos();
            if (help) {
                if (!hover.empty()) ImGui::Separator();
                draw_help({*help});
            }
            ImGui::EndTooltip();
        }
        ImGui::Dummy(ImVec2(0.0f, em * 0.35f));
    };
    // "Chaos Lord: Lord of Chaos" is the rule "Lord of Chaos" of an attached unit's part (D-109).
    const auto is_rule = [](const std::string& ability, const std::string& rule) {
        return ability == rule || (ability.size() > rule.size() + 2 && ability.ends_with(": " + rule));
    };
    theme::section("ABILITIES");
    std::vector<bool> said(notes.in_effect.size(), false);
    for (const DatasheetAbility& a : v.abilities) {
        std::string status;
        ImVec4 status_ink = theme::kTextDim;
        ImVec4 bar = theme::kLine;
        std::string hover = a.text;
        for (std::size_t i = 0; i < notes.in_effect.size(); ++i) {
            const std::string& line = notes.in_effect[i];
            const std::size_t colon = line.find(": ");
            // Several lines may be of one ability: each is on its hover.
            if (colon == std::string::npos || !is_rule(a.name, line.substr(0, colon))) continue;
            said[i] = true;
            status = "in effect";
            status_ink = theme::kGood;
            bar = notes.colour;
            hover += "\n\nIn effect now: " + plain_text(line.substr(colon + 2));
        }
        const auto used = std::find_if(notes.used.begin(), notes.used.end(),
                                       [&](const UsedRule& u) { return is_rule(a.name, u.name); });
        if (used != notes.used.end()) {
            status = "used";
            status_ink = theme::kBad;
            hover += "\n\nUsed (" + used->limit + ").";
        }
        if (!a.applied) {
            status = "not applied";
            status_ink = effect_colour(EffectKind::NotInGame);
        }
        // M145 (D-147): whether the game applies it, and why not.
        hover += "\n\n" + a.label;
        // D-190: the one-sentence summary (D-181 section 10), the full text on the hover; the full text without one.
        const std::string summary = notes.summary ? notes.summary(a.name) : std::string();
        entry(bar, a.name, theme::kText, status, status_ink, summary.empty() ? a.text : summary, hover, a.help);
    }
    // M153 (D-155): the army's rules in effect on it that are no ability of its own, each with its source.
    for (std::size_t i = 0; i < notes.in_effect.size(); ++i) {
        if (said[i]) continue;
        const std::string& line = notes.in_effect[i];
        const std::size_t colon = line.find(": ");
        const std::string name = colon == std::string::npos ? "Army rule" : title_words(line.substr(0, colon));
        const std::string what = plain_text(colon == std::string::npos ? line : line.substr(colon + 2));
        // A rule with a choice shows the option chosen, the whole of it on the hover.
        const std::size_t chosen = what.rfind(" (chosen: ");
        const bool pick = chosen != std::string::npos && what.ends_with(')');
        entry(notes.colour, name, theme::kText, "in effect", theme::kGood,
              pick ? "Chosen: " + what.substr(chosen + 10, what.size() - chosen - 11) : what, pick ? what : "", std::nullopt);
    }
    if (!notes.mission.empty()) {
        std::string text;
        for (const std::string& m : notes.mission) text += (text.empty() ? "" : "\n") + m;
        entry(theme::kBone, "Mission", theme::kBone, "", theme::kTextDim, text, "", std::nullopt);
    }
}

void App::weapon_table(const DatasheetView& v) {
    if (v.ranged.empty() && v.melee.empty()) return;
    const float em = ImGui::GetFontSize();
    if (!ImGui::BeginTable("##weapons", 7, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_BordersOuterH)) return;
    ImGui::TableSetupColumn("Weapon", ImGuiTableColumnFlags_WidthStretch);
    for (const char* h : {"Range", "A", "BS/WS", "S", "AP", "D"}) ImGui::TableSetupColumn(h, ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableNextRow();
    for (const char* h : {"Weapon", "Range", "A", "BS/WS", "S", "AP", "D"}) {
        ImGui::TableNextColumn();
        const theme::FontScope mono(theme::fonts().mono, 0.8f);
        ImGui::TextColored(theme::kTextDim, "%s", h);
    }
    for (const std::vector<DatasheetWeaponRow>* rows : {&v.ranged, &v.melee}) {
        for (const DatasheetWeaponRow& r : *rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Dummy(ImVec2(0.0f, em * 0.05f));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted((r.name + (r.carried_by > 1 ? " \u00d7" + std::to_string(r.carried_by) : "")).c_str());
            ImGui::PopTextWrapPos();
            // D-037: each ability is hoverable; abilities this game doesn't apply are orange.
            for (const HelpEntry& h : r.ability_help) {
                const ImVec4 ink = h.in_this_game ? theme::kTextDim : effect_colour(EffectKind::NotInGame);
                tag(title_words(h.title), ink, theme::kLine, false);
                help_tooltip_for_last_item({h});
            }
            ImGui::Dummy(ImVec2(0.0f, em * 0.05f));
            for (const std::string* s : {&r.range, &r.attacks, &r.skill, &r.strength, &r.armour_penetration, &r.damage}) {
                ImGui::TableNextColumn();
                ImGui::Dummy(ImVec2(0.0f, em * 0.05f));
                {
                    const theme::FontScope mono(theme::fonts().mono, 0.95f);
                    ImGui::TextUnformatted(s->c_str());
                }
                // D-069: hovering a random A or D explains Random Characteristics.
                if (s == &r.attacks && r.attacks_help) help_tooltip_for_last_item({*r.attacks_help});
                if (s == &r.damage && r.damage_help) help_tooltip_for_last_item({*r.damage_help});
            }
        }
    }
    ImGui::EndTable();
}

}  // namespace wh40k::client::app
