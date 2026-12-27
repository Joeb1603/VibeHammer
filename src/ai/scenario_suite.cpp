#include "scenario_suite.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <exception>
#include <functional>
#include <initializer_list>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <variant>

#include "arena.hpp"
#include "auto_actions.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/events.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/secondaries.hpp"
#include "core/serialization/json.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/terrain.hpp"
#include "session.hpp"
#include "weights.hpp"

namespace wh40k::ai {

namespace {

using core::DataError;
using core::GameState;
using core::Side;
using nlohmann::json;

constexpr const char* kPositionKind = "vibehammer-bot-position";
constexpr const char* kScenarioKind = "vibehammer-bot-scenario";

core::Side side_from(const json& j, const std::string& where) {
    const auto s = j.get<std::string>();
    if (s == "A") return Side::A;
    if (s == "B") return Side::B;
    throw DataError(where + ": a side is \"A\" or \"B\"");
}

void only_keys(const json& j, const std::string& where, std::initializer_list<std::string_view> keys) {
    if (!j.is_object()) throw DataError(where + ": expected an object");
    for (const auto& [key, value] : j.items()) {
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) throw DataError(where + ": unknown key \"" + key + "\"");
    }
}

core::UnitId unit_from(const json& j, const GameState& state, const std::string& where) {
    const core::UnitId id{j.get<std::uint32_t>()};
    const core::Unit* unit = state.find_unit(id);
    if (unit == nullptr || unit->models.empty()) {  // a destroyed unit stays in the state without models
        throw DataError(where + ": no unit " + std::to_string(id.v) + " on the battlefield");
    }
    return id;
}

std::string objective_from(const json& j, const GameState& state, const std::string& where) {
    const auto name = j.get<std::string>();
    const auto& areas = state.mission->objectives;
    if (std::none_of(areas.begin(), areas.end(), [&](const core::ObjectiveArea& a) { return a.name == name; })) {
        throw DataError(where + ": no objective \"" + name + "\"");
    }
    return name;
}

ScriptPlan plan_from(const json& j, const std::string& where) {
    const auto plan = script_plan_from_name(j.get<std::string>());
    if (!plan) throw DataError(where + ": a style is \"stay\", \"hold\" or \"charge\"");
    return *plan;
}

Script script_from(const json& j, const GameState& state, Side side, const std::string& where) {
    only_keys(j, where, {"style", "orders", "actions"});
    Script s;
    s.plan = plan_from(j.at("style"), where);
    s.actions = j.value("actions", false);
    for (const json& o : j.value("orders", json::array())) {
        only_keys(o, where + " orders", {"unit", "style", "objective", "target"});
        ScriptOrder order;
        order.unit = unit_from(o.at("unit"), state, where);
        if (state.find_unit(order.unit)->side != side) throw DataError(where + ": an order for the bot's own unit");
        order.plan = plan_from(o.at("style"), where);
        if (o.contains("objective")) order.objective = objective_from(o.at("objective"), state, where);
        if (o.contains("target")) {
            order.target = unit_from(o.at("target"), state, where);
            if (state.find_unit(*order.target)->side == side) throw DataError(where + ": a target of the opponent's own side");
        }
        s.orders.push_back(order);
    }
    return s;
}

// "move": the unit with its formation kept, its centre at `to`.
void move_unit(GameState& state, core::UnitId id, float x_in, float y_in) {
    core::Unit& u = *state.find_unit(id);
    float cx = 0.0f;
    float cy = 0.0f;
    for (const core::Model& m : u.models) {
        cx += m.position.x / static_cast<float>(u.models.size());
        cy += m.position.y / static_cast<float>(u.models.size());
    }
    for (core::Model& m : u.models) {
        m.position.x += core::inches_to_mm(x_in) - cx;
        m.position.y += core::inches_to_mm(y_in) - cy;
    }
}

void check_places(const GameState& state, core::UnitId id, const std::string& where) {
    const core::Unit& u = *state.find_unit(id);
    const std::string who = where + ": unit " + std::to_string(id.v) + " moved ";
    const core::Rect field{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm};
    for (const core::Model& m : u.models) {
        if (!core::wholly_within(field, core::pose_of(m))) throw DataError(who + "off the battlefield");
        for (const core::Unit& o : state.units) {
            if (o.id == id) continue;
            for (const core::Model& n : o.models) {
                if (core::bases_overlap(core::pose_of(m), core::pose_of(n))) {
                    throw DataError(who + "onto unit " + std::to_string(o.id.v));
                }
            }
        }
    }
}

// After "remove" or "move": what the engine recorded of the board before the player's Move Units step, as the edited board
// would have it. 14.02: control as at the end of the phase before; D-121: the turn history's start of the turn, which
// cards read ("started the turn within range of an objective").
void restate_board(GameState& state) {
    for (core::ObjectiveArea& area : state.mission->objectives) {
        const core::ControlOutcome c =
            core::determine_control(area, core::level_of_control(state, area), /*end_of_phase=*/true);
        area.controller = c.controller;
        area.secured_by = c.secured_by;
    }
    if (!state.mission->state) return;
    core::TurnStart start;
    for (const core::ObjectiveArea& area : state.mission->objectives) start.control.push_back(area.controller);
    for (const core::Unit& u : state.units) {
        if (u.models.empty()) continue;
        core::UnitTurnStart at{u.id, core::objectives_in_range(state, u), core::terrain_areas_within(state, u)};
        if (!at.objectives.empty() || !at.terrain_areas.empty()) start.units.push_back(std::move(at));
    }
    state.mission->state->history.start = std::move(start);
}

// "hand": the bot's active Tactical cards, instead of those of the position.
void set_hand(GameState& state, Side side, const std::vector<std::string>& names, const std::string& where) {
    if (!core::has_secondaries(state)) throw DataError(where + ": the position has no secondary missions");
    core::SecondaryHand& hand = state.mission->secondaries->hands[core::side_index(side)];
    if (hand.mode == core::SecondaryMode::Fixed) {
        throw DataError(where + ": a hand is of Tactical missions, and the position's are Fixed");
    }
    hand.mode = core::SecondaryMode::Tactical;
    for (const std::size_t ci : core::active_secondaries(state, side)) state.mission->cards[ci].active = false;
    for (const std::string& name : names) {
        const core::SecondaryCard* card = core::find_secondary_card(state, name);
        if (card == nullptr) throw DataError(where + ": no secondary card \"" + name + "\"");
        if (!card->rules.empty()) throw DataError(where + ": \"" + name + "\" selects something when drawn");
        std::erase(hand.deck, name);
        std::erase(hand.discarded, name);
        std::erase(hand.achieved, name);
        if (const auto ci = core::secondary_card_index(state, side, name)) {
            state.mission->cards[*ci].active = true;
        } else {
            state.mission->cards.push_back(
                core::secondary_scoring_card(state, *card, side, core::SecondaryMode::Tactical));
        }
    }
}

ScenarioCheck check_from(const json& j, const BotScenario& s, const std::string& where) {
    using Kind = ScenarioCheck::Kind;
    only_keys(j, where, {"controls", "scores", "charges", "destroys"});
    if (j.size() != 1) throw DataError(where + ": one thing per check");
    if (j.contains("controls")) return {Kind::Controls, objective_from(j.at("controls"), s.start, where), std::nullopt};
    if (j.contains("scores")) {
        const auto name = j.at("scores").get<std::string>();
        const auto& cards = s.start.mission->cards;
        const bool held = std::any_of(cards.begin(), cards.end(), [&](const core::ScoringCard& c) {
            return c.side == s.bot && c.active && c.name == name;
        });
        if (!held) throw DataError(where + ": the bot has no active card \"" + name + "\"");
        return {Kind::Scores, name, std::nullopt};
    }
    const bool destroys = j.contains("destroys");
    const json& v = destroys ? j.at("destroys") : j.at("charges");
    if (!destroys && v.is_string() && v.get<std::string>() == "any") return {Kind::Charges, {}, std::nullopt};
    const core::UnitId id = unit_from(v, s.start, where);
    if ((s.start.find_unit(id)->side == s.bot) == destroys) throw DataError(where + ": a unit of the wrong side");
    return {destroys ? Kind::Destroys : Kind::Charges, {}, id};
}

}  // namespace

