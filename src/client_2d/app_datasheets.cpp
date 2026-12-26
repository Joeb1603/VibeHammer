// App's pre-game notice and datasheet windows (D-034). D-024: the client reads core and changes the game only through
// GameSession.

#include "app.hpp"

namespace wh40k::client::app {

void App::open_sheet(core::UnitId unit) {
    if (std::find(open_sheets_.begin(), open_sheets_.end(), unit) == open_sheets_.end()) {
        open_sheets_.push_back(unit);
    }
    ImGui::SetWindowFocus(sheet_title(unit).c_str());  // bring an already open sheet to the front
}

const core::Unit* App::sheet_unit(core::UnitId id) const {
    const core::Unit* u = state().find_unit(id);
    return u != nullptr ? u : core::find_undeployed(state(), id);
}

std::string App::sheet_title(core::UnitId id) const {
    const core::Unit* u = sheet_unit(id);
    return "Datasheet: " + (u ? unit_display_name(state(), id) : std::string("unit")) + "##sheet" + std::to_string(id.v);
}

void App::draw_notice() {
    const PregameNotice n = pregame_notice(state());
    const ImGuiIO& io = ImGui::GetIO();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.45f), ImGuiCond_Appearing,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(em * 48.0f, io.DisplaySize.x * 0.9f),
                                    n.army_rules ? std::min(em * 34.0f, io.DisplaySize.y * 0.85f) : 0.0f),
                             ImGuiCond_Appearing);
    if (!ImGui::IsPopupOpen("Before the battle")) ImGui::OpenPopup("Before the battle");
    if (!ImGui::BeginPopupModal("Before the battle", nullptr, ImGuiWindowFlags_NoCollapse)) return;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(n.summary.c_str());
    if (n.army_rules) {
        const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
        ImGui::BeginChild("##notice_rules", ImVec2(0.0f, -footer), ImGuiChildFlags_Borders);
        const auto rule_line = [](const NoticeRule& r) {
            ImGui::Bullet();
            ImGui::TextUnformatted(r.name.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s", r.reason.c_str());
        };
        for (const core::Side side : {core::Side::A, core::Side::B}) {
            const NoticeSide& ns = n.sides[core::side_index(side)];
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec(side_color(side)));
            ImGui::SeparatorText(ns.title.c_str());
            ImGui::PopStyleColor();
            ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.5f, 1.0f), "%s", ns.applied.c_str());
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
    if (ImGui::Button("Begin", ImVec2(em * 8.0f, 0.0f))) {
        notice_open_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::draw_datasheets() {
    const Rectangle area = board_area();
    std::vector<core::UnitId> keep;
    for (std::size_t i = 0; i < open_sheets_.size(); ++i) {
        const core::UnitId id = open_sheets_[i];
        const core::Unit* u = sheet_unit(id);
        if (u == nullptr) continue;  // not in this game
        const float em = ImGui::GetFontSize();
        const float offset = em * 2.0f * static_cast<float>(id.v % 4);
        ImGui::SetNextWindowPos(ImVec2(area.x + em + offset, area.y + em + offset), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(em * 44.0f, em * 30.0f), ImGuiCond_FirstUseEver);
        const ImVec4 colour = to_imvec(side_color(u->side));
        ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(colour.x * 0.6f, colour.y * 0.6f, colour.z * 0.6f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_TitleBgActive, colour);
        bool open = true;
        const bool visible = ImGui::Begin(sheet_title(id).c_str(), &open, ImGuiWindowFlags_NoCollapse);
        ImGui::PopStyleColor(2);
        if (visible) {
            draw_datasheet(datasheet_view(*u, state().army_rules ? &*state().army_rules : nullptr),
                           army_rule_lines(state(), *u),  // M153 (D-155)
                           [this](std::string_view name) { return summaries_.for_name(state(), name); },  // D-190
                           scores_of(*u), unit_rule_state_lines(state(), *u));  // M182a (D-201)
        }
        ImGui::End();
        if (open) keep.push_back(id);
    }
    open_sheets_ = std::move(keep);
}

const std::optional<UnitScores>& App::scores_of(const core::Unit& unit) {
    auto it = scores_.find(unit.id.v);
    if (it == scores_.end() || !(it->second.first == unit)) {
        it = scores_.insert_or_assign(unit.id.v, std::pair{unit, ai::unit_scores(unit)}).first;
    }
    return it->second.second;
}

void App::draw_datasheet(const DatasheetView& v, const std::vector<std::string>& in_effect,
                         const std::function<std::string(std::string_view)>& summary_of,
                         const std::optional<UnitScores>& scores, const std::vector<std::string>& unit_rules) {
    ImGui::Text("%s, %s", v.side.c_str(), v.models.c_str());
    // Look A (D-190, part 5): the rough scores, with what they measure on the hover.
    if (scores) {
        ImGui::TextColored(theme::kBone, "%s", unit_scores_line(*scores).c_str());
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
            ImGui::TextUnformatted(unit_scores_explained().c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    // M107 (D-109): an attached unit's parts (19.01).
    if (!v.parts.empty()) ImGui::TextDisabled("Attached unit:");
    for (const std::string& p : v.parts) {
        ImGui::Bullet();
        ImGui::TextUnformatted(p.c_str());
    }
    if (v.battle_shocked) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1, 0.5f, 0.3f, 1), "Battle-shocked");
    }
    // M182a (D-201): its Combat Doctrines and psychic levels now, before its profile.
    if (!unit_rules.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        for (const std::string& line : unit_rules) {
            ImGui::Bullet();
            ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.85f, 1.0f), "%s", line.c_str());
        }
        ImGui::PopTextWrapPos();
    }
    constexpr ImGuiTableFlags kTable = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
    if (ImGui::BeginTable("##stats", 9, kTable)) {
        for (const char* h : {"Model", "M", "T", "Sv", "InSv", "W", "Ld", "OC", "Base"}) ImGui::TableSetupColumn(h);
        ImGui::TableHeadersRow();
        for (const DatasheetStatRow& r : v.stats) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%s x%d", r.model_type.c_str(), r.count);
            for (const std::string* s : {&r.move, &r.toughness, &r.save, &r.invuln_save, &r.wounds, &r.leadership,
                                         &r.objective_control, &r.base}) {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(s->c_str());
            }
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Hover a weapon ability or keyword to see what it does.");
    weapon_table("Ranged weapons", "BS", v.ranged);
    weapon_table("Melee weapons", "WS", v.melee);
    ImGui::SeparatorText("Abilities");
    ImGui::PushTextWrapPos(0.0f);
    for (const DatasheetAbility& a : v.abilities) {
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.4f, 1.0f), "%s", a.name.c_str());
        if (a.help) {  // M103 (D-105): a core ability; hovering the note shows its rule
            ImGui::SameLine();
            ImGui::TextDisabled("(core ability, %s)", a.help->rule.c_str());
            help_tooltip_for_last_item({*a.help});
        }
        // M145 (D-147): whether the game applies it, and why not.
        ImGui::TextColored(a.applied ? ImVec4(0.5f, 0.9f, 0.5f, 1.0f) : ImVec4(0.75f, 0.75f, 0.75f, 1.0f), "%s",
                           a.label.c_str());
        // Look A (D-190): the one-sentence summary (D-181 section 10) first, with the full text on hover; the full
        // text as before when the ability has no summary.
        const std::string summary = summary_of ? summary_of(a.name) : std::string();
        if (summary.empty()) {
            ImGui::TextUnformatted(a.text.c_str());
        } else {
            ImGui::TextUnformatted(summary.c_str());
            ImGui::TextDisabled("Full text (hover)");
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
                ImGui::TextUnformatted(a.text.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
        ImGui::Spacing();
    }
    if (!in_effect.empty()) {  // M153 (D-155): each with its source
        ImGui::SeparatorText("Army rules in effect now");
        for (const std::string& line : in_effect) {
            ImGui::Bullet();
            ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.85f, 1.0f), "%s", line.c_str());
        }
    }
    ImGui::SeparatorText("Keywords (hover for what they mean)");
    draw_help_tokens(v.keyword_help, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    ImGui::TextDisabled("Faction:");
    ImGui::SameLine();
    draw_help_tokens(v.faction_keyword_help, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
    ImGui::PopTextWrapPos();
}

void App::weapon_table(const char* title, const char* skill, const std::vector<DatasheetWeaponRow>& rows) {
    if (rows.empty()) return;
    ImGui::SeparatorText(title);
    constexpr ImGuiTableFlags kTable = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
    if (!ImGui::BeginTable(title, 9, kTable)) return;
    for (const char* h : {"Weapon", "Range", "A", skill, "S", "AP", "D", "Abilities", "Models"}) {
        ImGui::TableSetupColumn(h);
    }
    ImGui::TableHeadersRow();
    for (const DatasheetWeaponRow& r : rows) {
        ImGui::TableNextRow();
        for (const std::string* s : {&r.name, &r.range, &r.attacks, &r.skill, &r.strength, &r.armour_penetration,
                                     &r.damage}) {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(s->c_str());
            // D-069: hovering a random A or D explains Random Characteristics.
            if (s == &r.attacks && r.attacks_help) help_tooltip_for_last_item({*r.attacks_help});
            if (s == &r.damage && r.damage_help) help_tooltip_for_last_item({*r.damage_help});
        }
        // D-037: each ability is hoverable; abilities this game doesn't apply are orange.
        ImGui::TableNextColumn();
        for (std::size_t i = 0; i < r.ability_help.size(); ++i) {
            if (i > 0) ImGui::SameLine();
            const HelpEntry& h = r.ability_help[i];
            ImGui::TextColored(h.in_this_game ? ImVec4(0.6f, 0.85f, 1.0f, 1.0f) : effect_colour(EffectKind::NotInGame),
                               "%s", h.title.c_str());
            help_tooltip_for_last_item({h});
        }
        ImGui::TableNextColumn();
        ImGui::Text("%d", r.carried_by);
    }
    ImGui::EndTable();
}

}  // namespace wh40k::client::app
