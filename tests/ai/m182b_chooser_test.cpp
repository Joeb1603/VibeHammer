// M182b (D-202): the bot for batch 4.3, the chooser's half. A rule's move or a rolled pile-in that can't stand is
// committed "not made" (D-168, D-198), so the bot never stalls on it; the chooser weighs the Pile In decision like the
// Consolidate decision (D-198 section 4: DEVOUT PUSH, behind `pile_in_chooser`), its playouts make the fight moves
// (`playout_moves`) and count the units off the battlefield (`playout_offboard`), and its playouts are bounded by a step
// budget in rounds (`chooser_budget`, the PLAN's ruling 6), a decision within the budget taken exactly as unbounded.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "bot_configs.hpp"
#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/move_not_made.hpp"
#include "core/engine/movement.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/stratagems.hpp"
#include "normal/rule_chooser.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "support/long_tail_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

// ---- the Space Marine chapters' units (M181b's fixtures) ----

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) out.all.push_back(catalogue_faction(root, e));
        return out;
    }();
    return f;
}

const Catalogue& catalogue(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f->loaded.data;
}

const std::string kSM = "imperium_space_marines";
const std::string kBT = "imperium_black_templars";

Json default_json(const std::string& path, float x) {
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(path), path);
    Json models = Json::array();
    if (u && !u->models.empty()) {
        for (const ArmyModelGroup& g : u->models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    } else {
        const Json sheet = read_json_file(repo_root() / path);
        for (const Json& t : sheet.at("model_types")) {
            const int count = std::max(t.at("min").get<int>(), 1);
            models.push_back({{"type", t.at("name")}, {"count", count}, {"weapons", t.at("default_weapons")}});
        }
    }
    return {{"unit_file", path},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}

std::string path_of(const std::string& name, const std::string& chapter) {
    for (const CatalogueDatasheet& d : catalogue(chapter).datasheets) {
        if (d.name == name && d.path) return *d.path;
    }
    throw DataError("no datasheet " + name + " in " + chapter);
}
Json chapter_unit(const std::string& name, const std::string& chapter, float x = 20.0f) {
    return default_json(path_of(name, chapter), x);
}

ArmyUnit army_unit(const Json& u) {
    ArmyUnit au;
    au.unit_file = u.at("unit_file").get<std::string>();
    for (const Json& m : u.at("models")) {
        au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                           m.at("weapons").get<std::vector<std::string>>()});
    }
    return au;
}

ArmyList list_for(const std::string& chapter, const std::string& detachment, const std::vector<Json>& units) {
    const Catalogue& c = catalogue(chapter);
    const std::string chaplain_path = path_of("Chaplain", chapter);
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(chaplain_path), chaplain_path);
    if (!chaplain) throw DataError("no default Chaplain (" + chaplain_path + ")");
    ArmyList l{"M182b", chapter, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

GameState chapter_battle(const std::string& chapter, const std::string& detachment, const std::vector<Json>& a,
                         const Json& b = long_tail::termagants()) {
    Json scenario = small_battle(a, {b});
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, list_for(chapter, detachment, a), tyranids_strike_force(), factions().all, factions().resolve);
    return build(scenario);
}

std::uint32_t chapter_record(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

std::optional<action::UseRule> rule_offer(const GameState& gs, Side side, std::uint32_t record, std::uint32_t effect) {
    if (!gs.pending || gs.pending->side != side) return std::nullopt;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == record && u->effect == effect) return *u;
    }
    return std::nullopt;
}

