// M114 (D-116): the client's side of 23 Aircraft: the log lines of AircraftPlacedInReserves and of app 20.01.02's
// ReservesDestroyed, the AIRCRAFT keyword's help and the strategic reserves help, the army builder adding an AIRCRAFT unit
// in strategic reserves (23.01), and a session on the M114 replay saving and loading with a repositioned unit.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/state/reserves.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

Replay m114_replay() { return load_replay(wh40k::test::repo_root() / "tests/replays/m114_aircraft.json"); }

}  // namespace

TEST(M114_EventText, TheLogLines) {
    EXPECT_EQ(format_event(GameEvent{event::AircraftPlacedInReserves{UnitId{1}, Side::A}}),
              "[23.02] Side A's unit 1 (AIRCRAFT) returns to strategic reserves at the end of its opponent's turn");
    EXPECT_TRUE(contains(format_event(GameEvent{event::ReservesDestroyed{UnitId{5}, Side::B, true}}),
                         "Side B's unit 5 is in strategic reserves at the end of the battle's final turn, so it is "
                         "destroyed"));
    // 20.03's line is unchanged.
    EXPECT_TRUE(contains(format_event(GameEvent{event::ReservesDestroyed{UnitId{5}, Side::B}}),
                         "has not arrived from strategic reserves by the end of battle round 3"));
}

TEST(M114_Help, TheAircraftKeywordAndStrategicReserves) {
    const HelpEntry h = keyword_help("Aircraft");
    EXPECT_EQ(h.title, "AIRCRAFT");
    EXPECT_EQ(h.rule, "23.01-23.04");
    EXPECT_TRUE(h.in_this_game);
    EXPECT_TRUE(contains(h.summary, "starts in strategic reserves"));
    EXPECT_TRUE(contains(h.summary, "only FLYING units can charge it"));
    EXPECT_TRUE(contains(h.summary, "Plunging Fire, 23.03"));
    EXPECT_EQ(aircraft_help().summary, h.summary);
    EXPECT_TRUE(contains(strategic_reserves_help().summary, "AIRCRAFT units must start in reserves"));
}

TEST(M114_ArmyBuilder, AnAircraftUnitIsAddedInStrategicReserves) {
    // A data root with the stand-in fighter among the Chaos Space Marines' datasheets (none of the factions' is AIRCRAFT).
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "wh40k_m114_builder";
    fs::remove_all(root);
    fs::create_directories(root / "tests/data");
    fs::copy(wh40k::test::repo_root() / "data", root / "data", fs::copy_options::recursive);
    fs::copy(wh40k::test::repo_root() / "tests/data/units", root / "tests/data/units", fs::copy_options::recursive);
    nlohmann::json factions = read_json_file(root / "data/factions.json");
    factions["factions"][0]["unit_files"].push_back("tests/data/units/m114_stand_in_aircraft.json");
    std::ofstream(root / "data/factions.json") << factions.dump(2);
    ArmyBuilder b(root);
    ASSERT_EQ(b.add_unit(Side::A, "tests/data/units/m114_stand_in_aircraft.json"), std::nullopt);
    const std::size_t f = b.list(Side::A).units.size() - 1;
    EXPECT_TRUE(b.list(Side::A).units[f].reserves);  // 23.01
    // Taken out of reserves, the list has 23.01's problem.
    ASSERT_EQ(b.set_reserves(Side::A, f, false), std::nullopt);
    const DatasheetResolver resolve = caching_datasheet_resolver(root);
    bool reported = false;
    for (const ArmyProblem& p : reserves_problems(b.list(Side::A), resolve, 1000)) {
        reported = reported || contains(p.reason, "23.01 (D-116)");
    }
    EXPECT_TRUE(reported);
    fs::remove_all(root);
}

TEST(M114_Session, ARepositionedUnitSavesAndLoads) {
    const Replay r = m114_replay();
    GameSession s = GameSession::new_game(*r.initial.state, std::nullopt, {false, false}, {false, false});
    for (const ReplayStep& step : r.steps) ASSERT_TRUE(s.submit(step.action).ok());
    const Unit* f = find_in_reserves(s.state(), UnitId{1});
    ASSERT_NE(f, nullptr);
    EXPECT_TRUE(f->repositioned);
    const nlohmann::json saved = s.to_save_json();
    EXPECT_EQ(saved.at("format").get<int>(), kReplayFormatCurrent);
    const GameSession loaded = GameSession::from_save_json(saved);
    EXPECT_EQ(loaded.state(), s.state());
    // The log has the line of the fighter's return.
    bool logged = false;
    for (const LogEntry& entry : s.log()) {
        for (const GameEvent& e : entry.events) {
            logged = logged || contains(format_event(e), "(AIRCRAFT) returns to strategic reserves");
        }
    }
    EXPECT_TRUE(logged);
}
