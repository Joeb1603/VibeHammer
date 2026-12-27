// App's board tooltips. D-024: the client reads core and changes the game only through GameSession.

#include "app.hpp"

namespace wh40k::client::app {

void App::draw_aura_marks() {
    if (auras_.empty()) return;
    Color colour = ring_color(RingKind::Aura);
    colour.a = 200;  // the ring's own colour is faint: a small dot in it wouldn't show on a base
    for (const core::Unit& u : state().units) {
        if (!in_an_aura(auras_, u.id)) continue;
        for (const core::Model& m : u.models) {
            const Vector2 at = camera_.to_screen(m.position.x, m.position.y);
            DrawCircleV(at, 3.0f * ui_scale(), colour);
        }
    }
}

void App::draw_ring_tooltip(const core::Position& at) {
    std::vector<RingKind> kinds;
    for (const Circle& c : ring_circles_) {
        const bool inside = ring_contains(c, at);  // D-074 part 3: an oval's ring by its own outline
        if (inside && std::find(kinds.begin(), kinds.end(), c.kind) == kinds.end()) kinds.push_back(c.kind);
    }
    const std::vector<std::string> terrain = terrain_tooltip(state(), at);  // M88 (D-087)
    std::vector<std::string> objectives = objective_tooltip(state(), at);  // M109 (D-111)
    for (std::string& line : mission_tooltip(state(), at)) objectives.push_back(std::move(line));  // M133 (D-135)
    const std::vector<std::string> auras = aura_tooltip(state(), auras_, at);  // M153 (D-155)
    if (kinds.empty() && terrain.empty() && objectives.empty() && auras.empty()) return;
    // The review of 2026-12-26 (D-190 part 23): the board is read, not covered. Resting on it says in one dim line what
    // is there; the rules behind it show only while Alt is held.
    if (!ImGui::GetIO().KeyAlt) {
        std::string what;
        const auto add = [&what](std::string line) {
            line = plain_text(line);
            if (const std::size_t colon = line.find(": "); colon != std::string::npos) line.resize(colon);
            if (line.empty() || what.find(line) != std::string::npos) return;
            what += (what.empty() ? "" : " \u00b7 ") + line;
        };
        for (const std::string& line : objectives) {
            if (line.rfind("  ", 0) != 0) add(line);
        }
        if (!terrain.empty()) add(terrain.front());
        for (const std::string& line : auras) {
            if (line.rfind("  ", 0) != 0) add(line);
        }
        if (what.empty()) return;  // only a range ring: nothing by default
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(what.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("Alt: rules");
        ImGui::EndTooltip();
        return;
    }
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
    for (const RingKind k : kinds) {
        ImGui::TextColored(to_imvec(ring_color(k)), "%s", std::string(ring_name(k)).c_str());
        ImGui::TextUnformatted(plain_text(std::string(ring_meaning(k))).c_str());
    }
    for (const std::string& line : auras) {  // M153 (D-155): each aura's name, what it does and who is in it
        if (line.rfind("  ", 0) == 0) {
            ImGui::TextUnformatted(plain_text(line).c_str());
        } else {
            ImGui::TextColored(to_imvec(ring_color(RingKind::Aura)), "%s", plain_text(line).c_str());
        }
    }
    for (const std::string& line : objectives) {
        ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "%s", plain_text(line).c_str());
    }
    for (std::size_t i = 0; i < terrain.size(); ++i) {
        if (i == 0 || terrain[i].rfind("  ", 0) != 0) {
            ImGui::TextColored(ImVec4(0.85f, 0.8f, 0.6f, 1.0f), "%s", plain_text(terrain[i]).c_str());
        } else {
            ImGui::TextUnformatted(plain_text(terrain[i]).c_str());
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

AttackForecaster App::forecaster() { return [](const core::GameState& gs, const core::GameAction& a) {
    return ai::forecast_attack(gs, a);
}; }

// D-160: a choice's weapon with its profile, as the weapon menus word it ("Bolt Rifle - Focused Fire").
template <class Choice, class Option>
static std::string weapon_label(const Choice& c, const std::vector<Option>& options) {
    std::string profile;
    for (const Option& o : options) {
        if (o.weapon == c.weapon && o.declaration.profile_index == c.profile_index) profile = o.profile;
    }
    if (profile.rfind(c.weapon, 0) == 0) return profile;
    return profile.empty() ? c.weapon : c.weapon + " (" + profile + ")";
}

std::optional<std::string> App::best_weapon_text(core::UnitId target) {
    if (!board_.picking_target() || board_.custom_editor() || !board_.clickable(target) || target == board_.actor()) {
        return std::nullopt;
    }
    // The key names the attacker and its shooting type too: a shooter can be switched without an action.
    const ShotPlan* shot = board_.shot_plan();
    const MeleePlan* fight = shot ? nullptr : board_.melee_plan();
    const BestWeaponKey key{target.v, shot ? shot->unit().v : (fight ? fight->unit().v : 0u),
                            shot ? static_cast<int>(shot->type()) : -1,
                            session_ ? session_->history().size() : std::size_t{0}, generation_};
    if (best_weapon_cache_ && best_weapon_cache_->first == key) return best_weapon_cache_->second;
    std::vector<core::GameAction> choices;
    std::vector<std::string> names;
    if (const ShotPlan* plan = board_.shot_plan()) {
        for (const ShotChoice& c : plan->choices()) {
            if (c.target != target) continue;
            ShotPlan p = *plan;
            p.set_default(c);
            choices.emplace_back(p.expand());
            names.push_back(weapon_label(c, plan->options()));
        }
    } else if (const MeleePlan* melee = board_.melee_plan()) {
        for (const MeleeChoice& c : melee->choices()) {
            if (c.target != target) continue;
            MeleePlan p = *melee;
            p.set_default(c);
            choices.emplace_back(p.expand());
            names.push_back(weapon_label(c, melee->options()));
        }
    }
    std::optional<std::string> text;
    if (const std::optional<BestChoice> best = best_choice(choices, target, state(), forecaster())) {
        text = "Best here: " + names[best->index] + ", " + forecast_short(best->forecast);
    }
    best_weapon_cache_ = std::make_pair(key, text);
    return text;
}

std::optional<std::string> App::refused_target_text(core::UnitId target) {
    if (board_.picking_effect()) return board_.effect_refusal(state(), target);  // D-100 (M98): the selection's
    if (!board_.picking_target() || board_.clickable(target)) return std::nullopt;
    const ShotPlan* plan = board_.shot_plan();
    if (plan == nullptr) return std::nullopt;
    const core::Unit* shooter = state().find_unit(plan->unit());
    const core::Unit* t = state().find_unit(target);
    if (shooter == nullptr || t == nullptr || t->side == shooter->side) return std::nullopt;
    return target_refusal_text(state(), plan->unit(), plan->type(), target);
}

std::optional<std::string> App::cant_shoot_text(core::UnitId unit) {
    if (!session_ || board_.picking_target() || board_.picking_effect()) return std::nullopt;
    const std::tuple<std::uint32_t, std::size_t, std::uint64_t> key{unit.v, session_->history().size(), generation_};
    if (cant_shoot_cache_ && cant_shoot_cache_->first == key) return cant_shoot_cache_->second;
    cant_shoot_cache_ = std::pair{key, shooter_refusal_text(state(), unit)};
    return cant_shoot_cache_->second;
}

void App::draw_tooltip(const HoveredModel& h) {
    const core::Model& m = *h.model;
    ImGui::BeginTooltip();
    unit_swatch(h.unit->id);  // D-065
    ImGui::Text("%s (%s)", unit_display_name(state(), h.unit->id).c_str(), side_name(h.unit->side).c_str());
    // Look A (D-190): the model's id, position, base size and facing are left out (Joe's decision of 2026-12-22; the
    // base size is on the datasheet).
    ImGui::Text("%s: wounds %d/%d", m.type_name.c_str(), m.wounds_remaining, m.characteristics.wounds);
    ImGui::TextUnformatted(stat_line(m.characteristics).c_str());  // D-034
    if (const std::optional<UnitStatus> status = unit_status(state(), h.unit->id)) {  // D-190: in combat, or how far
        ImGui::TextColored(status->engaged() ? theme::kAmber : theme::kTextDim, "%s",
                           unit_status_text(state(), *status).c_str());
    }
    if (h.unit->battle_shocked) ImGui::TextColored(ImVec4(1, 0.5f, 0.3f, 1), "Battle-shocked");
    if (const std::optional<std::string> doing = performing_text(state(), *h.unit)) {  // M108 (D-110)
        ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", doing->c_str());
    }
    for (const std::string& tag : unit_tag_lines(state(), h.unit->id)) {  // M133 (D-135): the cards' tags
        ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "Tag: %s", tag.c_str());
    }
    if (const std::optional<std::string> secures = secure_rules_text(state(), *h.unit)) {  // M109 (D-111)
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
        ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", secures->c_str());
        ImGui::PopTextWrapPos();
    }
    if (const std::optional<std::string> best = best_weapon_text(h.unit->id)) {  // D-160
        ImGui::TextColored(ImVec4(0.55f, 0.95f, 0.55f, 1.0f), "%s", best->c_str());
    }
    if (const std::optional<std::string> refused = refused_target_text(h.unit->id)) {  // M88
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
        ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "%s: %s",
                           board_.picking_effect() ? "Can't be picked" : "Can't be targeted",
                           plain_text(*refused).c_str());  // D-181: no rule codes
        ImGui::PopTextWrapPos();
    }
    if (const std::optional<std::string> cant = cant_shoot_text(h.unit->id)) {  // D-181 (item 15)
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
        ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "Can't shoot: %s", plain_text(*cant).c_str());
        ImGui::PopTextWrapPos();
    }
    if (board_.idle_fighter(h.unit->id)) {  // D-185: a unit that can be selected to fight but has nothing to attack
        if (const std::optional<std::string> idle = idle_fighter_reason(state(), h.unit->id)) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "%s", idle->c_str());
            ImGui::PopTextWrapPos();
        }
    }
    draw_head_to_head(h.unit->id);  // D-190
    ImGui::TextDisabled("Right-click: datasheet");
    ImGui::EndTooltip();
}

