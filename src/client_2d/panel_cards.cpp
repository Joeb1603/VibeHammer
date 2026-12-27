#include "panel_cards.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "dice_popup.hpp"
#include "theme.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace theme = app::theme;

namespace {

ImVec4 side_colour(core::Side side) { return side == core::Side::B ? theme::kSideB : theme::kSideA; }

ImVec4 unit_colour(const core::GameState& gs, core::UnitId id) {
    const core::Unit* u = gs.find_unit(id);
    return side_colour(u != nullptr ? u->side : core::Side::A);
}

float right_edge() { return ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x; }

void dim_text(const std::string& text) {
    if (text.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

void gap(float em = 0.5f) { ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * em)); }

void rule() {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(p, ImVec2(right_edge(), p.y), ImGui::GetColorU32(theme::kLine));
}

// A row to pick from: a full-width box, its label wrapped, amber when picked. True when clicked.
bool pick_row(const std::string& label, bool picked) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float pad = ImGui::GetStyle().FramePadding.x * 1.5f;
    const float wrap = std::max(1.0f, w - pad * 2.0f);
    const ImVec2 t = ImGui::CalcTextSize(label.c_str(), nullptr, false, wrap);
    const float h = std::max(ImGui::GetFrameHeight() * 1.15f, t.y + ImGui::GetStyle().FramePadding.y * 2.0f);
    const bool clicked = ImGui::Selectable("##pick", picked, ImGuiSelectableFlags_None, ImVec2(w, h));
    const bool over = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRect(at, ImVec2(at.x + w, at.y + h),
                ImGui::GetColorU32(picked ? theme::kAmber : over ? theme::kTextDim : theme::kLine));
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(at.x + pad, at.y + (h - t.y) * 0.5f),
                ImGui::GetColorU32(theme::kText), label.c_str(), nullptr, wrap);
    return clicked;
}

}  // namespace

void price_chip(const std::string& price, ImVec2 p, float height) {
    const theme::FontScope mono(theme::fonts().mono, 0.9f);
    const ImVec2 t = ImGui::CalcTextSize(price.c_str());
    const float pad = ImGui::GetFontSize() * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = t.y + pad * 0.8f;
    const ImVec2 a(p.x, p.y + (height - h) * 0.5f);
    dl->AddRect(a, ImVec2(a.x + t.x + pad * 2.0f, a.y + h), ImGui::GetColorU32(theme::kAmber));
    dl->AddText(ImVec2(a.x + pad, a.y + (h - t.y) * 0.5f), ImGui::GetColorU32(theme::kAmber), price.c_str());
}
float price_width(const std::string& price) {
    if (price.empty()) return 0.0f;
    const theme::FontScope mono(theme::fonts().mono, 0.9f);
    return ImGui::CalcTextSize(price.c_str()).x + ImGui::GetFontSize();
}

void draw_panel_row(const PanelRow& row) {
    const float em = ImGui::GetFontSize();
    rule();
    gap(0.25f);
    const float left = ImGui::GetCursorScreenPos().x;
    const float right = right_edge();
    // The value's width first: the label wraps in what it leaves.
    const auto width = [](const std::string& s, float scale) {
        const theme::FontScope mono(theme::fonts().mono, scale);
        return ImGui::CalcTextSize(s.c_str()).x;
    };
    const std::string arrow = " \u2192 ";
    const float value_w = width(row.value + (row.after.empty() ? std::string() : arrow + row.after), 0.95f);
    // A value too long to stand beside its label goes under it.
    const bool under = value_w > (right - left) * 0.55f;
    const float y = ImGui::GetCursorScreenPos().y;
    ImGui::PushTextWrapPos(under ? 0.0f : ImGui::GetCursorPosX() + (right - left) - value_w - em);
    ImGui::TextUnformatted(row.label.c_str());
    ImGui::PopTextWrapPos();
    if (under) {
        dim_text(row.value);
    } else {
        const ImVec2 after = ImGui::GetCursorScreenPos();
        const theme::FontScope mono(theme::fonts().mono, 0.95f);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const std::string first = row.value + (row.after.empty() ? std::string() : arrow);
        const float x = right - value_w;
        dl->AddText(ImVec2(x, y), ImGui::GetColorU32(theme::kTextDim), first.c_str());
        if (!row.after.empty()) {
            dl->AddText(ImVec2(x + ImGui::CalcTextSize(first.c_str()).x, y),
                        ImGui::GetColorU32(row.better ? theme::kGood : theme::kBad), row.after.c_str());
        }
        ImGui::SetCursorScreenPos(after);
    }
    gap(0.1f);
}

