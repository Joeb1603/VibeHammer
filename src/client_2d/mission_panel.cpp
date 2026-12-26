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

// The text cut to fit `width` with "..." at its end; the whole text is the caller's hover.
std::string fit(const std::string& text, float width, bool* cut) {
    *cut = false;
    if (ImGui::CalcTextSize(text.c_str()).x <= width) return text;
    *cut = true;
    const float dots = ImGui::CalcTextSize("...").x;
    std::size_t n = text.size();
    while (n > 0 && ImGui::CalcTextSize(text.c_str(), text.c_str() + n).x + dots > width) {
        --n;
        while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;  // never split a UTF-8 character
    }
    while (n > 0 && text[n - 1] == ' ') --n;
    return text.substr(0, n) + "...";
}

// One line of text, cut to the width left before `right` (from the line's start); its whole text on hover when cut,
// or `hover` instead; "##" leaves the hover to the caller.
void one_line(const std::string& text, float right, ImVec4 colour, const std::string& hover = {}) {
    bool cut = false;
    const float width = std::max(10.0f, right - ImGui::GetCursorPosX());
    const std::string shown = fit(text, width, &cut);
    ImGui::TextColored(colour, "%s", shown.c_str());
    if (hover == "##") return;
    if (!hover.empty()) {
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
            ImGui::TextUnformatted(hover.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    } else if (cut) {
        ImGui::SetItemTooltip("%s", text.c_str());
    }
}

// Up to two lines of text, wrapped at a space and the second cut with "..." (Look A, D-190 layout pass 2: the mockups'
// rows read whole, not cut on one line); the hover as one_line's.
void two_lines(const std::string& text, float right, ImVec4 colour, const std::string& hover) {
    const float x = ImGui::GetCursorPosX();
    const float width = std::max(10.0f, right - x);
    if (ImGui::CalcTextSize(text.c_str()).x <= width) {
        one_line(text, right, colour, hover);
        return;
    }
    std::size_t split = 0;
    for (std::size_t i = text.find(' '); i != std::string::npos; i = text.find(' ', i + 1)) {
        if (ImGui::CalcTextSize(text.c_str(), text.c_str() + i).x > width) break;
        split = i;
    }
    if (split == 0) {
        one_line(text, right, colour, hover);
        return;
    }
    ImGui::BeginGroup();
    ImGui::TextColored(colour, "%s", text.substr(0, split).c_str());
    ImGui::SetCursorPosX(x);
    one_line(text.substr(split + 1), right, colour, "##");
    ImGui::EndGroup();
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
        ImGui::TextUnformatted((hover.empty() ? text : hover).c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

// Right-aligned text on the line just drawn (the cursor is put back on it).
void right_text(const std::string& text, float right, ImVec4 colour, float line_y) {
    const theme::FontScope mono(theme::fonts().mono);
    ImGui::SetCursorPos(ImVec2(right - ImGui::CalcTextSize(text.c_str()).x, line_y));
    ImGui::TextColored(colour, "%s", text.c_str());
}

const char* card_tag(const CardVpView& c) { return c.primary ? "PRIMARY" : c.fixed ? "FIXED" : "TACTICAL"; }

// Look A (D-190, the layout pass): a card as the mockups draw it: a raised block with its kind small and its name bold,
// its total on the right; then one line per way to score (the status box, the row's words, its VP) and under it one dim
// line (its moment and what it counts; amber at risk). The rule's whole wording is the line's hover.
void card_block(const CardVpView& c, std::optional<int> now) {
    const float em = ImGui::GetFontSize();
    const float pad = em * 0.55f;
    const float right = ImGui::GetContentRegionMax().x - pad;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);
    const ImVec2 top = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(0.0f, pad * 0.35f));
    ImGui::Indent(pad);
    {
        const float y = ImGui::GetCursorPosY();
        {
            const theme::FontScope mono(theme::fonts().mono, 0.75f);
            ImGui::SetCursorPosY(y + em * 0.2f);
            ImGui::TextColored(theme::kTextDim, "%s", card_tag(c));
        }
        ImGui::SameLine(0.0f, em * 0.5f);
        ImGui::SetCursorPosY(y);
        const std::string total = std::to_string(c.total);
        float total_w = 0.0f;
        {
            const theme::FontScope mono(theme::fonts().mono);
            total_w = ImGui::CalcTextSize(total.c_str()).x;
        }
        {
            const theme::FontScope bold(theme::fonts().heading, 1.1f);
            one_line(c.active ? c.name : c.name + " (" + c.status + ")", right - total_w - em,
                     c.active ? theme::kText : theme::kTextDim, "##");
        }
        card_tooltip(c, now);
        right_text(total, right, c.total > 0 ? theme::kBone : theme::kTextDim, y);
        ImGui::SetItemTooltip("Scored so far by this card.");
    }
    // A card whose every way to score comes later (at the end of their turn, say) keeps one dim line: nothing to do now.
    const bool later_only = !c.rows.empty() && std::all_of(c.rows.begin(), c.rows.end(), [](const MissionRowView& r) {
        return r.status == RowStatus::Later;
    });
    if (later_only) {
        std::string hover;
        for (const MissionRowView& r : c.rows) hover += (hover.empty() ? "" : "\n") + r.text;
        const theme::FontScope small(nullptr, 0.88f);
        one_line("Later: " + c.rows.front().when, right, theme::kTextDim, hover);
    }
    for (std::size_t i = 0; i < (later_only ? 0 : c.rows.size()); ++i) {
        const MissionRowView& r = c.rows[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::Dummy(ImVec2(0.0f, em * 0.1f));
        const float y = ImGui::GetCursorPosY();
        status_box(r.status);
        ImGui::SetItemTooltip("%s", status_words(r.status));
        ImGui::SameLine(0.0f, em * 0.5f);
        const float x = ImGui::GetCursorPosX();
        const std::string vp = r.vp > 0 ? (r.status == RowStatus::Scored ? "" : "+") + std::to_string(r.vp) : "-";
        float vp_w = 0.0f;
        {
            const theme::FontScope mono(theme::fonts().mono);
            vp_w = ImGui::CalcTextSize(vp.c_str()).x;
        }
        // The row's whole wording, its moment and its status on hover; under it one dim line only when it counts
        // something (the objectives or units it is about), so the column stays short.
        std::string hover = r.text;
        if (!r.when.empty()) hover += "\nScores at the " + r.when + ".";
        hover += std::string("\n") + status_words(r.status);
        two_lines(r.brief, right - vp_w - em * 0.6f, r.status == RowStatus::AtRisk ? theme::kAmber : theme::kText, hover);
        const float after = ImGui::GetCursorPosY();
        right_text(vp, right, r.vp > 0 ? theme::kBone : theme::kTextDim, y);
        ImGui::SetCursorPosY(std::max(after, ImGui::GetCursorPosY()));
        const std::string sub = r.counting;
        if (!sub.empty()) {
            ImGui::SetCursorPosX(x);
            const theme::FontScope small(nullptr, 0.88f);
            one_line(sub, right, r.status == RowStatus::AtRisk ? theme::kAmber : theme::kTextDim);
        }
        ImGui::PopID();
    }
    ImGui::Unindent(pad);
    ImGui::Dummy(ImVec2(0.0f, pad * 0.35f));
    const ImVec2 bottom(top.x + width, ImGui::GetCursorScreenPos().y);
    dl->ChannelsSetCurrent(0);
    // A clipped top-right corner, the mockups' card shape.
    const float clip = em * 0.6f;
    const ImVec2 pts[5] = {top, ImVec2(bottom.x - clip, top.y), ImVec2(bottom.x, top.y + clip), bottom,
                           ImVec2(top.x, bottom.y)};
    dl->AddConvexPolyFilled(pts, 5, ImGui::GetColorU32(theme::kRaised));
    dl->ChannelsMerge();
    ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
}

// The cards of one side, primaries then secondaries, with the secondaries' mode as a small line between.
void side_cards(const SideMissionView& s, const std::vector<CardForecast>& forecasts) {
    for (const CardVpView& c : s.primaries) {
        ImGui::PushID(static_cast<int>(c.card));
        card_block(c, c.active ? forecast_of(forecasts, c.card) : std::nullopt);
        ImGui::PopID();
    }
    if (s.secondary_mode.empty()) return;
    std::string mode = "SECONDARIES \u00b7 " + theme::upper(s.secondary_mode);
    if (s.secondary_mode == "Tactical") {
        mode += " \u00b7 " + std::to_string(s.deck_left) + " LEFT" + (s.swap_used ? " \u00b7 SWAP USED" : "");
    }
    {
        const theme::FontScope mono(theme::fonts().mono, 0.75f);
        ImGui::TextColored(theme::kTextDim, "%s", mode.c_str());
    }
    if (s.secondary_hidden) {
        ImGui::SetItemTooltip("Step 6: each player chooses Fixed or Tactical missions secretly; both choices are revealed "
                              "together once both have chosen.");
    }
    for (const CardVpView& c : s.secondaries) {
        ImGui::PushID(static_cast<int>(c.card));
        card_block(c, c.active ? forecast_of(forecasts, c.card) : std::nullopt);
        ImGui::PopID();
    }
}

// The mission's own lines, the side's disposition, role and VP, and the caps: the section heading's hover.
void mission_tooltip(const MissionPanelView& view, const SideMissionView* side) {
    if (!ImGui::BeginItemTooltip()) return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
    theme::heading(view.mission.c_str(), 1.1f, theme::kBone);
    if (view.layout) ImGui::TextDisabled("%s", view.layout->c_str());
    const auto side_lines = [](const SideMissionView& s) {
        std::string line = s.title;
        if (s.disposition) line += " \u00b7 " + *s.disposition;
        if (s.role) line += " \u00b7 " + *s.role;
        ImGui::TextColored(to_imvec(side_rgb(s.side)), "%s", line.c_str());
        ImGui::Text("%d VP: primary %d, secondary %d%s", s.total_vp, s.primary_vp, s.secondary_vp,
                    s.other_vp != 0 ? (", other " + std::to_string(s.other_vp)).c_str() : "");
    };
    if (side != nullptr) {
        side_lines(*side);
    } else {
        for (const SideMissionView& s : view.sides) side_lines(s);
    }
    if (!view.caps.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("VP limits");
        for (const std::string& c : view.caps) ImGui::TextUnformatted(c.c_str());
    }
    ImGui::Text("Scored: VP your cards gave this battle round. Open: VP your cards would give now.");
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// The section heading: "01  YOUR MISSION" on the left, a tally on the right; one group, so the caller's hover
// (mission_tooltip) covers the whole line, not only its last item.
void heading_line(const char* number, const std::string& title, const std::string& tally) {
    ImGui::BeginGroup();
    const float y = ImGui::GetCursorPosY();
    {
        const theme::FontScope mono(theme::fonts().mono, 0.85f);
        ImGui::TextColored(theme::kTextDim, "%s", number);
    }
    ImGui::SameLine(0.0f, ImGui::GetFontSize() * 0.7f);
    {
        const theme::FontScope font(theme::fonts().heading, 0.95f);
        ImGui::SetCursorPosY(y);
        ImGui::TextColored(theme::kText, "%s", title.c_str());
    }
    if (!tally.empty()) {
        const theme::FontScope mono(theme::fonts().mono, 0.85f);
        ImGui::SameLine();
        ImGui::SetCursorPos(ImVec2(std::max(ImGui::GetCursorPosX(),
                                            ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(tally.c_str()).x),
                                   y));
        ImGui::TextColored(theme::kTextDim, "%s", tally.c_str());
    }
    ImGui::EndGroup();
}

}  // namespace

void draw_mission_panel(const MissionPanelView& view, const std::vector<CardForecast>& forecasts,
                        std::optional<core::Side> yours) {
    if (!yours) {
        // Hotseat or bot against bot: both sides the same way, each under its own heading.
        for (const SideMissionView& s : view.sides) {
            ImGui::PushID(static_cast<int>(s.side));
            heading_line(s.side == core::Side::A ? "01" : "02", theme::upper(s.title),
                         std::to_string(s.total_vp) + " VP");
            mission_tooltip(view, &s);
            ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.2f));
            side_cards(s, forecasts);
            ImGui::PopID();
        }
        return;
    }
    // Look A (D-190): yours first and whole, then what they want in a dashed box.
    const SideMissionView& mine = view.sides[core::side_index(*yours)];
    const SideMissionView& theirs = view.sides[1 - core::side_index(*yours)];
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
    heading_line("01", "YOUR MISSION", "+" + std::to_string(scored) + " scored \u00b7 " + std::to_string(open) + " open");
    mission_tooltip(view, &mine);
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.2f));
    side_cards(mine, forecasts);
    // The dashed box of what they want: their cards on one line each, with what each would give now.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float em = ImGui::GetFontSize();
    const ImVec2 top = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float pad = em * 0.55f;
    const float right = ImGui::GetContentRegionMax().x - pad;
    ImGui::Indent(pad);
    ImGui::Dummy(ImVec2(0.0f, pad * 0.3f));
    const ImVec4 c = to_imvec(side_rgb(theirs.side));
    {
        const float y = ImGui::GetCursorPosY();
        const theme::FontScope bold(theme::fonts().bold);
        ImGui::TextColored(c, "They want");
        right_text(std::to_string(theirs.total_vp) + " VP", right, theme::kBone, y);
    }
    // The cards that would score for them now, one line each; the rest on one line, named on hover.
    std::string quiet;
    int quiet_count = 0;
    for (const std::vector<CardVpView>* cards : {&theirs.primaries, &theirs.secondaries}) {
        for (const CardVpView& card : *cards) {
            if (!card.active) continue;
            const std::optional<int> now = forecast_of(forecasts, card.card);
            if (!now || *now <= 0) {
                quiet += (quiet.empty() ? "" : ", ") + card.name;
                ++quiet_count;
                continue;
            }
            const float y = ImGui::GetCursorPosY();
            const std::string vp = "+" + std::to_string(*now) + " now";
            ImGui::PushID(static_cast<int>(card.card));
            one_line(card.name, right - em * 4.5f, theme::kText, "##");
            card_tooltip(card, now);
            right_text(vp, right, theme::kBad, y);
            ImGui::PopID();
        }
    }
    if (quiet_count > 0) {
        const theme::FontScope small(nullptr, 0.88f);
        one_line(std::to_string(quiet_count) + (quiet_count == 1 ? " card" : " cards") + " scoring nothing now: " + quiet,
                 right, theme::kTextDim, quiet);
    }
    if (theirs.secondary_hidden) {
        const theme::FontScope small(nullptr, 0.88f);
        one_line("Their secondaries: chosen, secret until both have chosen", right, theme::kTextDim);
    }
    ImGui::Dummy(ImVec2(0.0f, pad * 0.3f));
    ImGui::Unindent(pad);
    const ImVec2 bottom(top.x + width, ImGui::GetCursorScreenPos().y);
    const ImU32 col = ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, 0.8f));
    const float dash = em * 0.35f;
    const auto dashed = [&](ImVec2 a, ImVec2 b) {
        const float len = std::hypot(b.x - a.x, b.y - a.y);
        for (float t = 0.0f; t < len; t += dash * 2.0f) {
            const float e = std::min(len, t + dash);
            dl->AddLine(ImVec2(a.x + (b.x - a.x) * t / len, a.y + (b.y - a.y) * t / len),
                        ImVec2(a.x + (b.x - a.x) * e / len, a.y + (b.y - a.y) * e / len), col, 1.0f);
        }
    };
    dashed(top, ImVec2(bottom.x, top.y));
    dashed(ImVec2(bottom.x, top.y), bottom);
    dashed(bottom, ImVec2(top.x, bottom.y));
    dashed(ImVec2(top.x, bottom.y), top);
    ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
}

}  // namespace wh40k::client
