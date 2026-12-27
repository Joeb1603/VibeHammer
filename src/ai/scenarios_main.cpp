// wh40k_bot_scenarios (D-294): the bot in set positions against a hard-coded opponent, scored on VP. Run it in Release.
// docs/dev/bot_scenarios.md describes the scenarios and how to add one.
//
// Usage: wh40k_bot_scenarios [--set all|tuning|held_out] [--only <file>,...] [--seeds N] [--jobs N] [--weights key=value,...]
//                            [--scripts 0|1] [--against key=value,...|default] [--save <file>] [--compare <file>]
//                            [--tune "key=v1/v2;key2=v1"] [--dir <directory>]
//   Plays each scenario with the dice seeds 1 to N (default 4) and prints the VP the bot gains and concedes per turn,
//   the share of the scenario's checks it met and of its unit-turns spent idle, beside what a script gets on the bot's
//   side ("hold": sits on objectives and does the mission's actions; "charge": runs at the enemy; --scripts 0: not
//   played). --weights are the arena's (weights.hpp).
//   --against compares with the bot of those weights; --save writes the runs, and --compare compares with runs saved
//   before, for a change of the code: save on the old build, compare on the new one.
//   --tune tries each value of each key in turn on the tuning scenarios, keeps one that gains VP by more than twice the
//   error, then plays the result on the held-out scenarios. It prints a suggestion and changes nothing.
//   Exits 1 when an action was rejected or a player stopped, 2 for a bad flag or file.
//
// Making positions: --show <position file> prints what is in one.
//   --position <replay> --round R --side A|B --out <file>: the start of that side's Move Units step.
//   --position-battle <dispositionA>,<dispositionB>,<layout 1-3> [--army-a <list>] [--army-b <list>] [--seed N] --round R
//   --side A|B --out <file>: the same of a bot game of two army lists on the mission pack.

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "arena.hpp"
#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/text_file.hpp"
#include "core/engine/replay.hpp"
#include "core/serialization/json.hpp"
#include "scenario_suite.hpp"
#include "weights.hpp"

namespace {

namespace fs = std::filesystem;
namespace core = wh40k::core;
using namespace wh40k::ai;

std::vector<std::string> split_commas(const std::string& text) {
    std::stringstream in(text);
    std::vector<std::string> out;
    std::string item;
    while (std::getline(in, item, ',')) out.push_back(item);
    return out;
}

ScenarioPlayer bot_of(const std::string& weights) {
    ScenarioPlayer p;
    if (weights != "default") apply_weights(weights, p.config.move);
    return p;
}

core::Side side_of(const std::string& text) {
    if (text != "A" && text != "B") throw std::invalid_argument("--side is A or B");
    return text == "A" ? core::Side::A : core::Side::B;
}

nlohmann::json battle_position(const fs::path& root, const std::string& pairing, const std::string& army_a,
                               const std::string& army_b, std::uint64_t seed, int round, core::Side side) {
    const std::vector<std::string> parts = split_commas(pairing);
    if (parts.size() != 3) throw std::invalid_argument("--position-battle takes two dispositions and a layout");
    const auto da = core::force_disposition_from_name(parts[0]);
    const auto db = core::force_disposition_from_name(parts[1]);
    if (!da || !db) throw std::invalid_argument("--position-battle: no such force disposition");
    core::MissionPackChoice pack;
    pack.dispositions = {*da, *db};
    const core::MissionMatrix matrix = core::parse_mission_matrix(core::read_json_file(root / pack.matrix), pack.matrix);
    const std::vector<std::string>* layouts = core::matchup_layouts(matrix, *da, *db);
    const int layout = std::stoi(parts[2]);
    if (layouts == nullptr || layout < 1 || static_cast<std::size_t>(layout) > layouts->size()) {
        throw std::invalid_argument("--position-battle: the matchup has no such layout");
    }
    pack.layout = (*layouts)[static_cast<std::size_t>(layout - 1)];
    ArmySource source = load_army_source(root);
    source.army_rules = true;
    const core::ArmyList a = pack_stock_list(core::load_army(root / army_a), true, pack.disposition_free[0]);
    const core::ArmyList b = pack_stock_list(core::load_army(root / army_b), true, pack.disposition_free[1]);
    const core::GameState battle = mission_pack_battle_state(source, root, a, b, pack, {true, true});
    return position_from_battle(battle, seed, round, side,
                                "A bot game (" + pairing + ", " + army_a + " vs " + army_b + ", seed " +
                                    std::to_string(seed) + ")");
}

void print_change(const char* what, const SuiteChange& c) {
    std::printf("%s: VP gained %+.2f a turn (error %.2f), VP conceded %+.2f (error %.2f)%s\n", what, c.vp, c.vp_error,
                c.conceded, c.conceded_error,
                worth_taking(c)              ? ": better"
                : c.vp < -2.0 * c.vp_error ? ": worse"
                                             : ": no clear difference");
}

SuiteRuns only_set(const std::vector<BotScenario>& scenarios, const SuiteRuns& runs, ScenarioSet set) {
    SuiteRuns out = runs;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (scenarios[i].set != set) out[i].clear();
    }
    return out;
}

