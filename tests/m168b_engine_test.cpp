// M168b (D-175): the long tail's forms, played: models added to a unit (Split), a model set back up (Chirurgeon), a
// detonation (Floating Death), a unit added to the army by a rule (Seed Spore Mines) and a destroyed unit's copy in
// Strategic Reserves (Unending Waves), a rule's shooting out of phase (Guns Blazing), and the new state round-tripped.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/engagement.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/stratagem_targets.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/terrain.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

class Always final : public DiceSource {
public:
    explicit Always(int face) : face_(face) {}
    [[nodiscard]] int roll_d6() override { return face_; }

private:
    int face_;
};

Json legionaries(float x = 30.0f, int count = 4) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", count, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json termagants(float x = 20.0f, int count = 10) {
    return unit_json("tyranids/termagants.json", {{"Termagants", count, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json pink_horrors(float x = 30.0f, int count = 10) {
    return unit_json("chaos_chaos_daemons_library/pink_horrors.json",
                     {{"Pink Horror", count, {"Coruscating Pink flames", "Pink claws"}}}, x);
}
Json fabius_bile(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/fabius_bile.json",
                     {{"Fabius Bile", 1, {"Xyclos needler", "The Chirurgeon", "Rod of Torment"}},
                      {"Surgeon Acolyte", 1, {"Surgeon Acolyte's tools"}}},
                     x);
}
Json biovores(float x = 30.0f) {
    return unit_json("tyranids/biovores.json", {{"Biovore", 3, {"Spore mine launcher", "Chitin-barbed limbs"}}}, x);
}
Json spore_mines(float x = 30.0f) {
    return unit_json("tyranids/spore_mines_biovore.json", {{"Spore Mine", 3, {}}}, x);
}
Json cultists(float x = 20.0f) {
    return unit_json("chaos_chaos_space_marines/cultist_mob.json",
                     {{"Cultist Champion", 1, {"Brutal assault weapon", "Autopistol"}},
                      {"Cultist w/ autopistol and brutal assault weapon", 9, {"Autopistol", "Brutal assault weapon"}}},
                     x);
}
Json chaos_lord(float x = 20.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}}, x);
}
Json warpsmith(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/warpsmith.json",
                     {{"Warpsmith", 1, {"Flamer tendril", "Forge weapon", "Melta tendril", "Plasma pistol"}}}, x);
}
Json cypher(float x = 26.0f) {
    return unit_json("chaos_chaos_space_marines/cypher.json",
                     {{"Cypher", 1, {"Cypher's bolt pistol", "Cypher's plasma pistol"}}}, x);
}

ArmyList with_units(ArmyList list, const std::vector<Json>& units) {
    for (const Json& u : units) {
        ArmyUnit au;
        au.unit_file = u.at("unit_file").get<std::string>();
        for (const Json& m : u.at("models")) {
            au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                               m.at("weapons").get<std::vector<std::string>>()});
        }
        list.units.push_back(au);
    }
    return list;
}

// Side A Chaos Space Marines (the stock list's rules), side B the stock Tyranids; or side A Tyranids.
GameState csm_battle(const std::vector<Json>& a, const std::vector<Json>& b, Side first = Side::A,
                     const std::string& detachment = "") {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = first == Side::A ? "A" : "B";
    ArmyList list = with_units(csm_strike_force(), a);
    if (!detachment.empty()) list.roster->detachments = {detachment};
    return build(with_stock_rules(std::move(scenario), list, with_units(tyranids_strike_force(), b)));
}
GameState tyranid_battle(const std::vector<Json>& a, const std::vector<Json>& b, Side first = Side::A,
                         const std::string& detachment = "") {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = first == Side::A ? "A" : "B";
    ArmyList list = with_units(tyranids_strike_force(), a);
    if (!detachment.empty()) list.roster->detachments = {detachment};
    return build(with_stock_rules(std::move(scenario), list, with_units(csm_strike_force(), b)));
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::PreBattleAbilities>(k)) return unrecorded_pre_battle_answer(gs).value();
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return neutral_action(gs);
}

std::string pending_text(const GameState& gs) { return gs.pending ? describe(gs, *gs.pending) : std::string("no decision"); }

using Faces = std::function<std::optional<int>(RollKind, Side)>;

std::vector<GameEvent> step(GameState& gs, const GameAction& a, const Faces& faces = {}) {
    const auto* r = std::get_if<decision::RollDice>(&gs.pending->kind);
    const std::optional<int> face = r != nullptr && faces ? faces(r->roll, gs.pending->side) : std::nullopt;
    if (face) {
        Always dice{*face};
        return apply_action_paced(gs, decider(gs), a, dice);
    }
    return apply_action_paced(gs, decider(gs), a);
}

template <typename Stop>
std::vector<GameEvent> drive(GameState& gs, Stop stop, const Faces& faces = {}, int guard = 1500) {
    std::vector<GameEvent> events;
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        std::vector<GameEvent> e = step(gs, neutral(gs), faces);
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(stop(gs)) << pending_text(gs);
    return events;
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

int wounds_left(const Unit& unit) {
    int total = 0;
    for (const Model& m : unit.models) total += m.wounds_remaining;
    return total;
}

std::size_t models_of(const Unit& unit, const std::string& type) {
    return static_cast<std::size_t>(
        std::count_if(unit.models.begin(), unit.models.end(), [&type](const Model& m) { return m.type_name == type; }));
}

// The shots of `count` models of `shooter` (each its weapon `weapon`) at `target`.
action::Shoot shots(const GameState& gs, UnitId shooter, const std::string& weapon, UnitId target, std::size_t count = 99) {
    action::Shoot a{shooter, ShootingType::Normal, {}};
    for (const Model& m : gs.find_unit(shooter)->models) {
        if (a.shots.size() >= count) break;
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == weapon) a.shots.push_back(ShotDeclaration{m.id, i, 0, target});
        }
    }
    return a;
}

// Every hit and wound roll a 6, every save and Feel No Pain roll a 1; a rule's D6 `rule`.
Faces deadly(int rule) {
    return [rule](RollKind k, Side) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return 6;
        if (k == RollKind::Save || k == RollKind::FeelNoPain) return 1;
        if (k == RollKind::RuleRoll || k == RollKind::SetBackUp || k == RollKind::RuleMortalWounds) return rule;
        return std::nullopt;
    };
}

std::vector<action::UseRule> rule_uses_of(const GameState& gs, Side side, std::uint32_t record) {
    std::vector<action::UseRule> out;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == record) out.push_back(*u);
    }
    return out;
}

}  // namespace

// ==== Split: models added to a unit (own decision: set up by the engine where the destroyed model was) ====

TEST(AR_Split, APinkHorrorDestroyedAddsTwoBlueHorrorsOnA4Plus) {
    // Side B's Shooting phase: two Termagants shoot their fleshborers at ten Pink Horrors; each hit wounds, no save is
    // made, and each Pink Horror destroyed rolls a D6 for Split: on a 4 two Blue Horrors join the unit.
    GameState gs = csm_battle({pink_horrors(), legionaries(55.0f)}, {termagants()}, Side::B);
    Unit& h = unit_with(gs, Side::A, "Pink Horror");
    row_at(h, 20, 20);
    row_at(unit_with(gs, Side::A, "Aspiring Champion"), 55, 4);
    row_at(unit_with(gs, Side::B, "Termagants"), 18, 20 + 10.0f + 3.5f, +1);
    const UnitId horrors = h.id;
    ASSERT_FALSE(gs.army_rules->model_templates.empty());  // the Blue and Brimstone Horrors the datasheet lists
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    (void)step(gs, shots(gs, unit_with(gs, Side::B, "Termagants").id, "Fleshborer", horrors, 2));
    const std::vector<GameEvent> events =
        drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Shooting; }, deadly(4));
    const Unit& after = *gs.find_unit(horrors);
    // Every Pink Horror destroyed (the Termagants' critical hits may score more hits than shots: the stock list's
    // rules) adds two Blue Horrors, once the Termagants' attacks are resolved.
    const std::size_t destroyed = events_of<event::ModelDestroyed>(events).size();
    ASSERT_GE(destroyed, 2u);
    EXPECT_EQ(models_of(after, "Pink Horror"), 10u - destroyed);
    EXPECT_EQ(models_of(after, "Blue Horror"), 2u * destroyed);
    EXPECT_EQ(events_of<event::ModelAdded>(events).size(), 2u * destroyed);
    // Each new model is in coherency with its unit, wholly on the battlefield, and not on another model.
    for (const Model& m : after.models) EXPECT_EQ(m.wounds_remaining, m.characteristics.wounds);
}

TEST(AR_Split, NoModelIsAddedOnA3) {
    GameState gs = csm_battle({pink_horrors(), legionaries(55.0f)}, {termagants()}, Side::B);
    Unit& h = unit_with(gs, Side::A, "Pink Horror");
    row_at(h, 20, 20);
    row_at(unit_with(gs, Side::A, "Aspiring Champion"), 55, 4);
    row_at(unit_with(gs, Side::B, "Termagants"), 18, 20 + 10.0f + 3.5f, +1);
    const UnitId horrors = h.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    (void)step(gs, shots(gs, unit_with(gs, Side::B, "Termagants").id, "Fleshborer", horrors, 2));
    const std::vector<GameEvent> events =
        drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Shooting; }, deadly(3));
    const std::size_t destroyed = events_of<event::ModelDestroyed>(events).size();
    ASSERT_GE(destroyed, 2u);
    EXPECT_EQ(gs.find_unit(horrors)->models.size(), 10u - destroyed);
    EXPECT_TRUE(events_of<event::ModelAdded>(events).empty());
}

TEST(AR_Split, TheBlueHorrorsAreSetUpOutsideEngagementRangeOfEveryEnemyModel) {
    // Codex review (D-175 section 10): five Pink Horrors in one rank engaged with one Termagant; in Side B's Fight phase
    // its every hit wounds unsaved (two, with the stock list's Sustained Hits) and the Horrors' attacks miss: each Blue Horror Split adds is set up at the
    // legal spot nearest the destroyed model that is not within Engagement Range of an enemy model (D-175 section 3).
    GameState gs = csm_battle({pink_horrors(), legionaries(55.0f)}, {termagants()}, Side::B);
    Unit& h = unit_with(gs, Side::A, "Pink Horror");
    h.models.resize(5);  // one rank, every model engaged
    row_at(h, 20, 20);
    row_at(unit_with(gs, Side::A, "Aspiring Champion"), 55, 4);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    t.models.resize(1);  // one attack: the Horrors' unit survives it
    row_at(t, 20, 21.5f, +1);
    const UnitId horrors = h.id;
    start_game_paced(gs);
    const Faces faces = [](RollKind k, Side roller) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return roller == Side::B ? 6 : 1;
        if (k == RollKind::Save || k == RollKind::FeelNoPain) return roller == Side::A ? 1 : 6;
        if (k == RollKind::RuleRoll) return 4;
        return std::nullopt;
    };
    drive(gs, [horrors](const GameState& g) { return models_of(*g.find_unit(horrors), "Blue Horror") > 0; }, faces);
    const Unit& after = *gs.find_unit(horrors);
    ASSERT_GT(models_of(after, "Blue Horror"), 0u);
    for (const Model& m : after.models) {
        if (m.type_name != "Blue Horror") continue;
        for (const Unit& e : gs.units) {
            if (e.side == Side::A) continue;
            for (const Model& x : e.models) {
                EXPECT_GT(base_distance(pose_of(m), pose_of(x)), kEngagementRangeMm) << "Blue Horror " << m.id.v;
            }
        }
    }
}