GameState read_position(const std::filesystem::path& path) {
    const json j = core::read_json_file(path);
    const std::string where = path.filename().string();
    only_keys(j, where, {"kind", "from", "state"});
    if (j.value("kind", std::string()) != kPositionKind) throw DataError(where + ": not a position file");
    GameState state = j.at("state").get<GameState>();
    if (!state.mission || !state.pending) throw DataError(where + ": a position is of a mission game in play");
    return state;
}

namespace {

json position_json(const GameState& state, const std::string& from) {
    return json{{"kind", kPositionKind}, {"from", from}, {"state", state}};
}

bool at_move_units(const GameState& state, int round, Side side) {
    return state.pending && state.pending->side == side && state.flow.battle_round == round &&
           std::holds_alternative<core::decision::MoveUnits>(state.pending->kind);
}

// The windows a player doesn't answer are declined by its session, as the arena's.
void set_up_session(client::GameSession& session, Side side, const ScenarioPlayer& p) {
    const bool scripted = p.script.has_value();
    session.set_auto_decline(side, scripted || !p.config.plays_stratagems());
    session.set_declined_stratagems(side, scripted ? std::vector<core::Stratagem>{} : p.config.declined_stratagems());
    session.set_auto_skip_scouts(side, scripted || !p.config.plays_scouts(side, session.state().first_turn));
}

// `jobs` threads take the tasks 0 to n - 1 in order; the first exception is thrown again here.
void in_parallel(std::size_t n, int jobs, const std::function<void(std::size_t)>& task) {
    std::atomic<std::size_t> next{0};
    std::mutex lock;
    std::exception_ptr failed;
    const auto work = [&] {
        for (std::size_t i = next++; i < n; i = next++) {
            try {
                task(i);
            } catch (...) {
                const std::lock_guard<std::mutex> hold(lock);
                if (!failed) failed = std::current_exception();
                next = n;
            }
        }
    };
    std::vector<std::thread> threads;
    for (int t = 1; t < jobs; ++t) threads.emplace_back(work);
    work();
    for (std::thread& t : threads) t.join();
    if (failed) std::rethrow_exception(failed);
}

}  // namespace