void draw_matchup_title(const core::GameState& gs, core::UnitId from, const std::vector<core::UnitId>& to) {
    const theme::FontScope font(theme::fonts().heading, 1.85f);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(to.empty() ? theme::kText : unit_colour(gs, from), "%s", unit_player_name(gs, from).c_str());
    for (std::size_t i = 0; i < to.size(); ++i) {
        const std::string name = unit_player_name(gs, to[i]);
        const std::string joint = i == 0 ? "\u2192" : "+";
        const float room = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x -
                           ImGui::GetItemRectMax().x;
        if (ImGui::CalcTextSize((joint + "  " + name).c_str()).x + ImGui::GetStyle().ItemSpacing.x * 2.0f < room) {
            ImGui::SameLine();
        }
        ImGui::TextColored(theme::kTextDim, "%s", joint.c_str());
        ImGui::SameLine();
        ImGui::TextColored(unit_colour(gs, to[i]), "%s", name.c_str());
    }
    ImGui::PopTextWrapPos();
}

void draw_charge_card(const core::GameState& gs, const ChargeCard& card, const std::vector<core::UnitId>& targets,
                      const std::optional<core::TwoD6>& dice, const std::string& risk) {
    const float em = ImGui::GetFontSize();
    theme::section("CHARGE");
    draw_matchup_title(gs, card.unit, targets);
    const auto option = [&](core::UnitId id) -> const ChargeOption* {
        const auto it = std::find_if(card.options.begin(), card.options.end(),
                                     [&](const ChargeOption& o) { return o.target == id; });
        return it == card.options.end() ? nullptr : &*it;
    };
    // The targets chosen as one set: a rule's modifier can depend on all of them.
    const std::optional<ChargeSet> whole = charge_set(gs, card.unit, targets);
    if (targets.empty()) {
        dim_text("Click who to charge on the board.");
    } else {
        for (const core::UnitId t : targets) {
            if (const ChargeOption* o = option(t)) {
                dim_text(targets.size() > 1 ? unit_player_name(gs, t) + " is " + o->distance + " away."
                                            : "Needs " + std::to_string(o->needed) + "\" (the closest models are " +
                                                  o->distance + " apart).");
            }
        }
    }
    gap();
    if (dice) {
        const float size = std::round(em * 2.4f);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (std::size_t i = 0; i < 2; ++i) {
            DieFace die;
            die.value = dice->dice[i];
            die.neutral = true;
            draw_die_face(dl, ImVec2(p.x + static_cast<float>(i) * (size + em * 0.5f), p.y), size, die);
        }
        const theme::FontScope mono(theme::fonts().mono, 1.6f);
        const std::string total = "= " + std::to_string(card.max_in.value_or(dice->total())) + "\"";
        const float th = ImGui::GetTextLineHeight();
        dl->AddText(ImVec2(p.x + 2.0f * (size + em * 0.5f) + em * 0.6f, p.y + (size - th) * 0.5f),
                    ImGui::GetColorU32(theme::kText), total.c_str());
        ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, size));
    }
    gap();
    if (targets.empty()) {
        for (const ChargeOption& o : card.options) {
            if (o.reached) draw_panel_row({unit_player_name(gs, o.target), o.distance + " away", {}, false});
        }
    } else {
        if (whole) {
            draw_panel_row({"Chance it worked (before rolling)",
                            (targets.size() > 1 ? std::to_string(whole->needed) + "+  " : std::string()) +
                                std::to_string(whole->percent) + "%",
                            {}, false});
        }
        std::string also;
        for (const ChargeOption& o : card.options) {
            if (o.reached && std::find(targets.begin(), targets.end(), o.target) == targets.end()) {
                also += (also.empty() ? "" : ", ") + unit_player_name(gs, o.target);
            }
        }
        if (!also.empty()) draw_panel_row({"You can also reach", also, {}, false});
    }
    draw_panel_row({"Heroic Intervention risk", risk.empty() ? "none can" : risk, {}, false});
    rule();
    gap();
    theme::section(targets.empty() ? "HOW A CHARGE WORKS" : "THEN MAKE THE CHARGE MOVE");
    const std::string who = targets.empty() ? "the unit you charge" : unit_player_name(gs, targets.front());
    // With a rule's bonus for the targets chosen.
    const std::optional<int> reach = whole && whole->max_in ? whole->max_in : card.max_in;
    const std::array<std::string, 3> steps{
        reach ? "Each model can move up to " + std::to_string(*reach) + "\"." : std::string("Move each model."),
        targets.size() > 1 ? "End in combat with every unit you charged, and with no unit you didn't."
                           : "End in combat with " + who + ", and with no unit you didn't charge.",
        "Auto-place puts each model as close as it can."};
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float box = std::round(em * 1.15f);
        const std::string n = std::to_string(i + 1);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + box, p.y + box), ImGui::GetColorU32(theme::kHover));
        {
            const theme::FontScope mono(theme::fonts().mono, 0.8f);
            const ImVec2 t = ImGui::CalcTextSize(n.c_str());
            dl->AddText(ImVec2(p.x + (box - t.x) * 0.5f, p.y + (box - t.y) * 0.5f), ImGui::GetColorU32(theme::kTextDim),
                        n.c_str());
        }
        ImGui::Indent(box + em * 0.6f);
        ImGui::TextWrapped("%s", steps[i].c_str());
        ImGui::Unindent(box + em * 0.6f);
        gap(0.2f);
        rule();
        gap(0.3f);
    }
}