// A faction stratagem of `side` by its name, and its uses the pending decision lists.
Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}
std::vector<action::UseStratagem> uses_of(const GameState& gs, Side side, Stratagem s) {
    std::vector<action::UseStratagem> out;
    if (!gs.pending || gs.pending->side != side) return out;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == s && !u->discount) out.push_back(*u);
    }
    return out;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a, std::vector<int> faces = {}) {
    ScriptedDice dice{std::move(faces)};
    const ValidationResult v = validate_action(gs, gs.pending->side, a);
    EXPECT_TRUE(v.ok()) << v.reasons.front();
    std::vector<GameEvent> events = apply_action_paced(gs, gs.pending->side, a, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    return events;
}

// The pending roll made with `faces`.
void roll(GameState& gs, std::vector<int> faces) {
    const auto& r = std::get<decision::RollDice>(gs.pending->kind);
    paced(gs, action::RollDice{r.roll, r.unit}, std::move(faces));
}

// The bot answers side A's decisions until `stop` (at most `guard` answers), every answer legal and none stopped.
template <typename Stop>
void bot_plays(wh40k::ai::Bot& bot, GameState& gs, Stop stop, int guard = 40) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        const Side who = decider(gs);
        GameAction a = long_tail::neutral(gs);
        if (who == Side::A) {
            const wh40k::ai::BotChoice c = bot.decide(gs, who);
            ASSERT_FALSE(c.stopped) << c.reason;
            const ValidationResult v = validate_action(gs, who, c.action);
            ASSERT_TRUE(v.ok()) << c.reason << ": " << v.reasons.front();
            a = c.action;
        }
        (void)apply_action_paced(gs, who, a);
    }
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

Json tyranid_warriors() {
    return unit_json("tyranids/tyranid_warriors_with_melee_bio_weapons.json",
                     {{"Tyranid Prime", 1, {"Tyranid Warrior claws and talons"}},
                      {"Tyranid Warrior", 5, {"Tyranid Warrior claws and talons"}}},
                     20.0f);
}

// Side A's Sword Brethren (`brothers` Sword Brothers and the Castellan) `gap` inches south of side B's unit `b`
// (ten Termagants by default), eligible to pile in (a charge move made), at side A's Pile In decision in its Fight phase
// (Vow-Sworn Crusaders: DEVOUT PUSH).
struct PileInStep {
    GameState gs;
    UnitId brethren;
    UnitId enemy;
};
PileInStep pile_in_step(float gap, int brothers = 4, const Json& b = long_tail::termagants()) {
    Json squad = chapter_unit("Sword Brethren Squad", kBT, 20);
    for (Json& g : squad.at("models")) {
        if (g.at("type").get<std::string>() == "Sword Brother") g["count"] = brothers;
    }
    PileInStep out{chapter_battle(kBT, "Vow-Sworn Crusaders", {squad}, b), {}, {}};
    GameState& gs = out.gs;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Sword Brethren Squad") out.brethren = u.id;
        if (u.side == Side::B) out.enemy = u.id;
    }
    Unit& own = *gs.find_unit(out.brethren);
    row_at(own, 20, 30, +1);
    row_below(*gs.find_unit(out.enemy), own.models.front(), 1.0f);
    gs.first_turn = Side::A;
    start_game_paced(gs);
    long_tail::drive(gs, [](const GameState& g) {
        return std::holds_alternative<decision::PileIn>(g.pending->kind) && g.pending->side == Side::A;
    });
    // The enemy stood back `gap` inches: the squad is not engaged, and eligible to pile in by its charge (12.03).
    row_below(*gs.find_unit(out.enemy), gs.find_unit(out.brethren)->models.front(), gap);
    gs.find_unit(out.brethren)->turn_flags.made_charge_move = true;
    gs.command_points = {3, 3};
    return out;
}

}  // namespace

// ==== a move that is not made (D-168, D-198) ====

