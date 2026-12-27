// M111 (D-113): the client's side of transports (18, 24.14, 24.31): the log lines of UnitEmbarked, DisembarkStarted,
// UnitDisembarked, DisembarkCancelled, FiringDeckWeapons and a unit staying embarked; the decision's buttons (stay
// embarked, disembark, the set-up's auto-place / by hand / cancel, embark or not); the placement editor and its drawn
// circle for a disembark; the Game panel's lines and unit numbers counting embarked units; the help; Firing Deck in the
// shooting editor; the builder's "Embarked in" choice; a session that saves and loads.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "action_text.hpp"
#include "army_builder.hpp"
#include "board_interaction.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/state/transports.hpp"
#include "deploy_card.hpp"
#include "deploy_plan.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "saved_game.hpp"
#include "session.hpp"
#include "shot_plan.hpp"
#include "test_helpers.hpp"
#include "unit_style.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

GameState fixture() {
    return load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m111_transports_44x30.json",
                         wh40k::test::repo_root());
}

constexpr UnitId kTransport{1};
constexpr UnitId kPassengers{2};
constexpr UnitId kGants{4};

// A session on the fixture, every decision answered with its first legal action, until `done`.
template <typename Done>
GameSession played_until(Done done) {
    GameSession s = GameSession::new_game(fixture(), 111, {true, true}, {false, false});
    for (int guard = 0; guard < 3000 && s.state().pending && !done(s.state()); ++guard) {
        std::vector<GameAction> legal = legal_actions(s.state(), s.state().pending->side);
        GameAction a = legal.front();
        if (auto* oc = std::get_if<action::OrderCasualties>(&a); oc != nullptr && oc->priority.empty()) {
            for (const Model& m : find_unit_anywhere(s.state(), oc->target)->models) oc->priority.push_back(m.id);
        }
        (void)s.submit(a);
    }
    return s;
}

bool at_move_units(const GameState& gs) {
    return gs.flow.battle_round == 1 && gs.flow.stage == Stage::MoveUnits && gs.pending && gs.pending->side == Side::A;
}

bool at_shoot(const GameState& gs) {
    return gs.flow.battle_round == 1 && gs.pending && gs.pending->side == Side::A &&
           std::holds_alternative<decision::Shoot>(gs.pending->kind);
}

}  // namespace

TEST(M111_EventText, TheLogLines) {
    EXPECT_TRUE(contains(format_event(event::UnitEmbarked{UnitId{3}, kTransport, Side::A}),
                         "Side A's unit 3 embarks within unit 1 (it is no longer on the battlefield)"));
    EXPECT_TRUE(contains(format_event(event::DisembarkStarted{kPassengers, kTransport, DisembarkMode::Combat}),
                         "unit 2 makes a disembark move from unit 1: Combat Disembark (a hazard roll per model"));
    EXPECT_TRUE(contains(format_event(event::DisembarkStarted{kPassengers, kTransport, DisembarkMode::Emergency}),
                         "unit 1 is destroyed with unit 2 embarked within it: it must make an emergency disembark move"));
    EXPECT_TRUE(contains(format_event(event::UnitDisembarked{kPassengers, kTransport, DisembarkMode::Tactical, Side::A}),
                         "disembarks from unit 1 (Tactical Disembark); it now makes a normal or advance move"));
    const std::string emergency = format_event(event::UnitDisembarked{
        kPassengers, kTransport, DisembarkMode::Emergency, Side::A, {ModelId{3}, ModelId{4}}, true});
    EXPECT_TRUE(contains(emergency, "2 models could not be set up and are destroyed; it is battle-shocked"));
    EXPECT_TRUE(contains(emergency, "[18.05]"));
    EXPECT_TRUE(contains(format_event(event::DisembarkCancelled{kPassengers, kTransport}),
                         "unit 2 can't be set up, so it stays embarked within unit 1"));
    EXPECT_TRUE(contains(format_event(event::FiringDeckWeapons{kTransport, {ModelId{2}}, {"Bolt Rifle"}, 2, {kPassengers}}),
                         "unit 1 resolves its Firing Deck: it has Bolt Rifle (model 2) for its attacks; unit 2 can't shoot"));
    EXPECT_TRUE(contains(format_event(event::UnitRemainedStationary{kPassengers, false, true}),
                         "it stays embarked within its TRANSPORT"));
}

