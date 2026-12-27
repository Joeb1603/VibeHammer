#include "dice_popup.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

#include "board_view.hpp"
#include "theme.hpp"
#include "help_widgets.hpp"

namespace wh40k::client {

namespace {

constexpr double kTumbleSeconds = 0.45;
constexpr int kDicePerRow = 10;

ImU32 rgba(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }

// Pip positions on a 3x3 grid (column, row) for each face.
const std::array<std::vector<std::pair<int, int>>, 7> kPips{{
    {},
    {{1, 1}},
    {{0, 0}, {2, 2}},
    {{0, 0}, {1, 1}, {2, 2}},
    {{0, 0}, {2, 0}, {0, 2}, {2, 2}},
    {{0, 0}, {2, 0}, {1, 1}, {0, 2}, {2, 2}},
    {{0, 0}, {2, 0}, {0, 1}, {2, 1}, {0, 2}, {2, 2}},
}};

using Look = DieLook;

}  // namespace

void draw_die_face(ImDrawList* dl, ImVec2 p, float size, const DieFace& die, DieLook look, int tumble_face) {
    const float round = size * 0.18f;
    const ImVec2 q(p.x + size, p.y + size);
    ImU32 fill = rgba(235, 235, 235);
    ImU32 pip = rgba(30, 30, 30);
    ImU32 edge = rgba(20, 20, 20);
    const float edge_w = 1.5f;
    int face = die.value;
    if (look == Look::FaceDown) {
        // Look A (D-190): a die still to roll is an empty slot, as the mockups'.
        fill = rgba(28, 29, 32);
        edge = rgba(78, 82, 76);
    } else if (look == Look::Tumbling) {
        face = tumble_face;
    } else if (!die.neutral) {
        // The mockups' dice: a pass white, a critical that does something amber, a fail an outline with dim pips.
        fill = !die.pass ? rgba(24, 25, 28) : die.critical ? rgba(227, 166, 60) : rgba(236, 233, 226);
        pip = die.pass ? rgba(17, 18, 20) : rgba(120, 118, 112);
        edge = die.pass ? fill : rgba(78, 82, 76);
    }
    // M95: a critical hit or wound (an unmodified 6, DieFace::critical) has a gold border once its face shows.
    const bool gold = look == Look::Shown && die.critical;
    dl->AddRectFilled(p, q, fill, round);
    dl->AddRect(p, q, gold ? rgba(240, 195, 60) : edge, round, 0, gold ? std::max(2.5f, size * 0.08f) : edge_w);
    if (look == Look::Shown && die.rerolled) {
        // D-096: the die Command Re-roll replaced (15.02): a blue "R" in its top-right corner.
        const ImVec2 c(q.x, p.y);
        dl->AddCircleFilled(c, size * 0.18f, rgba(90, 160, 235));
        const char* mark = "R";
        const ImVec2 ts = ImGui::CalcTextSize(mark);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), rgba(20, 20, 30), mark);
    }
    if (look == Look::FaceDown) return;
    if (face <= 0 || face > 6) {
        const char* text = "A";  // an automatic hit: no roll was made
        const ImVec2 ts = ImGui::CalcTextSize(text);
        dl->AddText(ImVec2(p.x + (size - ts.x) * 0.5f, p.y + (size - ts.y) * 0.5f), pip, text);
        return;
    }
    const float r = size * 0.085f;
    for (const auto& [cx, cy] : kPips[static_cast<std::size_t>(face)]) {
        dl->AddCircleFilled(ImVec2(p.x + size * (0.25f + 0.25f * static_cast<float>(cx)),
                                   p.y + size * (0.25f + 0.25f * static_cast<float>(cy))),
                            r, pip);
    }
}

namespace {

bool big_button(const char* label, bool green) {
    // Look A (D-190): the card's main answer amber with dark text, as the panel's main button; every other answer a
    // raised button with a light edge, so none fades into the panel (Joe's playtest of 2026-12-26: "decline button
    // blends into background").
    namespace theme = app::theme;
    if (green) {
        ImGui::PushStyleColor(ImGuiCol_Button, theme::kAmber);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.949f, 0.737f, 0.373f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kAmberDark);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kBg);
        ImGui::PushStyleColor(ImGuiCol_Border, theme::kAmber);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, theme::kHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.245f, 0.27f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kLine);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kText);
        ImGui::PushStyleColor(ImGuiCol_Border, theme::kTextDim);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4f);
    // D-181 (item 10): a label too long for the button wraps onto more lines instead of being cut off.
    const float avail = ImGui::GetContentRegionAvail().x;
    const float room = avail - ImGui::GetStyle().FramePadding.x * 2.0f;
    std::string text;
    std::string line;
    std::string word;
    const std::string all = plain_text(label);  // D-181: no rule codes
    const auto flush_word = [&]() {
        if (word.empty()) return;
        const std::string tried = line.empty() ? word : line + " " + word;
        if (!line.empty() && ImGui::CalcTextSize(tried.c_str()).x > room) {
            text += (text.empty() ? "" : "\n") + line;
            line = word;
        } else {
            line = tried;
        }
        word.clear();
    };
    for (const char ch : all) {
        if (ch == ' ') {
            flush_word();
        } else {
            word += ch;
        }
    }
    flush_word();
    text += (text.empty() ? "" : "\n") + line;
    const float text_h = ImGui::CalcTextSize(text.c_str()).y + ImGui::GetStyle().FramePadding.y * 2.0f;
    const std::string id = text + "###" + std::string(label);
    const bool pressed = ImGui::Button(id.c_str(), ImVec2(avail, std::max(ImGui::GetFrameHeight() * 1.3f, text_h)));
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);
    return pressed;
}