std::string_view scenario_set_name(ScenarioSet set) { return set == ScenarioSet::Tuning ? "tuning" : "held_out"; }

std::string check_text(const ScenarioCheck& check) {
    const std::string unit = check.unit ? "unit " + std::to_string(check.unit->v) : std::string("any unit");
    switch (check.kind) {
        case ScenarioCheck::Kind::Controls: return "controls " + check.name;
        case ScenarioCheck::Kind::Scores: return "scores " + check.name;
        case ScenarioCheck::Kind::Charges: return unit + " charges";
        case ScenarioCheck::Kind::Destroys: return "destroys " + unit;
    }
    return {};
}

BotScenario load_bot_scenario(const std::filesystem::path& file, const std::filesystem::path& repo_root) {
    const std::string where = file.filename().string();
    const json j = core::read_json_file(file);
    try {
        only_keys(j, where,
                  {"format", "kind", "name", "asks", "set", "position", "bot", "remove", "move", "hand", "opponent", "turns",
                   "checks"});
        if (j.value("kind", std::string()) != kScenarioKind || j.value("format", 0) != 1) {
            throw DataError(where + ": not a format-1 bot scenario");
        }
        BotScenario s;
        s.file = file.stem().string();
        s.name = j.at("name").get<std::string>();
        s.asks = j.at("asks").get<std::string>();
        const auto set = j.at("set").get<std::string>();
        if (set != "tuning" && set != "held_out") throw DataError(where + ": a set is \"tuning\" or \"held_out\"");
        s.set = set == "tuning" ? ScenarioSet::Tuning : ScenarioSet::HeldOut;
        s.bot = side_from(j.at("bot"), where);
        s.turns = j.at("turns").get<int>();
        if (s.turns < 0) throw DataError(where + ": turns is 0 or more");
        s.start = read_position(repo_root / j.at("position").get<std::string>());
        if (s.start.pending->side != s.bot || !std::holds_alternative<core::decision::MoveUnits>(s.start.pending->kind)) {
            throw DataError(where + ": the position isn't at the Move Units step of the bot's side");
        }
        for (const json& u : j.value("remove", json::array())) {
            const core::UnitId id = unit_from(u, s.start, where);
            std::erase_if(s.start.units, [&](const core::Unit& x) { return x.id == id; });
        }
        std::vector<core::UnitId> moved;
        for (const json& m : j.value("move", json::array())) {
            only_keys(m, where + " move", {"unit", "to_in"});
            moved.push_back(unit_from(m.at("unit"), s.start, where));
            move_unit(s.start, moved.back(), m.at("to_in").at(0).get<float>(), m.at("to_in").at(1).get<float>());
        }
        for (const core::UnitId id : moved) check_places(s.start, id, where);
        if (!moved.empty()) core::check_terrain_data(s.start, where);  // D-087: no model on a Light or Dense feature
        if (!moved.empty() || j.contains("remove")) restate_board(s.start);
        if (j.contains("hand")) set_hand(s.start, s.bot, j.at("hand").get<std::vector<std::string>>(), where);
        s.opponent = script_from(j.at("opponent"), s.start, core::opponent(s.bot), where + " opponent");
        for (const json& c : j.value("checks", json::array())) s.checks.push_back(check_from(c, s, where + " checks"));
        return s;
    } catch (const json::exception& e) {
        throw DataError(where + ": " + e.what());
    }
}

