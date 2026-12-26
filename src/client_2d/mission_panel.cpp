#include "mission_panel.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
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

void mission_rows(const CardVpView& c);  // below (look A part 8)

// One row per card: its name, what it would score now, its total so far.
void card_rows(const std::vector<CardVpView>& cards, const std::vector<CardForecast>& forecasts, bool rows) {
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
        {
            const theme::FontScope mono(theme::fonts().mono);
            if (c.total == 0) {
                ImGui::TextDisabled("0");
            } else {
                ImGui::Text("%d", c.total);
            }
        }
        if (rows) {
            ImGui::PushID(static_cast<int>(c.card));
            mission_rows(c);
            ImGui::PopID();
        }
    }
}

// Look A part 8 (D-190): a row's status as the mockups draw it: a box, filled bone with a tick when scored, outlined with a
// tick when on track, amber with "!" when at risk, empty when it scores later.
void status_box(RowStatus status) {
    const float size = ImGui::GetFontSize() * 0.85f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 a(p.x, p.y + (ImGui::GetTextLineHeight() - size) * 0.5f);
    const ImVec2 b(a.x + size, a.y + size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 bone = ImGui::GetColorU32(theme::kBone);
    const ImU32 amber = ImGui::GetColorU32(theme::kAmber);
    const ImU32 dim = ImGui::GetColorU32(theme::kTextDim);
    const auto tick = [&](ImU32 colour) {
        const ImVec2 pts[3] = {ImVec2(a.x + size * 0.22f, a.y + size * 0.52f), ImVec2(a.x + size * 0.42f, a.y + size * 0.72f),
                               ImVec2(a.x + size * 0.78f, a.y + size * 0.28f)};
        dl->AddPolyline(pts, 3, colour, ImDrawFlags_None, 1.6f);
    };
    switch (status) {
        case RowStatus::Scored:
            dl->AddRectFilled(a, b, bone);
            tick(ImGui::GetColorU32(theme::kBg));
            break;
        case RowStatus::OnTrack:
            dl->AddRect(a, b, bone, 0.0f, ImDrawFlags_None, 1.2f);
            tick(bone);
            break;
        case RowStatus::AtRisk: {
            dl->AddRect(a, b, amber, 0.0f, ImDrawFlags_None, 1.2f);
            const ImVec2 t = ImGui::CalcTextSize("!");
            dl->AddText(ImVec2(a.x + (size - t.x) * 0.5f, a.y + (size - t.y) * 0.5f), amber, "!");
            break;
        }
        case RowStatus::Later:
            dl->AddRect(a, b, dim, 0.0f, ImDrawFlags_None, 1.0f);
            break;
    }
    ImGui::Dummy(ImVec2(size, ImGui::GetTextLineHeight()));
}

const char* status_words(RowStatus status) {
    switch (status) {
        case RowStatus::Scored: return "Scored this battle round.";
        case RowStatus::OnTrack: return "On track: it would score this now.";
        case RowStatus::AtRisk: return "At risk: it scores this turn and would give nothing now.";
        case RowStatus::Later: return "Scores later; nothing now.";
    }
    return "";
}

// A card's ways to score, one line each: the status box, the row's words, its moment and what it counts (dim), its VP.
void mission_rows(const CardVpView& c) {
    for (std::size_t i = 0; i < c.rows.size(); ++i) {
        const MissionRowView& r = c.rows[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Indent(ImGui::GetFontSize() * 0.4f);
        status_box(r.status);
        ImGui::SetItemTooltip("%s", status_words(r.status));
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x);
        ImGui::TextUnformatted(r.brief.c_str());
        ImGui::SetItemTooltip("%s", r.text.c_str());
        std::string sub = r.when;
        if (!r.counting.empty()) sub += (sub.empty() ? "" : "  \u00b7  ") + r.counting;
        if (!sub.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, r.status == RowStatus::AtRisk ? theme::kAmber : theme::kTextDim);
            ImGui::TextUnformatted(sub.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
        ImGui::Unindent(ImGui::GetFontSize() * 0.4f);
        ImGui::TableNextColumn();
        {
            const theme::FontScope mono(theme::fonts().mono);
            if (r.vp > 0) {
                ImGui::TextColored(theme::kBone, r.status == RowStatus::Scored ? "%d" : "+%d", r.vp);
            } else {
                ImGui::TextDisabled("-");
            }
        }
        ImGui::TableNextColumn();
        ImGui::PopID();
    }
}

void draw_side(const SideMissionView& s, const std::vector<CardForecast>& forecasts, bool rows) {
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
        card_rows(s.primaries, forecasts, rows);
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
            card_rows(s.secondaries, forecasts, rows);
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
}

}  // namespace

void draw_mission_panel(const MissionPanelView& view, const std::vector<CardForecast>& forecasts,
                        std::optional<core::Side> yours) {
    {
        const theme::FontScope font(theme::fonts().heading, 1.1f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(view.mission.c_str());
        ImGui::PopTextWrapPos();
    }
    if (view.layout) ImGui::TextDisabled("%s", view.layout->c_str());
    if (!yours) {
        for (const SideMissionView& s : view.sides) {
            ImGui::Spacing();
            ImGui::Separator();
            draw_side(s, forecasts, true);
        }
    } else {
        // Look A part 8 (D-190): yours first and whole, then what they want in a dashed box.
        const SideMissionView& mine = view.sides[core::side_index(*yours)];
        const SideMissionView& theirs = view.sides[1 - core::side_index(*yours)];
        ImGui::Spacing();
        int open = 0;
        // Every card's VP this round, achieved and discarded ones too (a Tactical card leaves its rows once achieved).
        const int scored = mine.scored_this_round;
        for (const std::vector<CardVpView>* cards : {&mine.primaries, &mine.secondaries}) {
            for (const CardVpView& c : *cards) {
                for (const MissionRowView& r : c.rows) {
                    if (r.status == RowStatus::OnTrack) open += r.vp;
                }
            }
        }
        theme::section("YOUR MISSION");
        ImGui::SameLine();
        {
            const theme::FontScope mono(theme::fonts().mono, 0.9f);
            const std::string tally = "+" + std::to_string(scored) + " scored \u00b7 " + std::to_string(open) + " open";
            ImGui::SameLine(std::max(ImGui::GetCursorPosX(),
                                     ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(tally.c_str()).x));
            ImGui::TextDisabled("%s", tally.c_str());
        }
        ImGui::SetItemTooltip("Scored: VP your cards gave this battle round. Open: VP your cards would give now.");
        draw_side(mine, forecasts, true);
        ImGui::Spacing();
        // The dashed box of what they want: their side's line, then each active card with what it would give now.
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const float pad = ImGui::GetFontSize() * 0.45f;
        ImGui::Indent(pad);
        ImGui::Dummy(ImVec2(0.0f, pad * 0.5f));
        {
            const ImVec4 c = to_imvec(side_rgb(theirs.side));
            const theme::FontScope bold(theme::fonts().bold);
            ImGui::TextColored(c, "They want");
            ImGui::SameLine();
            const std::string vp = std::to_string(theirs.total_vp) + " VP";
            ImGui::SameLine(std::max(ImGui::GetCursorPosX(),
                                     ImGui::GetContentRegionMax().x - pad - ImGui::CalcTextSize(vp.c_str()).x));
            ImGui::TextColored(theme::kBone, "%s", vp.c_str());
        }
        ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x - pad);
        for (const std::vector<CardVpView>* cards : {&theirs.primaries, &theirs.secondaries}) {
            for (const CardVpView& c : *cards) {
                if (!c.active) continue;
                std::string line = c.name;
                if (const std::optional<int> now = forecast_of(forecasts, c.card); now && *now > 0) {
                    line += "  (+" + std::to_string(*now) + " now)";
                }
                ImGui::TextUnformatted(line.c_str());
                card_tooltip(c, forecast_of(forecasts, c.card));
            }
        }
        if (theirs.secondary_hidden) ImGui::TextDisabled("Their secondaries: chosen, secret until both have chosen");
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0.0f, pad * 0.5f));
        ImGui::Unindent(pad);
        const ImVec2 bottom = ImGui::GetCursorScreenPos();
        const float right = top.x + ImGui::GetContentRegionAvail().x;
        // Dashed edges in their colour.
        const ImU32 col = ImGui::GetColorU32(to_imvec(side_rgb(theirs.side)));
        const float dash = pad;
        const auto dashed = [&](ImVec2 a, ImVec2 b) {
            const float len = std::hypot(b.x - a.x, b.y - a.y);
            for (float t = 0.0f; t < len; t += dash * 2.0f) {
                const float e = std::min(len, t + dash);
                dl->AddLine(ImVec2(a.x + (b.x - a.x) * t / len, a.y + (b.y - a.y) * t / len),
                            ImVec2(a.x + (b.x - a.x) * e / len, a.y + (b.y - a.y) * e / len), col, 1.0f);
            }
        };
        dashed(top, ImVec2(right, top.y));
        dashed(ImVec2(right, top.y), ImVec2(right, bottom.y));
        dashed(ImVec2(right, bottom.y), bottom);
        dashed(bottom, top);
        ImGui::Spacing();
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
