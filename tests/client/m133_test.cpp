// M133 (D-135): the client for missions: the custom battle on the mission pack (each side's force disposition and the
// matchup's layout), the Mission panel (both primaries and every secondary card with its VP per battle round; the
// secondary choice secret until both players have chosen), the cards in words, the decision bar's pickers (the
// secondary choice, a card rule's selection) and the board's operation markers and tags.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "card_text.hpp"
#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/primary_cards.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/secondary_cards.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/mission_state.hpp"
#include "core/rules/secondaries.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/objectives.hpp"
#include "launch_options.hpp"
#include "mission_picks.hpp"
#include "mission_view.hpp"
#include "phase_track.hpp"
#include "settings.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using wh40k::test::decider;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
namespace fs = std::filesystem;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

constexpr const char* kSecondariesFixture = "tests/data/scenarios/m128_secondaries.json";

// The M128 fixture (Take and Hold against Purge the Foe, the 18 secondary cards), started, at Side A's secondary choice.
GameState at_secondary_choice() {
    GameState gs = load_scenario(repo_root() / kSecondariesFixture, repo_root());
    start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return std::holds_alternative<decision::ChooseSecondaryMissions>(g.pending->kind);
    });
    EXPECT_TRUE(gs.pending && std::holds_alternative<decision::ChooseSecondaryMissions>(gs.pending->kind));
    return gs;
}

const SideMissionView& side_view(const MissionPanelView& v, Side s) { return v.sides[side_index(s)]; }

}  // namespace

// ==== The custom battle on the mission pack ====

TEST(M133_CustomPack, EveryPairingBuildsAndStartsOnEachOfItsLayouts) {
    ArmyBuilder b(repo_root());
    ASSERT_TRUE(b.pack_available());
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    std::size_t games = 0;
    for (const ForceDisposition a : kForceDispositions) {
        for (const ForceDisposition d : kForceDispositions) {
            ASSERT_EQ(b.set_disposition(Side::A, a), std::nullopt);
            ASSERT_EQ(b.set_disposition(Side::B, d), std::nullopt);
            const std::vector<LayoutOption> layouts = b.pack_layouts();
            ASSERT_EQ(layouts.size(), 3u) << force_disposition_name(a) << " v " << force_disposition_name(d);
            for (std::size_t i = 0; i < layouts.size(); ++i) {
                ASSERT_EQ(b.set_pack_layout(i), std::nullopt);
                EXPECT_EQ(b.pack_layout_index(), i);
                EXPECT_FALSE(contains(layouts[i].name, ".json")) << layouts[i].name;  // the file's name, read
                GameState gs = b.battle_state();
                ASSERT_TRUE(is_mission_pack(gs));
                EXPECT_EQ(gs.mission->pack->dispositions[0], a);
                EXPECT_EQ(gs.mission->pack->dispositions[1], d);
                EXPECT_EQ(gs.mission->pack->layout, layouts[i].name);
                EXPECT_TRUE(has_secondaries(gs));
                // Each side's primary is the matrix's card, named as the builder names it.
                for (const Side side : {Side::A, Side::B}) {
                    const auto it = std::find_if(gs.mission->cards.begin(), gs.mission->cards.end(), [side](const ScoringCard& c) {
                        return c.side == side && c.kind == CardKind::Primary;
                    });
                    ASSERT_NE(it, gs.mission->cards.end());
                    EXPECT_EQ(it->name, b.pack_primary(side));
                }
                EXPECT_EQ(gs.units.size(), 0u);  // set up by hand (D-128)
                start_game(gs);
                ASSERT_TRUE(gs.pending);
                EXPECT_TRUE(std::holds_alternative<decision::ChooseAttacker>(gs.pending->kind));  // step 5, rolled inline
                ++games;
            }
        }
    }
    EXPECT_EQ(games, 75u);
}