std::vector<BotScenario> load_bot_scenarios(const std::filesystem::path& dir, const std::filesystem::path& repo_root) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    std::vector<BotScenario> out;
    for (const auto& f : files) out.push_back(load_bot_scenario(f, repo_root));
    return out;
}

std::string describe_position(const GameState& state) {
    std::string out;
    char line[256];
    const auto add = [&](const char* format, auto... args) {
        std::snprintf(line, sizeof line, format, args...);
        out += line;
    };
    const core::VpTally vp = core::vp_tally(state);
    add("Battle round %d, VP %d - %d, CP %d - %d\n", state.flow.battle_round, vp.total[0], vp.total[1],
        state.command_points[0], state.command_points[1]);
    for (const Side side : {Side::A, Side::B}) {
        out += side == Side::A ? "Side A: " : "Side B: ";
        for (const core::ScoringCard& c : state.mission->cards) {
            if (c.side == side && c.active) out += c.name + (c.kind == core::CardKind::Primary ? " (primary)  " : "  ");
        }
        out += "\n";
        for (const core::Unit& u : state.units) {
            if (u.side != side || u.models.empty()) continue;
            float x = 0.0f;
            float y = 0.0f;
            int wounds = 0;
            for (const core::Model& m : u.models) {
                x += core::mm_to_inches(m.position.x) / static_cast<float>(u.models.size());
                y += core::mm_to_inches(m.position.y) / static_cast<float>(u.models.size());
                wounds += m.wounds_remaining;
            }
            add("  %2u %-28s %2d models %3d W at (%.1f, %.1f)", u.id.v, u.name.c_str(), static_cast<int>(u.models.size()),
                wounds, static_cast<double>(x), static_cast<double>(y));
            for (const std::size_t i : core::objectives_within(state, u, 0.0f)) out += "  on " + state.mission->objectives[i].name;
            out += "\n";
        }
    }
    for (const core::ObjectiveArea& a : state.mission->objectives) {
        add("  %-18s at (%.1f, %.1f) %s\n", a.name.c_str(), static_cast<double>(core::mm_to_inches(a.centre.x)),
            static_cast<double>(core::mm_to_inches(a.centre.y)),
            !a.controller ? "nobody's" : *a.controller == Side::A ? "A's" : "B's");
    }
    return out;
}

