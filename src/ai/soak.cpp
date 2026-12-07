#include "soak.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <map>
#include <memory>

#include "core/data/catalogue.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/scenario_loader.hpp"

namespace wh40k::ai {

bool SoakReport::clean() const {
    return std::all_of(factions.begin(), factions.end(), [](const SoakFaction& f) { return f.problems.empty(); }) &&
           std::all_of(games.begin(), games.end(), [](const SoakGame& g) { return g.clean; });
}

std::string roster_summary(const core::ArmyList& list, const core::Faction& faction,
                           const core::DatasheetResolver& resolve) {
    std::string out;
    if (list.roster) {
        std::string detachments;
        for (const std::string& d : list.roster->detachments) detachments += (detachments.empty() ? "" : " + ") + d;
        out += "detachments " + detachments;
        if (list.roster->disposition) out += ", " + std::string(core::force_disposition_title(*list.roster->disposition));
        out += ", army faction " + list.roster->army_faction;
    }
    std::map<std::string, std::string> names;
    std::string units;
    int enhancements = 0;
    int attached = 0;
    int embarked = 0;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const core::ArmyUnit& u = list.units[i];
        std::string name = u.unit_file;
        try {
            name = resolve(u.unit_file).name;
        } catch (const core::DataError&) {
        }
        const bool warlord = list.roster && list.roster->warlord && list.roster->warlord->unit == i;
        units += (units.empty() ? "" : "; ") + name + (warlord ? " (Warlord)" : "");
        if (u.enhancement) {
            units += " [" + u.enhancement->name + "]";
            ++enhancements;
        }
        attached += u.attached_to ? 1 : 0;
        embarked += u.embarked_in ? 1 : 0;
    }
    char buf[160];
    std::snprintf(buf, sizeof buf, "; %zu units, %d enhancements, %d attached, %d embarked, %d points: ",
                  list.units.size(), enhancements, attached, embarked, core::army_points(list, faction, resolve));
    return out + buf + units;
}