TEST(M133_CustomPack, ADispositionKeepsTheLayoutsPlaceAndAWrongLayoutIsRefused) {
    ArmyBuilder b(repo_root());
    EXPECT_FALSE(b.mission_pack());
    EXPECT_TRUE(b.pack_layouts().empty());
    EXPECT_TRUE(b.set_disposition(Side::A, ForceDisposition::Disruption).has_value());  // the pack is off
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    EXPECT_EQ(b.mission_pack()->layout, "data/layouts/take_and_hold_mirror_1.json");
    ASSERT_EQ(b.set_pack_layout(2), std::nullopt);
    ASSERT_EQ(b.set_disposition(Side::B, ForceDisposition::PurgeTheFoe), std::nullopt);
    EXPECT_EQ(b.mission_pack()->layout, "data/layouts/take_and_hold_vs_purge_the_foe_3.json");  // the third again
    EXPECT_TRUE(b.set_pack_layout(3).has_value());
    MissionPackChoice wrong = *b.mission_pack();
    wrong.layout = "data/layouts/take_and_hold_mirror_1.json";
    const std::optional<std::string> refused = b.set_mission_pack(wrong);
    ASSERT_TRUE(refused);
    EXPECT_TRUE(contains(*refused, "D-128")) << *refused;
    EXPECT_EQ(b.mission_pack()->layout, "data/layouts/take_and_hold_vs_purge_the_foe_3.json");  // unchanged
    EXPECT_EQ(b.pack_primary(Side::A), "Immovable Object");
    EXPECT_EQ(b.pack_primary(Side::B), "Unstoppable Force");
    // The scenario is core's mission_pack_battle_scenario: no battlefield, zones or formations of its own.
    const nlohmann::json j = b.battle_scenario();
    EXPECT_EQ(j.at("mission_pack").at("layout"), "data/layouts/take_and_hold_vs_purge_the_foe_3.json");
    EXPECT_FALSE(j.contains("battlefield"));
    for (const auto& u : j.at("sides").at("A").at("units")) EXPECT_FALSE(u.contains("formation"));
    // Off again: the objective mission's battle, as before.
    ASSERT_EQ(b.set_mission_pack(std::nullopt), std::nullopt);
    EXPECT_FALSE(b.battle_scenario().contains("mission_pack"));
}

TEST(M133_Settings, TheMissionPackIsSavedAndAnOlderFileReadsAsBefore) {
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.set_disposition(Side::A, ForceDisposition::Reconnaissance), std::nullopt);
    ASSERT_EQ(b.set_pack_layout(1), std::nullopt);
    const CustomBattleSettings s = b.settings();
    ASSERT_TRUE(s.mission_pack);
    const nlohmann::json j = custom_battle_to_json(s);
    EXPECT_EQ(j.at("mission_pack").at("dispositions").at("A"), "reconnaissance");
    EXPECT_FALSE(j.at("mission_pack").contains("matrix"));  // the default matrix is left out
    EXPECT_EQ(custom_battle_from_json(j), s);
    ArmyBuilder c(repo_root());
    c.apply(custom_battle_from_json(j));
    EXPECT_EQ(c.mission_pack(), b.mission_pack());
    // An older settings file has no "mission_pack": the pack is off, and writing it back leaves it out.
    const CustomBattleSettings old = custom_battle_from_json(nlohmann::json::object());
    EXPECT_FALSE(old.mission_pack);
    EXPECT_FALSE(custom_battle_to_json(old).contains("mission_pack"));
    // A layout the matrix doesn't list for the matchup is dropped when applied.
    nlohmann::json bad = j;
    bad["mission_pack"]["layout"] = "data/layouts/disruption_mirror_1.json";
    c.apply(custom_battle_from_json(bad));
    EXPECT_FALSE(c.mission_pack());
}

