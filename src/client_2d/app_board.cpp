// App's board drawing: the deployment ghost, rulers, attack lines and moves. D-024: the client reads core and changes
// the game only through GameSession.

#include "app.hpp"
#include "unit_status.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>
#include "board_font.hpp"

namespace wh40k::client::app {

void App::draw_deploy_ghost() {
    const std::optional<DeployPlan> shown = deploy_preview();
    if (!shown || shown->models().empty()) return;
    const DeployCheck& check = deploy_check(*shown);
    std::optional<core::ModelId> emphasised;
    if (deploy_drag_ && !deploy_drag_->whole_unit) emphasised = deploy_drag_->model;
    if (!deploy_drag_) emphasised = ghost_model_at(GetMousePosition());
    std::vector<GhostBase> bases;
    for (const DeployPlan::Placed& p : shown->models()) {
        const bool fault = std::find(check.at_fault.begin(), check.at_fault.end(), p.model) != check.at_fault.end();
        bases.push_back(GhostBase{p.pose(), fault, emphasised == p.model});
    }
    const auto style = unit_style(state(), shown->unit());
    draw_ghost_unit(camera_, bases, unit_color(state(), shown->unit()), style ? style->label : std::string(), ui_scale());
    const float s = ui_scale();
    // D-074 part 3: a single oval turned in the drag shows where it stood, at its old facing.
    if (deploy_drag_ && !deploy_drag_->whole_unit && deploy_drag_->turn_deg != 0.0f) {
        if (const DeployPlan::Placed* was = deploy_plan_->find(deploy_drag_->model)) {
            draw_base_outline(camera_, was->pose(), 0.0f, 1.0f, Color{255, 255, 255, 110});
        }
        if (const DeployPlan::Placed* now = shown->find(deploy_drag_->model)) {
            draw_base_outline(camera_, now->pose(), 0.0f, 1.5f * s, Color{227, 166, 60, 255});
        }
    }
    if (deploy_drag_ && deploy_drag_->can_turn) draw_turn_hint(GetMousePosition());  // D-181 (item 19)
    // The "Move unit" handle (as in a move), at the block's centre.
    const Vector2 h = camera_.to_screen(shown->centre());
    DrawPoly(h, 4, kHandlePx * s, 45.0f, Color{227, 166, 60, 230});
    DrawPolyLines(h, 4, kHandlePx * s, 45.0f, BLACK);
    // Why it can't stand there is in the panel's checks; here the models at fault are red.
}

void App::draw_ghost_tooltip(core::ModelId id) {
    const DeployPlan::Placed* p = deploy_plan_ ? deploy_plan_->find(id) : nullptr;
    const core::Unit* u = deploy_plan_ ? core::find_undeployed(state(), deploy_plan_->unit()) : nullptr;
    if (u == nullptr && deploy_plan_) u = core::find_in_reserves(state(), deploy_plan_->unit());  // M110 (D-112)
    if (u == nullptr && deploy_plan_) {
        if (const core::EmbarkedUnit* e = core::find_embarked(state(), deploy_plan_->unit())) u = &e->unit;  // D-113
    }
    if (p == nullptr || u == nullptr) return;
    std::string type;
    for (const core::Model& m : u->models) {
        if (m.id == id) type = m.type_name;
    }
    ImGui::BeginTooltip();
    unit_swatch(u->id);  // D-065
    ImGui::Text("%s: being placed", unit_display_name(state(), u->id).c_str());
    ImGui::TextUnformatted(type.c_str());
    ImGui::TextDisabled("Drag: move the unit. Shift-drag: this model alone. Right-click: datasheet");
    ImGui::EndTooltip();
}

void App::draw_turn_hint(Vector2 at) {
    const float s = ui_scale();
    const char* text = "Q / E or Shift+wheel: turn";
    const int size = static_cast<int>(kRulerText * 0.9f * s);
    const int w = board_text_width(text, size);
    const float x = at.x + 14.0f * s;
    const float y = at.y + 4.0f * s;
    DrawRectangleRec(Rectangle{x - 3.0f * s, y - 2.0f * s, static_cast<float>(w) + 6.0f * s, static_cast<float>(size) + 4.0f * s},
                     Color{15, 15, 20, 200});
    board_text(text, static_cast<int>(x), static_cast<int>(y), size, Color{255, 225, 120, 255});
}

void App::draw_ruler(Vector2 at, const std::optional<Ruler>& r) {
    if (!r) return;
    char text[96];
    // D-074 part 3: the move's description says when the model turned ("turned 45° then 1.50\" / 8.00\"").
    if (r->turned_deg >= 0.05f) {
        std::snprintf(text, sizeof(text), r->moved_mm > 0.0f ? "turned %.0f\u00b0 then %.2f\" / %.2f\""
                                                             : "turned %.0f\u00b0, %.2f\" / %.2f\"",
                      static_cast<double>(r->turned_deg),
                      static_cast<double>(core::mm_to_inches(r->moved_mm)),
                      static_cast<double>(core::mm_to_inches(r->max_mm)));
    } else {
        std::snprintf(text, sizeof(text), "%.2f\" / %.2f\"", static_cast<double>(core::mm_to_inches(r->moved_mm)),
                      static_cast<double>(core::mm_to_inches(r->max_mm)));
    }
    const float s = ui_scale();
    board_text(text, static_cast<int>(at.x + 14.0f * s), static_cast<int>(at.y - 22.0f * s),
             static_cast<int>(kRulerText * s), r->over ? RED : RAYWHITE);
}

void App::draw_attack_lines() {
    attack_hold_.update(state(), dice_.current() != nullptr);
    const std::optional<AttackView>& view = attack_hold_.view();
    if (!view) return;
    const float s = ui_scale();
    // D-181 (item 11): the attacking unit and its targets highlighted while the dice roll: a ring round each model,
    // the attacker's in its side's colour and the targets' in a pulsing orange.
    {
        const core::GameState& gs = state();
        const float pulse = 0.65f + 0.35f * std::sin(static_cast<float>(GetTime()) * 5.0f);
        const auto ring = [&](core::UnitId id, Color colour) {
            if (const core::Unit* u = gs.find_unit(id)) {
                for (const core::Model& m : u->models) {
                    draw_base_outline(camera_, core::pose_of(m), 5.0f * s, 3.0f * s, colour);
                }
            }
        };
        const Rgb side = look_rgb(view->side);
        ring(view->attacker, Color{side.r, side.g, side.b, 230});
        std::vector<core::UnitId> targets;
        for (const AttackLine& l : view->lines) {
            if (std::find(targets.begin(), targets.end(), l.target) == targets.end()) targets.push_back(l.target);
        }
        for (const core::UnitId t : targets) {
            ring(t, Color{255, 150, 40, static_cast<unsigned char>(255.0f * pulse)});
        }
    }
    for (const AttackLine& l : view->lines) {
        const Rgb c = view->weapons[static_cast<std::size_t>(l.weapon)].colour;
        const auto alpha = static_cast<unsigned char>(l.state == AttackLineState::Now       ? 255
                                                     : l.state == AttackLineState::Waiting ? 140
                                                                                           : 60);
        const float width = (l.state == AttackLineState::Now ? 3.0f : 1.75f) * s;
        const Color colour{c.r, c.g, c.b, alpha};
        const Vector2 a = camera_.to_screen(l.from);
        const Vector2 b = camera_.to_screen(l.to);
        DrawLineEx(a, b, width, colour);
        // An arrowhead at the target's end.
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len > 12.0f * s) {
            const float ux = dx / len;
            const float uy = dy / len;
            const float head = 10.0f * s;
            const Vector2 back{b.x - ux * head, b.y - uy * head};
            DrawTriangle(b, Vector2{back.x + uy * head * 0.5f, back.y - ux * head * 0.5f},
                         Vector2{back.x - uy * head * 0.5f, back.y + ux * head * 0.5f}, colour);
            DrawTriangle(b, Vector2{back.x - uy * head * 0.5f, back.y + ux * head * 0.5f},
                         Vector2{back.x + uy * head * 0.5f, back.y - ux * head * 0.5f}, colour);
        }
    }
    // Look A (D-190, the dice pass): no banner over the board, as the mockups: the dice card in the panel names the
    // attacker, the target and the weapon. Only the colour key stays when several weapons fire, a quiet strip at the
    // board's top, so each line's colour still reads.
    if (view->weapons.size() < 2) return;
    const Rectangle area = board_area();
    const int size = static_cast<int>(kRulerText * 0.95f * s);
    const float pad = 5.0f * s;
    float key_w = 0.0f;
    for (const AttackWeapon& w : view->weapons) {
        key_w += static_cast<float>(size) + 4.0f * s + static_cast<float>(board_text_width(w.name.c_str(), size)) + 14.0f * s;
    }
    const float x = area.x + std::max(4.0f * s, (area.width - key_w) * 0.5f);
    const float y = area.y + 8.0f * s;
    DrawRectangleRec(Rectangle{x - pad, y - pad, key_w + 2.0f * pad, static_cast<float>(size) + 2.0f * pad},
                     Color{24, 25, 28, 225});
    float kx = x;
    for (const AttackWeapon& wp : view->weapons) {
        DrawRectangleRec(Rectangle{kx, y + 2.0f * s, static_cast<float>(size) - 4.0f * s, static_cast<float>(size) - 4.0f * s},
                         Color{wp.colour.r, wp.colour.g, wp.colour.b, 255});
        kx += static_cast<float>(size) + 4.0f * s;
        board_text(wp.name.c_str(), static_cast<int>(kx), static_cast<int>(y), size, Color{220, 220, 220, 255});
        kx += static_cast<float>(board_text_width(wp.name.c_str(), size)) + 14.0f * s;
    }
}