json position_from_replay(const core::Replay& replay, const std::filesystem::path& repo_root, int round, Side side,
                          const std::string& from) {
    const core::Replay current = core::with_roll_steps(replay, repo_root);
    core::Match match(core::replay_initial_state(current, repo_root), core::RollMode::Paced);
    for (const core::ReplayStep& step : current.steps) {
        if (at_move_units(match.state(), round, side)) break;
        const core::ValidationResult r = match.submit(step.side, step.action);
        if (!r.ok()) throw DataError("the replay stops playing: " + r.reasons.front());
    }
    if (!at_move_units(match.state(), round, side)) throw DataError("the replay never gets to that turn");
    return position_json(match.state(), from);
}

json position_from_battle(const GameState& battle, std::uint64_t seed, int round, Side side, const std::string& from) {
    const ScenarioPlayer bot;
    client::GameSession session = client::GameSession::new_game(battle, seed, {true, true}, {false, false});
    for (const Side s : {Side::A, Side::B}) set_up_session(session, s, bot);
    (void)session.roll_automatically();
    client::AutoSettings autos;
    autos.bot_controlled = {true, true};
    std::array<Bot, 2> bots{Bot(bot.config), Bot(bot.config)};
    while (session.pending() && !at_move_units(session.state(), round, side)) {
        if (!client::run_auto_actions(session, autos).empty()) continue;
        const Side acting = session.pending()->side;
        const BotChoice choice = bots[core::side_index(acting)].decide(session.state(), acting);
        if (choice.stopped || !session.submit(choice.action).ok()) throw DataError("the bots' game stopped");
    }
    if (!session.pending()) throw DataError("the game ended before that turn");
    return position_json(session.state(), from);
}

