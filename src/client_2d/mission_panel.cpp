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
    if (!app::theme::begin_item_tooltip()) return;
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
        if (app::theme::begin_item_tooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
            ImGui::TextUnformatted(hover.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    } else if (cut) {
        app::theme::item_tooltip("%s", text.c_str());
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
    if (app::theme::begin_item_tooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
        ImGui::TextUnformatted((hover.empty() ? text : hover).c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

// Right-aligned text on the line just drawn (the cursor is put back on it).
void right_text(const std::string& text, float right, ImVec4 colour, float line_y, float scale = 1.0f) {
    const theme::FontScope mono(theme::fonts().mono, scale);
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
    const bool later_only = std::all_of(c.rows.begin(), c.rows.end(),
                                        [](const MissionRowView& r) { return r.status == RowStatus::Later; });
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
        // Right of the name: its VP so far, and for a card with nothing to do now when it scores.
        std::string total = std::to_string(c.total);
        if (later_only && c.active && !c.rows.empty()) {
            const std::string& when = c.rows.front().when;
            total = (when.rfind("end of ", 0) == 0 ? when.substr(7) : when) + "  " + total;
        }
        float total_w = 0.0f;
        {
            const theme::FontScope mono(theme::fonts().mono, 0.85f);
            total_w = ImGui::CalcTextSize(total.c_str()).x;
        }
        {
            const theme::FontScope bold(theme::fonts().heading, 1.1f);
            one_line(c.active ? c.name : c.name + " (" + c.status + ")", right - total_w - em,
                     c.active ? theme::kText : theme::kTextDim, "##");
        }
        card_tooltip(c, now);
        right_text(total, right, c.total > 0 ? theme::kBone : theme::kTextDim, y, 0.85f);
        app::theme::item_tooltip("Scored so far by this card.");
    }
    // A card whose every way to score comes later (at the end of their turn, say), or that is over, is its name alone, its
    // moment on the right of it: nothing to do now (D-190 part 24: the column stays short enough for the armies).
    for (std::size_t i = 0; i < (later_only ? 0 : c.rows.size()); ++i) {
        const MissionRowView& r = c.rows[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::Dummy(ImVec2(0.0f, em * 0.1f));
        const float y = ImGui::GetCursorPosY();
        status_box(r.status);
        app::theme::item_tooltip("%s", status_words(r.status));
        ImGui::SameLine(0.0f, em * 0.5f);
        const float x = ImGui::GetCursorPosX();
        const std::string vp = r.vp > 0 ? (r.status == RowStatus::Scored ? "" : "+") + std::to_string(r.vp)
                               : r.status == RowStatus::Scored || r.offer.empty() ? std::string("0") : r.offer;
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
        two_lines(r.brief, right - vp_w - em * 0.6f, theme::kText, hover);
        const float after = ImGui::GetCursorPosY();
        right_text(vp, right, r.vp > 0 ? theme::kBone : theme::kText, y);
        ImGui::SetCursorPosY(std::max(after, ImGui::GetCursorPosY()));
        const std::string& sub = r.status == RowStatus::AtRisk ? r.reason : r.counting;  // one short reason at most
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
        app::theme::item_tooltip("Step 6: each player chooses Fixed or Tactical missions secretly; both choices are revealed "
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
    if (!app::theme::begin_item_tooltip()) return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
    theme::heading(view.mission.c_str(), 1.1f, theme::kBone);
    if (view.layout) ImGui::TextDisabled("%s", view.layout->c_str());
    const auto side_lines = [](const SideMissionView& s) {
        std::string line = s.title;
        if (s.disposition) line += " \u00b7 " + *s.disposition;
        if (s.role) line += " \u00b7 " + *s.role;
        ImGui::TextColored(to_imvec(look_rgb(s.side)), "%s", line.c_str());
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
    ImGui::Text("Scored: VP your cards gave this battle round. Open: VP your cards would give now, and the VP a "
                "way to score at risk can still give this turn.");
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

float draw_mission_panel(const MissionPanelView& view, const std::vector<CardForecast>& forecasts,
                         std::optional<core::Side> yours, bool they_want) {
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
        return 0.0f;
    }
    // Look A (D-190): yours first and whole, then what they want in a dashed box.
    const SideMissionView& mine = view.sides[core::side_index(*yours)];
    const SideMissionView& theirs = view.sides[1 - core::side_index(*yours)];
    int open = 0;
    // Every card's VP this round, achieved and discarded ones too (a Tactical card leaves its rows once achieved).
    const int scored = mine.scored_this_round;
    for (const std::vector<CardVpView>* cards : {&mine.primaries, &mine.secondaries}) {
        for (const CardVpView& c : *cards) {
            open += open_vp(c.rows);
        }
    }
    heading_line("01", "YOUR MISSION", "+" + std::to_string(scored) + " scored \u00b7 " + std::to_string(open) + " open");
    mission_tooltip(view, &mine);
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.2f));
    side_cards(mine, forecasts);
    if (!they_want) return 0.0f;
    const float before = ImGui::GetCursorPosY();
    // The dashed box of what they want: their cards on one line each, with what each would give now.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float em = ImGui::GetFontSize();
    const ImVec2 top = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float pad = em * 0.55f;
    const float right = ImGui::GetContentRegionMax().x - pad;
    ImGui::Indent(pad);
    ImGui::Dummy(ImVec2(0.0f, pad * 0.3f));
    const ImVec4 c = to_imvec(look_rgb(theirs.side));
    {
        const float y = ImGui::GetCursorPosY();
        const theme::FontScope bold(theme::fonts().bold);
        ImGui::TextColored(c, "They want");
        right_text(std::to_string(theirs.total_vp) + " so far", right, theme::kTextDim, y);
    }
    // Their cards after one another, as a sentence: those that would score now with their VP, then the others, dim; each
    // card's hover is whole.
    bool first = true;
    for (const bool scoring : {true, false}) {
        for (const std::vector<CardVpView>* cards : {&theirs.primaries, &theirs.secondaries}) {
            for (const CardVpView& card : *cards) {
                const int now = forecast_of(forecasts, card.card).value_or(0);
                if (!card.active || (now > 0) != scoring) continue;
                const theme::FontScope small(nullptr, 0.92f);
                const std::string vp = scoring ? " +" + std::to_string(now) : std::string();
                if (!first) {
                    ImGui::SameLine(0.0f, em * 0.8f);
                    if (ImGui::GetCursorPosX() + ImGui::CalcTextSize((card.name + vp).c_str()).x > right) ImGui::NewLine();
                }
                first = false;
                ImGui::PushID(static_cast<int>(card.card));
                ImGui::BeginGroup();
                ImGui::TextColored(scoring ? theme::kText : theme::kTextDim, "%s", card.name.c_str());
                if (scoring) {
                    ImGui::SameLine(0.0f, 0.0f);
                    ImGui::TextColored(theme::kBad, "%s", vp.c_str());
                }
                ImGui::EndGroup();
                card_tooltip(card, now);
                ImGui::PopID();
            }
        }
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
    return ImGui::GetCursorPosY() - before;
}

void draw_they_want_line(const MissionPanelView& view, const std::vector<CardForecast>& forecasts, core::Side yours) {
    const SideMissionView& theirs = view.sides[1 - core::side_index(yours)];
    const float em = ImGui::GetFontSize();
    const float right = ImGui::GetContentRegionMax().x;
    std::string now;
    std::string others;
    for (const std::vector<CardVpView>* cards : {&theirs.primaries, &theirs.secondaries}) {
        for (const CardVpView& card : *cards) {
            if (!card.active) continue;
            const int vp = forecast_of(forecasts, card.card).value_or(0);
            std::string& out = vp > 0 ? now : others;
            out += (out.empty() ? "" : ", ") + card.name + (vp > 0 ? " +" + std::to_string(vp) : "");
        }
    }
    ImGui::BeginGroup();
    const float y = ImGui::GetCursorPosY();
    const std::string total = std::to_string(theirs.total_vp) + " so far";
    {
        const theme::FontScope bold(theme::fonts().bold);
        ImGui::TextColored(to_imvec(look_rgb(theirs.side)), "They want");
    }
    ImGui::SameLine(0.0f, em * 0.6f);
    one_line(now.empty() ? others : now, right - ImGui::CalcTextSize(total.c_str()).x - em * 1.4f,
             now.empty() ? theme::kTextDim : theme::kText, "##");
    right_text(total, right, theme::kTextDim, y);
    ImGui::EndGroup();
    if (app::theme::begin_item_tooltip()) {
        ImGui::PushTextWrapPos(em * 26.0f);
        if (!now.empty()) ImGui::TextUnformatted(("Were this turn to end now: " + now).c_str());
        if (!others.empty()) ImGui::TextDisabled("%s", ("Their other cards: " + others).c_str());
        if (theirs.secondary_hidden) ImGui::TextDisabled("Their secondaries: chosen, secret until both have chosen");
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

}  // namespace wh40k::client