TEST(M111_Decision, TheButtonsOfAnEmbarkedUnitAndItsSetUp) {
    GameSession s = played_until(at_move_units);
    ASSERT_TRUE(at_move_units(s.state()));
    const GameState& gs = s.state();
    EXPECT_EQ(action_label(gs, action::StartMove{kPassengers, MoveType::RemainStationary, std::nullopt}),
              "Stay embarked: Intercessor Squad 2 (in Stand-in Transport 1)");
    EXPECT_EQ(action_label(gs, action::StartDisembark{kPassengers, DisembarkMode::Tactical}),
              "Disembark (Tactical): Intercessor Squad 2");
    // They are step buttons of the board mode (the embarked unit has no place on the board).
    const BoardInteraction board(gs, legal_actions(gs, Side::A));
    const std::vector<GameAction> steps = board.step_buttons();
    EXPECT_NE(std::find(steps.begin(), steps.end(), GameAction{action::StartDisembark{kPassengers, DisembarkMode::Tactical}}),
              steps.end());
    // D-190 part 39: and a row of the panel each, with what it does.
    const ArrivalChooser rows = disembark_chooser(gs, steps);
    ASSERT_FALSE(rows.rows.empty());
    ASSERT_EQ(rows.rows.size(), rows.actions.size());
    EXPECT_EQ(rows.rows.front().unit, kPassengers);
    EXPECT_TRUE(contains(rows.rows.front().line, "Get out of Stand-in Transport 1")) << rows.rows.front().line;
    EXPECT_TRUE(disembark_chooser(gs, {}).rows.empty());
    ASSERT_TRUE(s.submit(action::StartDisembark{kPassengers, DisembarkMode::Tactical}).ok());
    const GameState& now = s.state();
    const std::vector<GameAction> legal = legal_actions(now, Side::A);
    ASSERT_EQ(legal.size(), 3u);
    EXPECT_EQ(action_label(now, legal[0]), "Disembark: Intercessor Squad 2 (auto-place)");
    EXPECT_EQ(action_label(now, legal[1]), "Disembark: Intercessor Squad 2 (by hand)");
    EXPECT_EQ(action_label(now, legal[2]), "Cancel the disembark: Intercessor Squad 2 stays embarked");
    EXPECT_EQ(action_label(now, action::Embark{UnitId{3}, kTransport}),
              "Embark within Stand-in Transport 1: Intercessor Squad 3");
    EXPECT_EQ(action_label(now, action::DeclineEmbark{UnitId{3}}), "Don't embark: Intercessor Squad 3");
}

TEST(M111_Editor, ADisembarkByHand) {
    GameSession s = played_until(at_move_units);
    ASSERT_TRUE(s.submit(action::StartDisembark{kPassengers, DisembarkMode::Tactical}).ok());
    const GameState& gs = s.state();
    std::optional<DeployPlan> plan = DeployPlan::start(gs, kPassengers);
    ASSERT_TRUE(plan);
    EXPECT_TRUE(plan->from_proposal());
    EXPECT_TRUE(plan->problems(gs).empty());
    // Moved 6" east: core's reason, with the models at fault.
    plan->translate(wh40k::test::in(6.0f), 0.0f);
    const std::vector<SetUpProblem> problems = plan->problems(gs);
    ASSERT_FALSE(problems.empty());
    EXPECT_TRUE(contains(problems.front().reason, "18.04:")) << problems.front().reason;
    // The circle drawn: the transport model's base grown by 3".
    const std::optional<DisembarkView> view = disembark_view(gs, kPassengers);
    ASSERT_TRUE(view);
    const Model& t = gs.find_unit(kTransport)->models.front();
    EXPECT_EQ(view->centre, t.position);
    EXPECT_NEAR(view->radius_mm, t.base.diameter_mm * 0.5f + wh40k::test::in(3.0f), 0.01f);
    EXPECT_EQ(view->mode, DisembarkMode::Tactical);
    EXPECT_FALSE(view->engage);
    EXPECT_FALSE(disembark_view(gs, UnitId{3}));  // not disembarking
}