// `before` against `after`, scenario by scenario and by set.
void print_comparison(const std::vector<BotScenario>& scenarios, const SuiteRuns& before, const SuiteRuns& after) {
    std::printf("\nVP a turn, before and after:\n");
    for (std::size_t i = 0; i < scenarios.size(); ++i) {
        if (before[i].empty()) {
            std::printf("  %-34s not in the runs before\n", scenarios[i].file.c_str());
            continue;
        }
        const ScenarioScore b = score_of(before[i]);
        const ScenarioScore a = score_of(after[i]);
        std::printf("  %-34s gained %5.1f -> %5.1f   conceded %5.1f -> %5.1f   checks %3.0f%% -> %3.0f%%\n",
                    scenarios[i].file.c_str(), b.vp, a.vp, b.conceded, a.conceded, 100.0 * b.checks, 100.0 * a.checks);
    }
    for (const ScenarioSet set : {ScenarioSet::Tuning, ScenarioSet::HeldOut}) {
        const SuiteRuns b = only_set(scenarios, before, set);
        if (std::all_of(b.begin(), b.end(), [](const auto& runs) { return runs.empty(); })) continue;
        print_change(set == ScenarioSet::Tuning ? "Tuning scenarios" : "Held-out scenarios",
                     compare_suites(b, only_set(scenarios, after, set)));
    }
}

void print_report(const std::vector<BotScenario>& scenarios, const SuiteRuns& bot, const SuiteRuns& hold,
                  const SuiteRuns& charge) {
    std::printf("%-34s %-8s %6s %8s %7s %5s", "scenario", "set", "VP", "conceded", "checks", "idle");
    if (!hold.empty()) std::printf("   %6s %6s", "hold", "charge");
    std::printf("   (VP a turn; \"hold\" and \"charge\": a script on the bot's side)\n");
    const auto line = [&](const std::string& name, const char* set, const ScenarioScore& s, bool checks,
                          const SuiteRuns& h, const SuiteRuns& c) {
        std::printf("%-34s %-8s %6.1f %8.1f ", name.c_str(), set, s.vp, s.conceded);
        checks ? std::printf("%6.0f%%", 100.0 * s.checks) : std::printf("%7s", "-");
        std::printf(" %4.0f%%", 100.0 * s.idle);
        if (!hold.empty()) std::printf("   %6.1f %6.1f", score_of(h).vp, score_of(c).vp);
        std::printf("\n");
    };
    for (std::size_t i = 0; i < scenarios.size(); ++i) {
        const auto one = [i](const SuiteRuns& runs) { return runs.empty() ? runs : SuiteRuns{runs[i]}; };
        line(scenarios[i].file, scenario_set_name(scenarios[i].set).data(), score_of(bot[i]), !scenarios[i].checks.empty(),
             one(hold), one(charge));
        for (std::size_t k = 0; k < scenarios[i].checks.size(); ++k) {
            const auto met = std::count_if(bot[i].begin(), bot[i].end(), [k](const ScenarioRun& r) { return r.checks[k]; });
            std::printf("    %s: %d of %d\n", check_text(scenarios[i].checks[k]).c_str(), static_cast<int>(met),
                        static_cast<int>(bot[i].size()));
        }
        for (const ScenarioRun& r : bot[i]) {
            for (const std::string& p : r.problems) std::printf("    PROBLEM %s\n", p.c_str());
        }
    }
    for (const ScenarioSet set : {ScenarioSet::Tuning, ScenarioSet::HeldOut}) {
        const SuiteRuns b = only_set(scenarios, bot, set);
        if (std::all_of(b.begin(), b.end(), [](const auto& runs) { return runs.empty(); })) continue;
        line("mean", scenario_set_name(set).data(), score_of(b), true, only_set(scenarios, hold, set),
             only_set(scenarios, charge, set));
    }
}