TEST(M182b_NotMade, TheBotCommitsAnAcrobaticEscapeThatCantLeaveEngagementAndTheGameGoesOn) {
    // Acrobatic Escape's Fall Back move of up to D6" (D-199): a 1 leaves the engaged Callidus no spot outside Engagement
    // Range, so the move is "not made" (D-168). The bot used to refuse that commit (the move's end has problems) and
    // reset it again and again; it commits it now (core::commit_not_made), and the game goes on.
    GameState gs = chapter_battle(kSM, "Gladius Task Force", {chapter_unit("Callidus Assassin", kSM, 20)});
    const UnitId callidus = unit_with(gs, Side::A, "Callidus Assassin").id;
    const std::uint32_t record = chapter_record(gs, "Acrobatic Escape");
    row_at(*gs.find_unit(callidus), 20.0f, 20.0f, -1);
    row_at(unit_with(gs, Side::B, "Termagants"), 19.0f, 21.5f, +1);
    gs.first_turn = Side::A;
    start_game_paced(gs);
    long_tail::drive(gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 0).has_value(); }, nullptr,
                     2000);
    paced(gs, *rule_offer(gs, Side::A, record, 0));
    roll(gs, {1});
    ASSERT_TRUE(gs.flow.move.has_value());
    ASSERT_EQ(gs.flow.move->type, MoveType::FallBack);
    ASSERT_FALSE(move_end_problems(gs).empty());  // staying put does not stand: still engaged
    EXPECT_TRUE(commit_not_made(gs));
    wh40k::ai::Bot bot;
    bot_plays(bot, gs, [](const GameState& g) { return !g.flow.move.has_value(); });
    EXPECT_FALSE(gs.flow.move.has_value());
}

TEST(M182b_NotMade, TheBotCommitsARolledPileInThatCantStandAndTheGameGoesOn) {
    // DEVOUT PUSH's pile-in of D3+3" (D-198): with the Termagants gone out of reach once it is rolled, no arrangement
    // ends engaged (12.03), so the move is not made; the bot commits it rather than resetting it to the same distance.
    PileInStep p = pile_in_step(4.0f);
    GameState& gs = p.gs;
    const Stratagem push = stratagem_named(gs, Side::A, "DEVOUT PUSH");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, push);
    ASSERT_EQ(uses.size(), 1u);
    paced(gs, uses.front());
    std::optional<action::StartPileIn> start;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* s = std::get_if<action::StartPileIn>(&a);
        if (s != nullptr && s->unit == p.brethren && !is_template(a)) start = *s;
    }
    ASSERT_TRUE(start.has_value());
    paced(gs, *start);
    roll(gs, {1});  // D3 = 1: 4"
    ASSERT_TRUE(std::holds_alternative<decision::MoveModels>(gs.pending->kind));
    row_at(*gs.find_unit(p.enemy), 20, 50, +1);  // now out of reach
    ASSERT_FALSE(move_end_problems(gs).empty());
    EXPECT_TRUE(commit_not_made(gs));
    wh40k::ai::Bot bot;
    bot_plays(bot, gs, [](const GameState& g) { return !g.flow.move.has_value(); });
    EXPECT_TRUE(gs.find_unit(p.brethren)->phase_flags.piled_in);
}

TEST(M182b_NotMade, ARevertedMoveIsToldApartFromAMoveNotMade) {
    event::UnitMoveReverted reverted{UnitId{1}, {"03.03: model 2 is out of coherency"}};
    EXPECT_FALSE(move_not_made(reverted));
    reverted.reasons.emplace_back(kRuleMoveNotMade);
    EXPECT_TRUE(move_not_made(reverted));
    reverted.reasons.back() = std::string(kFightMoveNotMade);
    EXPECT_TRUE(move_not_made(reverted));
    EXPECT_FALSE(move_not_made(event::UnitMoveReverted{UnitId{1}, {}}));
}

// ==== the Pile In decision weighed (D-198 section 4) ====