void App::draw_selection_and_moves() {
    const core::GameState& gs = state();
    draw_attack_lines();  // D-159
    draw_fire_preview(gs);  // D-190
    draw_highlights(gs);
    draw_target_line(gs);
    for (const core::UnitId id : board_.chosen_targets()) outline_unit(gs, id, Color{255, 90, 90, 255});
    draw_chosen_models(gs);
    draw_casualty_marks(gs);
    draw_selection(gs);
    draw_move_in_progress(gs);
    draw_drag_preview(gs);
}

// Look A (D-190): a weapon choice of the click menu (hovered, else the one Fire makes), drawn before it is picked: a line from each model that
// would attack to the closest model it can see of its target, amber at the unit clicked and the enemy's colour at any
// other, with that other target ringed (the review's finding 5: the rest of the unit can fire elsewhere).
std::optional<core::SightLine> App::shot_line(const core::GameState& gs, core::ModelId model, core::UnitId target,
                                              bool needs_sight) {
    const core::Model* from = core::find_model(gs, model);
    const core::Unit* unit = gs.find_unit(target);
    if (from == nullptr || unit == nullptr || unit->models.empty()) return std::nullopt;
    if (needs_sight) {
        // D-190 part 27: a line of sight the model has, not one through a wall.
        if (const auto sight = preview_sight_.between(gs, model, target)) return sight;
    }
    core::SightLine line{from->position, unit->models.front().position};
    float best = std::numeric_limits<float>::max();
    for (const core::Model& m : unit->models) {
        const float d = core::centre_distance(from->position, m.position);
        if (d < best) {
            best = d;
            line.to = m.position;
        }
    }
    return line;
}

