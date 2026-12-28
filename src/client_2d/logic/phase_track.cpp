#include "phase_track.hpp"

#include "session.hpp"

#include <array>
#include <cctype>

#include "core/engine/engine.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/securing.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/objectives.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/state/transports.hpp"
#include "unit_style.hpp"
#include "dice_cards.hpp"

namespace wh40k::client {

std::string spaced(std::string_view camel_case) {
    std::string out;
    for (std::size_t i = 0; i < camel_case.size(); ++i) {
        const char c = camel_case[i];
        if (i > 0 && std::isupper(static_cast<unsigned char>(c)) != 0) out += ' ';
        out += c;
    }
    return out;
}

PhaseTrack phase_track(const core::GameState& state) {
    PhaseTrack t;
    t.round = state.flow.battle_round;
    t.rounds = state.battle_rounds;
    const core::Stage stage = state.flow.stage;
    if (state.result) {
        t.result = state.result->reason;
        return t;
    }
    // D-081: the deployment step is nobody's turn either (01.03); it comes before battle round 1.
    t.deploying = stage == core::Stage::Deploy || stage == core::Stage::Redeploy;  // M150 (D-152): step 9 too
    t.pre_battle = stage == core::Stage::PreBattle;  // D-108: nobody's turn either
    // D-281: the mission pack's roll-offs and secondaries (battle round 0) are nobody's turn either ("Battle round 0
    // of 5", "Side A's turn" before).
    t.before_battle = state.flow.battle_round == 0 && !t.deploying && !t.pre_battle;
    const bool between_turns = stage == core::Stage::NotStarted || stage == core::Stage::StartOfBattleRound ||
                               stage == core::Stage::EndOfBattleRound || stage == core::Stage::GameOver ||
                               t.deploying || t.pre_battle || t.before_battle;
    if (!between_turns) t.turn = core::turn_side(state);
    const core::Phase phase = core::phase_of(stage);
    for (std::size_t i = 0; i < kTurnPhases.size(); ++i) {
        if (kTurnPhases[i] == phase) t.phase_index = i;
    }
    // D-281: "Start of Battle Round", as the rules name the step ("Start Of Battle Round" before).
    std::string step = spaced(core::stage_name(stage));
    for (std::size_t at = step.find(" Of "); at != std::string::npos; at = step.find(" Of ", at)) step[at + 1] = 'o';
    t.step = step + " (" + std::string(core::stage_rule(stage)) + ")";
    if (state.pending && (!t.turn || state.pending->side != *t.turn)) t.waiting_for = state.pending->side;
    return t;
}

std::string round_text(const PhaseTrack& t) {
    const std::string of = " of " + std::to_string(t.rounds);
    if (t.deploying) return "Deployment (before battle round 1" + of + ")";                          // D-081
    if (t.pre_battle) return "Resolve Pre-battle Abilities (before battle round 1" + of + ")";  // D-108
    if (t.before_battle) return "Before the battle (" + std::to_string(t.rounds) + " battle rounds)";  // D-281
    return "Battle round " + std::to_string(t.round) + of;
}

std::optional<GameOverText> game_over_text(const core::GameState& state) {
    if (!state.result) return std::nullopt;
    GameOverText t;
    t.reason = plain_text_codes(state.result->reason);  // D-185: no rule code ("D-007: every enemy unit ...")
    t.winner = state.result->winner;
    if (t.winner) {
        t.title = std::string(*t.winner == core::Side::A ? "Side A" : "Side B") + " (" + state.side(*t.winner).name +
                  ") wins!";
    } else {
        t.title = "Draw";
    }
    if (state.mission) {
        // D-084: the VP the result was decided on; after a wipe-out (D-007) the VP as the game ended.
        const core::VpTally vp = state.result->vp ? *state.result->vp : core::vp_tally(state);
        const auto one = [&](core::Side s) {
            const std::size_t i = core::side_index(s);
            // M133 (D-135): the mission cards' VP too, when there are any (as the result's reason).
            const std::string cards = vp.cards[0] != 0 || vp.cards[1] != 0
                                          ? " + " + std::to_string(vp.cards[i]) + " from mission cards"
                                          : std::string();
            return std::string(s == core::Side::A ? "Side A (" : "Side B (") + state.side(s).name + ") " +
                   std::to_string(vp.total[i]) + " (" + std::to_string(vp.objectives[i]) + " objectives + " +
                   std::to_string(vp.kills[i]) + " kills" + cards + ")";
        };
        t.vp = "Victory points: " + one(core::Side::A) + ", " + one(core::Side::B);
    }
    if (state.result_rule == core::ResultRule::PointsDestroyed || state.result_rule == core::ResultRule::Mission) {
        // D-076: the totals the result was decided on; after a wipe-out (D-007) the totals as the game ended.
        const core::PointsTally tally = state.result->points ? *state.result->points : core::points_destroyed(state);
        t.points = "Points destroyed: Side A (" + state.side(core::Side::A).name + ") " + tally.display[0] +
                   ", Side B (" + state.side(core::Side::B).name + ") " + tally.display[1];
    }
    return t;
}

std::optional<std::string> points_destroyed_text(const core::GameState& state) {
    if (state.result_rule != core::ResultRule::PointsDestroyed && state.result_rule != core::ResultRule::Mission) {
        return std::nullopt;
    }
    const core::PointsTally tally = state.result && state.result->points ? *state.result->points
                                                                         : core::points_destroyed(state);
    return "Points destroyed: Side A " + tally.display[0] + ", Side B " + tally.display[1];
}

std::optional<std::array<int, 2>> victory_point_totals(const core::GameState& state) {
    if (!state.mission) return std::nullopt;
    const core::VpTally vp = state.result && state.result->vp ? *state.result->vp : core::vp_tally(state);
    return std::array<int, 2>{vp.total[0], vp.total[1]};
}

std::optional<std::string> victory_points_text(const core::GameState& state) {
    if (!state.mission) return std::nullopt;
    const core::VpTally vp = state.result && state.result->vp ? *state.result->vp : core::vp_tally(state);
    const auto one = [&vp](core::Side s) {
        const std::size_t i = core::side_index(s);
        // M133 (D-135): the mission cards' VP too, when there are any.
        const std::string cards =
            vp.cards[0] != 0 || vp.cards[1] != 0 ? " + " + std::to_string(vp.cards[i]) + " cards" : std::string();
        return std::string(s == core::Side::A ? "Side A " : "Side B ") + std::to_string(vp.total[i]) + " (" +
               std::to_string(vp.objectives[i]) + " + " + std::to_string(vp.kills[i]) + " kills" + cards + ")";
    };
    return "Victory points: " + one(core::Side::A) + ", " + one(core::Side::B);
}

std::vector<ObjectiveMark> objective_marks(const core::GameState& state) {
    std::vector<ObjectiveMark> out;
    if (!state.mission) return out;
    const core::ObjectiveArea* consolidating =
        state.flow.move ? core::move_objective(state, *state.flow.move) : nullptr;
    const std::array<std::optional<std::size_t>, 2> homes{core::home_objective(state, core::Side::A),
                                                         core::home_objective(state, core::Side::B)};
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        const core::ObjectiveArea& a = state.mission->objectives[i];
        ObjectiveMark m;
        m.kind = a.kind;  // M118 (D-120)
        if (homes[0] == i) m.home_of = core::Side::A;
        if (homes[1] == i) m.home_of = core::Side::B;
        m.consolidating = &a == consolidating;
        m.centre = a.centre;
        m.radius_mm = a.diameter_mm * 0.5f;  // a marker's range circle (D-094)
        m.shape = a.shape;                   // M129 (D-131)
        if (a.marker) m.marker_radius_mm = core::kObjectiveMarkerDiameterMm * 0.5f;
        m.controller = a.controller;
        m.secured = a.secured_by.has_value();
        m.name = a.name;
        m.numbers = {a.vp[0], a.vp[1]};
        m.label = a.name + " " + std::to_string(a.vp[0]) + "/" + std::to_string(a.vp[1]);
        if (core::is_mission_pack(state)) {
            // D-181 (item 7): on the mission pack an objective scores through the cards, not its own VP: the label
            // shows each side's level of control on it (14.02), Side A's first.
            const std::array<int, 2> oc = core::level_of_control(state, a);
            m.numbers = oc;
            m.label = a.name + "  OC " + std::to_string(oc[0]) + " / " + std::to_string(oc[1]);
        }
        if (m.secured) m.label += " secured";  // M109 (D-111): 14.03
        out.push_back(std::move(m));
    }
    return out;
}