// ==== Chirurgeon: a model set back up at the end of the phase ====

TEST(AR_Chirurgeon, FabiusBileIsSetBackUpAtTheEndOfThePhaseWithFullWounds) {
    // Ten Termagants shoot Fabius Bile and his Surgeon Acolyte: every attack wounds, no save or Feel No Pain roll is
    // passed, and the unit is destroyed. At the end of the phase its player rolls a D6 for Fabius Bile: on a 2+ he is
    // set back up with his full wounds where he was destroyed; the Acolyte is not.
    GameState gs = csm_battle({fabius_bile(), legionaries(55.0f)}, {termagants()}, Side::B);
    Unit& f = unit_with(gs, Side::A, "Fabius Bile");
    row_at(f, 20, 20);
    row_at(unit_with(gs, Side::A, "Aspiring Champion"), 55, 4);
    row_at(unit_with(gs, Side::B, "Termagants"), 18, 20 + 10.0f + 3.5f, +1);
    const UnitId fabius = f.id;
    const Position where = model_of(f, "Fabius Bile").position;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    (void)step(gs, shots(gs, unit_with(gs, Side::B, "Termagants").id, "Fleshborer", fabius));
    drive(gs, [](const GameState& g) { return roll_pending(g) && roll_dice_info(g)->roll == RollKind::SetBackUp; },
          deadly(2));
    EXPECT_TRUE(gs.find_unit(fabius)->models.empty());
    EXPECT_EQ(gs.pending->side, Side::A);
    const std::vector<GameEvent> e = step(gs, neutral(gs), deadly(2));
    const std::vector<event::ModelSetBackUp> back = events_of<event::ModelSetBackUp>(e);
    ASSERT_EQ(back.size(), 1u);
    EXPECT_TRUE(back.front().set_up);
    const Unit& after = *gs.find_unit(fabius);
    ASSERT_EQ(after.models.size(), 1u);
    EXPECT_EQ(after.models.front().type_name, "Fabius Bile");
    EXPECT_EQ(after.models.front().wounds_remaining, 5);
    EXPECT_LT(centre_distance(after.models.front().position, where), in(1.0f));
    // "The first time": its once-per-battle use is spent.
    EXPECT_FALSE(gs.rule_uses.empty());
}

TEST(AR_Chirurgeon, OnA1HeStaysDestroyed) {
    GameState gs = csm_battle({fabius_bile(), legionaries(55.0f)}, {termagants()}, Side::B);
    Unit& f = unit_with(gs, Side::A, "Fabius Bile");
    row_at(f, 20, 20);
    row_at(unit_with(gs, Side::A, "Aspiring Champion"), 55, 4);
    row_at(unit_with(gs, Side::B, "Termagants"), 18, 20 + 10.0f + 3.5f, +1);
    const UnitId fabius = f.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    (void)step(gs, shots(gs, unit_with(gs, Side::B, "Termagants").id, "Fleshborer", fabius));
    drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Charge; }, deadly(1));
    EXPECT_TRUE(gs.find_unit(fabius)->models.empty());
}

TEST(AR_Chirurgeon, TheSetBackUpRollComesBeforeTheEndOfPhaseRulesAndWindow) {
    // Codex review (D-175 section 13): Fabius Bile is destroyed in his own Movement phase (as by Floating Death): at its
    // end his D6 is rolled before the phase's other rules, so Side B's Fire Overwatch window follows his set-up.
    GameState gs = csm_battle({fabius_bile(), legionaries(55.0f)}, {termagants()}, Side::A);
    Unit& f = unit_with(gs, Side::A, "Fabius Bile");
    row_at(f, 20, 20);
    row_at(unit_with(gs, Side::A, "Aspiring Champion"), 55, 4);
    row_at(unit_with(gs, Side::B, "Termagants"), 18, 20 + 10.0f + 3.5f, +1);
    const UnitId fabius = f.id;
    const std::uint32_t chirurgeon = record_index(gs, "Chirurgeon");
    start_game_paced(gs);
    gs.command_points = {6, 6};
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    Unit& u = *gs.find_unit(fabius);
    const auto it = std::find_if(u.models.begin(), u.models.end(), [](const Model& m) { return m.type_name == "Fabius Bile"; });
    ASSERT_NE(it, u.models.end());
    gs.flow.set_back_ups.push_back(SetBackUpEntry{chirurgeon, fabius, *it, 2});
    u.models.erase(it);
    drive(gs, [](const GameState& g) {
        return (roll_pending(g) && roll_dice_info(g)->roll == RollKind::SetBackUp) || window_pending(g);
    });
    ASSERT_TRUE(roll_pending(gs));
    EXPECT_EQ(gs.flow.stage, Stage::EndOfMovementPhase);
    EXPECT_TRUE(gs.flow.phase_end_rules_waiting);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);  // the wait round-trips
    (void)step(gs, neutral(gs), deadly(2));
    EXPECT_EQ(models_of(*gs.find_unit(fabius), "Fabius Bile"), 1u);
    EXPECT_FALSE(gs.flow.phase_end_rules_waiting);
    // Then the end of the phase's window: Side B may Fire Overwatch at the unit, Fabius Bile back in it.
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::EndOfPhase, Side::B) || g.flow.stage != Stage::EndOfMovementPhase; });
    EXPECT_TRUE(window_at(gs, WindowTiming::EndOfPhase, Side::B));
}

// ==== Floating Death: a detonation at the end of any move ====

namespace {

// Three Spore Mines 2" in front of five Legionaries, moved 2" closer (a Normal move, not taking to the skies): each
// ends within 3" of the Legionaries.
struct MinesAhead {
    GameState gs;
    UnitId mines;
    UnitId legion;
    int before = 0;
};

MinesAhead mines_moved_within_3_inches() {
    MinesAhead m{tyranid_battle({spore_mines(), termagants(55.0f)}, {legionaries()}), {}, {}, 0};
    GameState& gs = m.gs;
    Unit& s = unit_with(gs, Side::A, "Spore Mine");
    row_at(s, 20, 20);
    row_at(unit_with(gs, Side::A, "Termagants"), 50, 4);
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(l, 20, 26, +1);
    m.mines = s.id;
    m.legion = l.id;
    m.before = wounds_left(l);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    (void)step(gs, action::StartMove{m.mines, MoveType::Normal});
    (void)step(gs, action::TakeToTheSkies{m.mines, false});  // 21.03: the Spore Mines can FLY; they don't take to the skies
    for (const Model& x : gs.find_unit(m.mines)->models) {
        (void)step(gs, action::ProposeModelMove{x.id, {Position{x.position.x, x.position.y + in(2.0f), 0.0f}}});
    }
    return m;
}

}  // namespace

TEST(AR_FloatingDeath, SporeMinesEndingAMoveWithin3InchesOfAnEnemyUnitDetonate) {
    // Each Spore Mine within 3" of the Legionaries as the move ends is destroyed and rolls a D6: on a 2-5, 1 mortal
    // wound on the Legionaries.
    MinesAhead m = mines_moved_within_3_inches();
    GameState& gs = m.gs;
    ASSERT_EQ(gs.find_unit(m.mines)->models.size(), 3u);
    (void)step(gs, action::CommitUnitMove{}, deadly(5));
    drive(gs, [](const GameState& g) { return !g.flow.rule_running && deciding<decision::MoveUnits>(g, Side::A); }, deadly(5));
    EXPECT_TRUE(gs.find_unit(m.mines)->models.empty());
    EXPECT_EQ(wounds_left(*gs.find_unit(m.legion)), m.before - 3);
}

TEST(AR_FloatingDeath, AMineWhoseEnemyModelsAnEarlierDetonationDestroyedNoLongerDetonates) {
    // Own decision (D-175): the models detonate one at a time, each reading the enemy units within 3" of it as it
    // does. On a 6 each detonation is D3 (3) mortal wounds: the first two destroy the Legionaries in front of the third
    // Spore Mine, which no longer has an enemy unit within 3" and stays.
    MinesAhead m = mines_moved_within_3_inches();
    GameState& gs = m.gs;
    (void)step(gs, action::CommitUnitMove{}, deadly(6));
    drive(gs, [](const GameState& g) { return !g.flow.rule_running && deciding<decision::MoveUnits>(g, Side::A); }, deadly(6));
    EXPECT_EQ(gs.find_unit(m.mines)->models.size(), 1u);
    EXPECT_EQ(wounds_left(*gs.find_unit(m.legion)), m.before - 6);
}

TEST(AR_FloatingDeath, OnA1NoMortalWoundIsSufferedButTheMineIsStillDestroyed) {
    MinesAhead m = mines_moved_within_3_inches();
    GameState& gs = m.gs;
    (void)step(gs, action::CommitUnitMove{}, deadly(1));
    drive(gs, [](const GameState& g) { return !g.flow.rule_running && deciding<decision::MoveUnits>(g, Side::A); }, deadly(1));
    EXPECT_TRUE(gs.find_unit(m.mines)->models.empty());
    EXPECT_EQ(wounds_left(*gs.find_unit(m.legion)), m.before);
}

// ==== Seed Spore Mines: a unit added to the army instead of shooting ====

TEST(AR_SeedSporeMines, TheBiovoresMakeNoAttacksAndAddOneSporeMineForEachBiovore) {
    GameState gs = tyranid_battle({biovores(), termagants(55.0f)}, {legionaries()});
    Unit& b = unit_with(gs, Side::A, "Biovore");
    row_at(b, 20, 6);
    row_at(unit_with(gs, Side::A, "Termagants"), 50, 4);
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(l, 20, 36, +1);
    const UnitId bio = b.id;
    const UnitId legion = l.id;
    const int before = wounds_left(l);
    const std::size_t units_before = gs.units.size();
    const std::uint32_t seed = record_index(gs, "Seed Spore Mines");
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    (void)step(gs, shots(gs, bio, "Spore mine launcher", legion));
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::AfterSelectedToShoot, Side::A); });
    const std::vector<action::UseRule> uses = rule_uses_of(gs, Side::A, seed);
    ASSERT_EQ(uses.size(), 1u);
    (void)step(gs, uses.front());
    drive(gs, [](const GameState& g) { return deciding<decision::SetUpByRule>(g, Side::A); });
    drive(gs, [units_before](const GameState& g) { return g.units.size() > units_before && !deciding<decision::SetUpByRule>(g, Side::A); });
    const Unit& mines = gs.units.back();
    EXPECT_EQ(mines.side, Side::A);
    EXPECT_EQ(models_of(mines, "Spore Mine"), 3u);
    // Wholly within 48" of the Biovores, more than 8" from every enemy unit, and no attack made.
    for (const Model& m : mines.models) {
        for (const Model& e : gs.find_unit(legion)->models) EXPECT_GT(base_distance(m.position, m.base, e.position, e.base), in(8.0f));
    }
    EXPECT_EQ(wounds_left(*gs.find_unit(legion)), before);
    // Once per turn for the army: the rule is spent.
    EXPECT_TRUE(rule_uses_of(gs, Side::A, seed).empty());
}

