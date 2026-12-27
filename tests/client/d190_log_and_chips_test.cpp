// D-190 part 26: the battle log's lines, the shooting panel's chips, the hover card's words and the secondary missions'
// decision panel. Checked on games already played (the replays), so every number is the engine's.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "army_rules_view.hpp"
#include "attack_forecast.hpp"
#include "board_interaction.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/shooting.hpp"
#include "datasheet_view.hpp"
#include "head_to_head.hpp"
#include "roll_chips.hpp"
#include "rules_help.hpp"
#include "secondary_choice.hpp"
#include "session.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"
#include "timeline.hpp"
#include "turn_story.hpp"
#include "unit_status.hpp"
#include "word_case.hpp"

namespace {

using namespace wh40k::core;
using namespace wh40k::client;

Timeline game(const std::string& name) {
    const Replay r = load_replay(wh40k::test::repo_root() / ("tests/replays/" + name + ".json"));
    return Timeline::from_replay(r, wh40k::test::repo_root(), name);
}

std::vector<LogEntry> log_of(const Timeline& t) {
    std::vector<LogEntry> log;
    for (std::size_t i = 0; i < t.size(); ++i) {
        log.push_back(LogEntry{t.frame(i).label, t.frame(i).events, t.frame(i).heading});
    }
    return log;
}

const RollChip* chip(const std::vector<RollChip>& chips, const std::string& start) {
    const auto it = std::find_if(chips.begin(), chips.end(), [&](const RollChip& c) { return c.text.starts_with(start); });
    return it != chips.end() ? &*it : nullptr;
}

// V1's Intercessors shooting their first weapon at the Termagants, as the engine selects it.
struct Volley {
    GameState state;
    AttackContext context;
    std::vector<WeaponSelection> selections;
};
Volley v1_volley(bool cover) {
    Volley v{wh40k::test::load_v1_scenario(), {}, {}};
    const Unit& marines = v.state.units[0];
    const UnitId gants = v.state.units[1].id;
    for (const Model& m : marines.models) {
        WeaponSelection s = select_weapon_target(v.state, m.id, 0, 0, gants);
        s.benefit_of_cover = cover && v.selections.empty();
        v.selections.push_back(s);
    }
    return v;
}

}  // namespace

TEST(D190_WordCase, CapitalsReadAsTitles) {
    EXPECT_EQ(title_words("[SUSTAINED HITS 1]"), "Sustained Hits 1");
    EXPECT_EQ(title_words("ANTI-VEHICLE 4+"), "Anti-Vehicle 4+");
    EXPECT_EQ(title_words("LET THE GALAXY BURN"), "Let the Galaxy Burn");
    EXPECT_EQ(title_words("THE LAST STAND"), "The Last Stand");
    EXPECT_EQ(title_words("Dark Pacts"), "Dark Pacts");
    EXPECT_EQ(title_words(""), "");
}

// The whole log: every line has a heading and a name, an attack has its rolls, and each filter shows some and hides some.
TEST(D190_BattleLog, LinesHaveTheirRollsHeadingsAndFilters) {
    const Timeline t = game("m134_mission_pack_bot_game");
    ASSERT_TRUE(t.error().empty()) << t.error();
    const std::vector<LogEntry> log = log_of(t);
    const std::vector<StoryLine> lines = turn_story(t.frame(t.size() - 1).state, log, log.size(), true);
    ASSERT_FALSE(lines.empty());
    int shot = 0;
    std::set<StoryKind> kinds;
    for (const StoryLine& l : lines) {
        kinds.insert(l.kind);
        EXPECT_LE(l.bold, l.text.size());
        EXPECT_EQ(story_heading(l, Side::A).starts_with("BEFORE"), l.round < 1 || !l.turn);
        for (const std::string& d : l.dice) EXPECT_FALSE(d.empty());
        if (l.text.find(" shot ") != std::string::npos) {
            ++shot;
            EXPECT_FALSE(l.dice.empty()) << l.text;
        }
    }
    EXPECT_GT(shot, 0);
    EXPECT_TRUE(kinds.contains(StoryKind::Unit));
    EXPECT_TRUE(kinds.contains(StoryKind::Scoring));
    EXPECT_TRUE(kinds.contains(StoryKind::CommandPoints));
    for (const StoryFilter f : {StoryFilter::Dice, StoryFilter::Scoring, StoryFilter::TheirTurns}) {
        const auto shown = std::count_if(lines.begin(), lines.end(), [&](const StoryLine& l) { return story_shows(l, f, Side::B); });
        EXPECT_GT(shown, 0);
        EXPECT_LT(static_cast<std::size_t>(shown), lines.size());
    }
    EXPECT_TRUE(std::all_of(lines.begin(), lines.end(), [](const StoryLine& l) { return story_shows(l, StoryFilter::All, Side::B); }));
}