namespace {

std::string side_label(core::Side s) { return s == core::Side::A ? "Side A" : "Side B"; }

}  // namespace

std::vector<std::string> objective_tooltip(const core::GameState& state, const core::Position& p) {
    std::vector<std::string> out;
    if (!state.mission) return out;
    for (const core::ObjectiveArea& a : state.mission->objectives) {
        if (a.shape) {
            // M129 (D-131): a terrain objective: the point in its polygon.
            if (core::point_shape_signed_distance(core::oval_detail::to_vec(p), *a.shape) > 0.0) continue;
        } else {
            const float dx = p.x - a.centre.x;
            const float dy = p.y - a.centre.y;
            const float r = a.diameter_mm * 0.5f;
            if (dx * dx + dy * dy > r * r) continue;
        }
        std::string line = a.name + ": ";
        if (!a.controller) {
            line += "not controlled";
        } else {
            line += side_label(*a.controller) + " controls it";
            if (a.secured_by) {
                line += ", secured by " + side_label(*a.secured_by) + " (14.03: until " +
                        side_label(core::opponent(*a.secured_by)) +
                        "'s level of control is greater at the end of a phase)";
            }
        }
        out.push_back(std::move(line));
    }
    return out;
}

std::optional<std::string> secured_objectives_text(const core::GameState& state) {
    if (!state.mission) return std::nullopt;
    std::string text;
    for (const core::ObjectiveArea& a : state.mission->objectives) {
        if (!a.secured_by) continue;
        text += (text.empty() ? "Secured: " : ", ") + a.name + " (" + side_label(*a.secured_by) + ")";
    }
    if (text.empty()) return std::nullopt;
    return text;
}