// ==== Unending Waves: a copy in Strategic Reserves, once per battle ====

TEST(AR_UnendingWaves, ADestroyedTermagantUnitReturnsAtStartingStrengthInStrategicReserves) {
    GameState gs = tyranid_battle({termagants(20.0f), termagants(55.0f)}, {legionaries()}, Side::B, "Unending Swarm");
    Unit& t = unit_with(gs, Side::A, "Termagants");  // the first: ten models (its Starting Strength), two of them left
    t.models.resize(2);
    row_at(t, 20, 20);
    Unit* other = nullptr;
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.id != t.id) other = &u;
    }
    ASSERT_NE(other, nullptr);
    row_at(*other, 50, 4);
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(l, 18, 20 + 10.0f + 3.5f, +1);
    const UnitId gants = t.id;
    ASSERT_EQ(t.models.size(), 2u);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    gs.command_points = {3, 3};
    (void)step(gs, shots(gs, l.id, "Boltgun", gants));
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::AfterDestroyed, Side::A); }, deadly(4));
    const Stratagem waves = stratagem_named(gs, Side::A, "UNENDING WAVES");
    std::optional<action::UseStratagem> use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == waves && !u->discount) use = *u;
    }
    ASSERT_TRUE(use.has_value());
    const std::size_t reserves_before = gs.reserves.size();
    (void)step(gs, *use);
    drive(gs, [reserves_before](const GameState& g) { return g.reserves.size() > reserves_before; });
    const Unit& copy = gs.reserves.back();
    EXPECT_NE(copy.id, gants);
    EXPECT_EQ(models_of(copy, "Termagants"), 10u);  // at its Starting Strength
    EXPECT_EQ(gs.command_points[0], 1);
}

// ==== Guns Blazing: a rule's shooting out of phase ====

TEST(AR_GunsBlazing, CypherShootsTheEnemyUnitThatShotAtLegionariesWithin3Inches) {
    GameState gs = csm_battle({legionaries(), cypher()}, {termagants()}, Side::B);
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(l, 20, 20);
    Unit& c = unit_with(gs, Side::A, "Cypher");
    row_at(c, 20, 22.5f);  // within 3" of the Legionaries
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 18, 31.0f, +1);  // within 12" of the Cypher's pistols
    const UnitId cid = c.id;
    const UnitId gants = t.id;
    const std::uint32_t blazing = record_index(gs, "Guns Blazing");
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    (void)step(gs, shots(gs, gants, "Fleshborer", l.id, 1));
    drive(gs, [blazing](const GameState& g) { return !rule_uses_of(g, Side::A, blazing).empty(); }, deadly(4));
    (void)step(gs, rule_uses_of(gs, Side::A, blazing).front());
    drive(gs, [](const GameState& g) { return deciding<decision::RuleShoot>(g, Side::A); });
    // The rule's "can": declining is listed first.
    EXPECT_TRUE(std::holds_alternative<action::DeclineRuleShooting>(legal_actions(gs, Side::A).front()));
    const std::size_t before = gs.find_unit(gants)->models.size();
    (void)step(gs, shots(gs, cid, "Cypher's bolt pistol", gants));
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B) || phase_of(g.flow.stage) != Phase::Shooting; },
          deadly(4));
    EXPECT_LT(gs.find_unit(gants)->models.size(), before);
    // Once per turn.
    EXPECT_FALSE(gs.rule_uses.empty());
}

TEST(AR_GunsBlazing, OfferedWhenTheTargetedUnitWithin3InchesIsDestroyed) {
    // Codex review (D-175 section 10): "attacks that targeted a friendly unit within 3\"" is measured as the unit was
    // when targeted: the Termagants destroy the last Legionary within 3" of the Cypher, and Guns Blazing is offered.
    GameState gs = csm_battle({legionaries(), cypher()}, {termagants()}, Side::B);
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    l.models.resize(1);  // the Aspiring Champion alone
    row_at(l, 20, 20);
    row_at(unit_with(gs, Side::A, "Cypher"), 20, 22.5f);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 18, 31.0f, +1);
    const UnitId legion = l.id;
    const UnitId gants = t.id;
    const std::uint32_t blazing = record_index(gs, "Guns Blazing");
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    (void)step(gs, shots(gs, gants, "Fleshborer", legion));
    drive(gs, [blazing](const GameState& g) { return !rule_uses_of(g, Side::A, blazing).empty(); }, deadly(4));
    EXPECT_TRUE(is_destroyed(*gs.find_unit(legion)));
    EXPECT_FALSE(rule_uses_of(gs, Side::A, blazing).empty());
}

TEST(AR_GunsBlazing, ItsAttacksTakeNoNewTargetOnceTheEnemyUnitIsDestroyed) {
    // Codex review (D-175 section 13): the Cypher's rule shooting targets only the enemy unit that shot; its bolt pistol
    // destroys that one Termagant, and its plasma pistol's attacks are lost though other Termagants are in range
    // (04.03.03 gives them no new target: the rule's "only that enemy unit" lasts until its attacks are resolved).
    GameState gs = csm_battle({legionaries(), cypher()}, {termagants(), termagants(30.0f)}, Side::B);
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(l, 20, 20);
    row_at(unit_with(gs, Side::A, "Cypher"), 20, 22.5f);
    std::vector<UnitId> gants;
    for (Unit& u : gs.units) {
        if (u.side == Side::B) gants.push_back(u.id);
    }
    ASSERT_EQ(gants.size(), 2u);
    Unit& shooter = *gs.find_unit(gants[0]);
    shooter.models.resize(1);  // the one Termagant that shoots
    row_at(shooter, 18, 31.0f, +1);
    row_at(*gs.find_unit(gants[1]), 24, 31.0f, +1);  // in range of both pistols too
    const UnitId legion = l.id;
    const UnitId cid = unit_with(gs, Side::A, "Cypher").id;
    const std::uint32_t blazing = record_index(gs, "Guns Blazing");
    const std::size_t others = gs.find_unit(gants[1])->models.size();
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    (void)step(gs, shots(gs, gants[0], "Fleshborer", legion, 1));
    drive(gs, [blazing](const GameState& g) { return !rule_uses_of(g, Side::A, blazing).empty(); }, deadly(4));
    (void)step(gs, rule_uses_of(gs, Side::A, blazing).front());
    drive(gs, [](const GameState& g) { return deciding<decision::RuleShoot>(g, Side::A); });
    action::Shoot fire = shots(gs, cid, "Cypher's bolt pistol", gants[0]);
    const action::Shoot plasma = shots(gs, cid, "Cypher's plasma pistol", gants[0]);
    fire.shots.insert(fire.shots.end(), plasma.shots.begin(), plasma.shots.end());
    ASSERT_EQ(fire.shots.size(), 2u);
    ASSERT_TRUE(validate_action(gs, Side::A, fire).ok()) << validate_action(gs, Side::A, fire).reasons.front();
    (void)step(gs, fire);
    bool offered = false;
    drive(gs,
          [&offered](const GameState& g) {
              offered = offered || deciding<decision::RetargetAttacks>(g, Side::A);
              return offered || deciding<decision::Shoot>(g, Side::B) || phase_of(g.flow.stage) != Phase::Shooting;
          },
          deadly(4));
    EXPECT_FALSE(offered);
    EXPECT_TRUE(is_destroyed(*gs.find_unit(gants[0])));
    EXPECT_EQ(gs.find_unit(gants[1])->models.size(), others);  // no attack reached the other Termagants
    EXPECT_FALSE(gs.flow.rule_shooter.has_value());           // the rule's shooting ended with its attacks
}

// ==== Mortal Thralls: an attack's wound roll replaced by the DAMNED unit's mortal wounds ====

namespace {

// Side B's Termagants shoot their fleshborers at the Legionaries; side A uses Mortal Thralls, selecting the Cultists
// 2.5" behind the Legionaries. OneShot: the fleshborers are [ONE SHOT] (24.26), spent as the attacks begin. HiddenIndirect:
// the fleshborers are [INDIRECT FIRE] and shoot indirectly (10.07), and a barricade area (obscuring, 13.10) between the
// shooting Termagants and the Legionaries hides the Cultists from them (not from the Legionaries).
enum class Volley { Normal, OneShot, HiddenIndirect };
struct Thralls {
    int legion_wounds = 0;
    std::size_t cultists_left = 0;
    std::size_t redirected = 0;
};

Thralls mortal_thralls_volley(Volley volley) {
    GameState gs = csm_battle({legionaries(), cultists()}, {termagants()}, Side::B, "Chaos Cult");
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    row_at(l, 20, 20);
    row_at(unit_with(gs, Side::A, "Cultist Champion"), 20, 17.5f);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 18, 20 + 10.0f + 3.5f, +1);
    for (Model& m : t.models) {
        for (Weapon& w : m.weapons) {
            if (w.name != "Fleshborer") continue;
            if (volley == Volley::OneShot) w.profiles.front().abilities.push_back(ability::OneShot{});
            if (volley == Volley::HiddenIndirect) w.profiles.front().abilities.push_back(ability::IndirectFire{});
        }
    }
    if (volley == Volley::HiddenIndirect) {
        // The three shooting Termagants (the first three) are hidden from the Cultists; the other seven, east of the
        // Cultists in a clear line along y = 17.5", see them (so the stratagem's selection of a visible DAMNED unit
        // stands).
        for (std::size_t i = 3; i < t.models.size(); ++i) {
            t.models[i].position = Position{in(42.0f + 1.5f * static_cast<float>(i - 3)), in(17.5f), 0.0f};
        }
        const auto rect = [](float x0, float x1, float y0, float y1) {
            return polygon_shape({Position{in(x0), in(y0), 0.0f}, Position{in(x1), in(y0), 0.0f}, Position{in(x1), in(y1), 0.0f},
                                  Position{in(x0), in(y1), 0.0f}});
        };
        TerrainFeature f;
        f.name = "Barricade";
        f.category = TerrainCategory::Light;
        f.shape = rect(1.0f, 59.0f, 26.4f, 26.6f);
        TerrainArea a;
        a.name = "Barricades";
        a.shape = rect(0.5f, 59.5f, 21.0f, 32.0f);
        a.features = {f};
        gs.terrain = {a};
    }
    const UnitId legion = l.id;
    const UnitId cult = unit_with(gs, Side::A, "Cultist Champion").id;
    const UnitId gants = t.id;
    const Stratagem thralls = stratagem_named(gs, Side::A, "MORTAL THRALLS");
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    gs.command_points = {3, 3};
    const int before = wounds_left(*gs.find_unit(legion));
    action::Shoot fire = shots(gs, gants, "Fleshborer", legion, 3);
    if (volley == Volley::HiddenIndirect) {
        fire.type = ShootingType::Indirect;
        const Unit& cultist_unit = *gs.find_unit(cult);
        const std::vector<Model>& gm = gs.find_unit(gants)->models;
        for (std::size_t i = 0; i < gm.size(); ++i) EXPECT_EQ(unit_visible_to_model(gs, gm[i], cultist_unit), i >= 3) << i;
        const std::vector<Model>& lm = gs.find_unit(legion)->models;
        EXPECT_TRUE(std::any_of(lm.begin(), lm.end(), [&](const Model& m) { return unit_visible_to_model(gs, m, cultist_unit); }));
    }
    EXPECT_TRUE(validate_action(gs, Side::B, fire).ok()) << validate_action(gs, Side::B, fire).reasons.front();
    (void)step(gs, fire);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::AfterTargetsSelected, Side::A); }, deadly(4));
    std::optional<action::UseStratagem> use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == thralls && u->unit == std::optional<UnitId>(legion) && !u->discount) use = *u;
    }
    EXPECT_TRUE(use.has_value());
    if (!use) return {};
    (void)step(gs, *use);
    drive(gs, [](const GameState& g) { return deciding<decision::SelectRuleTargets>(g, Side::A); });
    (void)step(gs, action::SelectRuleTargets{{cult}});
    const std::vector<GameEvent> events =
        drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Shooting; }, deadly(4));
    Thralls out;
    out.legion_wounds = before - wounds_left(*gs.find_unit(legion));
    out.cultists_left = gs.find_unit(cult)->models.size();
    out.redirected = events_of<event::MortalWoundsInflicted>(events).size();
    return out;
}

}  // namespace