TEST(D190_BattleLog, TheHeadingSaysWhoseTurn) {
    StoryLine l;
    EXPECT_EQ(story_heading(l, Side::A), "BEFORE THE BATTLE");
    l.round = 2;
    l.turn = Side::A;
    l.phase = Phase::Shooting;
    EXPECT_EQ(story_heading(l, Side::A), "ROUND 2 \u00b7 YOUR TURN \u00b7 SHOOTING");
    EXPECT_EQ(story_heading(l, Side::B), "ROUND 2 \u00b7 THEIR TURN \u00b7 SHOOTING");
    EXPECT_EQ(story_heading(l, std::nullopt), "ROUND 2 \u00b7 SIDE A'S TURN \u00b7 SHOOTING");
}

// A bolt rifle (BS3+ S4 AP-1) at a Termagant (T3 Sv5+): 3+, 3+ and 6+ (05.01-05.04).
TEST(D190_RollChips, WhatEachRollNeeds_0501) {
    const Volley v = v1_volley(false);
    const WeaponProfile& w = v.state.units[0].models[0].weapons[0].profiles[0];
    const Model& gant = v.state.units[1].models[0];
    const std::vector<RollChip> chips = roll_chips(v.state, v.selections, v.context, WeaponKind::Ranged);
    ASSERT_EQ(chips.size(), 3u);
    EXPECT_EQ(chips[0].text, "Hit " + std::to_string(*w.skill) + "+");
    EXPECT_EQ(chips[0].tone, ChipTone::Plain);
    EXPECT_EQ(chips[1].text,
              "Wound " + std::to_string(required_wound_roll(w.strength, gant.characteristics.toughness)) + "+");
    EXPECT_EQ(chips[2].text, "Save " + std::to_string(*gant.characteristics.save - w.armour_penetration) + "+");
}

// 15.09: a snap shot hits on an unmodified 6, whatever its BS or the cover.
TEST(D190_RollChips, ASnapShotNeedsASix_1509) {
    for (const bool cover : {false, true}) {
        Volley v = v1_volley(cover);
        v.context = shooting_context(v.state, v.state.units[0], ShootingType::Snap);
        const std::vector<RollChip> chips = roll_chips(v.state, v.selections, v.context, WeaponKind::Ranged);
        ASSERT_FALSE(chips.empty());
        EXPECT_EQ(chips[0].text, "Hit 6+");
        EXPECT_EQ(chips[0].tone, ChipTone::Worse);
    }
}

// 13.08: the benefit of cover worsens the BS by 1, and the chip says how many of the shots it is.
TEST(D190_RollChips, CoverIsNamedWithTheShotsItAffects_1308) {
    const Volley v = v1_volley(true);
    const std::vector<RollChip> chips = roll_chips(v.state, v.selections, v.context, WeaponKind::Ranged);
    const int bs = *v.state.units[0].models[0].weapons[0].profiles[0].skill;
    const RollChip* cover = chip(chips, "Cover: ");
    ASSERT_NE(cover, nullptr);
    EXPECT_EQ(cover->text, "Cover: BS " + std::to_string(bs) + "+ \u2192 " + std::to_string(bs + 1) + "+ (1 of " +
                               std::to_string(v.selections.size()) + ")");
    EXPECT_EQ(cover->tone, ChipTone::Worse);
    EXPECT_FALSE(cover->why.empty());
    EXPECT_EQ(chip(chips, "Hit "), nullptr);  // the cover chip already says the roll
    EXPECT_TRUE(roll_chips(v.state, {}, v.context, WeaponKind::Ranged).empty());
}