TEST(M133_Launch, MissionPackFlagSetsTheDispositionsAndLayout) {
    const LaunchOptions o = parse_launch_args({"--mission-pack", "disruption,priority_assets,2"});
    ASSERT_TRUE(o.mission_pack);
    EXPECT_TRUE(o.custom_battle());
    EXPECT_EQ(o.mission_pack->dispositions[0], ForceDisposition::Disruption);
    EXPECT_EQ(o.mission_pack->layout, 1u);
    ArmyBuilder b(repo_root());
    apply_launch_armies(o, b);
    ASSERT_TRUE(b.mission_pack());
    EXPECT_EQ(b.mission_pack()->dispositions[1], ForceDisposition::PriorityAssets);
    EXPECT_EQ(b.pack_layout_index(), 1u);
    EXPECT_THROW((void)parse_launch_args({"--mission-pack", "disruption"}), std::invalid_argument);
    EXPECT_THROW((void)parse_launch_args({"--mission-pack", "disruption,nobody"}), std::invalid_argument);
    EXPECT_THROW((void)parse_launch_args({"--mission-pack", "disruption,disruption,4"}), std::invalid_argument);
    EXPECT_THROW((void)parse_launch_args({"--mission-pack", "disruption,disruption", "--scenario", "x.json"}),
                 std::invalid_argument);
}

// ==== The Mission panel ====

TEST(M133_MissionView, BothPrimariesAndTheSecondaryChoiceSecretUntilBothHaveChosen) {
    GameState gs = at_secondary_choice();
    ASSERT_EQ(gs.pending->side, Side::A);
    std::optional<MissionPanelView> v = mission_panel_view(gs);
    ASSERT_TRUE(v);
    EXPECT_EQ(v->battle_rounds, 5);
    ASSERT_TRUE(v->layout);
    for (const Side side : {Side::A, Side::B}) {
        const SideMissionView& s = side_view(*v, side);
        ASSERT_EQ(s.primaries.size(), 1u);
        EXPECT_EQ(s.primaries.front().vp_by_round.size(), 5u);
        EXPECT_FALSE(s.primaries.front().lines.empty());
        EXPECT_EQ(s.secondary_mode, "Choosing...");
        ASSERT_TRUE(s.role);  // step 5 is over
    }
    EXPECT_EQ(side_view(*v, Side::A).disposition, "Take and Hold");
    EXPECT_EQ(side_view(*v, Side::B).disposition, "Purge the Foe");
    EXPECT_EQ(side_view(*v, Side::A).primaries.front().name, "Immovable Object");
    EXPECT_EQ(side_view(*v, Side::B).primaries.front().name, "Unstoppable Force");
    EXPECT_EQ(v->caps.size(), 3u);
    // Side A chooses Fixed: hidden from both while Side B chooses.
    const std::vector<std::string> fixed = fixed_cards(gs);
    ASSERT_GE(fixed.size(), 2u);
    apply_action(gs, Side::A, action::ChooseSecondaryMissions{SecondaryMode::Fixed, {fixed[0], fixed[1]}});
    v = mission_panel_view(gs);
    EXPECT_TRUE(side_view(*v, Side::A).secondary_hidden);
    EXPECT_TRUE(contains(side_view(*v, Side::A).secondary_mode, "secret"));
    EXPECT_TRUE(side_view(*v, Side::A).secondaries.empty());
    EXPECT_EQ(side_view(*v, Side::B).secondary_mode, "Choosing...");
    // Side B chooses Tactical: both revealed.
    apply_action(gs, Side::B, action::ChooseSecondaryMissions{SecondaryMode::Tactical, {}});
    v = mission_panel_view(gs);
    const SideMissionView& a = side_view(*v, Side::A);
    const SideMissionView& b = side_view(*v, Side::B);
    EXPECT_FALSE(a.secondary_hidden);
    EXPECT_EQ(a.secondary_mode, "Fixed");
    ASSERT_EQ(a.secondaries.size(), 2u);
    EXPECT_TRUE(a.secondaries[0].fixed);
    EXPECT_EQ(a.secondaries[0].status, "active");
    EXPECT_EQ(b.secondary_mode, "Tactical");
    EXPECT_EQ(b.deck_left, gs.mission->secondaries->deck.size());
    EXPECT_TRUE(b.secondaries.empty());  // nothing drawn yet
}