void App::draw_fire_preview(const core::GameState& gs) {
    if (firing_plan_shown()) {  // D-190 part 29: the plan's own lines
        draw_firing_lines(gs);
        return;
    }
    // The choice under the mouse, else the one Fire makes.
    const std::optional<std::size_t> shown = menu_hovered_ ? menu_hovered_ : menu_focus_;
    if (!shown || *shown >= menu_.size()) {
        preview_sight_.clear();  // kept for one look at the menu: models move between two
        return;
    }
    const MenuEntry& entry = menu_[*shown];
    if (entry.cancel) return;
    const std::vector<FireLine> lines = fire_lines(gs, entry.action);
    if (lines.empty()) return;
    draw_missile_aim(gs, entry.action);  // M211b (D-244): its circle and the units in it
    const float s = ui_scale();
    const Color here{227, 166, 60, 235};
    const Color other{208, 88, 60, 235};
    std::vector<core::UnitId> others;
    const bool fight = std::holds_alternative<core::action::Fight>(entry.action);
    for (const FireLine& l : lines) {
        if (l.marker) continue;  // draw_missile_aim's
        const std::optional<core::SightLine> line = shot_line(gs, l.model, l.target, !fight);
        if (!line) continue;
        const bool at_clicked = !entry.target || l.target == *entry.target;
        if (!at_clicked && std::find(others.begin(), others.end(), l.target) == others.end()) others.push_back(l.target);
        DrawLineEx(camera_.to_screen(line->from), camera_.to_screen(line->to), 2.0f * s, at_clicked ? here : other);
    }
    for (const core::UnitId id : others) outline_unit(gs, id, other);
}

