#include "dice_popup.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <string>
#include <utility>

#include "board_view.hpp"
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
        fill = rgba(70, 74, 84);
        edge = rgba(130, 135, 150);
    } else if (look == Look::Tumbling) {
        face = tumble_face;
    } else if (!die.neutral) {
        fill = die.pass ? rgba(60, 160, 85) : rgba(95, 95, 100);
        pip = die.pass ? rgba(255, 255, 255) : rgba(200, 200, 200);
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
    if (look == Look::FaceDown) {
        const char* text = "?";
        const ImVec2 ts = ImGui::CalcTextSize(text);
        dl->AddText(ImVec2(p.x + (size - ts.x) * 0.5f, p.y + (size - ts.y) * 0.5f), rgba(200, 200, 210), text);
        return;
    }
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
    if (green) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.55f, 0.30f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.25f, 0.65f, 0.36f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.48f, 0.26f, 1.0f));
    }
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4f);
    const bool pressed = ImGui::Button(label, ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.3f));
    ImGui::PopFont();
    if (green) ImGui::PopStyleColor(3);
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

bool enter_or_space() {
    return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
           ImGui::IsKeyPressed(ImGuiKey_Space, false);
}

// A card's window, centred in `area`, in the roller's colour: who rolls, `counter` and the rule, the title, what the
// roll is for and needs, the weapon's notes, then the dice in `look`, in rows of up to ten. The window is left open
// for the caller's buttons (ImGui::End is the caller's). `focus_pending`: take the focus once (M48, D-059: not while a
// button elsewhere is held down; taking it every frame cleared the active item of every other window).
void begin_card_window(Rectangle area, float ui_scale, const DiceCard& card, Look look, const std::string& counter,
                       double now, bool& focus_pending, StratagemPicks* picks = nullptr) {
    const Color side = side_color(card.roller);
    const ImVec4 side_colour(side.r / 255.0f, side.g / 255.0f, side.b / 255.0f, 1.0f);
    const float die = 40.0f * ui_scale;
    const float gap = 8.0f * ui_scale;
    const int count = static_cast<int>(card.dice.size());
    const int per_row = std::max(1, std::min(count, kDicePerRow));
    const float dice_w = static_cast<float>(per_row) * die + static_cast<float>(per_row - 1) * gap;
    const float width = std::max(dice_w, 380.0f * ui_scale) + ImGui::GetStyle().WindowPadding.x * 2.0f;

    ImGui::SetNextWindowPos(ImVec2(area.x + area.width * 0.5f, area.y + area.height * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, area.height));
    if (focus_pending && !ImGui::IsAnyItemActive()) {
        ImGui::SetNextWindowFocus();
        focus_pending = false;
    }
    ImGui::PushStyleColor(ImGuiCol_Border, side_colour);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.11f, 0.12f, 0.15f, 0.97f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 3.0f * ui_scale);
    ImGui::Begin("##dice", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

    // Who rolls, what for, and what it needs.
    ImGui::PushStyleColor(ImGuiCol_Button, side_colour);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, side_colour);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, side_colour);
    // D-158: a secondary card drawn is a draw, not a roll.
    ImGui::SmallButton(card.card_draw ? (card.roller == core::Side::A ? "Side A draws" : "Side B draws")
                                      : (card.roller == core::Side::A ? "Side A rolls" : "Side B rolls"));
    ImGui::PopStyleColor(3);
    ImGui::SameLine();
    ImGui::TextDisabled("%s  (%s)", counter.c_str(), card.rule.c_str());
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.5f);
    ImGui::TextUnformatted(card.title.c_str());
    ImGui::PopFont();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - ImGui::GetStyle().WindowPadding.x * 2.0f);
    if (!card.purpose.empty()) ImGui::TextUnformatted(card.purpose.c_str());
    if (!card.need.empty()) ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", card.need.c_str());
    draw_effect_lines(card.notes);  // D-037: what the weapon's abilities did
    ImGui::PopTextWrapPos();
    ImGui::Spacing();

    // The dice, centred, in rows of up to ten.
    const int rows = (count + kDicePerRow - 1) / kDicePerRow;
    const float rows_h = static_cast<float>(rows) * die + static_cast<float>(std::max(0, rows - 1)) * gap;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float inner = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const int tick = static_cast<int>(now * 18.0);
    for (int i = 0; i < count; ++i) {
        const int row = i / kDicePerRow;
        const int col = i % kDicePerRow;
        const int in_row = std::min(kDicePerRow, count - row * kDicePerRow);
        const float row_w = static_cast<float>(in_row) * die + static_cast<float>(in_row - 1) * gap;
        const ImVec2 p(origin.x + (inner - row_w) * 0.5f + static_cast<float>(col) * (die + gap),
                       origin.y + static_cast<float>(row) * (die + gap));
        draw_die_face(dl, p, die, card.dice[static_cast<std::size_t>(i)], look, (tick + i * 5) % 6 + 1);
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
            if (clicked) picks->pick(k);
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

// D-096 (M95): a window's line and buttons, under the card's result: Command Re-roll (once a die is picked; a charge
// roll needs none), then the decline, green, which Enter / Space press too. The answer, when one is pressed.
std::optional<core::GameAction> window_buttons(StratagemPicks& picks) {
    std::optional<core::GameAction> answer;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s %s", picks.headline().c_str(), picks.hint().c_str());
    ImGui::PopTextWrapPos();
    if (picks.offers(core::Stratagem::CommandReroll)) {
        ImGui::BeginDisabled(!picks.reroll_ready());
        if (big_button(picks.reroll_label().c_str(), false)) answer = picks.command_reroll();
        ImGui::EndDisabled();
    }
    // M149 (D-151): a stratagem with a 15.01.01 cost change (Command Re-roll's on the picked die).
    const std::vector<ReactionChoice> cheaper = picks.discounted();
    for (std::size_t i = 0; i < cheaper.size(); ++i) {
        ImGui::PushID(static_cast<int>(700 + i));
        if (big_button(cheaper[i].label.c_str(), false)) answer = cheaper[i].action;
        ImGui::PopID();
    }
    // M147 (D-149): the records' optional re-rolls and roll changes, one button per answer.
    for (std::size_t i = 0; i < picks.rule_choices().size(); ++i) {
        ImGui::PushID(static_cast<int>(500 + i));
        if (big_button(picks.rule_choices()[i].label.c_str(), false)) answer = picks.rule_choices()[i].action;
        ImGui::PopID();
    }
    if (big_button(picks.decline_label().c_str(), true) || enter_or_space()) answer = StratagemPicks::decline();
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
                      prompt_focus_);
    const bool roll = big_button(card.card_draw ? "Draw" : "Roll", true) || enter_or_space();  // D-158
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
    begin_card_window(area, ui_scale, card, Look::Shown, "Rolled", now, window_focus_, &picks);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(card.result.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    const std::optional<core::GameAction> answer = window_buttons(picks);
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
    begin_card_window(area, ui_scale, card, Look::FaceDown, "Not rolled yet", now, prompt_focus_);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s %s", picks.headline().c_str(), picks.hint().c_str());
    ImGui::PopTextWrapPos();
    WindowPromptChoice choice = WindowPromptChoice::None;
    if (picks.offers(core::Stratagem::InsaneBravery) && big_button(picks.insane_bravery_label().c_str(), false)) {
        choice = WindowPromptChoice::Stratagem;
    }
    if (big_button("Roll", true) || enter_or_space()) choice = WindowPromptChoice::Roll;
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
    begin_card_window(area, ui_scale, card, look, counter, now, focus_pending_, window);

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
        ImGui::TextUnformatted(card.result.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        const bool last = queue_.size() == 1;
        const char* label = last ? (needs_roll(card) ? "Done" : "OK") : "Continue";
        if (window != nullptr) {
            answer = window_buttons(*window);  // D-096: the window's answer closes the card
            advance = answer.has_value();
        } else if (continue_button) {
            if (big_button(label, true) || enter_or_space()) advance = true;
        } else {
            dim_button_row("Continuing...");
            if (enter_or_space()) auto_advance = true;
        }
    } else if (buttons) {
        ImGui::BeginDisabled(rolling_since_.has_value());
        if ((big_button("Roll", true) || enter_or_space()) && !rolling_since_) rolling_since_ = now;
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

}  // namespace wh40k::client