std::optional<std::string> secure_rules_text(const core::GameState& state, const core::Unit& unit) {
    const std::vector<std::size_t> rules = core::unit_secure_rules(state, unit);
    if (rules.empty()) return std::nullopt;
    std::string text = "Secures objectives: ";
    for (std::size_t i = 0; i < rules.size(); ++i) {
        const core::SecureRule& r = state.secure_rules[rules[i]];
        text += (i == 0 ? "" : "; ") + r.name + " (at " + core::secure_rule_timing_text(r) + ")";
    }
    return text + " (14.03)";
}

std::optional<PhaseNotice> phase_notice(const core::GameState& state, core::Side opponent) {
    const core::Phase phase = core::phase_of(state.flow.stage);
    if (phase == core::Phase::None || state.flow.battle_round < 1) return std::nullopt;
    PhaseNotice n;
    n.title = state.side(opponent).name + ": " + std::string(core::phase_name(phase)) + " phase (battle round " +
              std::to_string(state.flow.battle_round) + ")";
    switch (phase) {
        case core::Phase::Command:
            n.body = "Your opponent gains Command points and takes battle-shock tests for the units that need them. "
                     "Mission cards may score now.";
            // M211b (D-244): D-232's Orders, issued in the Command phase.
            if (state.army_rules && !core::side_orders(*state.army_rules, opponent).empty()) {
                n.body += " Its OFFICERs issue Orders to its units: the stratagem drawer (S) lists that side's Orders and "
                          "the units they affect.";
            }
            break;
        case core::Phase::Movement:
            // M182a (D-201, M183's check): 15.08's target is any visible enemy unit within 24", and 15.07 is offered too.
            n.body = "Your opponent moves its units and may bring in reserves. When it has finished moving, you may be "
                     "offered Fire Overwatch (a stratagem: one of your units shoots at a visible enemy unit within "
                     "24\", hitting only on 6s) or Rapid Ingress (a unit in reserves arrives now).";
            break;
        case core::Phase::Shooting:
            n.body = "Your opponent shoots. Each time one of your units is hit and wounded, you roll its saves: the roll "
                     "box shows who is shooting, with which weapon, and what each save needs.";
            break;
        case core::Phase::Charge:
            n.body = "Your opponent declares charges and rolls 2D6 for each. Once its charges are done, you may be "
                     "offered Heroic Intervention (a stratagem: one of your units charges back).";
            break;
        case core::Phase::Fight:
            n.body = "Units in combat fight, the chargers first, then the players alternate. You roll saves against the "
                     "enemy's attacks, and you choose when your engaged units fight back.";
            break;
        case core::Phase::None:
            return std::nullopt;
    }
    return n;
}