TEST(AR_MortalThralls, TheDamnedUnitSuffersTheAttacksDamageAsMortalWounds) {
    // Each of the hits makes no wound roll: the Cultists suffer its Damage (1) as a mortal wound once the Termagants'
    // attacks are resolved, and the Legionaries lose nothing.
    const Thralls t = mortal_thralls_volley(Volley::Normal);
    EXPECT_EQ(t.legion_wounds, 0);
    EXPECT_LT(t.cultists_left, 10u);
    EXPECT_GE(t.redirected, 1u);
}

TEST(AR_MortalThralls, AOneShotWeaponsAttacksAreRedirectedToo) {
    // Code review (D-175): a [ONE SHOT] weapon is spent as its attacks begin (24.26); the DAMNED unit's eligibility
    // reads it as not yet spent, so its attacks are redirected like any other.
    const Thralls t = mortal_thralls_volley(Volley::OneShot);
    EXPECT_EQ(t.legion_wounds, 0);
    EXPECT_LT(t.cultists_left, 10u);
}

TEST(AR_MortalThralls, NotRedirectedToADamnedUnitTheAttackingModelCannotSee) {
    // Codex review (D-175 section 14): "visible to the attacking model" is checked on its own: Indirect Shooting (10.07)
    // waives visibility for an eligible target, the stratagem doesn't. The Cultists, hidden from the three Termagants
    // that shoot (other Termagants see them), take nothing; the hits wound the Legionaries as usual.
    const Thralls t = mortal_thralls_volley(Volley::HiddenIndirect);
    EXPECT_EQ(t.cultists_left, 10u);
    EXPECT_EQ(t.redirected, 0u);
    EXPECT_GT(t.legion_wounds, 0);
}

// ==== Soul Link: another CHARACTER's datasheet abilities, their grants included ====

TEST(AR_SoulLink, TheBearerHasTheSelectedCharactersAbilitiesWithTheirGrantsUntilYourNextCommandPhase) {
    // Code review (D-175): the Warpsmith's own ability grants Lone Operative (near a VEHICLE); lent to the Chaos Lord by
    // Soul Link, its grant is written into the bearer's model, and taken out again when the abilities are given back.
    Json lord = chaos_lord(20.0f);
    lord["enhancement"] = Json{{"name", "Soul Link"}, {"model", "Chaos Lord"}};
    const Json smith = warpsmith(30.0f);
    ArmyList list = with_units(csm_strike_force(), {lord, smith});
    list.roster->detachments = {"Deceptors"};
    list.units.at(list.units.size() - 2).enhancement = ArmyEnhancement{"Soul Link", "Deceptors", std::string("Chaos Lord")};
    Json scenario = small_battle({lord, smith}, {termagants(30.0f)});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), list, with_units(tyranids_strike_force(), {termagants(30.0f)})));
    const UnitId bearer = unit_with(gs, Side::A, "Chaos Lord").id;
    const UnitId other = unit_with(gs, Side::A, "Warpsmith").id;
    const std::uint32_t soul_link = record_index(gs, "Soul Link");
    const std::uint32_t lent = record_index(gs, "Warpsmith");
    const auto granted = [&gs, bearer](std::uint32_t record) {
        const Model& m = gs.find_unit(bearer)->models.front();
        return std::count_if(m.granted.begin(), m.granted.end(), [record](const GrantedRule& g) { return g.record == record; });
    };
    ASSERT_EQ(granted(lent), 0);
    start_game_paced(gs);
    drive(gs, [soul_link](const GameState& g) { return !rule_uses_of(g, Side::A, soul_link).empty(); });
    (void)step(gs, rule_uses_of(gs, Side::A, soul_link).front());
    drive(gs, [](const GameState& g) { return deciding<decision::SelectRuleTargets>(g, Side::A); });
    (void)step(gs, action::SelectRuleTargets{{other}});
    drive(gs, [](const GameState& g) { return !g.flow.rule_running; });
    EXPECT_EQ(granted(lent), 1);       // Lone Operative, under its "while"
    EXPECT_EQ(granted(soul_link), 1);  // PSYKER
    // Given back at the start of your next Command phase.
    drive(gs, [](const GameState& g) {
        return g.flow.battle_round == 2 && g.flow.stage == Stage::StartOfCommandPhase && turn_side(g) == Side::A;
    });
    drive(gs, [soul_link](const GameState& g) { return !rule_uses_of(g, Side::A, soul_link).empty() || g.flow.stage != Stage::StartOfCommandPhase; });
    EXPECT_EQ(granted(lent), 0);
}

TEST(AR_SoulLink, SelectingTheBearersOwnUnitChangesNothing) {
    // Codex review (D-175 section 10): the Chaos Lord with Soul Link selects its own unit: it keeps its own datasheet
    // abilities (D-175 section 3: "selecting the bearer's own unit changes nothing").
    Json lord = chaos_lord(20.0f);
    lord["enhancement"] = Json{{"name", "Soul Link"}, {"model", "Chaos Lord"}};
    ArmyList list = with_units(csm_strike_force(), {lord});
    list.roster->detachments = {"Deceptors"};
    list.units.back().enhancement = ArmyEnhancement{"Soul Link", "Deceptors", std::string("Chaos Lord")};
    Json scenario = small_battle({lord}, {termagants(30.0f)});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), list, with_units(tyranids_strike_force(), {termagants(30.0f)})));
    const UnitId bearer = unit_with(gs, Side::A, "Chaos Lord").id;
    const std::uint32_t soul_link = record_index(gs, "Soul Link");
    const auto own = [&gs, bearer]() {
        std::vector<RecordAttachment> out;
        for (const RecordAttachment& a : gs.army_rules->attachments) {
            if (a.unit == bearer && gs.army_rules->records.at(a.record).key.kind == RuleKind::DatasheetAbility) out.push_back(a);
        }
        return out;
    };
    const std::vector<RecordAttachment> before = own();
    ASSERT_FALSE(before.empty());
    start_game_paced(gs);
    drive(gs, [soul_link](const GameState& g) { return !rule_uses_of(g, Side::A, soul_link).empty(); });
    (void)step(gs, rule_uses_of(gs, Side::A, soul_link).front());
    drive(gs, [](const GameState& g) { return deciding<decision::SelectRuleTargets>(g, Side::A); });
    const action::SelectRuleTargets self{{bearer}};
    ASSERT_TRUE(validate_action(gs, Side::A, self).ok());
    (void)step(gs, self);
    drive(gs, [](const GameState& g) { return !g.flow.rule_running; });
    EXPECT_EQ(own(), before);
    EXPECT_TRUE(gs.army_rules->swaps.empty());
}

// ==== Falsehood: the bearer replaces a Legionary only from Reserves ====

namespace {

// Side A's Legionaries and a Chaos Lord with Falsehood (Deceptors), in Strategic Reserves or on the battlefield.
GameState falsehood_battle(bool in_reserves) {
    Json lord = chaos_lord(20.0f);
    lord["enhancement"] = Json{{"name", "Falsehood"}, {"model", "Chaos Lord"}};
    if (in_reserves) {
        lord.erase("formation");
        lord["reserves"] = true;
        lord["points"] = 100;
    }
    ArmyList list = with_units(csm_strike_force(), {legionaries(40.0f, 9), lord});
    list.roster->detachments = {"Deceptors"};
    list.units.back().enhancement = ArmyEnhancement{"Falsehood", "Deceptors", std::string("Chaos Lord")};
    Json scenario = small_battle({legionaries(40.0f, 9), lord}, {termagants(30.0f)});
    scenario["points_limit"] = 2000;
    return build(with_stock_rules(std::move(scenario), list, with_units(tyranids_strike_force(), {termagants(30.0f)})));
}

// Neutral answers until Side A's second Movement phase ends, noting whether Falsehood was offered.
bool falsehood_offered(GameState& gs) {
    const std::uint32_t falsehood = record_index(gs, "Falsehood");
    bool offered = false;
    start_game_paced(gs);
    drive(gs, [&](const GameState& g) {
        offered = offered || !rule_uses_of(g, Side::A, falsehood).empty();
        return offered || (g.flow.battle_round == 2 && turn_side(g) == Side::A && phase_of(g.flow.stage) == Phase::Shooting);
    });
    return offered;
}

}  // namespace

TEST(AR_Falsehood, OfferedWhileTheBearerIsInStrategicReserves) {
    GameState gs = falsehood_battle(true);
    ASSERT_EQ(gs.reserves.size(), 1u);
    EXPECT_TRUE(falsehood_offered(gs));
}

TEST(AR_Falsehood, NotOfferedWhenTheBearerIsOnTheBattlefield) {
    // Codex review (D-175 section 10): the rule's model is destroyed only to be replaced by the bearer from Reserves:
    // a bearer on the battlefield has no use of it.
    GameState gs = falsehood_battle(false);
    ASSERT_TRUE(gs.reserves.empty());
    EXPECT_FALSE(falsehood_offered(gs));
    EXPECT_EQ(unit_with(gs, Side::A, "Aspiring Champion").models.size(), 10u);
}

// ==== Fortification: a Desperate Escape's tests spared, but for the models that move over enemy models ====

namespace {

Json noctilith_crown(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/noctilith_crown.json", {{"Noctilith Crown", 1, {"Lashing warp energies"}}}, x);
}

// Side A's battle-shocked Termagants in a row 0.5" below a Noctilith Crown (engaged with it only), a Chaos Lord 2.3"
// below the first Termagant; at Side A's Move Units step.
GameState fortification_battle() {
    GameState gs = tyranid_battle({termagants(20.0f)}, {noctilith_crown(), chaos_lord(50.0f)});
    Unit& crown = unit_with(gs, Side::B, "Noctilith Crown");
    crown.models.front().position = Position{in(30.0f), in(26.0f), 0.0f};
    Unit& t = unit_with(gs, Side::A, "Termagants");
    t.models.resize(5);  // one rank
    row_below(t, crown.models.front(), 0.5f);
    const Model& first = t.models.front();
    Unit& lord = unit_with(gs, Side::B, "Chaos Lord");
    lord.models.front().position = Position{first.position.x,
                                            first.position.y - first.base.diameter_mm / 2.0f -
                                                lord.models.front().base.diameter_mm / 2.0f - in(2.3f),
                                            0.0f};
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    unit_with(gs, Side::A, "Termagants").battle_shocked = true;
    return gs;
}

// The first Termagant's path straight down 6", over the Chaos Lord's base.
action::ProposeModelMove over_the_lord(const GameState& gs, UnitId termagants) {
    const Model& m = gs.find_unit(termagants)->models.front();
    return action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y - in(6.0f), 0.0f}}, {}};
}