TEST(M182b_PileIn, TheChooserWeighsDevoutPushOnTheUnitThePolicyPilesIn) {
    PileInStep p = pile_in_step(4.8f);
    const GameState& gs = p.gs;
    const Stratagem push = stratagem_named(gs, Side::A, "DEVOUT PUSH");
    ASSERT_EQ(uses_of(gs, Side::A, push).size(), 1u);
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    wh40k::ai::normal::MoveWeights on;
    wh40k::ai::normal::MoveWeights off = without_m182b(on);
    EXPECT_TRUE(wh40k::ai::normal::chooser_applies(gs, legal, on));
    EXPECT_FALSE(wh40k::ai::normal::chooser_applies(gs, legal, off));
    std::optional<action::StartPileIn> start;
    for (const GameAction& a : legal) {
        const auto* s = std::get_if<action::StartPileIn>(&a);
        if (s != nullptr && s->unit == p.brethren && !is_template(a)) start = *s;
    }
    ASSERT_TRUE(start.has_value());
    const std::vector<GameAction> answers = wh40k::ai::normal::chooser_answers(gs, legal, *start, on);
    ASSERT_EQ(answers.size(), 1u);
    EXPECT_EQ(std::get<action::UseStratagem>(answers.front()).stratagem, push);
    // A policy that piles no unit in has nothing to weigh: the stratagem buys only a pile-in.
    EXPECT_TRUE(wh40k::ai::normal::chooser_answers(gs, legal, action::EndPileIns{}, on).empty());
}

TEST(M182b_PileIn, TheBotUsesDevoutPushWhereTheLongerPileInPaysAndNeverWithTheKeyOff) {
    // Ten Sword Brethren in two ranks 4" from six Tyranid Warriors: the squad's 3" pile-in brings only part of it within
    // Engagement Range, DEVOUT PUSH's D3+3" brings more of it in, so more of its attacks are made (the playouts make the
    // pile-in by the auto move, playout_moves).
    PileInStep p = pile_in_step(4.0f, 9, tyranid_warriors());
    const GameState& gs = p.gs;
    const Stratagem push = stratagem_named(gs, Side::A, "DEVOUT PUSH");
    wh40k::ai::Bot on;
    const wh40k::ai::BotChoice c = on.decide(gs, Side::A);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_TRUE(validate_action(gs, Side::A, c.action).ok());
    const auto* use = std::get_if<action::UseStratagem>(&c.action);
    ASSERT_NE(use, nullptr) << c.reason;
    EXPECT_EQ(use->stratagem, push);
    EXPECT_EQ(use->unit, p.brethren);
    wh40k::ai::Bot off(without_m182b());
    const wh40k::ai::BotChoice o = off.decide(gs, Side::A);
    ASSERT_FALSE(o.stopped) << o.reason;
    EXPECT_FALSE(std::holds_alternative<action::UseStratagem>(o.action)) << o.reason;
}

TEST(M182b_PileIn, NotWhereTheSquadsOwnPileInBringsItAllIn) {
    // Five Sword Brethren 4" from ten Termagants: the 3" pile-in already brings every model in, so DEVOUT PUSH's CP buys
    // nothing and the bot piles in without it.
    PileInStep p = pile_in_step(4.0f);
    const wh40k::ai::BotChoice c = wh40k::ai::Bot().decide(p.gs, Side::A);
    ASSERT_FALSE(c.stopped) << c.reason;
    EXPECT_TRUE(std::holds_alternative<action::StartPileIn>(c.action)) << c.reason;
}

// ==== the playouts ====

TEST(M182b_Playouts, AUnitOffTheBattlefieldCountsInTheValueWithTheKeyOn) {
    PileInStep p = pile_in_step(4.8f);
    GameState gs = p.gs;
    const double before = wh40k::ai::normal::playout_value(gs, Side::A, 0.0, true);
    EXPECT_EQ(before, wh40k::ai::normal::playout_value(gs, Side::A, 0.0, false));  // nothing off the battlefield
    // The squad taken off into Strategic Reserves: lost without the key, kept with it.
    auto it = std::find_if(gs.units.begin(), gs.units.end(), [&p](const Unit& u) { return u.id == p.brethren; });
    ASSERT_NE(it, gs.units.end());
    gs.reserves.push_back(*it);
    gs.units.erase(it);
    EXPECT_LT(wh40k::ai::normal::playout_value(gs, Side::A, 0.0, false), before);
    EXPECT_NEAR(wh40k::ai::normal::playout_value(gs, Side::A, 0.0, true), before, 1e-9);
}