TEST(M133_MissionView, TheHandAndTheVpPerCardPerBattleRound) {
    GameState gs = at_secondary_choice();
    apply_action(gs, Side::A, action::ChooseSecondaryMissions{SecondaryMode::Tactical, {}});
    apply_action(gs, Side::B, action::ChooseSecondaryMissions{SecondaryMode::Tactical, {}});
    // On to the first turn's Movement phase: the first player's two cards are drawn in its Command phase.
    wh40k::test::play_neutral_until(gs, [](const GameState& g) { return g.flow.stage == Stage::MoveUnits; });
    const Side first = gs.first_turn;
    std::optional<MissionPanelView> v = mission_panel_view(gs);
    ASSERT_TRUE(v);
    const SideMissionView& s = side_view(*v, first);
    ASSERT_EQ(s.secondaries.size(), active_secondaries(gs, first).size());
    EXPECT_GE(s.secondaries.size(), 1u);
    for (const CardVpView& c : s.secondaries) {
        EXPECT_FALSE(c.primary);
        EXPECT_FALSE(c.fixed);
        EXPECT_FALSE(c.lines.empty()) << c.name;
    }
    EXPECT_EQ(s.deck_left, secondary_hand(gs, first)->deck.size());
    // The VP per battle round, per card, and the totals (the cards' VP set here, as the engine stores them).
    const std::size_t primary = side_view(*v, first).primaries.front().card;
    const std::size_t secondary = s.secondaries.front().card;
    gs.mission->cards[primary].vp_by_round = {0, 7, 3};
    gs.mission->cards[secondary].vp_by_round = {0, 4};
    v = mission_panel_view(gs);
    const SideMissionView& t = side_view(*v, first);
    EXPECT_EQ(t.primaries.front().vp_by_round, (std::vector<int>{0, 7, 3, 0, 0}));
    EXPECT_EQ(t.primaries.front().total, 10);
    EXPECT_EQ(t.secondaries.front().total, 4);
    EXPECT_EQ(t.primary_vp, 10);
    EXPECT_EQ(t.secondary_vp, 4);
    EXPECT_EQ(t.total_vp, vp_tally(gs).total[side_index(first)]);
    EXPECT_EQ(t.other_vp, 0);  // the mission pack's mission scores nothing of its own
    // The Game panel's VP line counts the cards too.
    const std::string fourteen = std::string(first == Side::A ? "Side A" : "Side B") + " 14 (0 + 0 kills + 14 cards)";
    EXPECT_TRUE(victory_points_text(gs)->find(fourteen) != std::string::npos) << *victory_points_text(gs);
    // A discarded card keeps its VP, after the active ones.
    gs.mission->cards[secondary].active = false;
    gs.mission->secondaries->hands[side_index(first)].discarded.push_back(gs.mission->cards[secondary].name);
    v = mission_panel_view(gs);
    const SideMissionView& u = side_view(*v, first);
    EXPECT_EQ(u.secondaries.back().card, secondary);
    EXPECT_EQ(u.secondaries.back().status, "discarded");
    EXPECT_EQ(u.secondary_vp, 4);
}

TEST(M133_MissionView, NoPanelWithoutCards) {
    const GameState gs = load_scenario(repo_root() / "data/scenarios/incursion_terrain_44x60.json", repo_root());
    // D-084's house mission is a card per side since M121 (built when the battle starts): before that, no cards.
    const std::optional<MissionPanelView> v = mission_panel_view(gs);
    if (gs.mission->cards.empty()) {
        EXPECT_FALSE(v);
    } else {
        ASSERT_TRUE(v);
        EXPECT_FALSE(v->layout);
    }
    const GameState bare = load_scenario(repo_root() / "data/scenarios/rosters_44x60.json", repo_root());
    EXPECT_FALSE(mission_panel_view(bare));
}