ScenarioRun play_scenario(const BotScenario& scenario, const ScenarioPlayer& player, std::uint64_t seed,
                          std::size_t step_cap) {
    const Side us = scenario.bot;
    const Side them = core::opponent(us);
    GameState start = scenario.start;
    start.dice = core::DiceState{seed, 0};
    const core::VpTally before = core::vp_tally(start);
    client::GameSession session = client::GameSession::from_steps(std::move(start), {});
    set_up_session(session, us, player);
    set_up_session(session, them, ScenarioPlayer{{}, scenario.opponent});
    (void)session.roll_automatically();
    client::AutoSettings autos;
    autos.auto_allocate = false;
    autos.bot_controlled = {true, true};
    Bot bot(player.config);
    ScriptedPlayer reference(player.script.value_or(Script{}));
    ScriptedPlayer opponent(scenario.opponent);

    ScenarioRun run;
    run.turns = 1;
    run.checks.assign(scenario.checks.size(), false);
    TeamworkCounter teamwork;
    teamwork.observe({}, session.state());
    std::vector<std::string> scored;  // the secondary cards that gave VP
    std::size_t logged = session.log().size();
    const auto met = [&](ScenarioCheck::Kind kind, const auto& matches) {
        for (std::size_t i = 0; i < scenario.checks.size(); ++i) {
            if (scenario.checks[i].kind == kind && matches(scenario.checks[i])) run.checks[i] = true;
        }
    };
    const auto note = [&](const core::GameEvent& e) {
        if (const auto* t = std::get_if<core::event::TurnStarted>(&e)) {
            if (t->side == us) ++run.turns;
        } else if (const auto* v = std::get_if<core::event::MissionVpScored>(&e)) {
            if (v->side != us || v->vp <= 0) return;
            const bool secondary = session.state().mission->cards[v->card].kind == core::CardKind::Secondary;
            (secondary ? run.secondary : run.primary) += v->vp;
            if (secondary && std::find(scored.begin(), scored.end(), v->card_name) == scored.end()) {
                scored.push_back(v->card_name);
            }
            met(ScenarioCheck::Kind::Scores, [&](const ScenarioCheck& c) { return c.name == v->card_name; });
        } else if (const auto* c = std::get_if<core::event::ChargeResolved>(&e)) {
            const core::Unit* u = session.state().find_unit(c->unit);  // one that arrived during the run too
            if (u == nullptr) u = scenario.start.find_unit(c->unit);
            if (!c->charge_move_made || u == nullptr || u->side != us) return;
            ++run.charges;
            met(ScenarioCheck::Kind::Charges,
                [&](const ScenarioCheck& check) { return !check.unit || *check.unit == c->unit; });
        } else if (const auto* d = std::get_if<core::event::UnitDestroyed>(&e)) {
            met(ScenarioCheck::Kind::Destroys, [&](const ScenarioCheck& check) { return *check.unit == d->unit; });
        }
    };
    const auto count_new = [&] {
        for (; logged < session.log().size(); ++logged) {
            teamwork.observe(session.log()[logged].events, session.state());
            for (const core::GameEvent& e : session.log()[logged].events) note(e);
        }
    };
    // The run ends at the first Move Units step of the bot's turn after its last: that turn's Command phase scoring
    // belongs to what it did in the turns played.
    const auto over = [&] {
        return !session.pending() ||
               (scenario.turns > 0 && run.turns > scenario.turns && session.state().flow.stage >= core::Stage::MoveUnits);
    };
    while (!over()) {
        if (session.history().size() >= step_cap) {
            run.problems.push_back("the run didn't end");
            break;
        }
        const auto automatic = client::run_auto_actions(session, autos, [&](const core::GameAction& a) {
            const bool ok = session.submit(a).ok();
            count_new();
            return ok && !over();
        });
        if (!automatic.empty() || over()) continue;
        const Side side = session.pending()->side;
        const BotChoice choice = side == them               ? opponent.decide(session.state(), side)
                                 : player.script.has_value() ? reference.decide(session.state(), side)
                                                             : bot.decide(session.state(), side);
        if (choice.stopped) {
            run.problems.push_back("stopped: " + (choice.problems.empty() ? choice.reason : choice.problems.front()));
            break;
        }
        const core::ValidationResult r = session.submit(choice.action);
        if (!r.ok()) {
            run.problems.push_back("rejected " + std::string(core::action_name(choice.action)) + ": " + r.reasons.front());
            break;
        }
        count_new();
    }
    run.turns = std::max(1, scenario.turns > 0 ? std::min(run.turns, scenario.turns) : run.turns);
    run.cards_scored = static_cast<int>(scored.size());
    const core::VpTally after = core::vp_tally(session.state());
    run.vp = after.total[core::side_index(us)] - before.total[core::side_index(us)];
    run.conceded = after.total[core::side_index(them)] - before.total[core::side_index(them)];
    const TeamworkStats stats = teamwork.stats();
    run.unit_turns = stats.unit_turns[core::side_index(us)];
    run.idle_unit_turns = stats.idle_unit_turns[core::side_index(us)];
    met(ScenarioCheck::Kind::Controls, [&](const ScenarioCheck& c) {
        const auto& areas = session.state().mission->objectives;
        return std::any_of(areas.begin(), areas.end(),
                           [&](const core::ObjectiveArea& a) { return a.name == c.name && a.controller == us; });
    });
    return run;
}

SuiteRuns play_suite(const std::vector<BotScenario>& scenarios, const ScenarioPlayer& player, int seeds, int jobs,
                     std::size_t step_cap) {
    const auto per = static_cast<std::size_t>(std::max(1, seeds));
    SuiteRuns out(scenarios.size(), std::vector<ScenarioRun>(per));
    in_parallel(scenarios.size() * per, jobs, [&](std::size_t i) {
        out[i / per][i % per] = play_scenario(scenarios[i / per], player, i % per + 1, step_cap);
    });
    return out;
}

