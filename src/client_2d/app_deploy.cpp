// App's hand deployment (M76, D-082 part 2). D-024: the client reads core and changes the game only through
// GameSession.

#include "app.hpp"

namespace wh40k::client::app {

bool App::deploying_human() const {
    if (!(mode_ == Mode::Play && session_ && session_->pending() && !board_waits())) return false;
    const core::DecisionKind& k = session_->pending()->kind;
    if (std::holds_alternative<core::decision::DeployUnits>(k)) return true;
    // M110 (D-112): a unit from strategic reserves being set up by hand (its "by hand" button opened the editor): an
    // ingress move in Move Units (20.04) or for 15.07 Rapid Ingress, or 24.31's set-up before the battle.
    const bool reserves_decision = std::holds_alternative<core::decision::MoveUnits>(k) ||
                                   std::holds_alternative<core::decision::IngressMove>(k) ||
                                   std::holds_alternative<core::decision::PreBattleAbilities>(k);
    if (reserves_decision && deploy_plan_ && deploy_plan_->side() == session_->pending()->side &&
        core::find_in_reserves(session_->state(), deploy_plan_->unit()) != nullptr) {
        return true;
    }
    // M168b (D-175): a unit a rule sets up, placed by hand (its "by hand" button opened the editor).
    if (const auto* r = std::get_if<core::decision::SetUpByRule>(&k)) {
        return deploy_plan_ && deploy_plan_->side() == session_->pending()->side && deploy_plan_->unit() == r->unit;
    }
    // M111 (D-113): a disembarking unit set up by hand (its "by hand" button opened the editor), 18.04 / 18.05.
    const bool disembark_decision = std::holds_alternative<core::decision::DisembarkSetUp>(k) ||
                                    std::holds_alternative<core::decision::EmergencyDisembark>(k);
    return disembark_decision && deploy_plan_ && deploy_plan_->side() == session_->pending()->side &&
           core::find_embarked(session_->state(), deploy_plan_->unit()) != nullptr;
}

PlacingView App::placing_view() {
    PlacingView out;
    if (!deploying_human() || !deploy_plan_) {
        arrival_key_.reset();
        arrival_area_.clear();
        return out;
    }
    out.side = session_->pending()->side;
    if (const std::optional<DeployPlan> shown = deploy_preview()) {
        for (const DeployPlan::Placed& p : shown->models()) out.bases.push_back(p.pose());
    }
    // Measured once a step and unit: it looks at every quarter inch of the battlefield.
    const std::tuple<std::size_t, std::uint64_t, std::uint32_t> key{session_->history().size(), generation_,
                                                                   deploy_plan_->unit().v};
    if (arrival_key_ != key) {
        arrival_area_ = arrival_area(state(), deploy_plan_->unit());
        arrival_key_ = key;
    }
    out.lit = arrival_area_;
    return out;
}

bool App::start_reserves_placement(const std::vector<core::GameAction>& actions) {
    if (actions.size() != 1 || !session_) return false;
    const auto* d = std::get_if<core::action::DeployUnit>(&actions.front());
    if (d == nullptr || !d->models.empty()) return false;
    // M111 (D-113): or a disembarking unit (18.04, 18.05); M168b (D-175): or a unit a rule sets up.
    const auto* by_rule = std::get_if<core::decision::SetUpByRule>(&session_->pending()->kind);
    if (core::find_in_reserves(session_->state(), d->unit) == nullptr &&
        core::find_embarked(session_->state(), d->unit) == nullptr && (by_rule == nullptr || by_rule->unit != d->unit)) {
        return false;
    }
    std::optional<DeployPlan> p = DeployPlan::start(session_->state(), d->unit);
    if (!p) return false;
    deploy_drag_.reset();
    deploy_plan_ = std::move(p);
    reasons_.clear();
    return true;
}

void App::reset_deployment_editor() {
    deploy_plan_.reset();
    deploy_drag_.reset();
    deploy_check_.reset();
    resume_deploy_.reset();
    auto_deploy_ = {false, false};
}

void App::sync_deploy_plan() {
    deploy_drag_.reset();
    if (!deploying_human() || !std::holds_alternative<core::decision::DeployUnits>(session_->pending()->kind)) {
        // M110 (D-112): a placement from strategic reserves ends with the decision it was opened in.
        deploy_plan_.reset();
        resume_deploy_.reset();
        // D-190 part 39: a unit getting out of its TRANSPORT is placed at once, by hand; Esc shows the other answers.
        if (mode_ == Mode::Play && session_ && session_->pending() && !board_waits()) {
            if (const auto* d = std::get_if<core::decision::DisembarkSetUp>(&session_->pending()->kind)) {
                deploy_plan_ = DeployPlan::start(session_->state(), d->unit);
            }
        }
        return;
    }
    const core::GameState& gs = session_->state();
    const core::Side side = session_->pending()->side;
    std::optional<DeployPlan> plan;
    if (resume_deploy_) {
        if (const core::Unit* u = core::find_undeployed(gs, resume_deploy_->unit); u != nullptr && u->side == side) {
            plan = DeployPlan::from_action(gs, *resume_deploy_);
        }
        resume_deploy_.reset();
    }
    if (!plan && deploy_plan_ && deploy_plan_->side() == side &&
        core::find_undeployed(gs, deploy_plan_->unit()) != nullptr) {
        plan = deploy_plan_;
    }
    if (!plan) {
        // D-190 part 31 (Joe's playtest): with a choice of units the panel asks which one is next.
        if (const std::optional<core::UnitId> only = only_undeployed(gs, side)) plan = DeployPlan::start(gs, *only);
    }
    deploy_plan_ = std::move(plan);
    // --deploy-unit: once, in the first set-up decision of that unit's side.
    if (cli_deploy_) {
        const core::UnitId id{cli_deploy_->unit};
        if (const core::Unit* u = core::find_undeployed(gs, id); u != nullptr && u->side == side) {
            if (std::optional<DeployPlan> p = DeployPlan::start(gs, id)) {
                p->translate(core::inches_to_mm(cli_deploy_->dx_in), core::inches_to_mm(cli_deploy_->dy_in));
                if (cli_deploy_->model) {
                    (void)p->move_model(core::ModelId{*cli_deploy_->model},
                                        core::Position{core::inches_to_mm(cli_deploy_->x_in),
                                                       core::inches_to_mm(cli_deploy_->y_in), 0.0f});
                }
                deploy_plan_ = std::move(p);
            }
            cli_deploy_.reset();
        }
    }
}

void App::choose_deploy_unit(core::UnitId unit) {
    if (!deploying_human() || (deploy_plan_ && deploy_plan_->unit() == unit)) return;
    std::optional<DeployPlan> p = DeployPlan::start(session_->state(), unit);
    if (!p || p->side() != session_->pending()->side) return;
    deploy_drag_.reset();
    deploy_plan_ = std::move(p);
    reasons_.clear();
}

void App::apply_deploy_drag(DeployPlan& plan, const DeployDrag& d, const core::Position& cursor) {
    if (d.whole_unit) {
        plan.rotate_block(d.turn_deg);
        plan.translate(cursor.x - d.grab.x, cursor.y - d.grab.y);
    } else {
        (void)plan.move_model(d.model, drag_drop(d.model_at_grab, d.grab, cursor));  // D-075: the grab offset
        (void)plan.turn_model(d.model, d.turn_deg);
    }
}

std::optional<DeployPlan> App::deploy_preview() const {
    if (!deploying_human() || !deploy_plan_) return std::nullopt;
    DeployPlan p = *deploy_plan_;
    if (deploy_drag_) apply_deploy_drag(p, *deploy_drag_, deploy_drag_->current);
    return p;
}

auto App::deploy_check(const DeployPlan& plan) -> const DeployCheck& {
    const std::size_t step = session_->history().size();
    if (!deploy_check_ || deploy_check_->generation != generation_ || deploy_check_->step != step ||
        !(deploy_check_->plan == plan)) {
        DeployCheck c;
        c.generation = generation_;
        c.step = step;
        c.plan = plan;
        c.problems = plan.problems(session_->state());
        c.at_fault = models_at_fault(c.problems);
        deploy_check_ = std::move(c);
    }
    return *deploy_check_;
}

std::optional<core::ModelId> App::ghost_model_at(Vector2 screen) const {
    if (!deploying_human() || !deploy_plan_) return std::nullopt;
    return deploy_plan_->model_at(camera_.to_world(screen));
}

bool App::on_ghost_handle(Vector2 screen) const {
    return deploying_human() && deploy_plan_ &&
           distance_px(camera_.to_screen(deploy_plan_->centre()), screen) <= kHandlePx * ui_scale();
}

bool App::deploy_press(Vector2 mouse) {
    const bool handle = on_ghost_handle(mouse);
    const std::optional<core::ModelId> model = ghost_model_at(mouse);
    if (!handle && !model) return false;
    const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    DeployDrag d;
    d.grab = camera_.to_world(mouse);
    d.current = d.grab;
    d.grab_screen = mouse;
    const DeployPlan::Placed* p = model ? deploy_plan_->find(*model) : nullptr;
    if (p != nullptr && shift && !handle) {
        d.whole_unit = false;
        d.model = p->model;
        d.model_at_grab = p->position;
        d.can_turn = p->base.shape != core::BaseShape::Round;  // D-074: an oval can be turned
    } else {
        d.whole_unit = true;
        d.can_turn = true;  // the whole block turns round its centre
    }
    deploy_drag_ = d;
    clear_selection();
    return true;
}

void App::deploy_release(Vector2 mouse) {
    const DeployDrag d = *deploy_drag_;
    deploy_drag_.reset();
    if (!deploy_plan_) return;
    const bool moved = distance_px(d.grab_screen, mouse) >= kDragThresholdPx * ui_scale();
    if (!moved && d.turn_deg == 0.0f) return;
    apply_deploy_drag(*deploy_plan_, d, moved ? d.current : d.grab);
    reasons_.clear();
}

void App::turn_deploy_drag(float deg) {
    if (deploy_drag_ && deploy_drag_->can_turn) deploy_drag_->turn_deg = core::normalise_facing_deg(deploy_drag_->turn_deg + deg);
}

void App::place_deploy() {
    if (!deploying_human() || !deploy_plan_ || deploy_drag_) return;
    const DeployCheck& c = deploy_check(*deploy_plan_);
    if (!c.problems.empty()) {
        reasons_.clear();
        for (const core::SetUpProblem& p : c.problems) reasons_.push_back(p.reason);
        return;
    }
    if (submit(deploy_plan_->action())) status_ = "Set up " + unit_display_name(session_->state(), deploy_plan_->unit()) + ".";
}

}  // namespace wh40k::client::app