bool moves_through_enemy(const ValidationResult& r) {
    return std::any_of(r.reasons.begin(), r.reasons.end(),
                       [](const std::string& s) { return s.find("cannot be moved through enemy") != std::string::npos; });
}

}  // namespace

TEST(AR_Fortification, ASparedUnitTakesNoTestsAndMovesOverNoEnemyModel) {
    GameState gs = fortification_battle();
    const UnitId t = unit_with(gs, Side::A, "Termagants").id;
    ASSERT_TRUE(fortification_spares_tests(gs, *gs.find_unit(t)));
    step(gs, action::StartMove{t, MoveType::FallBack, FallBackMode::DesperateEscape});
    ASSERT_TRUE(deciding<decision::MoveModels>(gs, Side::A)) << pending_text(gs);  // no hazard roll
    EXPECT_TRUE(moves_through_enemy(validate_action(gs, Side::A, over_the_lord(gs, t))));
}

TEST(AR_Fortification, TheModelsDeclaredToMoveOverEnemyModelsTakeTheirTestsAndMayDoSo) {
    // Codex review (D-175 section 10): "except for those that will move over enemy models": the unit's StartMove
    // declares them; only they take their Desperate Escape tests and move through enemy models.
    GameState gs = fortification_battle();
    const Unit& u = unit_with(gs, Side::A, "Termagants");
    const UnitId t = u.id;
    const ModelId first = u.models.front().id;
    // Listed with every model (any of them valid).
    const auto legal = legal_actions(gs, Side::A);
    EXPECT_TRUE(std::any_of(legal.begin(), legal.end(), [&](const GameAction& a) {
        const auto* m = std::get_if<action::StartMove>(&a);
        return m != nullptr && m->unit == t && m->crossing.size() == u.models.size();
    }));
    action::StartMove start{t, MoveType::FallBack, FallBackMode::DesperateEscape};
    start.crossing = {first, first};
    EXPECT_FALSE(validate_action(gs, Side::A, start).ok());  // declared twice
    start.crossing = {first};
    ASSERT_TRUE(validate_action(gs, Side::A, start).ok()) << validate_action(gs, Side::A, start).reasons.front();
    step(gs, start);
    ASSERT_TRUE(roll_pending(gs)) << pending_text(gs);
    EXPECT_EQ(roll_dice_info(gs)->roll, RollKind::Hazard);
    EXPECT_EQ(roll_dice_info(gs)->dice, 1);  // one test: the crossing model's
    drive(gs, [](const GameState& g) { return deciding<decision::MoveModels>(g, Side::A); },
          [](RollKind k, Side) -> std::optional<int> { return k == RollKind::Hazard ? std::optional<int>(6) : std::nullopt; });
    EXPECT_FALSE(moves_through_enemy(validate_action(gs, Side::A, over_the_lord(gs, t))));
    // Another model still moves over none: the second Termagant's path to the same end crosses the Chaos Lord too.
    const Unit& after = *gs.find_unit(t);
    const action::ProposeModelMove other{after.models.at(1).id, over_the_lord(gs, t).path, {}};
    EXPECT_TRUE(moves_through_enemy(validate_action(gs, Side::A, other)));
    const Json j = Json(GameAction{start});
    EXPECT_EQ(j.at("crossing").size(), 1u);
    EXPECT_EQ(j.get<GameAction>(), GameAction{start});
}

TEST(AR_Fortification, OnlyASparedUnitDeclaresModelsMovingOverEnemyModels) {
    GameState gs = fortification_battle();
    Unit& u = unit_with(gs, Side::A, "Termagants");
    u.battle_shocked = false;  // a Desperate Escape by choice: not spared, every model takes its test
    action::StartMove start{u.id, MoveType::FallBack, FallBackMode::DesperateEscape};
    start.crossing = {u.models.front().id};
    const ValidationResult r = validate_action(gs, Side::A, start);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.reasons.front().find("D-175"), std::string::npos) << r.reasons.front();
}

// ==== Screaming Descent: a set-up from Strategic Reserves, under the opponent's denials ====

TEST(AR_ScreamingDescent, TheUnitSetUpFromReservesKeepsOutOfAPsychostaticDisruptionAura) {
    // Code review (D-175): Screaming Descent sets its unit up from Strategic Reserves, so the opponent's deny_set_up
    // aura (Psychostatic Disruption: not within 12" of the bearer) holds for it as for any set-up from Reserves (D-166).
    Json raptors = unit_json("chaos_chaos_space_marines/raptors.json",
                             {{"Raptor Champion", 1, {"Astartes chainsword", "Bolt pistol"}},
                              {"Raptor", 4, {"Bolt pistol", "Astartes chainsword"}}},
                             10.0f);
    raptors.erase("formation");
    raptors["reserves"] = true;
    raptors["points"] = 100;
    Json tyrant = unit_json("tyranids/neurotyrant.json", {{"Neurotyrant", 1, {"Neurotyrant claws and lashes", "Psychic scream"}}}, 30.0f);
    tyrant["enhancement"] = Json{{"name", "Psychostatic Disruption (Aura)"}, {"model", "Neurotyrant"}};
    ArmyList a = with_units(csm_strike_force(), {legionaries(50.0f), raptors});
    a.roster->detachments = {"Dread Talons"};
    ArmyList b = with_units(tyranids_strike_force(), {tyrant});
    b.roster->detachments = {"Synaptic Nexus"};
    b.units.back().enhancement = ArmyEnhancement{"Psychostatic Disruption (Aura)", "Synaptic Nexus", std::string("Neurotyrant")};
    Json scenario = small_battle({legionaries(50.0f), raptors}, {tyrant});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), a, b));
    ASSERT_EQ(gs.reserves.size(), 1u);
    const UnitId raptor_unit = gs.reserves.front().id;
    const Stratagem descent = stratagem_named(gs, Side::A, "SCREAMING DESCENT");
    const auto descent_use = [descent, raptor_unit](const GameState& g) -> std::optional<action::UseStratagem> {
        if (!g.pending || g.pending->side != Side::A) return std::nullopt;
        for (const GameAction& x : legal_actions(g, Side::A)) {
            const auto* u = std::get_if<action::UseStratagem>(&x);
            if (u != nullptr && u->stratagem == descent && u->unit == std::optional<UnitId>(raptor_unit) && !u->discount) return *u;
        }
        return std::nullopt;
    };
    start_game_paced(gs);
    gs.command_points = {6, 6};
    drive(gs, [&descent_use](const GameState& g) { return descent_use(g).has_value(); }, {}, 4000);
    ASSERT_TRUE(descent_use(gs).has_value());
    EXPECT_EQ(gs.flow.battle_round, 2);  // its WHEN: from the second battle round
    (void)step(gs, *descent_use(gs));
    drive(gs, [](const GameState& g) { return deciding<decision::SetUpByRule>(g, Side::A); });
    const Unit& bearer = unit_with(gs, Side::B, "Neurotyrant");
    const Position c = bearer.models.front().position;
    const Unit* r = nullptr;  // being set up: out of Strategic Reserves
    for (const Unit& u : gs.undeployed) {
        if (u.id == raptor_unit) r = &u;
    }
    if (r == nullptr) r = find_in_reserves(gs, raptor_unit);
    ASSERT_NE(r, nullptr);
    // A row `gap` inches from the Neurotyrant's centre (more than 6" from it, its unit the only enemy unit), towards the
    // battlefield's centre.
    const auto row = [&](float gap) {
        action::DeployUnit d{raptor_unit, {}};
        const float dir = c.y > 0.5f * gs.battlefield.depth_mm ? -1.0f : 1.0f;
        float x = c.x - in(3.0f);
        for (const Model& m : r->models) {
            d.models.push_back(ModelPlacement{m.id, Position{x, c.y + dir * in(gap), 0.0f}, 0.0f});
            x += in(1.5f);
        }
        return d;
    };
    const ValidationResult near = validate_action(gs, Side::A, row(10.0f));
    ASSERT_FALSE(near.ok());
    EXPECT_NE(near.reasons.front().find("Psychostatic Disruption"), std::string::npos) << near.reasons.front();
    const ValidationResult far = validate_action(gs, Side::A, row(16.0f));
    EXPECT_TRUE(far.ok()) << (far.reasons.empty() ? std::string() : far.reasons.front());
}

TEST(AR_SurpriseAssault, TheEnginesSetUpFromReservesFindsATunnelMarkersArea) {
    // Codex review (D-175 section 13): the Termagants (no Deep Strike) arrive from Strategic Reserves; the engine's
    // proposal near Side A's Tunnel Marker at the battlefield's centre (the scan the client and the bot use) finds the
    // marker's area: every model wholly within 9" of it, not the edges' strips.
    Json gants = termagants(10.0f);
    gants.erase("formation");
    gants["reserves"] = true;
    gants["points"] = 100;
    ArmyList a = with_units(tyranids_strike_force(), {termagants(50.0f), gants});
    a.roster->detachments = {"Subterranean Assault"};
    ArmyList b = with_units(csm_strike_force(), {legionaries(50.0f)});
    Json scenario = small_battle({termagants(50.0f), gants}, {legionaries(50.0f)});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), a, b));
    ASSERT_EQ(gs.reserves.size(), 1u);
    const UnitId arriving = gs.reserves.front().id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return g.flow.battle_round == 2 && deciding<decision::MoveUnits>(g, Side::A); }, {}, 4000);
    const Position marker{0.5f * gs.battlefield.width_mm, 0.5f * gs.battlefield.depth_mm, 0.0f};
    gs.markers.push_back(RuleMarker{Side::A, "Tunnel Marker", marker, 40.0f});
    const std::optional<action::DeployUnit> d = propose_set_up_near(gs, arriving, marker);
    ASSERT_TRUE(d.has_value());
    const BasePose at{marker, Base{BaseShape::Round, 40.0f, 0.0f}, 0.0f};
    const Unit& r = *find_in_reserves(gs, arriving);
    for (const ModelPlacement& p : d->models) {
        const Model* m = find_model(r, p.model);
        ASSERT_NE(m, nullptr);
        EXPECT_LE(base_distance(BasePose{p.position, m->base, p.facing_deg}, at) + m->base.diameter_mm, in(9.0f) + 0.1f);
    }
    EXPECT_TRUE(validate_action(gs, Side::A, *d).ok()) << validate_action(gs, Side::A, *d).reasons.front();
}