// M211b (D-244): the Deathstrike's marker (D-240): the 6" its missile reaches and the units in it, faint while it only
// stands there, strong while it is being placed (`v.placing`: under the mouse, with the marker itself) or fired.
void App::draw_warhead(const core::GameState& gs, const WarheadView& v, bool strong) {
    const float s = ui_scale();
    const Vector2 c = camera_.to_screen(v.at);
    const float r = camera_.to_px(v.radius_mm);
    DrawCircleV(c, r, ColorAlpha(kMissileReach, strong ? 0.16f : 0.07f));
    if (strong) {
        DrawRing(c, r - 2.5f * s, r, 0.0f, 360.0f, 72, kMissileReach);
    } else {
        constexpr int kDashes = 60;
        for (int i = 0; i < kDashes; i += 2) {
            const float a = 360.0f * static_cast<float>(i) / kDashes;
            DrawRing(c, r - 1.5f * s, r, a, a + 360.0f / kDashes, 4, ColorAlpha(kMissileReach, 0.8f));
        }
    }
    if (v.placing) {
        const float m = camera_.to_px(0.5f * kTargetMarkerMm);
        DrawCircleV(c, m, ColorAlpha(side_color(v.side), 0.45f));
        DrawRing(c, std::max(0.0f, m - 2.0f * s), m, 0.0f, 360.0f, 48, RAYWHITE);
        DrawLineEx(Vector2{c.x - m, c.y}, Vector2{c.x + m, c.y}, 1.5f * s, RAYWHITE);
        DrawLineEx(Vector2{c.x, c.y - m}, Vector2{c.x, c.y + m}, 1.5f * s, RAYWHITE);
    }
    // The units it would hit: the missile's own side's washed and ringed in red (a loss, whoever looks at it); the enemy's
    // ringed in amber. While it only stands there, a dot on each model instead of a ring.
    const auto mark = [&](const std::vector<core::UnitId>& units, Color colour, bool own) {
        for (const core::UnitId id : units) {
            if (strong) {
                if (own) {
                    for (const core::Model& m : gs.find_unit(id)->models) {
                        fill_base(camera_, core::pose_of(m), ColorAlpha(colour, 0.45f));
                    }
                }
                outline_unit(gs, id, colour);
                continue;
            }
            for (const core::Model& m : gs.find_unit(id)->models) {
                DrawCircleV(camera_.to_screen(m.position), 3.5f * s, BLACK);
                DrawCircleV(camera_.to_screen(m.position), 2.5f * s, colour);
            }
        }
    };
    mark(v.enemies, Color{227, 166, 60, 255}, false);
    mark(v.own, Color{255, 90, 90, 255}, true);
    if (v.placing) return;
    // Whose marker it is, on a plate across the circle's top edge: clear of the models round the marker itself.
    const std::string label = "Target marker: " + unit_display_name(gs, v.unit);
    const int size = static_cast<int>(std::lround(12.0f * s));
    const float pad = 4.0f * s;
    const float w = static_cast<float>(board_text_width(label.c_str(), size)) + 2.0f * pad;
    const float h = static_cast<float>(size) + pad;
    const Rectangle field = camera_.to_screen(core::Rect{0.0f, 0.0f, gs.battlefield.width_mm, gs.battlefield.depth_mm});
    const Rectangle plate{std::max(field.x, std::min(c.x - 0.5f * w, field.x + field.width - w)),
                          std::max(field.y, c.y - r - 0.5f * h), w, h};
    DrawRectangleRec(plate, Color{24, 25, 28, 235});  // board_view.cpp's label plate
    DrawRectangleLinesEx(plate, 1.0f, side_color(v.side));
    board_text(label.c_str(), static_cast<int>(std::lround(plate.x + pad)),
               static_cast<int>(std::lround(plate.y + 0.5f * pad)), size, RAYWHITE);
}

void App::draw_missile_aim(const core::GameState& gs, const core::GameAction& action) {
    const std::optional<WarheadView> missile = warhead_shot(gs, action);
    if (!missile) return;
    draw_warhead(gs, *missile, true);
    for (const FireLine& l : fire_lines(gs, action)) {
        const core::Model* from = l.marker ? core::find_model(gs, l.model) : nullptr;
        if (from == nullptr) continue;
        DrawLineEx(camera_.to_screen(from->position), camera_.to_screen(*l.marker), 2.0f * ui_scale(), Color{227, 166, 60, 235});
    }
}