// ==== The cards in words ====

TEST(M133_CardText, EveryRowOfEveryCardHasWords) {
    std::size_t rows = 0;
    for (const auto& entry : fs::recursive_directory_iterator(repo_root() / "data/missions/primaries")) {
        if (entry.path().extension() != ".json") continue;
        const PrimaryCardFile card = parse_primary_card(read_json_file(entry.path()), Side::A, entry.path().string());
        for (const ScoringBlock& b : card.card.blocks) {
            EXPECT_FALSE(block_heading(b, 5).empty());
            for (const ScoringRow& r : b.rows) {
                const std::string t = row_text(r);
                EXPECT_TRUE(contains(t, "VP")) << card.card.name << ": " << t;
                EXPECT_FALSE(contains(t, "items")) << card.card.name << ": " << t;
                ++rows;
            }
        }
        for (const CardRule& r : card.card.rules) EXPECT_FALSE(rule_text(r).empty()) << card.card.name;
        EXPECT_FALSE(card_lines(card.card, 5).empty()) << card.card.name;
    }
    std::size_t secondaries = 0;
    for (const auto& entry : fs::directory_iterator(repo_root() / "data/missions/secondaries")) {
        const SecondaryCard card = parse_secondary_card(read_json_file(entry.path()), entry.path().string()).card;
        ++secondaries;
        const std::vector<std::string> tactical = secondary_card_lines(card, SecondaryMode::Tactical, 5);
        EXPECT_FALSE(tactical.empty()) << card.name;
        const std::vector<std::string> fixed = secondary_card_lines(card, SecondaryMode::Fixed, 5);
        if (!card.fixed) {
            EXPECT_EQ(fixed, (std::vector<std::string>{"Can't be a Fixed mission"}));
        } else {
            EXPECT_FALSE(fixed.empty());
        }
        for (const ScoringBlock& b : card.tactical) {
            for (const ScoringRow& r : b.rows) {
                EXPECT_TRUE(contains(row_text(r), "VP")) << card.name;
                ++rows;
            }
        }
    }
    EXPECT_EQ(secondaries, 18u);
    EXPECT_GT(rows, 60u);
}

TEST(M133_CardText, BattlefieldDominanceInWords) {
    const PrimaryCardFile card = parse_primary_card(
        read_json_file(repo_root() / "data/missions/primaries/take_and_hold/battlefield_dominance.json"), Side::A, "card");
    const std::vector<std::string> lines = card_lines(card.card, 5);
    // D-161 (playtest item 3): the aim first, then each row as a sentence.
    ASSERT_EQ(lines.size(), 6u);
    EXPECT_EQ(lines[0], "Aim: " + card_summary("Battlefield Dominance"));
    EXPECT_EQ(lines[1], "Battle rounds 1-2, at the end of your turn");
    EXPECT_EQ(lines[2], "  2 VP if you control more objectives than your opponent");
    EXPECT_EQ(lines[3], "Battle rounds 2-5, at the end of your Command phase (in the last battle round: at the end of "
                        "your turn instead)");
    EXPECT_EQ(lines[4], "  +3 VP for each objective you control");
    EXPECT_EQ(lines[5], "  plus: +2 VP for each of those objectives, other than your home objective, if you control your "
                        "home objective");
}

// ==== The pickers ====