ScenarioScore score_of(const std::vector<ScenarioRun>& runs) {
    ScenarioScore s;
    if (runs.empty()) return s;
    const auto n = static_cast<double>(runs.size());
    int units = 0;
    int idle = 0;
    for (const ScenarioRun& r : runs) {
        s.vp += r.vp / (n * r.turns);
        s.conceded += r.conceded / (n * r.turns);
        const auto met = std::count(r.checks.begin(), r.checks.end(), true);
        if (!r.checks.empty()) s.checks += static_cast<double>(met) / (n * static_cast<double>(r.checks.size()));
        units += r.unit_turns;
        idle += r.idle_unit_turns;
        s.problems += static_cast<int>(r.problems.size());
    }
    if (units > 0) s.idle = static_cast<double>(idle) / units;
    return s;
}

ScenarioScore score_of(const SuiteRuns& runs) {
    ScenarioScore s;
    int played = 0;
    int checked = 0;
    for (const auto& scenario : runs) {
        if (scenario.empty()) continue;
        const ScenarioScore one = score_of(scenario);
        ++played;
        s.vp += one.vp;
        s.conceded += one.conceded;
        s.idle += one.idle;
        s.problems += one.problems;
        if (!scenario.front().checks.empty()) {
            ++checked;
            s.checks += one.checks;
        }
    }
    if (played > 0) {
        s.vp /= played;
        s.conceded /= played;
        s.idle /= played;
    }
    if (checked > 0) s.checks /= checked;
    return s;
}

SuiteChange compare_suites(const SuiteRuns& before, const SuiteRuns& after) {
    std::vector<std::size_t> played;  // the scenarios both have
    std::size_t seeds = std::numeric_limits<std::size_t>::max();
    for (std::size_t i = 0; i < before.size() && i < after.size(); ++i) {
        const std::size_t n = std::min(before[i].size(), after[i].size());
        if (n == 0) continue;
        played.push_back(i);
        seeds = std::min(seeds, n);
    }
    SuiteChange out;
    if (played.empty()) return out;
    // Seed by seed, the mean over the scenarios: they share their seeds, so their dice's luck is not independent.
    std::vector<double> vp(seeds, 0.0);
    std::vector<double> conceded(seeds, 0.0);
    const auto count = static_cast<double>(played.size());
    for (const std::size_t i : played) {
        for (std::size_t k = 0; k < seeds; ++k) {
            const ScenarioRun& b = before[i][k];
            const ScenarioRun& a = after[i][k];
            vp[k] += (static_cast<double>(a.vp) / a.turns - static_cast<double>(b.vp) / b.turns) / count;
            conceded[k] +=
                (static_cast<double>(a.conceded) / a.turns - static_cast<double>(b.conceded) / b.turns) / count;
        }
    }
    const auto measure = [n = static_cast<double>(seeds)](const std::vector<double>& d, double& mean, double& error) {
        for (const double x : d) mean += x / n;
        double ss = 0.0;
        for (const double x : d) ss += (x - mean) * (x - mean);
        // One seed says nothing about the dice.
        error = d.size() > 1 ? std::sqrt(ss / (n - 1.0) / n) : std::numeric_limits<double>::infinity();
    };
    measure(vp, out.vp, out.vp_error);
    measure(conceded, out.conceded, out.conceded_error);
    return out;
}

bool worth_taking(const SuiteChange& change) {
    return change.vp > 0.0 && change.vp > 2.0 * change.vp_error && change.vp >= change.conceded;
}

json suite_json(const std::vector<BotScenario>& scenarios, const SuiteRuns& runs) {
    json out = json::object();
    for (std::size_t i = 0; i < scenarios.size(); ++i) {
        json list = json::array();
        for (const ScenarioRun& r : runs[i]) {
            list.push_back({{"vp", r.vp},
                            {"conceded", r.conceded},
                            {"primary", r.primary},
                            {"secondary", r.secondary},
                            {"cards_scored", r.cards_scored},
                            {"turns", r.turns},
                            {"charges", r.charges},
                            {"unit_turns", r.unit_turns},
                            {"idle_unit_turns", r.idle_unit_turns},
                            {"checks", r.checks},
                            {"problems", r.problems}});
        }
        out[scenarios[i].file] = std::move(list);
    }
    return json{{"kind", "vibehammer-bot-scenario-runs"}, {"runs", std::move(out)}};
}