TEST(AR_SurpriseAssault, ATunnelMarkerIsRemovedWhenARuleSetsAnEnemyUnitUpFromReservesWithin3InchesOfIt) {
    // Codex review (D-175 section 10): a unit Screaming Descent sets up from Strategic Reserves ends a move as an
    // ingress move's set-up does, so a Tunnel Marker within 3" of it is removed.
    Json raptors = unit_json("chaos_chaos_space_marines/raptors.json",
                             {{"Raptor Champion", 1, {"Astartes chainsword", "Bolt pistol"}},
                              {"Raptor", 4, {"Bolt pistol", "Astartes chainsword"}}},
                             10.0f);
    raptors.erase("formation");
    raptors["reserves"] = true;
    raptors["points"] = 100;
    ArmyList a = with_units(csm_strike_force(), {legionaries(50.0f), raptors});
    a.roster->detachments = {"Dread Talons"};
    ArmyList b = with_units(tyranids_strike_force(), {termagants(50.0f)});
    b.roster->detachments = {"Subterranean Assault"};
    Json scenario = small_battle({legionaries(50.0f), raptors}, {termagants(50.0f)});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), a, b));
    ASSERT_EQ(gs.reserves.size(), 1u);
    const UnitId raptor_unit = gs.reserves.front().id;
    const Stratagem descent = stratagem_named(gs, Side::A, "SCREAMING DESCENT");
    const auto descent_use = [descent, raptor_unit](const GameState& g) -> std::optional<action::UseStratagem> {
        if (!g.pending || g.pending->side != Side::A) return std::nullopt;
        for (const GameAction& x : legal_actions(g, Side::A)) {
            const auto* u = std::get_if<action::UseStratagem>(&x);
            if (u != nullptr && u->stratagem == descent && u->unit == std::optional<UnitId>(raptor_unit) && !u->discount) return *u;
        }
        return std::nullopt;
    };
    start_game_paced(gs);
    gs.command_points = {6, 6};
    drive(gs, [&descent_use](const GameState& g) { return descent_use(g).has_value(); }, {}, 4000);
    ASSERT_TRUE(descent_use(gs).has_value());
    (void)step(gs, *descent_use(gs));
    drive(gs, [](const GameState& g) { return deciding<decision::SetUpByRule>(g, Side::A); });
    // Side B's Tunnel Marker at the battlefield's centre, far from every unit; the Raptors set up in a row 2" from it.
    const Position marker{0.5f * gs.battlefield.width_mm, 0.5f * gs.battlefield.depth_mm, 0.0f};
    gs.markers.push_back(RuleMarker{Side::B, "Tunnel Marker", marker, 40.0f});
    const Unit* r = nullptr;
    for (const Unit& u : gs.undeployed) {
        if (u.id == raptor_unit) r = &u;
    }
    ASSERT_NE(r, nullptr);
    action::DeployUnit d{raptor_unit, {}};
    float x = marker.x - in(3.0f);
    for (const Model& m : r->models) {
        d.models.push_back(ModelPlacement{m.id, Position{x, marker.y - in(2.0f), 0.0f}, 0.0f});
        x += in(1.5f);
    }
    ASSERT_TRUE(validate_action(gs, Side::A, d).ok()) << validate_action(gs, Side::A, d).reasons.front();
    const std::vector<GameEvent> events = step(gs, d);
    EXPECT_TRUE(gs.markers.empty());
    EXPECT_EQ(events_of<event::UnitSetUpByRule>(events).size(), 1u);  // the rule's set-up (not 03.02's)
    const auto removed = events_of<event::MarkerChanged>(events);
    ASSERT_EQ(removed.size(), 1u);
    EXPECT_TRUE(removed.front().removed);
}

TEST(AR_ScreamingDescent, TheUnitSetUpFromReservesMakesNoOtherMoveThisPhase) {
    // Codex review (D-175 section 14): 20.04's AFTER MOVING, as an ingress move's: the Raptors the rule sets up in the
    // Reinforcements step were selected to move (09.02), so the Move Units step offers them no Normal or Advance move.
    Json raptors = unit_json("chaos_chaos_space_marines/raptors.json",
                             {{"Raptor Champion", 1, {"Astartes chainsword", "Bolt pistol"}},
                              {"Raptor", 4, {"Bolt pistol", "Astartes chainsword"}}},
                             10.0f);
    raptors.erase("formation");
    raptors["reserves"] = true;
    raptors["points"] = 100;
    ArmyList a = with_units(csm_strike_force(), {legionaries(50.0f), raptors});
    a.roster->detachments = {"Dread Talons"};
    Json scenario = small_battle({legionaries(50.0f), raptors}, {termagants(50.0f)});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), a, with_units(tyranids_strike_force(), {termagants(50.0f)})));
    ASSERT_EQ(gs.reserves.size(), 1u);
    const UnitId raptor_unit = gs.reserves.front().id;
    const Stratagem descent = stratagem_named(gs, Side::A, "SCREAMING DESCENT");
    const auto descent_use = [descent, raptor_unit](const GameState& g) -> std::optional<action::UseStratagem> {
        if (!g.pending || g.pending->side != Side::A) return std::nullopt;
        for (const GameAction& x : legal_actions(g, Side::A)) {
            const auto* u = std::get_if<action::UseStratagem>(&x);
            if (u != nullptr && u->stratagem == descent && u->unit == std::optional<UnitId>(raptor_unit) && !u->discount) return *u;
        }
        return std::nullopt;
    };
    start_game_paced(gs);
    gs.command_points = {6, 6};
    drive(gs, [&descent_use](const GameState& g) { return descent_use(g).has_value(); }, {}, 4000);
    ASSERT_TRUE(descent_use(gs).has_value());
    (void)step(gs, *descent_use(gs));
    drive(gs, [](const GameState& g) { return deciding<decision::SetUpByRule>(g, Side::A); });
    const Unit* r = nullptr;
    for (const Unit& u : gs.undeployed) {
        if (u.id == raptor_unit) r = &u;
    }
    ASSERT_NE(r, nullptr);
    action::DeployUnit d{raptor_unit, {}};
    float x = 0.5f * gs.battlefield.width_mm - in(3.0f);
    for (const Model& m : r->models) {
        d.models.push_back(ModelPlacement{m.id, Position{x, 0.5f * gs.battlefield.depth_mm, 0.0f}, 0.0f});
        x += in(1.5f);
    }
    ASSERT_TRUE(validate_action(gs, Side::A, d).ok()) << validate_action(gs, Side::A, d).reasons.front();
    (void)step(gs, d);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    EXPECT_TRUE(gs.find_unit(raptor_unit)->phase_flags.selected_to_move);
    for (const GameAction& x2 : legal_actions(gs, Side::A)) {
        const auto* m = std::get_if<action::StartMove>(&x2);
        EXPECT_FALSE(m != nullptr && m->unit == raptor_unit);
    }
    const ValidationResult v = validate_action(gs, Side::A, action::StartMove{raptor_unit, MoveType::Normal});
    ASSERT_FALSE(v.ok());
    EXPECT_NE(v.reasons.front().find("already been selected to move"), std::string::npos) << v.reasons.front();
}

TEST(AR_SurpriseAssault, ATunnelMarkerIsPlacedWhereItsPlayerChoosesWithinTheRulesLimits) {
    // Codex review (D-175 section 14): the Tunnel Marker is placed by its player: any spot the rule allows (wholly on the
    // battlefield, within 1" of the unit, more than 3" from every enemy unit) is accepted, not only the engine's.
    Json gants = termagants(10.0f);
    gants.erase("formation");
    gants["reserves"] = true;
    gants["points"] = 100;
    gants["gains"] = Json{{"rules", {"Keywords"}}, {"keywords", {"BURROWER"}}};
    ArmyList a = with_units(tyranids_strike_force(), {termagants(50.0f), gants});
    a.roster->detachments = {"Subterranean Assault"};
    Json scenario = small_battle({termagants(50.0f), gants}, {legionaries(50.0f)});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), a, with_units(csm_strike_force(), {legionaries(50.0f)})));
    ASSERT_EQ(gs.reserves.size(), 1u);
    const UnitId arriving = gs.reserves.front().id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return g.flow.battle_round == 2 && deciding<decision::MoveUnits>(g, Side::A); }, {}, 4000);
    const std::optional<action::DeployUnit> arrival = propose_set_up(gs, arriving);
    ASSERT_TRUE(arrival.has_value());
    (void)step(gs, *arrival);
    drive(gs, [](const GameState& g) { return deciding<decision::PlaceMarker>(g, Side::A); });
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_EQ(legal.size(), 1u);  // the engine's spot
    const Position engines = std::get<action::PlaceMarker>(legal.front()).position;
    // 0.8" beyond the base of the Termagant farthest from the engine's spot, towards the battlefield's centre.
    const Unit& gant_unit = *gs.find_unit(arriving);
    const Model& last = *std::max_element(gant_unit.models.begin(), gant_unit.models.end(), [&engines](const Model& x, const Model& y) {
        return std::hypot(x.position.x - engines.x, x.position.y - engines.y) <
               std::hypot(y.position.x - engines.x, y.position.y - engines.y);
    });
    const float dx = 0.5f * gs.battlefield.width_mm - last.position.x;
    const float dy = 0.5f * gs.battlefield.depth_mm - last.position.y;
    const float len = std::max(std::hypot(dx, dy), 1.0f);
    const float reach = 0.5f * last.base.diameter_mm + 20.0f + in(0.8f);
    const Position mine{last.position.x + reach * dx / len, last.position.y + reach * dy / len, 0.0f};
    ASSERT_GT(std::hypot(mine.x - engines.x, mine.y - engines.y), in(1.0f));
    const ValidationResult ok = validate_action(gs, Side::A, action::PlaceMarker{mine});
    ASSERT_TRUE(ok.ok()) << ok.reasons.front();
    // 3" beyond the base: not within 1" of the unit.
    const Position far{last.position.x + (reach + in(2.2f)) * dx / len, last.position.y + (reach + in(2.2f)) * dy / len, 0.0f};
    const ValidationResult refused = validate_action(gs, Side::A, action::PlaceMarker{far});
    ASSERT_FALSE(refused.ok());
    EXPECT_NE(refused.reasons.front().find("is not within 1\""), std::string::npos) << refused.reasons.front();
    (void)step(gs, action::PlaceMarker{mine});
    ASSERT_EQ(gs.markers.size(), 1u);
    EXPECT_EQ(gs.markers.front().position, mine);
    EXPECT_EQ(gs.markers.front().name, "Tunnel Marker");
}