UnitRows draw_charge_chances(const core::GameState& gs, const std::vector<ChargeCard>& cards,
                               std::optional<core::UnitId> picked) {
    UnitRows out;
    if (cards.empty()) return out;
    gap();
    theme::section("WHO CAN CHARGE");
    for (const ChargeCard& c : cards) {
        if (c.options.empty()) continue;
        const ChargeOption& o = c.options.front();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::BeginGroup();
        draw_panel_row({unit_player_name(gs, c.unit) + " \u2192 " + unit_player_name(gs, o.target),
                        std::to_string(o.needed) + "+  " + std::to_string(o.percent) + "%", {}, false});
        ImGui::EndGroup();
        // The whole row is the button.
        const ImVec2 size(right_edge() - at.x, std::max(1.0f, ImGui::GetItemRectMax().y - at.y));
        const bool over = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, ImVec2(at.x + size.x, at.y + size.y));
        if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) out.clicked = c.unit;
        if (over || picked == c.unit) {
            const float out_x = ImGui::GetStyle().WindowPadding.x * 0.5f;
            ImGui::GetWindowDrawList()->AddRect(ImVec2(at.x - out_x, at.y), ImVec2(at.x + size.x + out_x, at.y + size.y),
                                                ImGui::GetColorU32(picked == c.unit ? theme::kAmber : theme::kTextDim));
        }
        if (over) {
            out.hovered = c.unit;
            app::theme::tooltip("%s away: 2D6 must roll %d or more. Click to pick this unit.", o.distance.c_str(), o.needed);
        }
    }
    rule();
    return out;
}