// M49 (D-060): in place of big_button on a bot's card that rolls by itself: a dim line in a row of the same
// height, so the auto-resizing pop-up doesn't jump when the bots are paused or resumed mid-card.
void dim_button_row(const char* text) {
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4f);
    const float row_h = ImGui::GetFrameHeight() * 1.3f;
    ImGui::PopFont();
    const float avail = ImGui::GetContentRegionAvail().x;
    const float text_h = ImGui::CalcTextSize(text, nullptr, false, avail).y;
    const ImVec2 start = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(start.x, start.y + std::max(0.0f, (row_h - text_h) * 0.5f)));
    ImGui::PushTextWrapPos(start.x + avail);
    ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), "%s", text);
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPos(start);
    ImGui::Dummy(ImVec2(avail, std::max(row_h, text_h)));
}

// Look A (D-190): "Roll 8 dice   [Space]", as the mockups' button ("Draw" for a card drawn, D-158).
std::string roll_label(const DiceCard& card) {
    if (card.card_draw) return "Draw  (Space)";
    // A re-roll of some of the dice rolls those alone.
    const auto again = static_cast<std::size_t>(
        std::count_if(card.dice.begin(), card.dice.end(), [](const DieFace& d) { return d.rerolled; }));
    const std::size_t n = again > 0 ? again : card.dice.size();
    if (n == 0) return "Roll  (Space)";
    return "Roll " + std::to_string(n) + (n == 1 ? " die" : " dice") + "  (Space)";
}

// A popup over the game (a datasheet, a question) has the keyboard.
bool popup_over() { return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel); }

bool enter_or_space() {
    if (popup_over()) return false;
    return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
           ImGui::IsKeyPressed(ImGuiKey_Space, false);
}

// D-181 (item 12): one side of a matchup: its title, its characteristics (the ones that decide the roll in gold, boxed)
// and its keywords.
// D-181 section 10: the last item's summary as its tooltip, when there is one.
void hover_tip(const CardPlacement& placement, std::string_view name) {
    if (!placement.hover || !ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) return;
    const std::string text = placement.hover(name);
    if (text.empty()) return;
    app::theme::begin_tooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// D-181 section 10: "[HEAVY] [RAPID FIRE 1]" as tokens, each with its summary on hover.
void draw_keyword_tokens(const std::string& keywords, const CardPlacement& placement) {
    std::vector<HelpEntry> tokens;
    std::size_t i = 0;
    while (i < keywords.size()) {
        const std::size_t open = keywords.find('[', i);
        if (open == std::string::npos) break;
        const std::size_t close = keywords.find(']', open);
        if (close == std::string::npos) break;
        HelpEntry h;
        h.title = keywords.substr(open, close - open + 1);
        if (placement.hover) h.summary = placement.hover(h.title);
        h.in_this_game = true;
        i = close + 1;
        // Look A (D-190): a granted ability's source after it ("[LETHAL HITS] (Onslaught)") stays on its token.
        // Its parentheses balanced: a core source's name has its rule number in its own ("Plunging Fire (22.05)").
        if (keywords.compare(i, 2, " (") == 0) {
            std::size_t end = std::string::npos;
            int depth = 0;
            for (std::size_t k = i + 1; k < keywords.size(); ++k) {
                if (keywords[k] == '(') ++depth;
                if (keywords[k] == ')' && --depth == 0) {
                    end = k;
                    break;
                }
            }
            if (end != std::string::npos) {
                h.title += keywords.substr(i, end - i + 1);
                i = end + 1;
            }
        }
        tokens.push_back(std::move(h));
    }
    if (tokens.empty()) {
        ImGui::TextDisabled("%s", keywords.c_str());
        return;
    }
    draw_help_tokens(tokens, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
}

// Look A (D-190, Joe's playtest of 2026-12-26: "these are uneven"): side by side, the matchup draws each part in its own
// table row (titles, then stats, then keywords), so both sides' stats stand on one line whatever their titles' lengths.
enum StatParts : unsigned { kStatTitle = 1u, kStatValues = 2u, kStatKeywords = 4u, kStatAll = 7u };

void draw_stat_block(const StatBlock& b, const CardPlacement& placement, unsigned parts = kStatAll) {
    if ((parts & kStatTitle) != 0u) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.95f, 1.0f), "%s", b.title.c_str());
        ImGui::PopTextWrapPos();
    }
    if ((parts & kStatValues) == 0u) {
        if ((parts & kStatKeywords) != 0u && !b.keywords.empty()) draw_keyword_tokens(b.keywords, placement);
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 gold = IM_COL32(240, 195, 60, 255);
    for (std::size_t i = 0; i < b.stats.size(); ++i) {
        const StatCell& cell = b.stats[i];
        if (i > 0) ImGui::SameLine(0.0f, ImGui::GetFontSize() * 0.7f);
        // Each stat a column of its own: the label over the value, both centred, the value larger.
        const float big = ImGui::GetStyle().FontSizeBase * 1.2f;
        ImGui::PushFont(nullptr, big);
        const float value_w = ImGui::CalcTextSize(cell.value.c_str()).x;
        ImGui::PopFont();
        const float label_w = ImGui::CalcTextSize(cell.label.c_str()).x;
        const float w = std::max({value_w, label_w, ImGui::GetFontSize() * 1.6f});
        ImGui::BeginGroup();
        const float x0 = ImGui::GetCursorPosX();
        ImGui::SetCursorPosX(x0 + (w - label_w) * 0.5f);
        ImGui::TextDisabled("%s", cell.label.c_str());
        ImGui::SetCursorPosX(x0 + (w - value_w) * 0.5f);
        ImGui::PushFont(nullptr, big);
        if (cell.key) {
            ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.3f, 1.0f), "%s", cell.value.c_str());
        } else {
            ImGui::TextUnformatted(cell.value.c_str());
        }
        ImGui::PopFont();
        ImGui::SetCursorPosX(x0);
        ImGui::Dummy(ImVec2(w, 0.0f));
        ImGui::EndGroup();
        if (cell.key) {
            const ImVec2 lo = ImGui::GetItemRectMin();
            const ImVec2 hi = ImGui::GetItemRectMax();
            const float pad = ImGui::GetFontSize() * 0.2f;
            dl->AddRect(ImVec2(lo.x - pad, lo.y - pad * 0.5f), ImVec2(hi.x + pad, hi.y + pad * 0.5f), gold, pad, 0, 2.0f);
        }
    }
    if ((parts & kStatKeywords) != 0u && !b.keywords.empty()) draw_keyword_tokens(b.keywords, placement);
}