RoundSnapshot round_snapshot(const core::GameState& state) {
    RoundSnapshot snap;
    snap.battle_round = state.flow.battle_round;
    if (state.mission) snap.vp = core::vp_tally(state).total;
    const auto add = [&](const core::Unit& u) {
        // A destroyed unit stays in GameState::units with no models (is_destroyed): it is lost already.
        if (core::is_destroyed(u)) return;
        snap.units[core::side_index(u.side)].emplace_back(u.id, unit_display_name(state, u.id));
    };
    for (const core::Unit& u : state.units) add(u);
    for (const core::Unit& u : state.reserves) add(u);
    for (const core::EmbarkedUnit& e : state.embarked) add(e.unit);
    return snap;
}

RoundSummary round_summary(const RoundSnapshot& start, const core::GameState& now, std::array<int, 2> next_round_vp) {
    RoundSummary out;
    out.battle_round = start.battle_round;
    out.has_vp = now.mission.has_value();
    if (now.mission) {
        const core::VpTally vp = now.result && now.result->vp ? *now.result->vp : core::vp_tally(now);
        for (std::size_t i = 0; i < 2; ++i) {
            out.vp_total[i] = vp.total[i] - next_round_vp[i];
            out.vp_scored[i] = out.vp_total[i] - start.vp[i];
        }
        for (const core::ObjectiveArea& a : now.mission->objectives) {
            if (a.controller) out.objectives_held[core::side_index(*a.controller)].push_back(a.name);
        }
    }
    for (std::size_t i = 0; i < 2; ++i) {
        for (const auto& [id, name] : start.units[i]) {
            // Gone, or still listed with no models left (a destroyed unit keeps its entry: is_destroyed).
            const core::Unit* u = core::find_unit_anywhere(now, id);
            if (u == nullptr || core::is_destroyed(*u)) out.units_lost[i].push_back(name);
        }
    }
    return out;
}

std::array<int, 2> vp_since_round_started(const std::vector<LogEntry>& log, int round) {
    std::array<int, 2> vp{};
    for (auto it = log.rbegin(); it != log.rend(); ++it) {
        // Within an entry the events are in order: count those after the round's start, newest entry first.
        std::array<int, 2> after{};
        for (auto e = it->events.rbegin(); e != it->events.rend(); ++e) {
            if (const auto* s = std::get_if<core::event::BattleRoundStarted>(&*e); s != nullptr && s->round == round) {
                for (std::size_t i = 0; i < 2; ++i) vp[i] += after[i];
                return vp;
            }
            if (const auto* v = std::get_if<core::event::VictoryPointsScored>(&*e)) after[core::side_index(v->side)] += v->vp;
            if (const auto* v = std::get_if<core::event::MissionVpScored>(&*e)) after[core::side_index(v->side)] += v->vp;
        }
        for (std::size_t i = 0; i < 2; ++i) vp[i] += after[i];
    }
    return {};
}

}  // namespace wh40k::client