void App::outline_unit(const core::GameState& gs, core::UnitId id, Color colour) {
    if (const core::Unit* u = gs.find_unit(id)) {
        for (const core::Model& m : u->models) {
            if (m.base.shape != core::BaseShape::Round) {  // D-074 part 3: round the oval at its facing
                draw_base_outline(camera_, core::pose_of(m), 3.25f * ui_scale(), 2.5f * ui_scale(), colour);
                continue;
            }
            const float r = camera_.to_px(m.base.diameter_mm * 0.5f) + 3.0f * ui_scale();
            DrawRing(camera_.to_screen(m.position), r - ui_scale(), r + 1.5f * ui_scale(), 0.0f, 360.0f, 48,
                     colour);
        }
    }
}

void App::draw_highlights(const core::GameState& gs) {
    if (board_.actor() && !moving_unit()) outline_unit(gs, *board_.actor(), Color{227, 166, 60, 255});
    // D-190 part 27: the units the action button under the mouse names, in any decision.
    if (session_ && session_->pending() && !bot_deciding()) {
        for (const core::UnitId id : panel_.hovered_units()) outline_unit(gs, id, Color{255, 214, 120, 255});
    }
    if (list_hovered_unit_) outline_unit(gs, *list_hovered_unit_, Color{255, 214, 120, 255});  // the army list's row
    // Both are set again when the panels are drawn after the board: one that isn't drawn leaves no ring behind.
    panel_.clear_hovered_units();
    list_hovered_unit_.reset();
    // M96 (D-097): a human's window that follows no roll: the units its buttons offer, outlined in gold (the hovered
    // button's brighter), so "Termagants 2" can be found on the board.
    if (human_window_waiting()) {
        if (StratagemPicks* picks = panel_.stratagem_picks(*session_); picks != nullptr && picks->reaction_window()) {
            const std::optional<core::UnitId> hovered = panel_.hovered_reaction_unit();
            for (const ReactionChoice& c : picks->reactions(gs)) {
                outline_unit(gs, c.unit, hovered == c.unit ? Color{227, 166, 60, 255} : Color{227, 166, 60, 120});
            }
        }
    } else if (session_ && session_->pending() && !bot_deciding()) {
        const core::DecisionKind& kind = session_->pending()->kind;
        // M97 (D-099): an Explosives button hovered at the Shoot step: its unit in gold; D-190 part 25: a row of "Who can
        // charge" too.
        if (const auto hovered = panel_.hovered_reaction_unit();
            hovered && (std::holds_alternative<core::decision::Shoot>(kind) ||
                        std::holds_alternative<core::decision::Charge>(kind))) {
            outline_unit(gs, *hovered, Color{227, 166, 60, 255});
        }
        // D-190 part 26: the unit picked to charge, and the enemies its charge could be at (the ones 2D6 can reach).
        if (const ChargeCard* c = panel_.picked_charge(); c != nullptr && std::holds_alternative<core::decision::Charge>(kind)) {
            outline_unit(gs, c->unit, Color{227, 166, 60, 255});
            for (const ChargeOption& o : c->options) {
                if (o.percent > 0) outline_unit(gs, o.target, Color{236, 230, 214, 200});
            }
        }
        // M97 (D-099): the selection's button hovered: the enemy unit in gold, and the model with a gold ring.
        if (const auto& e = panel_.hovered_effect(); e && std::holds_alternative<core::decision::SelectModelAndEnemy>(kind)) {
            outline_unit(gs, e->enemy, Color{227, 166, 60, 255});
            if (const core::Model* m = core::find_model(gs, e->model)) {
                draw_base_outline(camera_, core::pose_of(*m), 3.75f * ui_scale(), 3.5f * ui_scale(),
                                  Color{227, 166, 60, 255});
            }
        }
    }
}