// The width a stat block's one line of stat columns takes, as draw_stat_block lays it out.
float stat_row_width(const StatBlock& b) {
    const float big = ImGui::GetStyle().FontSizeBase * 1.2f;
    float total = 0.0f;
    for (std::size_t i = 0; i < b.stats.size(); ++i) {
        const StatCell& cell = b.stats[i];
        if (i > 0) total += ImGui::GetFontSize() * 0.7f;
        ImGui::PushFont(nullptr, big);
        const float value_w = ImGui::CalcTextSize(cell.value.c_str()).x;
        ImGui::PopFont();
        total += std::max({value_w, ImGui::CalcTextSize(cell.label.c_str()).x, ImGui::GetFontSize() * 1.6f});
    }
    return total;
}

// D-181 (item 12): the attacker's weapon and the target's profile side by side, then the working. A box too narrow
// for both rows of stats side by side (the fallback width when no strip beside the board fits) stacks them instead,
// so no highlighted stat is clipped.
// Look A (D-190, Joe's playtest of 2026-12-26): the working as base | modifier | result, the values under their headings,
// and a save's invulnerable save on its own line under it, lit while it is the one used. The words are its hover.
void draw_working_table(const WorkingTable& t, const std::string& words) {
    namespace theme = app::theme;
    if (ImGui::BeginTable("##working", 3, ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersInnerV |
                                              ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        const char* heads[3] = {nullptr, "Modifier", "Needs"};
        const std::string base_head = t.base_label;
        for (int i = 0; i < 3; ++i) {
            ImGui::TableSetColumnIndex(i);
            theme::FontScope label_font(theme::fonts().text, 0.85f);
            ImGui::TextColored(theme::kTextDim, "%s", i == 0 ? base_head.c_str() : heads[i]);
        }
        ImGui::TableNextRow();
        const std::string* values[3] = {&t.base, &t.modifier, &t.result};
        for (int i = 0; i < 3; ++i) {
            ImGui::TableSetColumnIndex(i);
            theme::FontScope mono(theme::fonts().mono, 1.3f);
            const bool used = i == 2 && !t.invuln_used;
            ImGui::TextColored(used ? theme::kAmber : (i == 1 && *values[i] == "none" ? theme::kTextDim : theme::kText),
                               "%s", values[i]->c_str());
        }
        if (t.invuln) {
            ImGui::TableNextRow();
            if (t.invuln_used) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(theme::kAmberDark));
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(t.invuln_used ? theme::kText : theme::kTextDim, "Invulnerable");
            ImGui::TableSetColumnIndex(1);
            ImGui::TextColored(theme::kTextDim, "ignores AP");
            ImGui::TableSetColumnIndex(2);
            theme::FontScope mono(theme::fonts().mono, 1.3f);
            ImGui::TextColored(t.invuln_used ? theme::kAmber : theme::kTextDim, "%s", t.invuln->c_str());
        }
        ImGui::EndTable();
    }
    if (!words.empty()) app::theme::item_tooltip("%s", words.c_str());
}

void draw_matchup(const Matchup& m, const CardPlacement& placement) {
    const ImGuiStyle& style = ImGui::GetStyle();
    const float cell_pad = style.CellPadding.x * 2.0f + style.ItemSpacing.x;
    const float needed = 2.0f * (std::max(stat_row_width(m.attacker), stat_row_width(m.target)) + cell_pad);
    // A scroll bar that comes in (offers under the dice) doesn't stack the blocks: they would jump while being read.
    const float bar = ImGui::GetScrollMaxY() > 0.0f ? style.ScrollbarSize : 0.0f;
    if (ImGui::GetContentRegionAvail().x + bar < needed) {
        ImGui::TextDisabled("ATTACKER");
        draw_stat_block(m.attacker, placement);
        ImGui::Separator();
        ImGui::TextDisabled("TARGET");
        draw_stat_block(m.target, placement);
    } else if (ImGui::BeginTable("##matchup", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchSame |
                                               ImGuiTableFlags_PadOuterX)) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextDisabled("ATTACKER");
        draw_stat_block(m.attacker, placement, kStatTitle);
        ImGui::TableSetColumnIndex(1);
        ImGui::TextDisabled("TARGET");
        draw_stat_block(m.target, placement, kStatTitle);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_stat_block(m.attacker, placement, kStatValues);
        ImGui::TableSetColumnIndex(1);
        draw_stat_block(m.target, placement, kStatValues);
        if (!m.attacker.keywords.empty() || !m.target.keywords.empty()) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            draw_stat_block(m.attacker, placement, kStatKeywords);
            ImGui::TableSetColumnIndex(1);
            draw_stat_block(m.target, placement, kStatKeywords);
        }
        ImGui::EndTable();
    }
    if (m.table) {
        draw_working_table(*m.table, m.working);
    } else if (!m.working.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(app::theme::kTextDim, "%s", m.working.c_str());
        ImGui::PopTextWrapPos();
    }
    // Look A (D-190): a wound roll's table (05.02), the row for this S against this T lit. Joe's playtest of 2026-12-26:
    // the lit row is what each die needs, known before the roll, so it says so ("needed"), never a result.
    if (!m.wound_table.empty()) app::theme::section("What each die needs");
    if (!m.wound_table.empty() &&
        ImGui::BeginTable("##wound_table", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("##when", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##need", ImGuiTableColumnFlags_WidthFixed);
        for (const WoundTableRow& row : m.wound_table) {
            ImGui::TableNextRow();
            if (row.applies) {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(app::theme::kAmberDark));
            }
            const ImVec4 colour = row.applies ? app::theme::kText : app::theme::kTextDim;
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(colour, "%s", row.when.c_str());
            ImGui::TableSetColumnIndex(1);
            {
                app::theme::FontScope mono(app::theme::fonts().mono);
                ImGui::TextColored(colour, "%d+", row.need);
            }
            ImGui::TableSetColumnIndex(2);
            if (row.applies) ImGui::TextColored(app::theme::kAmber, "needed");
        }
        ImGui::EndTable();
    }
}