TEST(D190_AttackPrompt, NamesTheWeaponAndTheTargetOfAWeaponRowOnly) {
    const GameState gs = wh40k::test::load_v1_scenario();
    MenuEntry e;
    e.action = action::Shoot{gs.units[0].id, ShootingType::Normal, {}};
    e.target = gs.units[1].id;
    e.short_label = "Bolt rifle";
    const AttackPrompt p = attack_prompt(gs, e);
    EXPECT_TRUE(p.lead.ends_with(": ")) << p.lead;
    EXPECT_TRUE(p.choice.starts_with("Bolt rifle at ")) << p.choice;
    e.custom = true;
    EXPECT_EQ(attack_prompt(gs, e), AttackPrompt{});
    e.custom = false;
    e.target.reset();
    EXPECT_EQ(attack_prompt(gs, e), AttackPrompt{});
}

TEST(D190_Datasheet, TheWoundsLeftOfDamagedModels) {
    GameState gs = wh40k::test::load_v1_scenario();
    Unit& marines = gs.units[0];
    EXPECT_TRUE(datasheet_view(marines).wounds.empty());
    marines.models[0].wounds_remaining = 1;
    const std::string w = datasheet_view(marines).wounds;
    EXPECT_NE(w.find("has 1 of 2 wounds left"), std::string::npos) << w;
}

TEST(D190_ProfileStats, ARandomDamageIsNotDoubled) {
    WeaponProfile p = wh40k::test::load_v1_scenario().units[0].models[0].weapons[0].profiles[0];
    p.damage = parse_dice_expr("D6+1");
    const std::string s = profile_stats(p);
    EXPECT_TRUE(s.ends_with("  D6+1")) << s;
    EXPECT_EQ(s.find("DD6"), std::string::npos) << s;
}

// D-166: "do not make an Advance roll; instead add 8\" to M": the row says so, and names no roll.
TEST(D190_MoveRow, AnAdvanceWithoutARollSaysSo_0906) {
    using namespace wh40k::test;
    nlohmann::json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    add_test_record(scenario, Side::A, "d166_flank_speed", {"Legionaries"});
    const GameState gs = build(scenario);
    const UnitId legion = gs.units.front().id;
    const std::vector<GameAction> legal{action::StartMove{legion, MoveType::Normal, std::nullopt},
                                        action::StartMove{legion, MoveType::Advance, std::nullopt}};
    GameState moving = gs;
    moving.pending = PendingDecision{Side::A, decision::MoveUnits{}};
    BoardInteraction board(moving, legal);
    const ClickResult r = board.click(moving, legion);
    ASSERT_GE(r.menu.size(), 2u);
    EXPECT_EQ(r.menu[0].detail, "Up to 6\"");
    EXPECT_EQ(r.menu[1].detail, "6\" + 8\", without a roll");
}

// 15.02: Command Re-roll on a battle-shock roll is told between the test and its re-roll: only the last result stays.
TEST(D190_BattleLog, ATestReRolledWithAStratagemIsToldOnce) {
    const GameState gs = wh40k::test::load_v1_scenario();
    const Unit& unit = gs.units.front();
    event::BattleShockRolled failed{unit.id, {}};
    failed.roll.becomes_battle_shocked = true;
    event::BattleShockRolled passed{unit.id, {}};
    passed.roll.leadership.success = true;
    event::StratagemUsed used;
    used.side = unit.side;
    used.stratagem = Stratagem::CommandReroll;
    used.unit = unit.id;
    std::vector<LogEntry> log(2);
    log[0].events = {event::TurnStarted{}, failed};
    log[1].events = {used, event::DiceRerolled{RollKind::BattleShock, unit.id, std::nullopt, {1, 2}, {6, 6}, passed}};
    const std::vector<StoryLine> whole = turn_story(gs, log, log.size(), true);
    ASSERT_EQ(whole.size(), 2u);
    EXPECT_EQ(whole[0].kind, StoryKind::Stratagem);
    EXPECT_NE(whole[1].text.find("passed its battle-shock test"), std::string::npos) << whole[1].text;
    // The roll as it stands, then the re-roll and what made it; the first roll isn't told a second time.
    ASSERT_EQ(whole[1].dice.size(), 2u);
    EXPECT_TRUE(whole[1].dice[0].starts_with("test")) << whole[1].dice[0];
    EXPECT_NE(whole[1].dice[0].find("passed"), std::string::npos) << whole[1].dice[0];
    EXPECT_EQ(whole[1].dice[1], "Command Re-roll: 1 2 \u2192 6 6");
    const std::vector<StoryLine> turn = turn_story(gs, log, log.size());
    ASSERT_EQ(turn.size(), 1u);
    EXPECT_EQ(turn[0].kind, StoryKind::Stratagem);
}