void App::draw_target_line(const core::GameState& gs) {
    // D-029: while picking a target, a line from the acting unit to the cursor; once one is picked, the lines of sight of
    // the choice (draw_fire_preview) take its place: this one can cross a wall.
    if (menu_focus_ && *menu_focus_ < menu_.size()) return;
    if (board_.picking_target() && board_.actor()) {
        if (const core::Unit* u = gs.find_unit(*board_.actor()); u != nullptr && !u->models.empty()) {
            float x = 0, y = 0;
            for (const core::Model& m : u->models) {
                x += m.position.x;
                y += m.position.y;
            }
            const float n = static_cast<float>(u->models.size());
            const bool menu_open = !menu_.empty() && menu_anchor_.has_value();
            const Vector2 mouse = menu_open ? camera_.to_screen(*menu_anchor_) : GetMousePosition();
            const float s = ui_scale();
            // Look A part 9 (D-190): only over the board (not into the panels, nor to a menu's anchor panned off it),
            // and no words at the cursor: the bar under the board says what to do.
            if (!CheckCollisionPointRec(mouse, board_area())) return;
            DrawLineEx(camera_.to_screen(x / n, y / n), mouse, 2.5f * s, Color{227, 166, 60, 200});
        }
    }
}

void App::draw_chosen_models(const core::GameState& gs) {
    // D-100 (M98): the model chosen at 15.05 / 15.06's selection: filled and ringed in gold, outside the unit's
    // selection rings (D-042's red ring and cross mean removal).
    if (const auto chosen = board_.effect_model()) {
        if (const core::Model* m = core::find_model(gs, *chosen)) {
            fill_base(camera_, core::pose_of(*m), Color{227, 166, 60, 120});
            draw_base_outline(camera_, core::pose_of(*m), 6.5f * ui_scale(), 3.0f * ui_scale(),
                              Color{227, 166, 60, 255});
        }
    }
    // D-042: the model chosen for removal (coherency).
    if (const auto chosen = board_.chosen_model()) {
        if (const core::Model* m = core::find_model(gs, *chosen); m != nullptr && m->base.shape != core::BaseShape::Round) {
            // D-074 part 3: the ring and the cross at the oval's facing.
            draw_base_outline(camera_, core::pose_of(*m), 3.75f * ui_scale(), 3.5f * ui_scale(),
                              Color{255, 90, 90, 255});
            draw_base_cross(camera_, core::pose_of(*m), 3.0f * ui_scale(), Color{255, 90, 90, 230});
        } else if (m != nullptr) {
            const float r = camera_.to_px(m->base.diameter_mm * 0.5f) + 3.0f * ui_scale();
            DrawRing(camera_.to_screen(m->position), r - ui_scale(), r + 2.5f * ui_scale(), 0.0f, 360.0f, 48,
                     Color{255, 90, 90, 255});
            DrawLineEx(camera_.to_screen(m->position.x - m->base.diameter_mm * 0.35f, m->position.y - m->base.diameter_mm * 0.35f),
                       camera_.to_screen(m->position.x + m->base.diameter_mm * 0.35f, m->position.y + m->base.diameter_mm * 0.35f),
                       3.0f * ui_scale(), Color{255, 90, 90, 230});
            DrawLineEx(camera_.to_screen(m->position.x - m->base.diameter_mm * 0.35f, m->position.y + m->base.diameter_mm * 0.35f),
                       camera_.to_screen(m->position.x + m->base.diameter_mm * 0.35f, m->position.y - m->base.diameter_mm * 0.35f),
                       3.0f * ui_scale(), Color{255, 90, 90, 230});
        }
    }
}