// D-181 (item 13): the re-rolled dice on their own: what each showed and what it shows now (face down until rolled).
void draw_rerolled(const DiceCard& card, Look look, float die, float gap, int tick) {
    if (card.rerolled_from.empty()) return;
    const bool after = !card.rerolled_to.empty();
    ImGui::TextDisabled("%s", after ? "Re-rolled dice (before \u2192 after):" : "The dice being re-rolled:");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float arrow = ImGui::CalcTextSize("\u2192").x + gap * 2.0f;
    const float pair = after ? die * 2.0f + arrow : die;
    const float inner = ImGui::GetContentRegionAvail().x;
    const int per_row = std::max(1, static_cast<int>((inner + gap * 2.0f) / (pair + gap * 2.0f)));
    const int count = static_cast<int>(card.rerolled_from.size());
    const int rows = (count + per_row - 1) / per_row;
    for (int i = 0; i < count; ++i) {
        const ImVec2 p(origin.x + static_cast<float>(i % per_row) * (pair + gap * 2.0f),
                       origin.y + static_cast<float>(i / per_row) * (die + gap));
        draw_die_face(dl, p, die, card.rerolled_from[static_cast<std::size_t>(i)], Look::Shown);
        if (!after) continue;
        dl->AddText(ImVec2(p.x + die + gap, p.y + (die - ImGui::GetFontSize()) * 0.5f), IM_COL32(200, 200, 210, 255), "\u2192");
        DieFace to = card.rerolled_to[static_cast<std::size_t>(std::min(i, static_cast<int>(card.rerolled_to.size()) - 1))];
        to.rerolled = false;
        draw_die_face(dl, ImVec2(p.x + die + arrow, p.y), die, to, look, (tick + i * 5) % 6 + 1);
    }
    ImGui::Dummy(ImVec2(inner, static_cast<float>(rows) * die + static_cast<float>(std::max(0, rows - 1)) * gap));
    if (after) ImGui::TextDisabled("All the dice now:");
}

