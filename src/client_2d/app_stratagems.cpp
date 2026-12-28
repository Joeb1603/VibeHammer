// App's stratagem drawer (D-190 part 28), as the mockups draw it: over the action panel, a side's stratagems usable now
// with their uses, later this turn and not this turn. D-024: which is which is core's; a use goes through GameSession.

#include "app.hpp"
#include "panel_cards.hpp"

namespace wh40k::client::app {

void App::toggle_stratagems() {
    if (stratagems_open_) {
        stratagems_open_ = false;
        return;
    }
    if (!state().army_rules) return;
    stratagems_side_ = human_side().value_or(state().pending ? state().pending->side : core::Side::A);
    stratagems_open_ = true;
}

const std::string& App::use_gain(const DrawerUse& use) {
    static const std::string kNone;
    if (!menu_focus_ || *menu_focus_ >= menu_.size()) return kNone;
    const MenuEntry& entry = menu_[*menu_focus_];
    const auto* shoot = std::get_if<core::action::Shoot>(&entry.action);
    if (shoot == nullptr || shoot->unit != use.unit || !entry.forecast) return kNone;
    if (!(gains_for_ == entry.action)) {
        gains_for_ = entry.action;
        use_gains_.clear();
    }
    for (const auto& [action, text] : use_gains_) {
        if (action == use.action) return text;
    }
    std::string text;
    for (const AttackForecast& f : ai::forecast_attack_with(state(), use.action, entry.action)) {
        if (f.target != entry.forecast->target) continue;
        const std::string before = one_decimal(entry.forecast->damage);
        const std::string after = one_decimal(f.damage);
        text = unit_player_name(state(), use.unit) + " vs " + unit_player_name(state(), f.target) + ": " + before +
               (after == before ? " dmg, no change" : " \u2192 " + after + " dmg");
    }
    use_gains_.emplace_back(use.action, std::move(text));
    return use_gains_.back().second;
}

bool App::draw_drawer_card(const DrawerCard& card, float strength) {
    const float em = ImGui::GetFontSize();
    const float pad = std::round(em * 0.75f);  // whole pixels: a button's edge is drawn straight
    const bool now = !card.uses.empty();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    std::optional<core::GameAction> chosen;
    ImGui::PushID(card.name.c_str());
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, strength);
    ImGui::SetCursorScreenPos(ImVec2(at.x + pad, at.y + pad * 0.8f));
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - pad * 2.0f);
    {
        const float chip = price_width(card.price);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        float name_w = 0.0f;
        float name_h = 0.0f;
        {
            const theme::FontScope font(theme::fonts().heading, 1.3f);
            const std::string name = fit_one_line(card.name, width - pad * 2.0f - chip - em * 0.6f);
            ImGui::TextUnformatted(name.c_str());
            name_w = ImGui::CalcTextSize(name.c_str()).x;
            name_h = ImGui::GetTextLineHeight();
        }
        price_chip(card.price, ImVec2(p.x + name_w + em * 0.6f, p.y), name_h);
    }
    // The price is beside the name: the sentence's "(1CP)" isn't said again.
    const std::string summary = without_cost(summaries_.for_name(state(), card.row.card.name));
    if (now) {
        ImGui::TextUnformatted(summary.empty() ? plain_text(card.row.card.effect).c_str() : summary.c_str());
    }
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextUnformatted(card.note.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    if (now) {
        // The unit picked on the board first, in amber; with one use only and no unit acting, that one. The rest are quiet, two to a row.
        const std::optional<core::UnitId> picked = board_.actor() ? board_.actor() : selected_unit_;
        const DrawerUse* main = card.uses.size() == 1 && !board_.actor() ? &card.uses.front() : nullptr;
        for (const DrawerUse& u : card.uses) {
            if (main == nullptr && picked == u.unit) main = &u;
        }
        const bool wait = board_waits() || mode_ != Mode::Play;  // a replay's are only shown: there is no game to use them in
        ImGui::BeginDisabled(wait);
        const float room = std::floor(width - pad * 2.0f);
        const float tall = std::round(ImGui::GetFrameHeight() * 1.25f);
        ImGui::Dummy(ImVec2(0.0f, em * 0.15f));
        const auto hover = [&](const DrawerUse& u) {
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) list_hovered_unit_ = u.unit;
        };
        if (main != nullptr) {
            if (const std::string& gain = use_gain(*main); !gain.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, gain.ends_with("no change") ? theme::kTextDim : theme::kGood);
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + room);
                ImGui::TextUnformatted(gain.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopStyleColor();
            }
            if (theme::main_button(main->label, nullptr, ImVec2(room, tall))) chosen = main->action;
            hover(*main);
            if (!main->full.empty()) theme::item_tooltip("%s", main->full.c_str());
        }
        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const float half = std::floor((room - gap) * 0.5f);
        bool second = false;
        for (std::size_t i = 0; i < card.uses.size(); ++i) {
            const DrawerUse& u = card.uses[i];
            if (&u == main) continue;
            ImGui::PushID(static_cast<int>(i));
            const bool wide = ImGui::CalcTextSize(u.label.c_str()).x > half - em;
            if (second && !wide) ImGui::SameLine(0.0f, gap);
            if (theme::quiet_button(fit_one_line(u.label, room - em).c_str(), ImVec2(wide ? room : half, tall))) chosen = u.action;
            hover(u);
            if (wide || !u.full.empty()) theme::item_tooltip("%s", (u.full.empty() ? u.label : u.full).c_str());
            second = !wide && !second;
            ImGui::PopID();
        }
        ImGui::EndDisabled();
    }
    ImGui::EndGroup();
    const float bottom = ImGui::GetItemRectMax().y + pad * 0.8f;
    dl->AddRect(at, ImVec2(at.x + width, bottom), ImGui::GetColorU32(now ? theme::kAmber : theme::kLine));
    ImGui::PopStyleVar();
    const bool over_buttons = ImGui::IsAnyItemHovered();
    if (!over_buttons && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, ImVec2(at.x + width, bottom))) {
        draw_card_tooltip(card.row.card, summary);  // the whole card: WHEN, TARGET, EFFECT
    }
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(width, bottom - at.y));
    ImGui::PopID();
    if (!chosen) return false;
    stratagems_open_ = false;
    // The unit and its target stay picked: the next Space fires the attack the gain was shown for.
    keep_aim_.reset();
    if (const auto shooter = board_.shooter()) {
        std::optional<core::UnitId> target;
        if (menu_focus_ && *menu_focus_ < menu_.size()) target = menu_[*menu_focus_].target;
        if (const ShotPlan* plan = board_.custom_shot() ? board_.shot_plan() : nullptr; plan != nullptr && plan->unit_default()) {
            target = plan->unit_default()->target;
        }
        if (target) keep_aim_ = KeptAim{*shooter, *target, generation_, session_->state().flow.stage};
    }
    const std::size_t before = session_->history().size();
    submit_all({*chosen});
    if (session_->history().size() == before) keep_aim_.reset();  // refused
    return true;
}