// The log's rolls say what they needed from the attack's own profile (05.01, 05.02, 05.04): a snap shot's 6, indirect
// fire's failures, a wound modifier. A re-rolled hit is told once, as it stands, with the die that changed.
TEST(D190_BattleLog, RollsSayWhatTheyNeedAndAReRollIsToldOnce) {
    const GameState gs = wh40k::test::load_v1_scenario();
    const Unit& shooter = gs.units.front();
    const Unit& target = gs.units.back();
    AttackProfile profile;
    profile.skill = 3;
    profile.unmodified_hit_fails_to = 5;
    profile.wound_modifier = 1;
    profile.armour_penetration = -1;
    AttackBatch batch;
    batch.target = target.id;
    batch.profile = profile;
    event::ShootingStarted start;
    start.unit = shooter.id;
    WeaponSelection selection;
    selection.target = target.id;
    start.selections = {selection};
    event::AttackBatchesGathered gathered;
    gathered.batches = {batch};
    const auto hits = [&](std::array<int, 2> dice) {
        event::HitRollsMade e;
        e.rolls = judge_hit_rolls(profile, 2, dice);
        return e;
    };
    event::StratagemUsed used;
    used.side = shooter.side;
    used.stratagem = Stratagem::CommandReroll;
    used.unit = shooter.id;
    event::WoundRollsMade wounds;
    wounds.rolls.required = 4;
    AllocationGroup group;
    group.save = 3;
    std::vector<LogEntry> log(1);
    log[0].events = {event::TurnStarted{},
                     start,
                     gathered,
                     hits({6, 1}),
                     used,
                     event::DiceRerolled{RollKind::Hit, shooter.id, std::size_t{1}, {6, 1}, {6, 6}, hits({6, 6})},
                     wounds,
                     event::AllocationOrderDeclared{target.id, {group}},
                     event::SaveRollsMade{target.id, {5, 2}}};
    const std::vector<StoryLine> lines = turn_story(gs, log, log.size(), true);
    ASSERT_FALSE(lines.empty());
    const std::vector<std::string>& dice = lines[0].dice;
    ASSERT_EQ(dice.size(), 4u);
    EXPECT_TRUE(dice[0].starts_with("hit    6 6  need 6+")) << dice[0];
    EXPECT_EQ(dice[1], "Command Re-roll: 1 \u2192 6");
    EXPECT_EQ(wound_needed_on(profile, 4), 3);
    EXPECT_TRUE(dice[2].starts_with("wound")) << dice[2];
    EXPECT_EQ(dice[3], "save   5 2  need 4+");
}

// 09.04: a unit that stayed still reads "Stationary", not "Moved", though the state records it only where a rule reads it.
TEST(D190_ArmyList, AUnitThatStayedStillIsStationary_0904) {
    GameState gs = wh40k::test::load_v1_scenario();
    Unit& unit = gs.units.front();
    gs.flow.stage = Stage::StartOfShootingPhase;
    unit.phase_flags.selected_to_move = true;
    std::vector<LogEntry> log(2);
    log[0].events = {event::UnitRemainedStationary{unit.id}};
    log[1].events = {event::TurnStarted{}, event::UnitRemainedStationary{unit.id}};
    EXPECT_EQ(stationary_this_turn(log, 2), std::vector<UnitId>{unit.id});
    log[1].events = {event::TurnStarted{}};
    EXPECT_TRUE(stationary_this_turn(log, 2).empty());
    EXPECT_EQ(unit_activity_word(gs, unit.id, true), "Stationary");
    EXPECT_EQ(unit_activity_word(gs, unit.id), "Moved");
}