void App::draw_casualty_marks(const core::GameState& gs) {
    // D-051: what the casualty picks so far do: a red ring and cross for a model that dies, an orange ring
    // for one that only loses wounds, with the wounds lost beside it.
    if (const CasualtyPicks* picks = board_.casualty_picks()) {
        const float s = ui_scale();
        for (const CasualtyMark& mark : picks->marks()) {
            const core::Model* m = core::find_model(gs, mark.model);
            if (m == nullptr) continue;
            const Color colour = mark.destroyed ? Color{255, 90, 90, 255} : Color{255, 170, 60, 255};
            const Vector2 c = camera_.to_screen(m->position);
            const bool oval = m->base.shape != core::BaseShape::Round;
            // D-074 part 3: an oval's ring at its facing; the text beside its widest extent.
            const float r = camera_.to_px(oval ? core::circumscribed_radius(m->base) : m->base.diameter_mm * 0.5f) +
                            3.0f * s;
            // D-069: a provisional mark (reached only after an earlier random roll) has a thin ring.
            if (oval) {
                draw_base_outline(camera_, core::pose_of(*m), 3.0f * s + (mark.provisional ? 0.5f : 1.5f) * s - 0.5f * s,
                                  (mark.provisional ? 1.5f : 3.5f) * s, colour);
            } else {
                DrawRing(c, r - s, r + (mark.provisional ? 0.5f : 2.5f) * s, 0.0f, 360.0f, 48, colour);
            }
            if (mark.destroyed && oval) {
                draw_base_cross(camera_, core::pose_of(*m), 6.0f * s, BLACK);
                draw_base_cross(camera_, core::pose_of(*m), 3.0f * s, colour);
            } else if (mark.destroyed) {
                // A black outline under the red cross, so it shows on red (Termagant) bases too.
                const float k = m->base.diameter_mm * 0.35f;
                const Vector2 a0 = camera_.to_screen(m->position.x - k, m->position.y - k);
                const Vector2 a1 = camera_.to_screen(m->position.x + k, m->position.y + k);
                const Vector2 b0 = camera_.to_screen(m->position.x - k, m->position.y + k);
                const Vector2 b1 = camera_.to_screen(m->position.x + k, m->position.y - k);
                DrawLineEx(a0, a1, 6.0f * s, BLACK);
                DrawLineEx(b0, b1, 6.0f * s, BLACK);
                DrawLineEx(a0, a1, 3.0f * s, colour);
                DrawLineEx(b0, b1, 3.0f * s, colour);
            }
            // D-069: "-7?" is the most a random D can do (the preview's stand-in).
            const std::string text = "-" + std::to_string(mark.wounds_lost) + (mark.stand_in ? "?" : "");
            const int tx = static_cast<int>(c.x + r + 2.0f * s);
            const int ty = static_cast<int>(c.y - r);
            const int size = static_cast<int>(kRulerText * s);
            board_text(text.c_str(), tx + 1, ty + 1, size, BLACK);  // shadow, for the same reason
            board_text(text.c_str(), tx, ty, size, colour);
        }
    }
}

void App::draw_selection(const core::GameState& gs) {
    if (!selected_unit_) return;
    if (const core::Unit* u = gs.find_unit(*selected_unit_)) {
        for (const core::Model& m : u->models) {
            const bool chosen = selected_model_ == m.id;
            if (m.base.shape != core::BaseShape::Round) {  // D-074 part 3: at its facing
                draw_base_outline(camera_, core::pose_of(m), 3.0f, 1.0f, chosen ? Color{227, 166, 60, 255} : WHITE);
                if (chosen) draw_base_outline(camera_, core::pose_of(m), 5.0f, 1.0f, Color{227, 166, 60, 255});
                continue;
            }
            const float r = camera_.to_px(m.base.diameter_mm * 0.5f) + 3.0f;
            DrawCircleLinesV(camera_.to_screen(m.position), r, chosen ? Color{227, 166, 60, 255} : WHITE);
            if (chosen) DrawCircleLinesV(camera_.to_screen(m.position), r + 2.0f, Color{227, 166, 60, 255});
        }
    }
}

void App::draw_move_in_progress(const core::GameState& gs) {
    if (const core::Unit* u = gs.flow.move ? gs.find_unit(gs.flow.move->unit) : nullptr) {  // M76 audit: checked
        for (const core::Model& m : u->models) {
            const std::vector<core::Position> path = model_path(gs, m.id);
            if (path.size() < 2) continue;
            if (m.base.shape != core::BaseShape::Round) {  // D-074 part 3: where it started, at its start facing
                const core::BasePose was{path.front(), m.base, core::move_start_facing_deg(gs, m.id).value_or(0.0f)};
                fill_base(camera_, was, Color{255, 255, 255, 40});
                draw_base_outline(camera_, was, 0.0f, 1.0f, Color{255, 255, 255, 140});
            } else {
                const float r = camera_.to_px(m.base.diameter_mm * 0.5f);
                DrawCircleV(camera_.to_screen(path.front()), r, Color{255, 255, 255, 40});
                DrawCircleLinesV(camera_.to_screen(path.front()), r, Color{255, 255, 255, 140});
            }
            for (std::size_t i = 1; i < path.size(); ++i) {
                DrawLineEx(camera_.to_screen(path[i - 1]), camera_.to_screen(path[i]), 2.0f,
                           Color{255, 255, 255, 160});
            }
        }
    }
    if (const auto handle = unit_handle_screen()) {
        const Vector2 h = *handle;
        DrawPoly(h, 4, kHandlePx * ui_scale(), 45.0f, Color{227, 166, 60, 230});
        DrawPolyLines(h, 4, kHandlePx * ui_scale(), 45.0f, BLACK);
    }
}