UnitRows draw_deploy_rows(const core::GameState& gs, core::Side side, const std::vector<DeployRow>& rows) {
    UnitRows out;
    const float em = ImGui::GetFontSize();
    const float line = ImGui::GetTextLineHeight();
    const float h = std::round(line * 2.0f + em * 1.1f);
    for (const DeployRow& r : rows) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float right = right_edge();
        ImGui::PushID(static_cast<int>(r.unit.v));
        if (ImGui::InvisibleButton("##place", ImVec2(std::max(1.0f, right - p.x), h))) out.clicked = r.unit;
        const bool over = ImGui::IsItemHovered();
        if (over) {
            out.hovered = r.unit;
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) out.sheet = r.unit;
        }
        app::theme::item_tooltip("Click to place it on the board. Right-click: its datasheet.");
        ImGui::PopID();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 q(right, p.y + h);
        dl->AddRectFilled(p, q, ImGui::GetColorU32(over ? theme::kLine : theme::kRaised));
        dl->AddRect(p, q, ImGui::GetColorU32(over ? theme::kAmber : theme::kLine));
        // The badge the board and the army list give it, its name, and its size under it.
        const float radius = em * 0.75f;
        const ImVec2 c(p.x + em * 1.3f, p.y + h * 0.5f);
        dl->AddCircleFilled(c, radius, ImGui::GetColorU32(side_colour(side)), 24);
        if (const std::optional<UnitStyle> style = unit_style(gs, r.unit)) {
            const ImVec2 t = ImGui::CalcTextSize(style->label.c_str());
            dl->AddText(ImVec2(c.x - t.x * 0.5f, c.y - t.y * 0.5f), ImGui::GetColorU32(theme::kBg), style->label.c_str());
        }
        const float x = p.x + em * 2.6f;
        dl->PushClipRect(p, ImVec2(right - em * 0.4f, q.y), true);
        {
            const theme::FontScope bold(theme::fonts().bold);
            dl->AddText(ImVec2(x, p.y + em * 0.5f), ImGui::GetColorU32(theme::kText), r.name.c_str());
        }
        dl->AddText(ImVec2(x, p.y + em * 0.6f + line), ImGui::GetColorU32(theme::kTextDim), r.line.c_str());
        dl->PopClipRect();
    }
    return out;
}

UnitRows draw_fight_order(const core::GameState& gs, const FightOrder& order, const std::vector<core::UnitId>& pickable) {
    UnitRows out;
    const float em = ImGui::GetFontSize();
    theme::section("FIGHT ORDER");
    // A big fight's list is kept short: the last to fight, everyone who can be picked next, the first who wait.
    const auto count = [&](FightTurn t) {
        return std::count_if(order.rows.begin(), order.rows.end(), [t](const FightOrderRow& r) { return r.turn == t; });
    };
    const std::ptrdiff_t skip_fought = std::max<std::ptrdiff_t>(0, count(FightTurn::Fought) - 3);
    constexpr std::ptrdiff_t kNext = 5;
    constexpr std::ptrdiff_t kWaiting = 3;
    std::array<std::ptrdiff_t, 4> seen{};
    std::ptrdiff_t hidden = 0;
    int number = 0;
    for (const FightOrderRow& r : order.rows) {
        ++number;
        const std::ptrdiff_t k = seen[static_cast<std::size_t>(r.turn)]++;
        if (r.turn == FightTurn::Fought && k < skip_fought) continue;
        if ((r.turn == FightTurn::Next && k >= kNext) || (r.turn == FightTurn::Waiting && k >= kWaiting)) {
            ++hidden;
            continue;
        }
        const bool now = r.turn == FightTurn::Now;
        const float h = std::round(em * (now ? 2.4f : 1.9f));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float right = right_edge();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (now) {
            dl->AddRectFilled(p, ImVec2(right, p.y + h), ImGui::GetColorU32(theme::kRaised));
            dl->AddRectFilled(p, ImVec2(p.x + std::max(2.0f, em * 0.2f), p.y + h), ImGui::GetColorU32(theme::kAmber));
        }
        const float ty = p.y + (h - ImGui::GetTextLineHeight()) * 0.5f;
        dl->AddLine(ImVec2(p.x, p.y + h), ImVec2(right, p.y + h), ImGui::GetColorU32(theme::kLine));
        const bool done = r.turn == FightTurn::Fought;
        const float note_w = ImGui::CalcTextSize(r.note.c_str()).x;
        const float name_x = p.x + em * 2.4f;
        {
            const theme::FontScope mono(theme::fonts().mono, 0.85f);
            const std::string n = done || now ? std::to_string(number) : std::string("\u00b7");
            dl->AddText(ImVec2(p.x + em * 0.7f, ty + em * 0.1f), ImGui::GetColorU32(theme::kTextDim), n.c_str());
        }
        dl->PushClipRect(p, ImVec2(right - note_w - em * 0.4f, p.y + h), true);
        dl->AddText(ImVec2(name_x, ty), ImGui::GetColorU32(done ? theme::kTextDim : unit_colour(gs, r.unit)), r.name.c_str());
        dl->PopClipRect();
        dl->AddText(ImVec2(right - note_w, ty), ImGui::GetColorU32(theme::kTextDim), r.note.c_str());
        if (std::find(pickable.begin(), pickable.end(), r.unit) != pickable.end()) {
            ImGui::PushID(static_cast<int>(r.unit.v));
            if (ImGui::InvisibleButton("##fight", ImVec2(right - p.x, h))) out.clicked = r.unit;
            ImGui::PopID();
            if (ImGui::IsItemHovered()) dl->AddRect(p, ImVec2(right, p.y + h), ImGui::GetColorU32(theme::kAmber));
        } else {
            ImGui::Dummy(ImVec2(right - p.x, h));
        }
        if (ImGui::IsItemHovered()) out.hovered = r.unit;
        if (ImGui::IsItemHovered() && ImGui::CalcTextSize(r.name.c_str()).x > right - note_w - em * 0.4f - name_x) {
            app::theme::tooltip("%s", r.name.c_str());
        }
    }
    if (hidden > 0) dim_text("and " + std::to_string(hidden) + " more");
    gap(0.4f);
    dim_text(order.rule);
    if (!order.after.empty()) {
        gap(0.4f);
        theme::section("AFTER THIS");
        ImGui::TextWrapped("%s", order.after.c_str());
    }
    gap();
    return out;
}

