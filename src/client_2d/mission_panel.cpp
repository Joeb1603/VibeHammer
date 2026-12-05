#include "mission_panel.hpp"

#include <imgui.h>

#include <string>

#include "unit_style.hpp"

namespace wh40k::client {
namespace {

ImVec4 to_imvec(Rgb c) { return ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f); }

const ImVec4 kHeading(0.95f, 0.85f, 0.45f, 1.0f);
const ImVec4 kInactive(0.6f, 0.6f, 0.62f, 1.0f);

// One row per card: its name, the VP of each battle round, its total; hovering the name shows what it scores.
void card_rows(const std::vector<CardVpView>& cards, int rounds) {
    for (const CardVpView& c : cards) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const std::string name = c.primary ? c.name : c.name + (c.fixed ? " (Fixed)" : "");
        if (c.active) {
            ImGui::TextUnformatted(name.c_str());
        } else {
            ImGui::TextColored(kInactive, "%s (%s)", name.c_str(), c.status.c_str());
        }
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
            ImGui::TextColored(kHeading, "%s", c.name.c_str());
            for (const std::string& line : c.lines) ImGui::TextUnformatted(line.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        for (int r = 0; r < rounds; ++r) {
            ImGui::TableNextColumn();
            const int vp = static_cast<std::size_t>(r) < c.vp_by_round.size() ? c.vp_by_round[static_cast<std::size_t>(r)] : 0;
            if (vp == 0) {
                ImGui::TextDisabled("-");
            } else {
                ImGui::Text("%d", vp);
            }
        }
        ImGui::TableNextColumn();
        ImGui::Text("%d", c.total);
    }
}

void draw_side(const SideMissionView& s, int rounds) {
    ImGui::TextColored(to_imvec(side_rgb(s.side)), "%s", s.title.c_str());
    std::string line;
    if (s.disposition) line += *s.disposition;
    if (s.role) line += (line.empty() ? "" : ", ") + *s.role;
    line += (line.empty() ? "" : ", ") + std::to_string(s.cp) + " CP";
    ImGui::TextDisabled("%s", line.c_str());
    ImGui::SameLine();
    ImGui::Text("  %d VP", s.total_vp);
    ImGui::SetItemTooltip("Primary %d + secondary %d%s VP", s.primary_vp, s.secondary_vp,
                          s.other_vp != 0 ? (" + other " + std::to_string(s.other_vp)).c_str() : "");
    constexpr ImGuiTableFlags kTable = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV;
    ImGui::PushID(static_cast<int>(s.side));
    if (ImGui::BeginTable("##cards", rounds + 2, kTable)) {
        ImGui::TableSetupColumn("Card", ImGuiTableColumnFlags_WidthStretch);
        for (int r = 1; r <= rounds; ++r) ImGui::TableSetupColumn(("R" + std::to_string(r)).c_str());
        ImGui::TableSetupColumn("VP");
        ImGui::TableHeadersRow();
        card_rows(s.primaries, rounds);
        if (!s.secondary_mode.empty()) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            std::string mode = "Secondaries: " + s.secondary_mode;
            if (s.secondary_mode == "Tactical") {
                mode += " (" + std::to_string(s.deck_left) + " left" + (s.swap_used ? ", swap used" : "") + ")";
            }
            ImGui::TextColored(kHeading, "%s", mode.c_str());
            if (s.secondary_hidden) {
                ImGui::SetItemTooltip("Step 6: each player chooses Fixed or Tactical missions secretly; both choices "
                                      "are revealed together once both have chosen.");
            }
            for (int r = 0; r <= rounds; ++r) ImGui::TableNextColumn();
            card_rows(s.secondaries, rounds);
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
}

}  // namespace

void draw_mission_panel(const MissionPanelView& view) {
    ImGui::TextWrapped("%s%s", view.mission.c_str(), view.layout ? (", " + *view.layout).c_str() : "");
    for (const SideMissionView& s : view.sides) {
        ImGui::Spacing();
        draw_side(s, view.battle_rounds);
    }
    if (!view.caps.empty()) {
        ImGui::TextDisabled("Caps (hover)");
        if (ImGui::BeginItemTooltip()) {
            for (const std::string& c : view.caps) ImGui::TextUnformatted(c.c_str());
            ImGui::EndTooltip();
        }
    }
}

}  // namespace wh40k::client