void App::draw_doctrine_list(core::Side side) {
    // M182a (D-201): the side's Combat Doctrines (D-180): each once per battle, and the units it is active for now.
    const std::vector<DoctrineView> doctrines = side_doctrine_views(state(), side);
    if (doctrines.empty()) return;
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.6f));
    theme::section("COMBAT DOCTRINES");
    ImGui::PushTextWrapPos(0.0f);
    for (const DoctrineView& d : doctrines) {
        ImGui::TextColored(d.active_for.empty() ? theme::kText : theme::kGood, "%s", d.title.c_str());
        if (theme::begin_item_tooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
            ImGui::TextUnformatted(d.effect.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        std::string status = doctrine_status_text(d);
        if (!d.active_for.empty()) {
            status += ". Active for " + std::to_string(d.active_for.size()) + (d.active_for.size() == 1 ? " unit: " : " units: ");
            for (std::size_t i = 0; i < d.active_for.size(); ++i) {
                status += (i == 0 ? "" : ", ") + unit_display_name(state(), d.active_for[i]);
            }
        }
        ImGui::TextDisabled("%s", status.c_str());
    }
    ImGui::PopTextWrapPos();
}

void App::draw_order_list(core::Side side) {
    // M211b (D-244): the side's Orders (D-232): how many its OFFICERs have left this battle round, then each Order with the
    // units it affects now.
    const OrdersView view = side_orders_view(state(), side);
    if (view.orders.empty()) return;
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.6f));
    theme::section("ORDERS");
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(orders_left_text(state(), view).c_str());
    for (const OrderView& o : view.orders) {
        ImGui::TextColored(o.affects.empty() ? theme::kText : theme::kGood, "%s", o.title.c_str());
        ImGui::SameLine();
        const std::string what = o.effect + (o.to.empty() ? "" : " (only to " + o.to + ")");
        ImGui::TextDisabled("%s", what.c_str());
        if (!o.affects.empty()) ImGui::TextColored(theme::kGood, "%s", order_status_text(state(), o).c_str());
    }
    ImGui::PopTextWrapPos();
}