TEST(M182b_Playouts, ThePlayoutsMakeThePileInWithTheKeyOn) {
    // The policy's own pile-in, played out: with playout_moves the squad piles in by the auto move (more of it fights),
    // without it the pile-in is committed with no model moved.
    PileInStep p = pile_in_step(4.8f);
    const GameState& gs = p.gs;
    std::optional<GameAction> start;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* s = std::get_if<action::StartPileIn>(&a);
        if (s != nullptr && s->unit == p.brethren && !is_template(a)) start = a;
    }
    ASSERT_TRUE(start.has_value());
    wh40k::ai::normal::PlayoutPolicy moves;
    moves.turn = true;
    moves.fight_moves = true;
    wh40k::ai::normal::PlayoutPolicy still = moves;
    still.fight_moves = false;
    const std::optional<double> moved = wh40k::ai::normal::simulated_value(gs, Side::A, *start, std::nullopt, 7, 4, moves);
    const std::optional<double> stayed = wh40k::ai::normal::simulated_value(gs, Side::A, *start, std::nullopt, 7, 4, still);
    ASSERT_TRUE(moved.has_value());
    ASSERT_TRUE(stayed.has_value());
    EXPECT_NE(*moved, *stayed);
}

// ==== the budget (the PLAN's ruling 6) ====

TEST(M182b_Budget, ADecisionWithinTheBudgetIsTakenExactlyAsUnbounded) {
    PileInStep p = pile_in_step(4.0f, 9, tyranid_warriors());  // DEVOUT PUSH pays (M182b_PileIn)
    const GameState& gs = p.gs;
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    std::optional<GameAction> start;
    for (const GameAction& a : legal) {
        const auto* s = std::get_if<action::StartPileIn>(&a);
        if (s != nullptr && s->unit == p.brethren && !is_template(a)) start = a;
    }
    ASSERT_TRUE(start.has_value());
    wh40k::ai::normal::MoveWeights unbounded;
    unbounded.chooser_budget = 0.0;
    wh40k::ai::normal::MoveWeights roomy = unbounded;
    roomy.chooser_budget = 1e9;
    const auto a = wh40k::ai::normal::choose_rule_answer(gs, Side::A, legal, *start, 11, unbounded);
    const auto b = wh40k::ai::normal::choose_rule_answer(gs, Side::A, legal, *start, 11, roomy);
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    {
        EXPECT_EQ(a->action, b->action);
        EXPECT_EQ(a->gain, b->gain);
        EXPECT_EQ(a->reason, b->reason);
    }
}

TEST(M182b_Budget, ASpentBudgetStopsAfterTwoRounds) {
    // Past the budget after the first two rounds: the decision is the one two playouts each make (the same seeds).
    PileInStep p = pile_in_step(4.0f, 9, tyranid_warriors());  // DEVOUT PUSH pays (M182b_PileIn)
    const GameState& gs = p.gs;
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    std::optional<GameAction> start;
    for (const GameAction& a : legal) {
        const auto* s = std::get_if<action::StartPileIn>(&a);
        if (s != nullptr && s->unit == p.brethren && !is_template(a)) start = a;
    }
    ASSERT_TRUE(start.has_value());
    wh40k::ai::normal::MoveWeights tight;
    tight.chooser_budget = 1.0;
    wh40k::ai::normal::MoveWeights two;
    two.chooser_budget = 0.0;
    two.rule_samples = 2.0;
    ASSERT_GT(tight.rule_samples, 2.0);
    const auto a = wh40k::ai::normal::choose_rule_answer(gs, Side::A, legal, *start, 11, tight);
    const auto b = wh40k::ai::normal::choose_rule_answer(gs, Side::A, legal, *start, 11, two);
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    {
        EXPECT_EQ(a->action, b->action);
        EXPECT_EQ(a->gain, b->gain);
        EXPECT_EQ(a->reason, b->reason);
        EXPECT_NE(a->reason.find(", 2 playouts each"), std::string::npos) << a->reason;
    }
}