SuiteRuns suite_from_json(const json& j, const std::vector<BotScenario>& scenarios, int seeds) {
    SuiteRuns out(scenarios.size());
    try {
        if (j.at("kind") != "vibehammer-bot-scenario-runs") throw DataError("not a file of saved scenario runs");
        for (std::size_t i = 0; i < scenarios.size(); ++i) {
            const auto it = j.at("runs").find(scenarios[i].file);
            if (it == j.at("runs").end() || it->size() < static_cast<std::size_t>(seeds)) continue;
            for (int k = 0; k < seeds; ++k) {
                const json& r = (*it)[static_cast<std::size_t>(k)];
                ScenarioRun run;
                run.vp = r.at("vp").get<int>();
                run.conceded = r.at("conceded").get<int>();
                run.primary = r.at("primary").get<int>();
                run.secondary = r.at("secondary").get<int>();
                run.cards_scored = r.at("cards_scored").get<int>();
                run.turns = std::max(1, r.at("turns").get<int>());
                run.charges = r.at("charges").get<int>();
                run.unit_turns = r.at("unit_turns").get<int>();
                run.idle_unit_turns = r.at("idle_unit_turns").get<int>();
                run.checks = r.at("checks").get<std::vector<bool>>();
                run.problems = r.at("problems").get<std::vector<std::string>>();
                out[i].push_back(std::move(run));
            }
        }
    } catch (const json::exception& e) {
        throw DataError(std::string("saved scenario runs: ") + e.what());
    }
    return out;
}

std::vector<TuneKey> parse_tune(const std::string& text) {
    const auto split = [](const std::string& s, char at) {
        std::vector<std::string> parts;
        std::size_t from = 0;
        while (from <= s.size()) {
            const std::size_t to = std::min(s.find(at, from), s.size());
            if (to > from) parts.push_back(s.substr(from, to - from));
            from = to + 1;
        }
        return parts;
    };
    std::vector<TuneKey> out;
    for (const std::string& item : split(text, ';')) {
        const std::size_t eq = item.find('=');
        if (eq == std::string::npos) throw std::invalid_argument("--tune takes key=value/value;key=value");
        TuneKey k{item.substr(0, eq), split(item.substr(eq + 1), '/')};
        if (k.key.empty() || k.values.empty()) throw std::invalid_argument("--tune: a key without values");
        for (const std::string& v : k.values) {
            normal::MoveWeights w;
            apply_weights(k.key + "=" + v, w);  // refuses an unknown key or a bad value before anything is played
        }
        out.push_back(std::move(k));
    }
    return out;
}

TuneResult tune(const std::vector<BotScenario>& scenarios, const std::string& weights, const std::vector<TuneKey>& keys,
                int seeds, int jobs, std::size_t step_cap) {
    const auto player = [](const std::string& text) {
        ScenarioPlayer p;
        apply_weights(text, p.config.move);
        return p;
    };
    TuneResult out;
    out.weights = weights;
    SuiteRuns best = play_suite(scenarios, player(weights), seeds, jobs, step_cap);
    out.problems = score_of(best).problems;
    if (out.problems > 0) return out;  // nothing compares with a run cut short
    for (const TuneKey& key : keys) {
        const std::string base = out.weights;  // each value of a key is tried on the same base
        for (const std::string& value : key.values) {
            const std::string text = base + (base.empty() ? "" : ",") + key.key + "=" + value;
            SuiteRuns runs = play_suite(scenarios, player(text), seeds, jobs, step_cap);
            TuneStep step{key.key, value, compare_suites(best, runs), false};
            const int problems = score_of(runs).problems;
            out.problems += problems;
            step.taken = problems == 0 && worth_taking(step.change);  // a run cut short says nothing about its VP
            if (step.taken) {
                out.weights = text;
                best = std::move(runs);
            }
            out.steps.push_back(std::move(step));
        }
    }
    return out;
}

}  // namespace wh40k::ai