float App::drawer_width() const {
    return std::max({ImGui::GetFontSize() * 25.0f, action_area().width, static_cast<float>(GetScreenWidth()) * 0.27f});
}

void App::draw_stratagem_drawer() {
    if (!state().army_rules) {
        stratagems_open_ = false;
        return;
    }
    const std::size_t step = mode_ == Mode::Play && session_ ? session_->log().size() : frame_;
    const std::tuple<core::Side, std::uint64_t, std::size_t, bool> key{stratagems_side_, generation_, step, showing_held_state()};
    if (drawer_key_ != key) {
        drawer_key_ = key;
        drawer_ = stratagem_drawer(state(), stratagems_side_);
        gains_for_.reset();
        use_gains_.clear();
    }
    const StratagemDrawer& d = drawer_;
    const float em = ImGui::GetFontSize();
    const float width = drawer_width();
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(GetScreenWidth()) - width, bar_height_));
    ImGui::SetNextWindowSize(ImVec2(width, static_cast<float>(GetScreenHeight()) - bar_height_));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 1.2f, em * 1.0f));
    ImGui::Begin("##stratagems", nullptr, kFixed & ~ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
    theme::section("STRATAGEMS");
    {
        const theme::FontScope mono(theme::fonts().mono, 1.05f);
        const std::string cp = std::to_string(d.command_points) + " CP";
        ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(cp.c_str()).x);
        ImGui::TextColored(theme::kAmber, "%s", cp.c_str());
    }
    // Whose: "YOURS | THEIRS" against the bot, each side's army otherwise; the drawer closes with S, Esc or Close.
    const std::optional<core::Side> mine = human_side();
    const std::array<core::Side, 2> order = mine ? std::array<core::Side, 2>{*mine, core::opponent(*mine)}
                                                 : std::array<core::Side, 2>{core::Side::A, core::Side::B};
    const float line = std::round(ImGui::GetFrameHeight() * 1.1f);
    const float close_w = em * 5.6f;
    core::Side show = stratagems_side_;
    for (const core::Side side : order) {
        const std::string label = mine ? (side == *mine ? "YOURS" : "THEIRS") : theme::upper(side_name(side));
        ImGui::PushStyleColor(ImGuiCol_Text, side == stratagems_side_ ? theme::kText : theme::kTextDim);
        ImGui::PushStyleColor(ImGuiCol_Border, side == stratagems_side_ ? theme::kAmber : theme::kLine);
        if (theme::quiet_button((label + "##side").c_str(), ImVec2(em * 5.6f, line))) show = side;
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
    }
    ImGui::SameLine(ImGui::GetContentRegionMax().x - close_w);
    if (theme::quiet_button("Close", "S", ImVec2(close_w, line))) stratagems_open_ = false;
    if (!d.rules.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        ImGui::TextWrapped("%s", d.rules.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::BeginChild("##cards", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    bool used = false;
    const auto group = [&](const char* title, const std::vector<DrawerCard>& cards, float strength, const char* none) {
        if (used || (cards.empty() && none == nullptr)) return;
        ImGui::Dummy(ImVec2(0.0f, em * 0.35f));
        theme::section(title);
        if (cards.empty()) ImGui::TextDisabled("%s", none);
        for (const DrawerCard& c : cards) {
            if (draw_drawer_card(c, strength)) {  // the view is of the step before now
                used = true;
                return;
            }
        }
    };
    group("USABLE NOW", d.now, 1.0f, "None at this moment.");
    group("LATER THIS TURN", d.later, 0.85f, nullptr);
    group("NOT THIS TURN", d.not_now, 0.55f, nullptr);
    if (!used && !d.core_rest.empty()) {
        std::string names;
        for (std::size_t i = 0; i < d.core_rest.size() && i < 2; ++i) names += (i == 0 ? "" : ", ") + d.core_rest[i].name;
        const std::string label = (core_stratagems_shown_ ? "- " : "+ ") + std::to_string(d.core_rest.size()) +
                                  " core stratagems (" + names + (d.core_rest.size() > 2 ? ", ...)" : ")");
        ImGui::Dummy(ImVec2(0.0f, em * 0.35f));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        if (ImGui::Selectable((label + "###core").c_str())) core_stratagems_shown_ = !core_stratagems_shown_;
        ImGui::PopStyleColor();
        if (core_stratagems_shown_) {
            for (const DrawerCard& c : d.core_rest) draw_drawer_card(c, 0.7f);
        }
    }
    if (!used) draw_doctrine_list(stratagems_side_);
    if (!used) draw_order_list(stratagems_side_);
    ImGui::EndChild();
    ImGui::End();
    stratagems_side_ = show;
}

}  // namespace wh40k::client::app