void App::draw_drag_preview(const core::GameState& gs) {
    if (!drag_) return;
    const Vector2 cursor = camera_.to_screen(drag_->current);
    const Vector2 dropped = camera_.to_screen(drag_->drop);
    // D-052: a red ghost when the fix found no spot for a refused drop.
    const Color ghost = drag_->refused ? Color{230, 60, 60, 110} : Color{255, 255, 255, 70};
    if (drag_->whole_unit) {
        const float dx = drag_->drop.x - drag_->grab.x;
        const float dy = drag_->drop.y - drag_->grab.y;
        const core::Unit* u = gs.find_unit(drag_->unit);
        std::optional<Ruler> worst;
        for (const core::Model& m : u != nullptr ? u->models : std::vector<core::Model>{}) {  // M76 audit
            const core::Position to{m.position.x + dx, m.position.y + dy, 0.0f};
            draw_path_to(gs, m, camera_.to_screen(to), Color{255, 255, 255, 160});
            fill_base(camera_, core::BasePose{to, m.base, m.facing_deg}, Color{255, 255, 255, 60});
            const auto r = ruler(gs, m.id, to);
            if (r && (!worst || r->moved_mm > worst->moved_mm)) worst = r;
        }
        draw_ruler(cursor, worst);
    } else {
        const core::Model* m = nullptr;
        if (const core::Unit* u = gs.find_unit(drag_->unit)) {  // M76 audit: checked
            for (const core::Model& x : u->models) {
                if (x.id == drag_->model) m = &x;
            }
        }
        if (m != nullptr) {
            // D-075: the model keeps its grab offset; the raw drop (before a fix) is there, not at the cursor.
            const core::Position target = drag_drop(drag_->model_at_grab, drag_->grab, drag_->current);
            const Vector2 aimed = camera_.to_screen(target);
            draw_path_to(gs, *m, dropped, Color{227, 166, 60, 255});
            const core::BasePose ghost_pose{drag_->drop, m->base, drag_->can_turn ? drag_->facing : 0.0f};
            if (drag_->turned()) {
                // D-074 part 3 (03.01): the turn preview: the area the turn sweeps where it is made (at the
                // line's start, or at its end when only move-then-turn is accepted), and the footprint at the
                // new facing.
                const TurnedDrop how = turned_drop(gs, m->id, drag_->drop, drag_->facing);
                const core::Position pivot = how.how == TurnedDrop::How::MoveThenTurn ? drag_->drop : m->position;
                draw_world_loop(camera_,
                                turn_swept_outline(m->base, pivot, drag_->start_facing, drag_->facing),
                                1.5f * ui_scale(), Color{255, 220, 80, 150});
                draw_base_outline(camera_, core::BasePose{pivot, m->base, drag_->start_facing}, 0.0f, 1.0f,
                                  Color{255, 255, 255, 90});
            }
            fill_base(camera_, ghost_pose, ghost);
            if (drag_->can_turn) draw_base_outline(camera_, ghost_pose, 0.0f, 1.5f * ui_scale(), Color{227, 166, 60, 255});
            draw_ruler(cursor, ruler(gs, m->id, drag_->drop,
                                     drag_->can_turn ? std::optional<float>(drag_->facing) : std::nullopt));
            if (drag_->can_turn) draw_turn_hint(cursor);  // D-181 (item 19)
            if (drag_->fixed) {
                draw_base_outline(camera_, core::BasePose{target, m->base, ghost_pose.facing_deg}, 0.0f, 1.0f,
                                  kFixCue);
                DrawLineEx(aimed, dropped, 1.5f * ui_scale(), kFixCue);
                DrawCircleLinesV(aimed, 4.0f * ui_scale(), kFixCue);
            }
        }
    }
    // D-052: the cursor and where the fixed drop will go (the whole unit's handle).
    if (drag_->fixed && drag_->whole_unit) {
        DrawLineEx(cursor, dropped, 1.5f * ui_scale(), kFixCue);
        DrawCircleLinesV(cursor, 4.0f * ui_scale(), kFixCue);
    }
}

}  // namespace wh40k::client::app