// A card's window, in the action panel (Look A, D-190; else beside the board, D-181 item 4), in the roller's colour: who rolls,
// `counter`, the title, what the roll is for and needs, the rule's text, the matchup, the weapon's notes, then the dice
// in `look`, in rows of up to ten. Rule codes are left out of what it shows (D-181), and the card's rule is the
// counter's tooltip. The window is left open for the caller's buttons (ImGui::End is the caller's). `focus_pending`:
// take the focus once (M48, D-059: not while a button elsewhere is held down; taking it every frame cleared the active
// item of every other window).
void begin_card_window(Rectangle area, float ui_scale, const DiceCard& card, Look look, const std::string& counter,
                       double now, bool& focus_pending, CardPlacement& placement, StratagemPicks* picks = nullptr) {
    const Color side = side_color(card.roller);
    const ImVec4 side_colour(side.r / 255.0f, side.g / 255.0f, side.b / 255.0f, 1.0f);
    const float die = 40.0f * ui_scale;
    const float gap = 8.0f * ui_scale;
    const int count = static_cast<int>(card.dice.size());
    const int per_row = std::max(1, std::min(count, kDicePerRow));
    const float dice_w = static_cast<float>(per_row) * die + static_cast<float>(per_row - 1) * gap;
    const float pad = ImGui::GetStyle().WindowPadding.x * 2.0f;
    // D-181 (item 4): narrow enough for the strip beside the board: six dice a row at the least, more rows below.
    const float six_w = 6.0f * die + 5.0f * gap;
    const float min_w = std::max(std::min(dice_w, six_w), 260.0f * ui_scale) + pad;
    const float max_w = std::max(min_w, (card.matchup ? 600.0f : 460.0f) * ui_scale + pad);
    const bool in_panel = placement.panel.width > 0.0f;
    const bool board_known = placement.board.width > 0.0f;
    const RollBoxSpot spot =
        in_panel      ? RollBoxSpot{placement.panel.x, placement.panel.y, placement.panel.width, false}
        : board_known ? roll_box_spot(area.x, area.y, area.width, placement.board.x, placement.board.width, min_w, max_w,
                                      8.0f * ui_scale)
                      : RollBoxSpot{area.x + (area.width - min_w) * 0.5f, area.y + area.height * 0.25f, min_w, false};
    const float width = spot.width;
    const float max_h = in_panel ? placement.panel.height : area.height;
    ImGui::SetNextWindowPos(ImVec2(spot.x, spot.y), ImGuiCond_Always);
    // Look A (D-190): in the action panel the card takes its whole height, so the panel's own content stays hidden.
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, in_panel ? max_h : 0.0f), ImVec2(width, max_h));
    if (focus_pending && !ImGui::IsAnyItemActive()) {
        ImGui::SetNextWindowFocus();
        focus_pending = false;
    }
    // Look A (D-190): in the action panel the card is the panel's own (its edge the panel's line); beside the board it
    // keeps its roller's colour.
    ImGui::PushStyleColor(ImGuiCol_Border, in_panel ? app::theme::kLine : side_colour);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, (in_panel ? 2.0f : 3.0f) * ui_scale);
    ImGui::Begin("##dice", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

    // Who rolls, what for, and what it needs. Look A (D-190): the roll's name small and in capitals with who rolls in
    // their colour, then, on an attack's card, "Attacker -> Target" large in their sides' colours, as the mockups'.
    {
        namespace theme = app::theme;
        // In capitals once plain_text has named its units and dropped its codes (it reads them in their own case).
        std::string head = plain_text(card.title);
        for (char& ch : head) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        theme::FontScope label_font(theme::fonts().heading, 0.9f);
        ImGui::TextColored(theme::kTextDim, "%s", head.c_str());
        ImGui::SameLine();
        // D-158: a secondary card drawn is a draw, not a roll.
        ImGui::TextColored(side_colour, "%s",
                           card.card_draw ? (card.roller == core::Side::A ? "Side A draws" : "Side B draws")
                                          : (card.roller == core::Side::A ? "Side A rolls" : "Side B rolls"));
        ImGui::SameLine();
        ImGui::TextColored(theme::kTextDim, "%s", counter.c_str());
        if (!card.rule.empty()) app::theme::item_tooltip("Rule %s", card.rule.c_str());
    }
    if (card.matchup) {
        namespace theme = app::theme;
        const auto unit_part = [](const std::string& title) {
            const std::size_t colon = title.find(':');
            return colon == std::string::npos ? title : title.substr(0, colon);
        };
        // The save (and Feel No Pain) rolls are the target's player's: the attacker is the other side. The hit, wound
        // and damage rolls are the attacker's.
        const bool target_rolls = card.roll && (*card.roll == core::RollKind::Save || *card.roll == core::RollKind::FeelNoPain);
        const core::Side attacker_side = target_rolls ? (card.roller == core::Side::A ? core::Side::B : core::Side::A)
                                                      : card.roller;
        const core::Side target_side = attacker_side == core::Side::A ? core::Side::B : core::Side::A;
        const Color ac = side_color(attacker_side);
        const Color tc = side_color(target_side);
        theme::FontScope big(theme::fonts().heading, 1.6f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ImVec4(ac.r / 255.0f, ac.g / 255.0f, ac.b / 255.0f, 1.0f), "%s",
                           plain_text(unit_part(card.matchup->attacker.title)).c_str());
        ImGui::SameLine();
        ImGui::TextColored(theme::kTextDim, "\u2192");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(tc.r / 255.0f, tc.g / 255.0f, tc.b / 255.0f, 1.0f), "%s",
                           plain_text(card.matchup->target.title).c_str());
        ImGui::PopTextWrapPos();
    } else {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.5f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(plain_text(card.title).c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    }
    hover_tip(placement, card.title);  // D-181 section 10: a rule's re-roll is titled by its rule
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - pad);
    if (!card.purpose.empty()) ImGui::TextColored(app::theme::kTextDim, "%s", plain_text(card.purpose).c_str());
    if (!card.need.empty()) ImGui::TextColored(app::theme::kAmber, "%s", plain_text(card.need).c_str());
    ImGui::PopTextWrapPos();
    // D-181 (item 13): the rule behind a re-roll, in its own box: its text where a datasheet carries it, else (a
    // detachment rule, an enhancement) its stored summary (section 10).
    std::string rule_box = card.rule_text;
    if (rule_box.empty() && !card.rule_name.empty() && placement.hover) rule_box = placement.hover(card.rule_name);
    if (!rule_box.empty()) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.18f, 0.16f, 0.10f, 1.0f));
        if (ImGui::BeginChild("##rule_text", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_FrameStyle)) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(rule_box.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
    if (card.matchup) draw_matchup(*card.matchup, placement);  // D-181 (item 12)
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - pad);
    std::vector<EffectLine> notes = card.notes;
    for (EffectLine& line : notes) line.text = plain_text(line.text);
    for (const EffectLine& line : notes) {  // D-037: what the weapon's abilities did
        draw_effect_lines({line});
        hover_tip(placement, line.text);  // D-181 section 10
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const int tick = static_cast<int>(now * 18.0);
    draw_rerolled(card, look, die, gap, tick);  // D-181 (item 13)

    // The dice, centred, in rows of up to ten (fewer when the box is narrower).
    const float inner = ImGui::GetContentRegionAvail().x;
    const int dice_per_row = std::clamp(static_cast<int>((inner + gap) / (die + gap)), 1, kDicePerRow);
    const int rows = (count + dice_per_row - 1) / dice_per_row;
    const float rows_h = static_cast<float>(rows) * die + static_cast<float>(std::max(0, rows - 1)) * gap;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // D-185 (Joe, 2026-12-22): on a re-roll's card only the re-rolled dice tumble; the dice kept stay on their faces (a
    // whole roll re-rolled, a charge roll's, marks every die, so every die still tumbles).
    const bool some_rerolled = std::any_of(card.dice.begin(), card.dice.end(), [](const DieFace& d) { return d.rerolled; });
    for (int i = 0; i < count; ++i) {
        const int row = i / dice_per_row;
        const int col = i % dice_per_row;
        const int in_row = std::min(dice_per_row, count - row * dice_per_row);
        const float row_w = static_cast<float>(in_row) * die + static_cast<float>(in_row - 1) * gap;
        const ImVec2 p(origin.x + (inner - row_w) * 0.5f + static_cast<float>(col) * (die + gap),
                       origin.y + static_cast<float>(row) * (die + gap));
        const DieFace& face = card.dice[static_cast<std::size_t>(i)];
        draw_die_face(dl, p, die, face, some_rerolled && !face.rerolled ? Look::Shown : look, (tick + i * 5) % 6 + 1);
        // D-096 (M95): a window's dice, once shown, are picked with a click (Command Re-roll's die, 15.02).
        if (picks != nullptr && look == Look::Shown) {
            const std::size_t k = static_cast<std::size_t>(i);
            const ImVec2 cursor = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(i);
            const bool clicked = ImGui::InvisibleButton("##pick", ImVec2(die, die));
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            ImGui::SetCursorScreenPos(cursor);
            if (clicked) picks->click(k);
            const ImVec2 q(p.x + die, p.y + die);
            const float ring = 3.0f * ui_scale;
            if (picks->picked() == k) {
                // Picked: a blue ring around the die and a blue "R" in its corner, as the re-rolled die is marked on
                // the re-roll's card (gold is the critical dice's border).
                const ImU32 blue = IM_COL32(90, 160, 235, 255);
                dl->AddRect(ImVec2(p.x - ring * 1.5f, p.y - ring * 1.5f), ImVec2(q.x + ring * 1.5f, q.y + ring * 1.5f),
                            blue, die * 0.25f, 0, ring);
                const ImVec2 c(q.x, p.y);
                dl->AddCircleFilled(c, die * 0.18f, blue);
                const char* mark = "R";
                const ImVec2 ts = ImGui::CalcTextSize(mark);
                dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), IM_COL32(20, 20, 30, 255), mark);
            } else if (hovered && picks->pickable(k)) {
                dl->AddRect(p, q, IM_COL32(90, 160, 235, 160), die * 0.18f, 0, 1.5f);
            }
        }
    }
    ImGui::Dummy(ImVec2(inner, rows_h));
    ImGui::Spacing();
}