TEST(M111_Panel, TheEmbarkedUnitsAndTheirNumbers) {
    const GameState gs = fixture();
    const std::vector<ReserveLine> a = embarked_lines(gs, Side::A);
    ASSERT_EQ(a.size(), 1u);
    EXPECT_EQ(a[0].unit, kPassengers);
    EXPECT_EQ(a[0].text, "Intercessor Squad 2: 5 models, 90 pts, embarked within Stand-in Transport 1");
    EXPECT_TRUE(embarked_lines(gs, Side::B).empty());
    // D-065: the embarked unit has its number and shade among its side's units.
    EXPECT_EQ(unit_display_name(gs, kPassengers), "Intercessor Squad 2");
    EXPECT_EQ(unit_display_name(gs, UnitId{3}), "Intercessor Squad 3");
    EXPECT_TRUE(unit_style(gs, kPassengers).has_value());
}

TEST(M111_Help, TransportsAndFiringDeck) {
    EXPECT_EQ(transports_help().rule, "18.01-18.05");
    EXPECT_TRUE(transports_help().in_this_game);
    EXPECT_TRUE(contains(transports_help().summary, "emergency disembark"));
    const HelpEntry keyword = keyword_help("Transport");
    EXPECT_TRUE(keyword.in_this_game);
    EXPECT_EQ(keyword.rule, "18.01");
    EXPECT_TRUE(contains(keyword_help("Dedicated Transport").summary, "scout move (24.31)"));
    const HelpEntry deck = unit_ability_help(*parse_unit_ability("Firing Deck 2"));
    EXPECT_TRUE(deck.in_this_game);
    EXPECT_TRUE(contains(deck.summary, "up to 2 of their models"));
    EXPECT_FALSE(contains(deck.summary, "Not applied"));
}

TEST(M111_Shooting, FiringDeckInTheShootingEditor) {
    const GameSession s = played_until(at_shoot);
    ASSERT_TRUE(at_shoot(s.state()));
    const GameState& gs = s.state();
    const std::vector<FiringDeckWeapon> options = firing_deck_options(gs, kTransport);
    ASSERT_EQ(options.size(), 10u);
    EXPECT_EQ(firing_deck_label(gs, options[0]), "Bolt Rifle (model 2, Intercessor Squad 2)");
    // Toggling: one weapon per model, at most X.
    std::vector<FiringDeckWeapon> chosen = toggle_firing_deck({}, options[0], 2);
    EXPECT_EQ(chosen, std::vector<FiringDeckWeapon>{options[0]});
    chosen = toggle_firing_deck(chosen, options[1], 2);  // the same model's Bolt pistol replaces its Bolt Rifle
    EXPECT_EQ(chosen, std::vector<FiringDeckWeapon>{options[1]});
    chosen = toggle_firing_deck(chosen, options[2], 2);
    chosen = toggle_firing_deck(chosen, options[4], 2);  // a third model: refused, at X
    EXPECT_EQ(chosen.size(), 2u);
    chosen = toggle_firing_deck(chosen, options[1], 2);  // off again
    EXPECT_EQ(chosen, std::vector<FiringDeckWeapon>{options[2]});
    // The plan: the transport model has the lent weapon among its options, and the Shoot carries it.
    const ShotPlan plain(gs, kTransport, ShootingType::Normal);
    const ShotPlan with(gs, kTransport, ShootingType::Normal, {options[0]});
    EXPECT_GT(with.options().size(), plain.options().size());
    const bool lent = std::any_of(with.options().begin(), with.options().end(),
                                  [](const ShotOption& o) { return o.declaration.weapon_index == 2; });
    EXPECT_TRUE(lent);
    const action::Shoot a = with.expand();
    EXPECT_EQ(a.firing_deck, std::vector<FiringDeckWeapon>{options[0]});
    EXPECT_TRUE(validate_action(gs, Side::A, a).ok()) << validate_action(gs, Side::A, a).reasons.front();
    EXPECT_TRUE(contains(action_label(gs, a), "(Firing Deck: 1 weapon)"));
}