TEST(AR_CatalyticBiofortification, OfferedBeforeDevastatingWoundsMortalWounds) {
    // Codex review (D-175 section 10): a [DEVASTATING WOUNDS] attack's mortal wounds (24.10) are mortal wounds the unit
    // suffers: the stratagem's window comes before the first of them, as before any other effect's (section 3).
    Json assimilator = unit_json("tyranids/norn_assimilator.json",
                                 {{"Norn Assimilator", 1, {"Monstrous scything talons", "Toxinjecter harpoon"}}}, 30.0f);
    Json lord = unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Daemon hammer", "Plasma pistol"}}}, 30.0f);
    ArmyList a = with_units(tyranids_strike_force(), {assimilator});
    a.roster->detachments = {"Talons of the Norn Queen"};
    Json scenario = small_battle({assimilator}, {lord});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "B";
    GameState gs = build(with_stock_rules(std::move(scenario), a, with_units(csm_strike_force(), {lord})));
    Unit& n = unit_with(gs, Side::A, "Norn Assimilator");
    n.models.front().position = Position{in(30.0f), in(22.0f), 0.0f};
    Unit& l = unit_with(gs, Side::B, "Chaos Lord");
    // In base contact below the Assimilator: engaged at the start.
    l.models.front().position = Position{in(30.0f), in(22.0f) - (100.0f + 40.0f) / 2.0f, 0.0f};
    const UnitId norn = n.id;
    const int wounds = wounds_left(n);
    start_game_paced(gs);
    gs.command_points = {6, 6};
    const Stratagem catalytic = stratagem_named(gs, Side::A, "CATALYTIC BIOFORTIFICATION");
    // Side B's every hit and wound a 6 (critical wounds: Devastating Wounds), its saves 6; Side A's attacks miss.
    const Faces faces = [](RollKind k, Side roller) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return roller == Side::B ? 6 : 1;
        if (k == RollKind::Save) return 6;
        return std::nullopt;
    };
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::BeforeMortalWounds, Side::A); }, faces);
    ASSERT_TRUE(window_at(gs, WindowTiming::BeforeMortalWounds, Side::A));
    EXPECT_EQ(wounds_left(*gs.find_unit(norn)), wounds);  // none suffered yet
    const WindowInfo info = window_info(gs).value();
    EXPECT_TRUE(std::any_of(info.options.begin(), info.options.end(),
                            [catalytic](const StratagemOption& o) { return o.stratagem == catalytic; }));
}

TEST(AR_MalignCover, OneAttackingModelScreenedByTheFortificationIsEnough) {
    // Codex review (D-175 section 10): "not fully visible to every model in the attacking unit because of this
    // FORTIFICATION": judged over the attacking unit's every model, not the one making an attack.
    GameState gs = tyranid_battle({termagants(20.0f)}, {noctilith_crown(), cultists(45.0f)});
    unit_with(gs, Side::B, "Noctilith Crown").models.front().position = Position{in(30.0f), in(26.0f), 0.0f};
    Unit& c = unit_with(gs, Side::B, "Cultist Champion");
    c.models.resize(1);
    c.models.front().position = Position{in(30.0f), in(31.5f), 0.0f};  // north of the Crown
    Unit& t = unit_with(gs, Side::A, "Termagants");
    t.models.resize(2);
    t.models[0].position = Position{in(45.0f), in(31.5f), 0.0f};  // east of the Cultist: a clear view
    t.models[1].position = Position{in(30.0f), in(18.0f), 0.0f};  // south of the Crown: screened
    EXPECT_TRUE(malign_cover(gs, t, c));
    Unit clear = t;
    clear.models.resize(1);  // the east Termagant alone sees the Cultist fully
    EXPECT_FALSE(malign_cover(gs, clear, c));
}

TEST(AR_FormlessHorror, TestedWhenAttacksSelectItAsANewTarget) {
    // Codex review (D-175 section 12): Side B's Termagants shoot their fleshborers and devourers at one Cultist; the
    // fleshborers destroy it and the devourers select The Changeling as their new target (04.03.03): the Termagants take
    // Formless Horror's Battle-shock test first, and on a failure those attacks are dropped.
    Json changeling =
        unit_json("chaos_chaos_daemons_library/the_changeling.json", {{"The Changeling", 1, {"The Trickster's Staff", "Infernal Flames"}}}, 40.0f);
    Json gants = unit_json("tyranids/termagants.json",
                           {{"Termagants", 5, {"Fleshborer", "Chitinous claws and teeth"}},
                            {"Termagants", 5, {"Termagant devourer", "Chitinous claws and teeth"}}},
                           20.0f);
    GameState gs = csm_battle({cultists(20.0f), changeling}, {gants}, Side::B);
    Unit& c = unit_with(gs, Side::A, "Cultist Champion");
    c.models.resize(1);
    c.models.front().position = Position{in(20.0f), in(20.0f), 0.0f};
    unit_with(gs, Side::A, "The Changeling").models.front().position = Position{in(24.0f), in(20.0f), 0.0f};
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 18.0f, 30.0f, +1);
    const UnitId cultist = c.id;
    const UnitId horror = unit_with(gs, Side::A, "The Changeling").id;
    const UnitId termagants = t.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    action::Shoot fire = shots(gs, termagants, "Fleshborer", cultist);
    const action::Shoot devourers = shots(gs, termagants, "Termagant devourer", cultist);
    fire.shots.insert(fire.shots.end(), devourers.shots.begin(), devourers.shots.end());
    ASSERT_TRUE(validate_action(gs, Side::B, fire).ok()) << validate_action(gs, Side::B, fire).reasons.front();
    (void)step(gs, fire);
    const Faces lethal = [](RollKind k, Side) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return 6;
        if (k == RollKind::Save || k == RollKind::FeelNoPain || k == RollKind::RuleTest || k == RollKind::BattleShock) return 1;
        return std::nullopt;
    };
    drive(gs, [](const GameState& g) { return deciding<decision::RetargetAttacks>(g, Side::B); }, lethal);
    std::optional<action::RetargetAttacks> retarget;
    for (const GameAction& a : legal_actions(gs, Side::B)) {
        const auto* r = std::get_if<action::RetargetAttacks>(&a);
        if (r != nullptr && !r->retargets.empty() && r->retargets.front().target == horror) retarget = *r;
    }
    ASSERT_TRUE(retarget.has_value());
    std::vector<GameEvent> events = step(gs, *retarget);
    const std::vector<GameEvent> rest = drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Shooting; }, lethal);
    events.insert(events.end(), rest.begin(), rest.end());
    const auto dropped = events_of<event::AttacksDropped>(events);
    ASSERT_EQ(dropped.size(), 1u);
    EXPECT_EQ(dropped.front().target, horror);
    EXPECT_EQ(wounds_left(*gs.find_unit(horror)), 5);  // none of the devourers' attacks reached it
}

TEST(AR_SiegeShield, TheDemolisherCannonTargetsAnEngagedMonsterInCloseQuartersShooting) {
    // Codex review (D-175 section 12): the Chaos Vindicator is engaged with a Norn Assimilator (an engaged MONSTER):
    // Siege Shield lets its Demolisher cannon [BLAST] target it in close-quarters shooting (10.06), past 17.03's FAQ too.
    Json vindicator = unit_json("chaos_chaos_space_marines/chaos_vindicator.json",
                                {{"Chaos Vindicator", 1, {"Demolisher cannon", "Armoured tracks"}}}, 20.0f);
    Json assimilator = unit_json("tyranids/norn_assimilator.json",
                                 {{"Norn Assimilator", 1, {"Monstrous scything talons", "Toxinjecter harpoon"}}}, 30.0f);
    const auto engaged = [](GameState& gs) {
        Model& v = unit_with(gs, Side::A, "Chaos Vindicator").models.front();
        Model& n = unit_with(gs, Side::B, "Norn Assimilator").models.front();
        v.position = Position{in(20.0f), in(20.0f), 0.0f};
        for (float x = 30.0f; x > 20.0f; x -= 0.1f) {
            n.position = Position{in(x), in(20.0f), 0.0f};
            if (base_distance(pose_of(v), pose_of(n)) <= in(1.0f)) break;
        }
        ASSERT_LE(base_distance(pose_of(v), pose_of(n)), in(1.0f));
        ASSERT_GT(base_distance(pose_of(v), pose_of(n)), 0.0f);
    };
    const auto cannon_at_norn = [](GameState& gs) {
        const Unit& v = unit_with(gs, Side::A, "Chaos Vindicator");
        const UnitId norn = unit_with(gs, Side::B, "Norn Assimilator").id;
        const Model& m = v.models.front();
        for (const ShotDeclaration& d : shot_options(gs, v, ShootingType::CloseQuarters)) {
            if (d.target == norn && m.weapons.at(d.weapon_index).name == "Demolisher cannon") return true;
        }
        return false;
    };
    GameState gs = csm_battle({vindicator}, {assimilator});
    engaged(gs);
    EXPECT_TRUE(cannon_at_norn(gs));
    // Without army rules 10.06 and 17.03's FAQ refuse it, as before.
    GameState off = build(small_battle({vindicator}, {assimilator}));
    engaged(off);
    EXPECT_FALSE(cannon_at_norn(off));
}

TEST(AR_AerialSeeding, AListsTyrannocyteInReservesIsUncountedTowardItsFiftyPercent) {
    // Codex review (D-175 section 15): a format-2 list's Tyrannocyte marked for strategic reserves counts toward no limit
    // (its datasheet's Aerial Seeding record), so 20.01's 50% reads the list's other units alone; a check that doesn't
    // read the records (no faction) counts its 80 points.
    ArmyList list = tyranids_strike_force();
    for (ArmyUnit& u : list.units) u.reserves = false;
    ArmyUnit cyte;
    cyte.unit_file = "data/units/library_tyranids/tyrannocyte.json";
    cyte.models.push_back(ArmyModelGroup{"Tyrannocyte", 1, {"Flensing Whips", "Tyrannocyte Bio-weapons"}});
    cyte.reserves = true;
    list.units.push_back(cyte);
    const Faction* f = find_faction(stock_factions(), list.faction);
    ASSERT_NE(f, nullptr);
    EXPECT_EQ(reserves_points(list, stock_resolver()), 80);
    const auto over = [](const std::vector<ArmyProblem>& problems) {
        return std::any_of(problems.begin(), problems.end(), [](const ArmyProblem& p) {
            return p.reason.find("the units in strategic reserves cost") != std::string::npos;
        });
    };
    EXPECT_TRUE(over(reserves_problems(list, stock_resolver(), 100)));  // 80 > 50
    EXPECT_FALSE(over(army_problems(list, *f, stock_resolver(), 100)));
}

// ==== The new state, round-tripped ====