const std::optional<HeadToHead>& App::head_to_head_now(core::UnitId yours, core::UnitId theirs) {
    // D-190: the bot's odds take a moment, so the answer is kept until the units or the game change.
    const std::size_t step = mode_ == Mode::Play && session_ ? session_->log().size() : frame_;
    const HeadToHeadKey key{yours.v, theirs.v, generation_, step, showing_held_state()};
    if (head_to_head_key_ != key) {
        head_to_head_key_ = key;
        head_to_head_ = ai::head_to_head(state(), yours, theirs);
    }
    return head_to_head_;
}

void App::draw_head_to_head(core::UnitId hovered) {
    // Look A (D-190): with a unit selected, an enemy unit's hover shows how the two trade, and what pays.
    if (!selected_unit_) return;
    const core::Unit* mine = state().find_unit(*selected_unit_);
    const core::Unit* theirs = state().find_unit(hovered);
    if (mine == nullptr || theirs == nullptr || mine->side == theirs->side) return;
    const std::optional<HeadToHead>& h = head_to_head_now(mine->id, theirs->id);
    if (!h) return;
    ImGui::Separator();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
    theme::section(("HEAD TO HEAD WITH " + theme::upper(unit_display_name(state(), mine->id))).c_str());
    for (const std::string& line : head_to_head_lines(*h)) ImGui::TextUnformatted(line.c_str());
    {
        const theme::FontScope bold(theme::fonts().bold);
        ImGui::TextColored(theme::kAmber, "%s", head_to_head_verdict(*h).c_str());
    }
    ImGui::TextDisabled("Expected models lost, from where they stand now (no cover); a charge's survivors fight back.");
    ImGui::PopTextWrapPos();
}