int problems_in(const SuiteRuns& runs) { return score_of(runs).problems; }

int run(const std::map<std::string, std::string>& flags) {
    const fs::path root = WH40K_REPO_ROOT;
    const auto flag = [&](const std::string& name, const std::string& otherwise) {
        const auto it = flags.find(name);
        return it == flags.end() ? otherwise : it->second;
    };
    const auto given = [&](const std::string& name) { return flags.count(name) > 0; };
    if (given("show")) {
        std::printf("%s", describe_position(read_position(flag("show", ""))).c_str());
        return 0;
    }
    if (given("position") || given("position-battle")) {
        if (!given("round") || !given("side") || !given("out")) throw std::invalid_argument("needs --round, --side and --out");
        const int round = std::stoi(flag("round", ""));
        const core::Side side = side_of(flag("side", ""));
        const nlohmann::json position =
            given("position")
                ? position_from_replay(core::load_replay(flag("position", "")), root, round, side,
                                       "The replay " + fs::path(flag("position", "")).filename().string())
                : battle_position(root, flag("position-battle", ""),
                                  flag("army-a", "data/armies/chaos_space_marines_incursion.json"),
                                  flag("army-b", "data/armies/tyranids_incursion.json"), std::stoull(flag("seed", "1")),
                                  round, side);
        core::write_text_file(flag("out", ""), position.dump() + "\n");
        std::printf("%s", describe_position(position.at("state").get<core::GameState>()).c_str());
        return 0;
    }

    const int seeds = std::stoi(flag("seeds", "4"));
    const int jobs = std::stoi(flag("jobs", std::to_string(std::max(1u, std::thread::hardware_concurrency()))));
    if (seeds < 1 || jobs < 1) throw std::invalid_argument("--seeds and --jobs are 1 or more");
    std::vector<BotScenario> scenarios =
        load_bot_scenarios(given("dir") ? fs::path(flag("dir", "")) : root / "data/bot_scenarios", root);
    const std::string set = flag("set", "all");
    if (set != "all" && set != "tuning" && set != "held_out") throw std::invalid_argument("--set is all, tuning or held_out");
    const std::vector<std::string> only = split_commas(flag("only", ""));
    for (const std::string& name : only) {
        if (std::none_of(scenarios.begin(), scenarios.end(), [&](const BotScenario& s) { return s.file == name; })) {
            throw std::invalid_argument("--only: no scenario " + name);
        }
    }
    std::erase_if(scenarios, [&](const BotScenario& s) {
        return (set != "all" && set != scenario_set_name(s.set)) ||
               (!only.empty() && std::find(only.begin(), only.end(), s.file) == only.end());
    });
    if (scenarios.empty()) throw std::invalid_argument("no scenario to play");
    const std::string weights = flag("weights", "default");

    if (given("tune")) {
        std::vector<BotScenario> tuning;
        std::vector<BotScenario> held_out;
        for (BotScenario& s : scenarios) (s.set == ScenarioSet::Tuning ? tuning : held_out).push_back(std::move(s));
        if (tuning.empty()) throw std::invalid_argument("--tune: no tuning scenario");
        const std::string from = weights == "default" ? "" : weights;
        const TuneResult r = tune(tuning, from, parse_tune(flag("tune", "")), seeds, jobs);
        for (const TuneStep& s : r.steps) {
            print_change((s.key + "=" + s.value + (s.taken ? " (taken)" : "")).c_str(), s.change);
        }
        if (r.problems > 0) std::printf("PROBLEMS: %d runs stopped early; run without --tune to see them\n", r.problems);
        if (r.steps.empty() && r.problems > 0) return 1;  // the settings it starts from: nothing was tried
        if (r.weights == from) {
            std::printf("Nothing tried is clearly better than the settings it started from.\n");
            return r.problems > 0 ? 1 : 0;
        }
        std::printf("\nSuggested: --weights %s\n", r.weights.c_str());
        int held_out_problems = 0;
        if (!held_out.empty()) {
            const SuiteRuns before = play_suite(held_out, bot_of(from), seeds, jobs);
            const SuiteRuns after = play_suite(held_out, bot_of(r.weights), seeds, jobs);
            print_change("On the held-out scenarios", compare_suites(before, after));
            held_out_problems = problems_in(before) + problems_in(after);
            if (held_out_problems > 0) std::printf("PROBLEMS: %d held-out runs stopped early\n", held_out_problems);
        }
        return r.problems + held_out_problems > 0 ? 1 : 0;
    }

    // Read before anything is played or saved: --save may name the same file.
    std::optional<SuiteRuns> earlier;
    if (given("compare")) earlier = suite_from_json(core::read_json_file(flag("compare", "")), scenarios, seeds);
    const SuiteRuns bot = play_suite(scenarios, bot_of(weights), seeds, jobs);
    SuiteRuns hold;
    SuiteRuns charge;
    if (flag("scripts", "1") != "0") {
        ScenarioPlayer script;
        script.script = Script{ScriptPlan::Hold, {}, true};
        hold = play_suite(scenarios, script, seeds, jobs);
        script.script = Script{ScriptPlan::Charge, {}, false};
        charge = play_suite(scenarios, script, seeds, jobs);
    }
    print_report(scenarios, bot, hold, charge);
    int problems = problems_in(bot) + problems_in(hold) + problems_in(charge);
    if (given("save")) core::write_text_file(flag("save", ""), suite_json(scenarios, bot).dump(1) + "\n");
    if (earlier) print_comparison(scenarios, *earlier, bot);
    if (given("against")) {
        const SuiteRuns other = play_suite(scenarios, bot_of(flag("against", "")), seeds, jobs);
        problems += problems_in(other);
        print_comparison(scenarios, other, bot);
    }
    return problems > 0 ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    static const std::vector<std::string> kFlags = {
        "set",  "only",  "seeds",    "jobs",            "weights", "scripts", "against", "save", "compare",
        "tune", "dir",   "position", "position-battle", "army-a",  "army-b",  "seed",    "round", "side",
        "out",  "show"};
    std::map<std::string, std::string> flags;
    for (int i = 1; i < argc; i += 2) {
        const std::string arg = argv[i];
        if (arg.rfind("--", 0) != 0 || i + 1 >= argc ||
            std::find(kFlags.begin(), kFlags.end(), arg.substr(2)) == kFlags.end()) {
            std::fprintf(stderr, "bad flag %s (see the top of src/ai/scenarios_main.cpp)\n", arg.c_str());
            return 2;
        }
        flags[arg.substr(2)] = argv[i + 1];
    }
    try {
        return run(flags);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 2;
    }
}
