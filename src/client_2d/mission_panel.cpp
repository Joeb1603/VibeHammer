#include "mission_panel.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "theme.hpp"
#include "unit_style.hpp"

namespace wh40k::client {
namespace {

namespace theme = app::theme;

ImVec4 to_imvec(Rgb c) { return ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f); }

std::optional<int> forecast_of(const std::vector<CardForecast>& forecasts, std::size_t card) {
    for (const CardForecast& f : forecasts) {
        if (f.card == card) return f.vp;
    }
    return std::nullopt;
}

// A card's hover: what it scores, then its VP in each battle round.
void card_tooltip(const CardVpView& c, std::optional<int> now) {
    if (!ImGui::BeginItemTooltip()) return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
    theme::heading(c.name.c_str(), 1.15f, theme::kBone);
    if (!c.active) ImGui::TextDisabled("No longer active: %s", c.status.c_str());
    for (const std::string& line : c.lines) ImGui::TextUnformatted(line.c_str());
    ImGui::Spacing();
    std::string rounds;
    for (std::size_t r = 0; r < c.vp_by_round.size(); ++r) {
        rounds += (r == 0 ? "" : "   ") + std::string("R") + std::to_string(r + 1) + " " +
                  (c.vp_by_round[r] == 0 ? std::string("-") : std::to_string(c.vp_by_round[r]));
    }
    {
        const theme::FontScope mono(theme::fonts().mono);
        ImGui::TextDisabled("%s", rounds.c_str());
    }
    ImGui::Text("Scored so far: %d VP", c.total);
    if (now) {
        if (*now > 0) {
            ImGui::TextColored(theme::kBone, "Were this turn to end now: +%d VP", *now);
        } else {
            ImGui::TextDisabled("Were this turn to end now: nothing");
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// One row per card: its name, what it would score now, its total so far.
void card_rows(const std::vector<CardVpView>& cards, const std::vector<CardForecast>& forecasts) {
    for (const CardVpView& c : cards) {
        const std::optional<int> now = c.active ? forecast_of(forecasts, c.card) : std::nullopt;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const std::string name = c.primary ? c.name : c.name + (c.fixed ? " (Fixed)" : "");
        if (c.active) {
            const theme::FontScope bold(c.primary ? theme::fonts().bold : nullptr);
            ImGui::TextUnformatted(name.c_str());
        } else {
            ImGui::TextDisabled("%s (%s)", name.c_str(), c.status.c_str());
        }
        card_tooltip(c, now);
        ImGui::TableNextColumn();
        {
            const theme::FontScope mono(theme::fonts().mono);
            if (now && *now > 0) {
                ImGui::TextColored(theme::kBone, "+%d", *now);
            } else if (now) {
                ImGui::TextDisabled("-");
            }
        }
        if (now) card_tooltip(c, now);
        ImGui::TableNextColumn();
        const theme::FontScope mono(theme::fonts().mono);
        if (c.total == 0) {
            ImGui::TextDisabled("0");
        } else {
            ImGui::Text("%d", c.total);
        }
    }
}

void draw_side(const SideMissionView& s, const std::vector<CardForecast>& forecasts) {
    const ImVec4 colour = to_imvec(side_rgb(s.side));
    {
        const theme::FontScope font(theme::fonts().heading, 1.15f);
        ImGui::TextColored(colour, "%s", theme::upper(s.title).c_str());
    }
    // The side's VP, right-aligned and large.
    {
        const theme::FontScope mono(theme::fonts().mono, 1.3f);
        const std::string vp = std::to_string(s.total_vp) + " VP";
        ImGui::SameLine();  // the title's end, so a long title is never drawn over
        const float title_end = ImGui::GetCursorPosX();
        ImGui::SameLine(std::max(title_end, ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(vp.c_str()).x));
        ImGui::TextColored(theme::kBone, "%s", vp.c_str());
    }
    ImGui::SetItemTooltip("Primary %d + secondary %d%s VP", s.primary_vp, s.secondary_vp,
                          s.other_vp != 0 ? (" + other " + std::to_string(s.other_vp)).c_str() : "");
    std::string line;
    if (s.disposition) line += *s.disposition;
    if (s.role) line += (line.empty() ? "" : "  \u00b7  ") + *s.role;
    line += (line.empty() ? "" : "  \u00b7  ") + std::to_string(s.cp) + " CP";
    ImGui::TextDisabled("%s", line.c_str());
    constexpr ImGuiTableFlags kTable = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg;
    ImGui::PushID(static_cast<int>(s.side));
    if (ImGui::BeginTable("##cards", 3, kTable)) {
        ImGui::TableSetupColumn("Card", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Now");
        ImGui::TableSetupColumn("VP");
        card_rows(s.primaries, forecasts);
        if (!s.secondary_mode.empty()) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            std::string mode = "SECONDARIES  " + theme::upper(s.secondary_mode);
            if (s.secondary_mode == "Tactical") {
                mode += "  \u00b7  " + std::to_string(s.deck_left) + " left" + (s.swap_used ? ", swap used" : "");
            }
            theme::section(mode.c_str());
            if (s.secondary_hidden) {
                ImGui::SetItemTooltip("Step 6: each player chooses Fixed or Tactical missions secretly; both choices "
                                      "are revealed together once both have chosen.");
            }
            ImGui::TableNextColumn();
            ImGui::TableNextColumn();
            card_rows(s.secondaries, forecasts);
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
}

}  // namespace

void draw_mission_panel(const MissionPanelView& view, const std::vector<CardForecast>& forecasts) {
    {
        const theme::FontScope font(theme::fonts().heading, 1.1f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(view.mission.c_str());
        ImGui::PopTextWrapPos();
    }
    if (view.layout) ImGui::TextDisabled("%s", view.layout->c_str());
    if (!forecasts.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        ImGui::TextWrapped("+N: what a card would score were this turn to end now (hover a card)");
        ImGui::PopStyleColor();
    }
    for (const SideMissionView& s : view.sides) {
        ImGui::Spacing();
        ImGui::Separator();
        draw_side(s, forecasts);
    }
    if (!view.caps.empty()) {
        ImGui::TextDisabled("VP limits (hover)");  // D-281 ("Caps (hover)" before)
        if (ImGui::BeginItemTooltip()) {
            for (const std::string& c : view.caps) ImGui::TextUnformatted(c.c_str());
            ImGui::EndTooltip();
        }
    }
}

}  // namespace wh40k::client