void App::draw_not_set_up(const core::GameState& s) {
    // M150 (D-152): and a unit redeployed in the Redeploy stage (app 03.02.03).
    const bool deploying = (s.flow.stage == core::Stage::Deploy || s.flow.stage == core::Stage::Redeploy) && s.pending &&
                           std::holds_alternative<core::decision::DeployUnits>(s.pending->kind);
    const core::Side now = deploying ? s.pending->side : core::Side::A;
    ImGui::Spacing();
    if (deploying) {
        ImGui::TextColored(to_imvec(side_color(now)), "%s sets up a unit (03.02, D-081)", side_name(now).c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        // M182a (D-201): the Defender first in a mission-pack game.
        ImGui::TextWrapped("%zu of %zu units set up. %s", s.units.size(), s.units.size() + s.undeployed.size(),
                           deployment_order_text(s).c_str());
        ImGui::PopStyleColor();
    }
    for (const core::Side side : {now, core::opponent(now)}) {
        const bool pickable = deploying && side == now && deploying_human();
        bool header = false;
        for (const core::Unit& u : s.undeployed) {  // in id order (D-081)
            if (u.side != side) continue;
            if (!header) {
                header = true;
                const std::string title = side_name(side) + " not set up yet" +
                                          (pickable ? " (click one to place it):" : ":");
                ImGui::TextColored(to_imvec(side_color(side), pickable ? 1.0f : 0.7f), "%s", title.c_str());
            }
            unit_swatch(u.id);  // D-065: the shade and number it will have on the board
            const std::string text =
                unit_display_name(s, u.id) + " (" + std::to_string(u.id.v) + "): " + models_and_points_text(u);
            if (pickable) {
                ImGui::PushID(static_cast<int>(u.id.v));
                if (ImGui::Selectable(text.c_str(), deploy_plan_ && deploy_plan_->unit() == u.id)) {
                    choose_deploy_unit(u.id);
                }
                ImGui::SetItemTooltip("Place %s (unit %u) by hand.", unit_display_name(s, u.id).c_str(), u.id.v);
                ImGui::PopID();
            } else {
                ImGui::TextDisabled("%s", text.c_str());
            }
        }
    }
}

}  // namespace wh40k::client::app