TEST(M133_MissionPicks, TheSecondaryChoiceMakesOnlyValidAnswers) {
    GameState gs = at_secondary_choice();
    MissionPicks p(gs);
    ASSERT_EQ(p.kind(), MissionPicks::Kind::SecondaryChoice);
    EXPECT_EQ(p.fixed_cards(), fixed_cards(gs));
    EXPECT_EQ(p.deck_names().size(), gs.mission->secondaries->deck.size());
    EXPECT_FALSE(p.fixed_choice());
    EXPECT_EQ(MissionPicks::problem(gs, MissionPicks::tactical()), std::nullopt);
    p.toggle_fixed(2);
    p.toggle_fixed(0);
    const std::optional<GameAction> choice = p.fixed_choice();
    ASSERT_TRUE(choice);
    const auto& two = std::get<action::ChooseSecondaryMissions>(*choice);
    EXPECT_EQ(two.fixed, (std::vector<std::string>{p.fixed_cards()[0], p.fixed_cards()[2]}));  // the deck's order
    EXPECT_EQ(MissionPicks::problem(gs, *choice), std::nullopt);
    EXPECT_FALSE(p.fixed_lines(0).empty());
    // A third pick replaces the earlier of the two.
    p.toggle_fixed(1);
    EXPECT_FALSE(p.fixed_picked(2));
    EXPECT_TRUE(p.fixed_picked(0));
    EXPECT_TRUE(p.fixed_picked(1));
    p.toggle_fixed(1);
    EXPECT_FALSE(p.fixed_choice());
    EXPECT_FALSE(contains(p.hint(), "objective"));
    // Not the decision: inactive.
    apply_action(gs, Side::A, MissionPicks::tactical());
    EXPECT_EQ(MissionPicks(gs).kind(), MissionPicks::Kind::SecondaryChoice);  // Side B's choice now
    apply_action(gs, Side::B, MissionPicks::tactical());
    EXPECT_FALSE(MissionPicks(gs).active());
}

TEST(M133_MissionPicks, ACardRuleSelectionIsAChecklistWithinItsBounds) {
    // Locate and Deny (Disruption against Priority Assets): at the start of the battle, select 5 terrain areas not
    // within your deployment zone (too many subsets for a button each).
    ArmyBuilder b(repo_root());
    ASSERT_EQ(b.use_mission_pack(), std::nullopt);
    ASSERT_EQ(b.set_disposition(Side::A, ForceDisposition::Disruption), std::nullopt);
    ASSERT_EQ(b.set_disposition(Side::B, ForceDisposition::PriorityAssets), std::nullopt);
    EXPECT_EQ(b.pack_primary(Side::A), "Locate and Deny");
    GameState gs = b.battle_state();
    start_game(gs);
    wh40k::test::play_neutral_until(gs, [](const GameState& g) {
        return std::holds_alternative<decision::SelectCardItems>(g.pending->kind);
    }, 2000);
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::SelectCardItems>(gs.pending->kind));
    MissionPicks p(gs);
    ASSERT_EQ(p.kind(), MissionPicks::Kind::CardSelection);
    EXPECT_EQ(p.card_name(), "Locate and Deny");
    EXPECT_EQ(p.min(), 5);
    EXPECT_EQ(p.max(), 5);
    ASSERT_GT(p.items().size(), 5u);
    EXPECT_EQ(p.picked_count(), 5u);  // the first five, to start
    EXPECT_TRUE(contains(p.hint(), "terrain areas")) << p.hint();
    // D-282: each area as the board labels it.
    for (const MissionPicks::Item& item : p.items()) {
        EXPECT_FALSE(contains(item.label, "terrain area")) << item.label;
        EXPECT_EQ(item.label, gs.terrain[item.id].name);
    }
    EXPECT_EQ(MissionPicks::problem(gs, p.selection()), std::nullopt);
    // A sixth pick drops the earliest: still five, still valid.
    p.toggle_item(5);
    EXPECT_FALSE(p.items()[0].picked);
    EXPECT_TRUE(p.items()[5].picked);
    EXPECT_EQ(p.picked_count(), 5u);
    EXPECT_EQ(MissionPicks::problem(gs, p.selection()), std::nullopt);
    // Four: refused, with the engine's reason.
    p.toggle_item(5);
    const std::optional<std::string> problem = MissionPicks::problem(gs, p.selection());
    ASSERT_TRUE(problem);
    EXPECT_TRUE(contains(*problem, "select 5")) << *problem;
    // The answer goes through: Side A's operation markers on the five areas.
    p.toggle_item(6);
    const GameAction answer = p.selection();
    ASSERT_EQ(MissionPicks::problem(gs, answer), std::nullopt);
    const Side side = gs.pending->side;
    apply_action(gs, side, answer);
    EXPECT_EQ(gs.mission->state->markers.size(), 5u);
    const std::vector<MissionMark> marks = mission_marks(gs);
    ASSERT_EQ(marks.size(), 5u);
    for (const MissionMark& m : marks) {
        EXPECT_TRUE(m.marker);
        EXPECT_EQ(m.owner, side);
        EXPECT_EQ(m.subject.kind, SubjectKind::TerrainArea);
    }
}