SoakReport run_soak(ArmySource& source, const std::filesystem::path& repo_root, const SoakOptions& options) {
    SoakReport report;
    const std::vector<std::string> ids = add_catalogue_factions(source, repo_root);
    if (!source.mission) {
        source.mission = core::load_mission_block(repo_root / "data/scenarios/incursion_objectives_44x60.json");
    }
    const core::MissionMatrix matrix = core::parse_mission_matrix(
        core::read_json_file(repo_root / "data/missions/matrix.json"), "data/missions/matrix.json");
    std::filesystem::create_directories(options.dir);
    char buf[512];
    const auto wanted = [&options](const std::string& id) {
        return options.only.empty() || std::find(options.only.begin(), options.only.end(), id) != options.only.end();
    };
    for (int round = 0; round < options.rounds; ++round) {
        const std::uint64_t round_seed = options.seed + static_cast<std::uint64_t>(round);
        // Every musterable faction's roster for this round: built, written, read back, checked.
        std::vector<std::string> musterable;
        std::map<std::string, core::ArmyList> lists;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const std::string& id = ids[i];
            const core::Faction* f = core::find_faction(source.factions, id);
            SoakFaction sf;
            sf.id = id;
            sf.round = round;
            if (f == nullptr) {
                sf.problems.push_back("D-144: not among the arena's factions");
            } else if (const auto why = core::undrawable_reason(*f, source.resolve, options.size)) {
                sf.unmusterable = *why;
                sf.battle_size = why->rfind("25.03", 0) == 0;  // M144 (D-146)
                sf.phase4 = !sf.battle_size && !core::unmusterable_reason(*f).has_value();
            } else {
                musterable.push_back(id);
                try {
                    const std::uint64_t roster_seed = (round_seed << 8) + i;
                    const core::ArmyList list = core::random_roster_army(*f, source.resolve, roster_seed, options.size);
                    const std::filesystem::path file =
                        options.dir / (id + "_" + std::string(core::battle_size_json_name(options.size)) + "_" +
                                       std::to_string(round_seed) + ".json");
                    core::save_army(list, file);
                    const core::ArmyList loaded = core::load_army(file);
                    if (!(loaded == list)) sf.problems.push_back("D-144: the army file read back differs from the list");
                    for (const core::ArmyProblem& p : core::army_problems(loaded, *f, source.resolve)) {
                        sf.problems.push_back("the list read back: " + p.reason);
                    }
                    sf.list = roster_summary(loaded, *f, source.resolve);
                    for (const core::ArmyProblem& p : core::unverified_limits(loaded, *f, source.resolve)) {
                        sf.unverified.push_back(p.reason);  // M144 (D-146): legality unverified, never a problem
                    }
                    if (sf.problems.empty()) lists.emplace(id, loaded);
                } catch (const std::exception& e) {
                    sf.problems.push_back(e.what());
                }
            }
            if (f != nullptr && !core::unmusterable_reason(*f)) {
                for (const core::RosterPoolEntry& e : core::random_roster_pool(*f, source.resolve)) {
                    if (e.left_out && e.left_out->rfind("D-144", 0) == 0) sf.left_out.push_back(e.name + ": " + *e.left_out);
                }
            }
            if (!wanted(id)) continue;
            for (const std::string& l : sf.left_out) report.text += "left out " + id + ": " + l + "\n";
            if (sf.unmusterable) {
                std::snprintf(buf, sizeof buf, "faction %s round %d: %s: ", id.c_str(), round,
                              sf.phase4         ? "not drawn (Phase 4)"
                              : sf.battle_size ? "not drawn (battle size)"
                                               : "not musterable");
                report.text += buf + *sf.unmusterable + "\n";
            } else {
                std::snprintf(buf, sizeof buf, "faction %s round %d: %s: ", id.c_str(), round,
                              sf.problems.empty() ? "ok" : "PROBLEM");
                report.text += buf + (sf.problems.empty() ? sf.list : sf.problems.front());
                if (!sf.unverified.empty()) {  // M144 (D-146)
                    report.text += "; unverified: " + std::to_string(sf.unverified.size()) + " (" + sf.unverified.front() + ")";
                }
                report.text += "\n";
            }
            report.factions.push_back(std::move(sf));
        }
        // Each musterable faction (side A) against the next (side B), on the house mission and on the pack.
        for (std::size_t k = 0; k < musterable.size(); ++k) {
            const std::string& ia = musterable[k];
            const std::string& ib = musterable[(k + 1) % musterable.size()];
            if (!wanted(ia) || ia == ib) continue;
            const std::uint64_t game_seed = (round_seed << 8) + k;
            for (const char* mission_name : {"house", "pack"}) {
                const std::string mission = mission_name;
                if ((mission == "house" && !options.house) || (mission == "pack" && !options.pack)) continue;
                SoakGame g;
                g.seed = game_seed;
                g.mission = mission;
                g.side_a = ia;
                g.side_b = ib;
                if (lists.count(ia) == 0 || lists.count(ib) == 0) {
                    g.problems.push_back("D-144: a side's roster could not be built (see its faction line)");
                } else {
                    try {
                        const core::ArmyList& la = lists.at(ia);
                        const core::ArmyList& lb = lists.at(ib);
                        const std::array<bool, 2> attach{options.a.attaches(), options.b.attaches()};
                        const std::array<bool, 2> reserves{options.a.places_reserves(), options.b.places_reserves()};
                        const core::GameState state =
                            mission == "house"
                                ? custom_battle_state(source, la, lb, k % 2 == 0 ? core::Side::A : core::Side::B,
                                                      core::DeploymentMode::Auto, attach, reserves)
                                : mission_pack_battle_state(source, repo_root, la, lb,
                                                            roster_pack_choice(matrix, la, lb, 0, game_seed), attach,
                                                            reserves);
                        const GameRecord r = play_bot_game(state, game_seed, options.a, options.b, options.step_cap);
                        g.end_round = r.end_round;
                        g.steps = r.steps;
                        g.rejected = r.rejected;
                        g.reverted = r.reverted;
                        g.fallbacks = r.fallbacks;
                        g.winner = r.winner;
                        g.problems = r.problems;
                        g.clean = r.finished && r.rejected == 0 && r.reverted == 0;
                        if (!r.finished && g.problems.empty()) g.problems.push_back("unfinished (step cap)");
                    } catch (const std::exception& e) {
                        g.problems.push_back(std::string("exception: ") + e.what());
                    }
                }
                std::snprintf(buf, sizeof buf,
                              "game %s vs %s %s seed %llu: %s round %d steps %zu winner %s rejected %zu reverted %zu "
                              "fallbacks %zu",
                              ia.c_str(), ib.c_str(), mission.c_str(), static_cast<unsigned long long>(game_seed),
                              g.clean ? "clean" : "PROBLEM", g.end_round, g.steps,
                              g.winner ? (*g.winner == core::Side::A ? "A" : "B") : "none", g.rejected, g.reverted,
                              g.fallbacks);
                report.text += buf;
                for (const std::string& p : g.problems) report.text += "; " + p;
                report.text += "\n";
                std::fputs(report.text.substr(report.text.rfind('\n', report.text.size() - 2) + 1).c_str(), stderr);
                report.games.push_back(std::move(g));
            }
        }
    }
    int musterable_factions = 0;
    int clean_factions = 0;
    int phase4_factions = 0;
    int size_factions = 0;
    int unverified_rows = 0;
    std::size_t left_out = 0;
    for (const SoakFaction& f : report.factions) {
        if (f.round == 0) left_out += f.left_out.size();
        phase4_factions += f.phase4 ? 1 : 0;
        size_factions += f.battle_size ? 1 : 0;
        unverified_rows += f.unverified.empty() ? 0 : 1;
        if (f.unmusterable) continue;
        ++musterable_factions;
        const bool games_clean = std::all_of(report.games.begin(), report.games.end(), [&](const SoakGame& g) {
            return (g.side_a != f.id && g.side_b != f.id) || g.clean;
        });
        clean_factions += f.problems.empty() && games_clean ? 1 : 0;
    }
    const auto count = [&report](const std::string& mission) {
        int n = 0;
        int c = 0;
        for (const SoakGame& g : report.games) {
            if (g.mission != mission) continue;
            ++n;
            c += g.clean ? 1 : 0;
        }
        return std::make_pair(c, n);
    };
    const auto [house_clean, house_n] = count("house");
    const auto [pack_clean, pack_n] = count("pack");
    std::snprintf(buf, sizeof buf,
                  "soak: %zu faction rows, %d drawn, %d clean (the rows' rosters and every game they played), %d not "
                  "drawn for Phase 4, %d not drawn at this battle size; %d rosters with legality unverified (D-146); "
                  "house mission %d of %d games clean, mission pack %d of %d; %zu datasheet rows left out for Phase 4\n",
                  report.factions.size(), musterable_factions, clean_factions, phase4_factions, size_factions,
                  unverified_rows, house_clean, house_n, pack_clean, pack_n, left_out);
    report.text += buf;
    return report;
}

}  // namespace wh40k::ai