// An ability named twice is one row: a datasheet's Leader with the core ability's text, and the bodyguard's Dark Pacts
// for its leader too.
TEST(D190_Datasheet, EachAbilityIsShownOnce) {
    Unit unit = wh40k::test::load_v1_scenario().units.front();
    const AbilityText pacts{"Dark Pacts", "Each time it shoots."};
    AbilityText core_leader{"Leader", "Before the battle."};
    core_leader.ability = unit_ability::Leader{};
    unit.abilities = {pacts};
    AttachedUnit lord;
    lord.name = "Chaos Lord";
    lord.abilities = {AbilityText{"Leader", "CHOSEN, LEGIONARIES"}, pacts, core_leader};
    unit.attached = {lord};
    const DatasheetView v = datasheet_view(unit, nullptr);
    ASSERT_EQ(v.abilities.size(), 2u);
    EXPECT_EQ(v.abilities[0].name, "Dark Pacts");
    EXPECT_EQ(v.abilities[1].name, "Chaos Lord: Leader");
    EXPECT_EQ(v.abilities[1].text, "CHOSEN, LEGIONARIES\nBefore the battle.");
    EXPECT_TRUE(v.abilities[1].help.has_value());
    EXPECT_TRUE(v.abilities[1].applied);
}

// One model with several wounds: its wounds, never "0.0 of 1 model".
TEST(D190_Forecast, OneBigModelIsCountedInWounds) {
    AttackForecast f;
    f.models_destroyed = 0.04;
    f.damage = 1.3;
    f.target_models = 1;
    f.target_wounds = 8;
    EXPECT_EQ(forecast_short(f), "1.3 of 8 wounds");
    HeadToHead h;
    h.you_shoot.possible = true;
    h.you_shoot.damage = 1.3;
    h.you_shoot.target_models = 1;
    h.you_shoot.target_wounds = 8;
    EXPECT_EQ(head_to_head_lines(h)[0], "Shooting: you deal 1.3 of 8 wounds; they kill nothing in reach");
}

// A record's limited uses, each once with its limit in words; none with army rules off.
TEST(D190_UsedRules, AUnitsLimitedUsesOnce) {
    std::size_t seen = 0;
    for (const std::string name : {"m151_army_rules", "m163_chaos_cult", "m164_unholy_bloodshed", "m181_devout_push"}) {
        const Timeline t = game(name);
        ASSERT_TRUE(t.error().empty()) << t.error();
        for (std::size_t f = 0; f < t.size(); ++f) {
            const GameState& gs = t.frame(f).state;
            if (gs.rule_uses.empty()) continue;
            for (const Unit& u : gs.units) {
                const std::vector<UsedRule> used = used_rules(gs, u);
                for (std::size_t i = 0; i < used.size(); ++i) {
                    ++seen;
                    EXPECT_FALSE(used[i].name.empty());
                    EXPECT_FALSE(used[i].limit.empty());
                    const auto here = used.begin() + static_cast<std::ptrdiff_t>(i);
                    EXPECT_EQ(std::find(used.begin(), here, used[i]), here);
                }
            }
        }
    }
    EXPECT_GT(seen, 0u);
    const GameState off = wh40k::test::load_v1_scenario();
    EXPECT_TRUE(used_rules(off, off.units[0]).empty());
}