TEST(M111_ArmyBuilder, TheEmbarkedInChoice) {
    // A data root with the stand-in TRANSPORT among the Chaos Space Marines' datasheets (none of the factions' is one).
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "wh40k_m111_builder";
    fs::remove_all(root);
    fs::create_directories(root / "tests/data");
    fs::copy(wh40k::test::repo_root() / "data", root / "data", fs::copy_options::recursive);
    fs::copy(wh40k::test::repo_root() / "tests/data/units", root / "tests/data/units", fs::copy_options::recursive);
    nlohmann::json factions = wh40k::core::read_json_file(root / "data/factions.json");
    factions["factions"][0]["unit_files"].push_back("tests/data/units/m111_stand_in_transport.json");
    std::ofstream(root / "data/factions.json") << factions.dump(2);
    ArmyBuilder b(root);
    // The stock Chaos Space Marines: Legionaries 1, Chaos Lord 2, Terminators 3, Havocs 4, Legionaries 5: no choice yet.
    EXPECT_TRUE(b.embark_options(Side::A, 0).empty());
    ASSERT_EQ(b.add_unit(Side::A, "tests/data/units/m111_stand_in_transport.json"), std::nullopt);
    const std::size_t t = b.list(Side::A).units.size() - 1;
    const std::vector<AttachOptionView> options = b.embark_options(Side::A, 0);
    ASSERT_EQ(options.size(), 2u);
    EXPECT_EQ(options[0].label, "Not embarked");
    EXPECT_TRUE(options[0].chosen);
    EXPECT_EQ(options[1].bodyguard, t);
    EXPECT_FALSE(options[1].refusal.has_value());
    // The ten Terminators take 20 spaces: refused. The ten Legionaries fit (10), and then the Havocs (5) don't.
    const std::optional<std::string> terminators = b.set_embarked_in(Side::A, 2, t);
    ASSERT_TRUE(terminators);
    EXPECT_TRUE(contains(*terminators, "takes up the space of 20 models")) << *terminators;
    ASSERT_EQ(b.set_embarked_in(Side::A, 0, t), std::nullopt);
    const std::optional<std::string> full = b.set_embarked_in(Side::A, 3, t);
    ASSERT_TRUE(full);
    EXPECT_TRUE(contains(*full, "has 0 left of its transport capacity")) << *full;
    EXPECT_TRUE(b.embark_options(Side::A, 3)[1].refusal.has_value());
    EXPECT_EQ(b.list(Side::A).units[0].embarked_in, t);
    // Removing a unit before the transport keeps the link.
    ASSERT_EQ(b.remove_unit(Side::A, 1), std::nullopt);
    EXPECT_EQ(b.list(Side::A).units[0].embarked_in, t - 1);
    fs::remove_all(root);
}

TEST(M111_Session, EmbarkedUnitsSaveAndLoad) {
    GameSession s = played_until(at_move_units);
    ASSERT_TRUE(s.submit(action::StartDisembark{kPassengers, DisembarkMode::Tactical}).ok());
    const nlohmann::json saved = s.to_save_json();
    EXPECT_EQ(saved.at("format").get<int>(), kReplayFormatCurrent);
    const GameSession loaded = GameSession::from_save_json(saved);
    EXPECT_EQ(loaded.state(), s.state());
    ASSERT_TRUE(loaded.state().flow.disembark.has_value());
    EXPECT_EQ(loaded.state().embarked.size(), 1u);
}

// Saves for the screenshots (docs/dev/client_flags.md): `--load <save> --screenshot <png>`. Run on purpose only, with
// WH40K_SCREEN_DIR set:
//   wh40k_client_tests --gtest_also_run_disabled_tests --gtest_filter=M111_Screens.DISABLED_WriteSaves
TEST(M111_Screens, DISABLED_WriteSaves) {
    const char* dir = std::getenv("WH40K_SCREEN_DIR");
    if (dir == nullptr) GTEST_SKIP() << "set WH40K_SCREEN_DIR";
    const std::filesystem::path out(dir);
    // Side A's Move Units: the transport and the embarked unit's buttons (the Game panel lists it embarked).
    GameSession move = played_until(at_move_units);
    save_game_file(out / "m111_move_units.json", move, SavePlayers{});
    // Its disembark set-up's buttons.
    ASSERT_TRUE(move.submit(action::StartDisembark{kPassengers, DisembarkMode::Tactical}).ok());
    save_game_file(out / "m111_disembark.json", move, SavePlayers{});
    // Side A's Shoot step: the transport's shooting with Firing Deck's checkboxes.
    const GameSession shoot = played_until(at_shoot);
    save_game_file(out / "m111_shoot.json", shoot, SavePlayers{});
}