ReactionDrawn draw_reaction_card(const core::GameState& gs, const ReactionCard& card,
                                 const std::optional<ReactionPick>& picked,
                                 const std::optional<ReactionForecast>& forecast, const std::string& effect) {
    ReactionDrawn out;
    const float em = ImGui::GetFontSize();
    {
        const theme::FontScope font(theme::fonts().heading, 0.95f);
        ImGui::TextColored(theme::kAmber, "%s",
                           ((card.reaction ? "YOUR REACTION \u00b7 " : "YOUR CHOICE \u00b7 ") + card.moment).c_str());
    }
    const ReactionOffer* offer = picked && picked->offer < card.offers.size() ? &card.offers[picked->offer] : nullptr;
    if (offer == nullptr && card.offers.size() == 1) offer = &card.offers.front();
    // The title: the stratagem's name with its price; several and none picked: a question.
    ImVec2 chip_at;
    float line = 0.0f;
    {
        const std::string name = offer != nullptr ? offer->name : std::string("Use one of these?");
        const std::string price = offer != nullptr ? offer->price : std::string();
        const float chip = price_width(price);
        const theme::FontScope font(theme::fonts().heading, 1.7f);
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float text_w = std::min(ImGui::CalcTextSize(name.c_str()).x, width - chip - em * 0.6f);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::max(em * 4.0f, width - chip - em * 0.6f));
        ImGui::TextUnformatted(name.c_str());
        ImGui::PopTextWrapPos();
        chip_at = ImVec2(p.x + text_w + em * 0.6f, p.y);
        line = ImGui::GetTextLineHeight();
    }
    if (offer != nullptr && !offer->price.empty()) price_chip(offer->price, chip_at, line);
    if (offer != nullptr && !offer->unit.empty() &&
        (!offer->note.empty() || card.situation.find(offer->unit) == std::string::npos)) {
        dim_text("For " + offer->unit + (offer->note.empty() ? "." : ": " + offer->note + "."));
    }
    // Fire can be split: with a unit picked, the attacks at that unit.
    const ReactionChoice* choice =
        picked && offer != nullptr && picked->choice < offer->choices.size() ? &offer->choices[picked->choice] : nullptr;
    const std::string at_picked = choice != nullptr ? attack_sentence(gs, choice->unit) : std::string();
    dim_text(at_picked.empty() ? card.situation : at_picked);
    gap();
    if (card.offers.size() > 1 || (offer != nullptr && offer->choices.size() > 1)) {
        for (std::size_t i = 0; i < card.offers.size(); ++i) {
            const ReactionOffer& o = card.offers[i];
            ImGui::PushID(static_cast<int>(i));
            if (card.offers.size() > 1) {
                theme::section(theme::upper(o.name + (o.price.empty() ? "" : " \u00b7 " + o.price)).c_str());
            }
            for (std::size_t k = 0; k < o.choices.size(); ++k) {
                ImGui::PushID(static_cast<int>(k));
                const ReactionPick here{i, k};
                if (pick_row(o.choice_names[k], picked == here)) out.clicked = here;
                if (ImGui::IsItemHovered()) {
                    out.hovered = o.choices[k].unit;
                    if (!o.effect.empty()) app::theme::tooltip("%s", o.effect.c_str());
                }
                ImGui::PopID();
            }
            ImGui::PopID();
            gap(0.3f);
        }
    }
    if (forecast) {
        for (const ReactionRow& r : reaction_rows(gs, *forecast)) draw_panel_row({r.label, r.before, r.after, r.better});
        rule();
        gap();
        if (forecast->before == forecast->after) dim_text("Using it changes none of these numbers.");
    }
    dim_text(effect);
    gap(0.4f);
    dim_text("You have " + std::to_string(card.command_points) + " CP.");
    return out;
}