// Every Tactical secondary decision of the played games: the panel's keep and cards are legal answers, all of them.
TEST(D190_SecondaryChoice, EveryAnswerIsTheEngines_D129) {
    std::set<SecondaryStep> steps;
    for (const std::string name : {"m127_secondaries", "m128_secondaries", "m134_mission_pack_bot_game"}) {
        const Timeline t = game(name);
        ASSERT_TRUE(t.error().empty()) << t.error();
        for (std::size_t f = 0; f < t.size(); ++f) {
            const GameState& gs = t.frame(f).state;
            const auto* d = gs.pending ? std::get_if<decision::ResolveSecondary>(&gs.pending->kind) : nullptr;
            const std::vector<GameAction> answers = d != nullptr ? legal_actions(gs, gs.pending->side) : std::vector<GameAction>{};
            const std::optional<SecondaryChoice> c = secondary_choice(gs, answers);
            if (d == nullptr) {
                EXPECT_FALSE(c.has_value());
                continue;
            }
            if (!c) continue;
            steps.insert(d->step);
            EXPECT_EQ(c->options.size() + 1, answers.size());
            EXPECT_TRUE(validate_action(gs, gs.pending->side, c->keep_action).ok());
            EXPECT_EQ(c->asks_about_one, d->step == SecondaryStep::WhenDrawn || d->step == SecondaryStep::Achieve);
            for (const SecondaryOption& o : c->options) {
                EXPECT_FALSE(o.card.empty());
                EXPECT_FALSE(o.lines.empty()) << o.card;
                EXPECT_TRUE(validate_action(gs, gs.pending->side, o.action).ok());
            }
            if (d->step == SecondaryStep::Achieve) EXPECT_TRUE(c->price.ends_with(" VP")) << c->price;
        }
    }
    EXPECT_TRUE(steps.contains(SecondaryStep::Swap));
    EXPECT_TRUE(steps.contains(SecondaryStep::Achieve));
    EXPECT_TRUE(steps.contains(SecondaryStep::Discard));
}

// Part 39: the replay's jumps from turn to turn, and an exported replay's name.
TEST(D190_Replay, TheJumpsGoToATurnsStart) {
    const Timeline t = game("m134_mission_pack_bot_game");
    ASSERT_GT(t.size(), 10u);
    const auto turn = [&](std::size_t i) {
        const FlowState& f = t.frame(i).state.flow;
        return std::pair{f.battle_round, f.turn_in_round};
    };
    std::size_t at = 0;
    std::vector<std::size_t> starts;
    for (;;) {
        const std::size_t next = t.next_turn(at);
        if (next == t.size() - 1 && turn(next) == turn(at)) break;
        ASSERT_GT(next, at);
        EXPECT_NE(turn(next), turn(next - 1));
        starts.push_back(next);
        if (next == t.size() - 1) break;
        at = next;
    }
    ASSERT_GE(starts.size(), 2u);
    EXPECT_EQ(t.previous_turn(starts[1]), starts[0]) << "from a turn's start, the turn before";
    if (starts[1] > starts[0] + 1) {
        EXPECT_EQ(t.previous_turn(starts[1] - 1), starts[0]) << "from inside a turn, its start";
    }
    EXPECT_EQ(t.previous_turn(0), 0u);
    EXPECT_EQ(t.next_turn(t.size() - 1), t.size() - 1);
}

TEST(D190_Replay, AnExportsDayIsThePlayersOwn) {
    // Just after midnight and just before the next one, by the local clock: the same day, whatever the time zone.
    for (const auto& [hour, minute] : {std::pair{0, 30}, std::pair{12, 0}, std::pair{23, 30}}) {
        std::tm local{};
        local.tm_year = 2026 - 1900;
        local.tm_mon = 11;
        local.tm_mday = 27;
        local.tm_hour = hour;
        local.tm_min = minute;
        local.tm_isdst = -1;
        const std::chrono::year_month_day day = local_day(std::chrono::system_clock::from_time_t(std::mktime(&local)));
        EXPECT_TRUE((day == std::chrono::year_month_day{std::chrono::year{2026}, std::chrono::month{12}, std::chrono::day{27}}))
            << hour << ":" << minute;
    }
}

TEST(D190_Replay, AnExportsNameIsAFileName) {
    EXPECT_EQ(replay_file_stem("2026-12-27", "Chaos Space Marines", "Tyranids"), "2026-12-27 Chaos Space Marines vs Tyranids");
    EXPECT_EQ(replay_file_stem("2026-12-27", "Side A: T'au/Empire?", "B*\\"), "2026-12-27 Side A T'auEmpire vs B");
}