// D-181 (item 21): a test's outcome in big words, green or red, once its dice show.
void draw_verdict(const DiceCard& card) {
    if (!card.verdict) return;
    const std::string text = card.verdict_text.empty() ? (*card.verdict ? "Passed" : "Failed") : card.verdict_text;
    // D-282: a long verdict ("Winner: Chaos Space Marines") shrinks to the card's width instead of running past it.
    float size = ImGui::GetStyle().FontSizeBase * 2.4f;
    ImGui::PushFont(nullptr, size);
    const float full = ImGui::CalcTextSize(text.c_str()).x;
    ImGui::PopFont();
    const float avail = ImGui::GetContentRegionAvail().x;
    if (full > avail && full > 0.0f) size = std::max(ImGui::GetStyle().FontSizeBase * 1.2f, size * avail / full);
    ImGui::PushFont(nullptr, size);
    const float w = ImGui::CalcTextSize(text.c_str()).x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (ImGui::GetContentRegionAvail().x - w) * 0.5f));
    ImGui::TextColored(*card.verdict ? ImVec4(0.35f, 0.85f, 0.45f, 1.0f) : ImVec4(0.95f, 0.35f, 0.3f, 1.0f), "%s",
                       text.c_str());
    ImGui::PopFont();
}

// D-096 (M95): a window's offers, under the card's result. The review of 2026-12-26 (D-190 part 23), as the mockup's: a
// die is clicked, then each offer on it is one box (what gives it, its price, what it does), with the decline always
// first in the last row, so it can't run off the panel. Space answers the amber button: the offer on a die the player
// picked, else the decline (a CP is never spent by pressing Space through the dice); Esc always declines.
// The last frame the mouse rested on an offer (dice_offer_hovered): a frame, not a flag, so an answered window's offer
// isn't still hovered while the next dice card shows.
int g_offer_hovered_frame = -2;