std::optional<std::size_t> draw_secondary_choice(const SecondaryChoice& choice, std::optional<std::size_t> picked) {
    std::optional<std::size_t> clicked;
    const float em = ImGui::GetFontSize();
    {
        const theme::FontScope font(theme::fonts().heading, 0.95f);
        ImGui::TextColored(theme::kAmber, "%s", choice.moment.c_str());
    }
    {
        const float chip = price_width(choice.price);
        const theme::FontScope font(theme::fonts().heading, 1.7f);
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float room = std::max(em * 4.0f, width - chip - em * 0.6f);
        const float text_w = std::min(ImGui::CalcTextSize(choice.question.c_str()).x, room);
        const float line = ImGui::GetTextLineHeight();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + room);
        ImGui::TextUnformatted(choice.question.c_str());
        ImGui::PopTextWrapPos();
        if (!choice.price.empty()) price_chip(choice.price, ImVec2(p.x + text_w + em * 0.6f, p.y), line);
    }
    dim_text(choice.help);
    gap();
    if (choice.asks_about_one) {
        theme::section("THE CARD");
        for (const std::string& line : choice.options.front().lines) ImGui::TextWrapped("%s", line.c_str());
        return clicked;
    }
    theme::section("YOUR CARDS");
    for (std::size_t i = 0; i < choice.options.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (pick_row(choice.options[i].card, picked == i)) clicked = i;
        if (ImGui::IsItemHovered() && !choice.options[i].lines.empty()) {
            app::theme::begin_tooltip();
            ImGui::PushTextWrapPos(em * 26.0f);
            for (const std::string& line : choice.options[i].lines) ImGui::TextUnformatted(line.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::PopID();
        gap(0.25f);
    }
    return clicked;
}

void draw_casualty_card(const core::GameState& gs, core::UnitId unit, int damage_left, bool random, bool forced) {
    {
        const theme::FontScope font(theme::fonts().heading, 0.95f);
        ImGui::TextColored(theme::kAmber, "%s", "CASUALTIES");
    }
    {
        const theme::FontScope font(theme::fonts().heading, 1.7f);
        ImGui::TextWrapped("%s", "Who takes the damage?");
    }
    ImGui::TextColored(unit_colour(gs, unit), "%s", unit_display_name(gs, unit).c_str());
    gap(0.3f);
    draw_panel_row({"Damage left to place", (random ? "up to " : "") + std::to_string(damage_left), {}, false});
    rule();
    gap();
    if (damage_left > 0 && forced) {
        ImGui::TextWrapped("%s", "Only one model can take it: there is nothing to pick.");
    } else if (damage_left > 0) {
        ImGui::TextWrapped("%s", "Click the model that takes the next damage. It keeps taking damage until it is destroyed.");
        gap(0.3f);
        dim_text("Or let the game choose: models furthest from the enemy first, special models last.");
    } else {
        ImGui::TextWrapped("%s", "All the damage is placed.");
    }
    if (random) dim_text("The damage is rolled when you confirm.");
}

}  // namespace wh40k::client