// ==== The board's marks ====

TEST(M133_MissionMarks, MarkersAndTagsOnObjectivesAreasAndUnits) {
    GameState gs = at_secondary_choice();
    ASSERT_TRUE(gs.mission->state);
    EXPECT_TRUE(mission_marks(gs).empty());
    (void)place_operation_marker(gs, Side::A, objective_subject(0));
    (void)place_operation_marker(gs, Side::A, objective_subject(0));
    (void)place_operation_marker(gs, Side::B, objective_subject(0));
    (void)add_tag(gs, MissionTag{"consecrated", objective_subject(1), Side::B, TagLifetime::Battle, 0, std::nullopt});
    ASSERT_FALSE(gs.terrain.empty());
    (void)add_tag(gs, MissionTag{"plundered", area_subject(0), Side::A, TagLifetime::Battle, 0, std::nullopt});
    std::vector<MissionMark> marks = mission_marks(gs);
    ASSERT_EQ(marks.size(), 4u);
    EXPECT_TRUE(marks[0].marker);
    EXPECT_EQ(marks[0].owner, Side::A);
    EXPECT_EQ(marks[0].count, 2);
    EXPECT_EQ(marks[0].at, gs.mission->objectives[0].centre);
    EXPECT_EQ(marks[1].owner, Side::B);
    EXPECT_EQ(marks[1].count, 1);
    EXPECT_FALSE(marks[2].marker);
    EXPECT_EQ(marks[2].text, "consecrated");
    EXPECT_EQ(marks[3].subject, area_subject(0));
    // The hover over the objective, and its lines.
    const std::vector<std::string> lines = subject_mark_lines(gs, objective_subject(0));
    EXPECT_EQ(lines, (std::vector<std::string>{"2 of Side A's operation markers", "Side B's operation marker"}));
    const std::vector<std::string> hover = mission_tooltip(gs, gs.mission->objectives[1].centre);
    ASSERT_FALSE(hover.empty());
    EXPECT_TRUE(contains(hover.front(), "consecrated by Side B")) << hover.front();
    // A tag on a unit: in its hover box, and drawn at its models once it is on the battlefield.
    const UnitId unit = gs.undeployed.empty() ? gs.units.front().id : gs.undeployed.front().id;
    (void)add_tag(gs, MissionTag{"condemned", unit_subject(unit), Side::B, TagLifetime::StartOfOwnersNextTurn, 1,
                                 std::nullopt});
    const std::vector<std::string> unit_lines = unit_tag_lines(gs, unit);
    ASSERT_EQ(unit_lines.size(), 1u);
    EXPECT_EQ(unit_lines.front(), "condemned (Side B's card, until the start of Side B's next turn)");
    const bool on_battlefield = gs.find_unit(unit) != nullptr;
    EXPECT_EQ(mission_marks(gs).size(), on_battlefield ? 5u : 4u);
    // A tag's data name reads as words.
    (void)add_tag(gs, MissionTag{"tempting_target", unit_subject(unit), Side::A, TagLifetime::Battle, 0, std::nullopt});
    EXPECT_EQ(unit_tag_lines(gs, unit).back(), "tempting target (Side A's card)");
}