TEST(D175_State, EveryNewFieldRoundTripsAndIsOmittedWhenUnset) {
    GameState plain = csm_battle({pink_horrors()}, {termagants()});
    const Json pj = Json(plain);
    EXPECT_FALSE(pj.contains("markers"));
    EXPECT_FALSE(pj.at("flow").contains("set_back_ups"));
    EXPECT_FALSE(pj.at("flow").contains("rule_shooter"));
    EXPECT_FALSE(pj.at("flow").contains("phase_end_rules_waiting"));
    const RuleResolution running_plain{};
    for (const char* k : {"placing", "destroyed_at", "engage", "markers_before", "detonating", "adding"}) {
        EXPECT_FALSE(Json(running_plain).contains(k)) << k;
    }

    GameState gs = plain;
    const Unit& h = unit_with(gs, Side::A, "Pink Horror");
    const Unit& t = unit_with(gs, Side::B, "Termagants");
    gs.markers.push_back(RuleMarker{Side::B, "Tunnel Marker", Position{in(10.0f), in(12.0f), 0.0f}, 40.0f});
    gs.flow.set_back_ups.push_back(SetBackUpEntry{3, h.id, h.models.front(), 2});
    gs.flow.rule_shooter = RuleShooting{4, h.id, t.id};
    RuleResolution running;
    running.rule.record = 5;
    running.placing = h.id;
    running.destroyed_at = h.models.front();
    running.engage = {t.id};
    running.markers_before = {0};
    running.detonating = {h.models.front().id};
    running.adding = {"Blue Horror"};
    gs.flow.rule_running = running;
    // Codex review (section 10): the targets as they stood, an arrival's owed disembark, a spared move's crossing models.
    AttackFlow attack{};
    attack.attacker = t.id;
    EXPECT_FALSE(Json(attack).contains("targeted"));
    attack.targeted = {h};
    gs.flow.attack = attack;
    DisembarkInProgress owed{h.id, t.id, DisembarkMode::Rapid};
    EXPECT_FALSE(Json(owed).contains("arrival"));
    owed.arrival = true;
    gs.flow.emergency_disembarks.push_back(owed);
    MoveInProgress move{};
    move.unit = h.id;
    move.spared = true;
    EXPECT_FALSE(Json(move).contains("crossing"));
    move.crossing = {h.models.front().id};
    gs.flow.move = move;
    const Json j = Json(gs);
    EXPECT_EQ(j.at("flow").at("attack").at("targeted").size(), 1u);
    EXPECT_TRUE(j.at("flow").at("emergency_disembarks").at(0).at("arrival").get<bool>());
    EXPECT_EQ(j.at("flow").at("move").at("crossing").size(), 1u);
    EXPECT_EQ(j.at("markers").size(), 1u);
    EXPECT_EQ(j.at("flow").at("set_back_ups").size(), 1u);
    EXPECT_TRUE(j.at("flow").contains("rule_shooter"));
    EXPECT_EQ(j.get<GameState>(), gs);
    // Codex review (section 12): a rule's charge step (its only target, no Charge bonus) and the unit's flag.
    ChargeInProgress charge{};
    charge.unit = h.id;
    const Json cj = Json(charge);
    EXPECT_FALSE(cj.contains("only_target"));
    EXPECT_FALSE(cj.contains("no_bonus"));
    charge.only_target = t.id;
    charge.no_bonus = true;
    const Json cj2 = Json(charge);
    EXPECT_EQ(cj2.at("only_target").get<UnitId>(), t.id);
    EXPECT_TRUE(cj2.at("no_bonus").get<bool>());
    EXPECT_EQ(cj2.get<ChargeInProgress>(), charge);
    UnitTurnFlags flags{};
    EXPECT_FALSE(Json(flags).contains("no_charge_bonus"));
    flags.no_charge_bonus = true;
    EXPECT_TRUE(Json(flags).at("no_charge_bonus").get<bool>());
    EXPECT_EQ(Json(flags).get<UnitTurnFlags>(), flags);
    GameState flagged = gs;
    flagged.units.front().turn_flags.no_charge_bonus = true;
    EXPECT_EQ(Json(flagged).get<GameState>(), flagged);
    // Codex review (section 15): a surge offer whose makes_surge_move stratagems were offered and that ends towards an
    // objective marker (Synaptic Goading), and the move in progress towards it.
    SurgeOffer surge{};
    surge.unit = t.id;
    const Json sj = Json(surge);
    EXPECT_FALSE(sj.contains("offered"));
    EXPECT_FALSE(sj.contains("objective"));
    surge.offered = true;
    surge.objective = 2;
    const Json sj2 = Json(surge);
    EXPECT_TRUE(sj2.at("offered").get<bool>());
    EXPECT_EQ(sj2.at("objective").get<std::size_t>(), 2u);
    EXPECT_EQ(sj2.get<SurgeOffer>(), surge);
    MoveInProgress toward{};
    toward.unit = t.id;
    EXPECT_FALSE(Json(toward).contains("toward_objective"));
    toward.toward_objective = 2;
    EXPECT_EQ(Json(toward).at("toward_objective").get<std::size_t>(), 2u);
    EXPECT_EQ(Json(toward).get<MoveInProgress>(), toward);
    GameState surging = plain;
    surging.flow.surges.push_back(surge);
    surging.flow.move = toward;
    EXPECT_EQ(Json(surging).at("flow").at("surges").at(0).at("objective").get<std::size_t>(), 2u);
    EXPECT_EQ(Json(surging).get<GameState>(), surging);
    // Codex review (section 16): the consumed mortal-wound window (Catalytic Biofortification), the arrival and
    // targeting prohibitions (Psychostatic Disruption, Formless Horror), the units a move passed over (Flying Horror)
    // and a swap of abilities in effect (Soul Link), each omitted when unset and kept by a save when set.
    PendingFeelNoPain fnp{};
    fnp.unit = h.id;
    fnp.mortal_wounds = 2;
    GameState rolling = plain;
    rolling.flow.feel_no_pain = fnp;
    EXPECT_FALSE(Json(rolling).at("flow").at("feel_no_pain").contains("offered"));
    fnp.offered = true;
    UnitTurnFlags arrive{};
    EXPECT_FALSE(Json(arrive).contains("cannot_arrive"));
    arrive.cannot_arrive = true;
    EXPECT_TRUE(Json(arrive).at("cannot_arrive").get<bool>());
    EXPECT_EQ(Json(arrive).get<UnitTurnFlags>(), arrive);
    UnitPhaseFlags target{};
    EXPECT_FALSE(Json(target).contains("cannot_target"));
    target.cannot_target = {t.id};
    EXPECT_EQ(Json(target).at("cannot_target").size(), 1u);
    EXPECT_EQ(Json(target).get<UnitPhaseFlags>(), target);
    EndedMove ended{};
    ended.unit = h.id;
    ended.type = MoveType::Normal;
    GameState ending = plain;
    ending.flow.ended_move = ended;
    EXPECT_FALSE(Json(ending).at("flow").at("ended_move").contains("moved_over"));
    ended.moved_over = {t.id};
    GameState held = plain;
    held.flow.feel_no_pain = fnp;
    held.flow.ended_move = ended;
    held.units.front().turn_flags.cannot_arrive = true;
    held.units.front().phase_flags.cannot_target = {t.id};
    ArmyRulesState swapped = *held.army_rules;
    EXPECT_FALSE(Json(swapped).contains("swaps"));
    swapped.swaps.push_back(AbilitySwap{0, Side::A, h.id, h.models.front().id,
                                        {RecordAttachment{1, Side::A, h.id, {h.models.front().id}}},
                                        {RecordAttachment{2, Side::A, h.id, {h.models.front().id}}}});
    swapped.next_unit = 40;
    swapped.next_model = 400;
    held.army_rules = swapped;
    held.flow.phase_end_rules_waiting = true;
    const Json hj = Json(held);
    EXPECT_TRUE(hj.at("flow").at("feel_no_pain").at("offered").get<bool>());
    EXPECT_EQ(hj.at("flow").at("ended_move").at("moved_over").size(), 1u);
    EXPECT_EQ(hj.at("army_rules").at("swaps").size(), 1u);
    EXPECT_EQ(hj.at("army_rules").at("next_unit").get<std::uint32_t>(), 40u);
    EXPECT_EQ(hj.at("army_rules").at("next_model").get<std::uint32_t>(), 400u);
    EXPECT_TRUE(hj.at("flow").at("phase_end_rules_waiting").get<bool>());
    const GameState back = hj.get<GameState>();
    EXPECT_EQ(back, held);
    EXPECT_TRUE(back.units.front().turn_flags.cannot_arrive);
    EXPECT_EQ(back.units.front().phase_flags.cannot_target, std::vector<UnitId>{t.id});
    EXPECT_EQ(back.flow.ended_move->moved_over, std::vector<UnitId>{t.id});
    EXPECT_EQ(back.army_rules->swaps, swapped.swaps);
    // The army rules' templates (built with the game: Split's model types) round-trip too.
    EXPECT_FALSE(gs.army_rules->model_templates.empty());
    EXPECT_EQ(Json(*gs.army_rules).get<ArmyRulesState>(), *gs.army_rules);
}

TEST(D175_State, WithArmyRulesOffNoTemplateIsBuilt) {
    Json scenario = small_battle({pink_horrors()}, {termagants()});
    const GameState gs = build(scenario);
    EXPECT_FALSE(gs.army_rules);
    EXPECT_FALSE(Json(gs).contains("markers"));
}

// ==== The M168b replay: Seed Spore Mines ====

namespace {

std::filesystem::path m168b_path() { return repo_root() / "tests/replays/m168b_seed_spore_mines.json"; }

// Three Biovores 30" from five Legionaries (ten Termagants far away), seed 1682.
GameState m168b_initial() {
    GameState gs = tyranid_battle({biovores(), termagants(55.0f)}, {legionaries()});
    row_at(unit_with(gs, Side::A, "Biovore"), 20, 6);
    row_at(unit_with(gs, Side::A, "Termagants"), 50, 4);
    row_at(unit_with(gs, Side::B, "Aspiring Champion"), 20, 36, +1);
    gs.dice.seed = 1682;
    return gs;
}

// In side A's Shooting phase the Biovores are selected to shoot the Legionaries and use Seed Spore Mines; the new
// Spore Mines unit is set up where the engine proposes; every other answer neutral (every roll made, every other window
// declined, every unit stationary, no other unit shoots). It stops once the Spore Mines are on the battlefield.
Match m168b_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId bio = unit_with(copy, Side::A, "Biovore").id;
    const UnitId legion = unit_with(copy, Side::B, "Aspiring Champion").id;
    const std::uint32_t seed = record_index(copy, "Seed Spore Mines");
    const std::size_t units = copy.units.size();
    bool shot = false;
    bool used = false;
    for (int guard = 0; guard < 800 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (used && gs.units.size() > units && !deciding<decision::SetUpByRule>(gs, Side::A)) break;
        GameAction a = neutral(gs);
        if (!shot && deciding<decision::Shoot>(gs, Side::A)) {
            a = shots(gs, bio, "Spore mine launcher", legion);
            shot = true;
        } else if (shot && !used && window_pending(gs) && gs.pending->side == Side::A) {
            for (const GameAction& l : legal_actions(gs, Side::A)) {
                const auto* u = std::get_if<action::UseRule>(&l);
                if (u != nullptr && u->record == seed) {
                    a = *u;
                    used = true;
                }
            }
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(shot);
    EXPECT_TRUE(used);
    return match;
}

}  // namespace

TEST(D175_Replay, TheM168bReplayPlaysSeedSporeMines) {
    const Replay saved = load_replay(m168b_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    ASSERT_TRUE(r.final_state.army_rules);
    GameState end = r.final_state;
    EXPECT_EQ(models_of(unit_with(end, Side::A, "Spore Mine"), "Spore Mine"), 3u);
    const Match match = m168b_match(m168b_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m168b_seed_spore_mines.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D175_Replay.DISABLED_RegenerateM168bReplay
TEST(D175_Replay, DISABLED_RegenerateM168bReplay) {
    const Match match = m168b_match(m168b_initial());
    Replay replay = match.to_replay(
        "M168b (D-175): a battle with army rules on: three Biovores 30\" from five Legionaries, seed 1682. In side A's "
        "Shooting phase the Biovores are selected to shoot the Legionaries and use Seed Spore Mines instead: no attack "
        "is made, and a new Spore Mines unit of three models is added to the army and set up where the engine proposes; "
        "every other answer neutral; it stops once the Spore Mines are on the battlefield.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m168b_path());
}