// `esc`: Esc keeps the roll (false while the Menu or Settings answers it).
std::optional<core::GameAction> window_buttons(StratagemPicks& picks, bool esc) {
    namespace theme = app::theme;
    std::optional<core::GameAction> answer;
    const float em = ImGui::GetFontSize();
    const float height = std::round(ImGui::GetFrameHeight() * 1.45f);
    const bool keys = !ImGui::GetIO().WantTextInput && !popup_over();
    // 1 to 9 pick a die, as a click on it does.
    for (std::size_t k = 0; keys && k < 9; ++k) {
        if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_1 + static_cast<int>(k)), false)) picks.click(k);
    }
    const std::vector<RollOffer> offers = picks.roll_offers();
    ImGui::Spacing();
    if (picks.needs_pick()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(theme::kTextDim, "Click a die to see what can change it.");
        ImGui::PopTextWrapPos();
    }
    const bool space_uses = picks.space_uses();
    // The offers of one rule are one box with a button each.
    std::vector<bool> drawn(offers.size(), false);
    for (std::size_t i = 0; i < offers.size(); ++i) {
        if (drawn[i]) continue;
        const RollOffer& o = offers[i];
        ImGui::PushID(static_cast<int>(500 + i));
        ImGui::PushStyleColor(ImGuiCol_Border, space_uses && i == 0 ? theme::kAmber : theme::kLine);
        if (ImGui::BeginChild("##offer", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders)) {
            {
                const theme::FontScope bold(theme::fonts().bold, 1.05f);
                ImGui::TextWrapped("%s", o.name.c_str());
            }
            if (!o.price.empty()) {
                const bool cp = o.price.find("CP") != std::string::npos;
                ImGui::TextColored(theme::kAmber, "%s", o.price.c_str());
                if (cp) {
                    ImGui::SameLine();
                    ImGui::TextColored(theme::kTextDim, "you have %d", picks.info().command_points);
                }
            }
            const ImVec2 size(ImGui::GetContentRegionAvail().x, height);
            for (std::size_t k = i; k < offers.size(); ++k) {
                const RollOffer& same = offers[k];
                if (drawn[k] || same.name != o.name || same.price != o.price) continue;
                drawn[k] = true;
                ImGui::PushID(static_cast<int>(k));
                if (space_uses && k == 0 ? theme::main_button(same.what, "Space", size)
                                         : theme::quiet_button(same.what.c_str(), size)) {
                    answer = same.action;
                }
                ImGui::PopID();
            }
            if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) g_offer_hovered_frame = ImGui::GetFrameCount();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopID();
        ImGui::Dummy(ImVec2(0.0f, em * 0.15f));
    }
    // "Keep the roll" stays at the panel's foot, over the offers when they are taller than the panel (their place under
    // it is kept, so they scroll clear).
    const float pad = ImGui::GetStyle().WindowPadding.y;
    const float foot = height + pad;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float bottom = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - pad;
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(width, foot));
    // A card taller than the panel opens at its foot, where the dice and these answers are; and again once a die's
    // offers come in.
    static std::size_t offers_shown = 0;
    if (ImGui::IsWindowAppearing() || offers.size() > offers_shown) ImGui::SetScrollHereY(1.0f);
    offers_shown = offers.size();
    const ImVec2 after = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(at.x, std::max(bottom - foot, ImGui::GetWindowPos().y)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::kPanel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    bool keep = false;
    if (ImGui::BeginChild("##keep", ImVec2(width, foot), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
        // Its ground covers the panel to the edge, so nothing scrolled under it shows below the button.
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 from(at.x, bottom - foot);
        const ImVec2 to(at.x + width, bottom + pad - 2.0f);
        dl->PushClipRect(from, to, false);
        dl->AddRectFilled(from, to, ImGui::GetColorU32(theme::kPanel));
        dl->PopClipRect();
        ImGui::SetCursorPosY(pad);
        const ImVec2 size(width, height);
        keep = space_uses ? theme::quiet_button(picks.decline_label(), "Esc", size)
                          : theme::main_button(picks.decline_label(), "Space", size);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::SetCursorScreenPos(after);
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    const bool space = enter_or_space();
    if (keep || (keys && esc && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) || (space && !space_uses)) {
        answer = StratagemPicks::decline();
    } else if (space && space_uses) {
        answer = offers.front().action;
    }
    return answer;
}

}  // namespace

void DicePopup::push(std::vector<DiceCard> cards) {
    if (queue_.empty()) shown_ = 0;
    for (DiceCard& c : cards) queue_.push_back(std::move(c));
}

void DicePopup::clear() {
    prompt_shown_ = false;
    queue_.clear();
    shown_ = 0;
    revealed_ = false;
    rolling_since_.reset();
    card_since_.reset();
    revealed_at_.reset();
    focus_pending_ = false;
}

void DicePopup::start_rolling() {
    if (queue_.empty() || revealed_ || rolling_since_) return;
    rolling_since_ = ImGui::GetTime();  // D-095: the Roll was pressed on the pre-roll card; the faces tumble now
}

bool DicePopup::draw_prompt(Rectangle area, float ui_scale, const DiceCard& card) {
    const double now = ImGui::GetTime();
    if (!prompt_shown_) {
        prompt_shown_ = true;
        prompt_focus_ = true;
    }
    begin_card_window(area, ui_scale, card, Look::FaceDown, card.card_draw ? "Not drawn yet" : "Not rolled yet", now,
                      prompt_focus_, placement_);
    const bool roll = big_button(roll_label(card).c_str(), true) || enter_or_space();  // D-158
    ImGui::End();
    if (roll) prompt_shown_ = false;
    return roll;
}

std::optional<core::GameAction> DicePopup::draw_window(Rectangle area, float ui_scale, const DiceCard& card,
                                                       StratagemPicks& picks) {
    const double now = ImGui::GetTime();
    if (!window_shown_) {
        window_shown_ = true;
        window_focus_ = true;
    }
    begin_card_window(area, ui_scale, card, Look::Shown, "Rolled", now, window_focus_, placement_, &picks);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(plain_text(card.result).c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    draw_verdict(card);
    const std::optional<core::GameAction> answer = window_buttons(picks, window_esc_);
    ImGui::End();
    if (answer) window_shown_ = false;
    return answer;
}

WindowPromptChoice DicePopup::draw_window_prompt(Rectangle area, float ui_scale, const DiceCard& card,
                                                 const StratagemPicks& picks) {
    const double now = ImGui::GetTime();
    if (!prompt_shown_) {
        prompt_shown_ = true;
        prompt_focus_ = true;
    }
    begin_card_window(area, ui_scale, card, Look::FaceDown, "Not rolled yet", now, prompt_focus_, placement_);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", plain_text(picks.headline() + " " + picks.hint()).c_str());
    ImGui::PopTextWrapPos();
    WindowPromptChoice choice = WindowPromptChoice::None;
    if (picks.offers(core::Stratagem::InsaneBravery)) {
        if (big_button(picks.insane_bravery_label().c_str(), false)) choice = WindowPromptChoice::Stratagem;
        if (ImGui::IsItemHovered()) g_offer_hovered_frame = ImGui::GetFrameCount();  // its card, as a roll's offers
    }
    if (big_button(roll_label(card).c_str(), true) || enter_or_space()) choice = WindowPromptChoice::Roll;
    ImGui::End();
    if (choice != WindowPromptChoice::None) prompt_shown_ = false;
    return choice;
}

void DicePopup::advance() {
    if (queue_.empty()) return;
    if (!revealed_) {
        revealed_ = true;
        rolling_since_.reset();
        return;
    }
    next();
}

void DicePopup::next() {
    queue_.pop_front();
    ++shown_;
    revealed_ = false;
    rolling_since_.reset();
    card_since_.reset();
    revealed_at_.reset();
    if (queue_.empty()) shown_ = 0;
}

std::optional<core::GameAction> DicePopup::draw(Rectangle area, float ui_scale, std::optional<DicePace> pace,
                                                StratagemPicks* picks) {
    if (queue_.empty()) return std::nullopt;
    const DiceCard& card = queue_.front();
    const double now = ImGui::GetTime();
    if (!card_since_) {
        card_since_ = now;
        focus_pending_ = true;
    }
    if (rolling_since_ && now - *rolling_since_ >= kTumbleSeconds) {
        rolling_since_.reset();
        revealed_ = true;
    }
    if (!needs_roll(card)) revealed_ = true;  // D-053: nothing to roll, so no Roll click
    bool auto_advance = false;
    if (pace) {
        // D-054: the bot rolls after a short pause (at once at Instant speed, with no tumble) and continues
        // after a dwell. A click skips the wait too, but only on the pop-up or the bare board (below, M48).
        if (!revealed_ && !rolling_since_) {
            if (pace->roll_pause_s <= 0.0) {
                revealed_ = true;
            } else if (now - *card_since_ >= pace->roll_pause_s) {
                rolling_since_ = now;
            }
        } else if (revealed_) {
            if (!revealed_at_) revealed_at_ = now;
            if (!pace->wait_for_continue && now - *revealed_at_ >= pace->dwell_s) auto_advance = true;
        }
    }
    // M48 (D-059): a left click on the bare board: io.WantCaptureMouse is false when no ImGui window is under
    // the mouse (the sidebar, the action bar, a datasheet) and no combo or other popup is open.
    const bool clicked = pace.has_value() && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    DiceClickTarget click_target = ImGui::GetIO().WantCaptureMouse ? DiceClickTarget::OtherWindow
                                                                    : DiceClickTarget::BareBoard;

    const int total = shown_ + static_cast<int>(queue_.size());
    const std::string counter = "Roll " + std::to_string(shown_ + 1) + " of " + std::to_string(total);
    const Look look = revealed_ ? Look::Shown : (rolling_since_ ? Look::Tumbling : Look::FaceDown);
    // D-096: the window's dice are picked only on a human's card (no pace) whose faces show.
    StratagemPicks* window = pace.has_value() || !revealed_ ? nullptr : picks;
    begin_card_window(area, ui_scale, card, look, counter, now, focus_pending_, placement_, window);

    bool advance = false;
    std::optional<core::GameAction> answer;
    // M49 (D-060): the buttons show exactly when the card isn't paced (dice_buttons_shown: a human's card, or a
    // bot's while the bots are paused or the setting is off). A paced card has a dim line instead; Enter / Space
    // and a click on the pop-up or the bare board still skip its wait.
    const bool buttons = !pace.has_value();
    // D-158: a bot's card that waits for Continue shows it once its dice show (it still rolls by itself).
    const bool continue_button = buttons || (revealed_ && pace->wait_for_continue);
    if (revealed_) {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
        ImGui::PushTextWrapPos(0.0f);  // M61: a re-roll card's result can be long (the window edge wraps it)
        ImGui::TextUnformatted(plain_text(card.result).c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        draw_verdict(card);  // D-181 (item 21)
        const bool last = queue_.size() == 1;
        const char* label = last ? (needs_roll(card) ? "Done" : "OK") : "Continue";
        if (window != nullptr) {
            answer = window_buttons(*window, window_esc_);  // D-096: the window's answer closes the card
            advance = answer.has_value();
        } else if (continue_button) {
            if (big_button(label, true) || enter_or_space()) advance = true;
        } else {
            dim_button_row("Continuing...");
            if (enter_or_space()) auto_advance = true;
        }
    } else if (buttons) {
        ImGui::BeginDisabled(rolling_since_.has_value());
        if ((big_button(roll_label(card).c_str(), true) || enter_or_space()) && !rolling_since_) rolling_since_ = now;
        ImGui::EndDisabled();
    } else {
        dim_button_row("The bot rolls its own dice. Pause the bots to roll them yourself.");
        if (enter_or_space() && !rolling_since_) rolling_since_ = now;
    }
    // M48: a click on the pop-up itself skips; on its button, the button acts on its release instead. M49: with
    // no button (a paced card), a click anywhere on the pop-up, its dim line included, skips.
    if (ImGui::IsWindowHovered()) {
        click_target = continue_button && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)
                           ? DiceClickTarget::PopUpButton
                           : DiceClickTarget::PopUp;
    }
    ImGui::End();
    if (click_skips_bot_dice_wait(clicked, click_target) && !advance) {
        if (!revealed_ && !rolling_since_) {
            rolling_since_ = now;
        } else if (revealed_ && !continue_button) {
            auto_advance = true;  // D-158: a card waiting for Continue goes on only by its button (or Enter / Space)
        }
    }
    if (advance || auto_advance) next();
    return answer;
}

bool dice_offer_hovered() {
    // The cards are drawn before the dice card, so this frame reads the last one's.
    return ImGui::GetFrameCount() - g_offer_hovered_frame <= 1;
}

}  // namespace wh40k::client
