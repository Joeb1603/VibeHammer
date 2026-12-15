// M150 (D-152): out of sequence, and eligibility: a rule's Normal move outside its unit's Movement phase (Skulking
// Horrors, Millennia of Experience: app 03.01.04 "up to", app 09.05.01 one Normal move in a phase, app 07.02.01 no other
// phase-locked rule), "just after an enemy unit ends a move" (ends_move), Overrun's extra 3" to a consolidation and its
// Normal move instead (12.08), eligibility to shoot and charge after falling back (10.02, 11.02: Eager for Vengeance)
// and its +1 to the Charge roll, Fights First granted (12.04: Bringers of Despair), and redeploying after deployment
// (app 03.02.03: Alien Cunning).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/transports.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
// Ten, so that the unit outlasts a round of the Genestealers' attacks (the Overrun tests).
Json ten_legionaries() {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 9, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     30.0f);
}
Json chaos_lord(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json genestealers(float x = 40.0f) {
    return unit_json("tyranids/genestealers.json", {{"Genestealer", 5, {"Genestealers claws and talons"}}}, x);
}
Json hive_tyrant(float x = 45.0f) {
    return unit_json("tyranids/hive_tyrant.json",
                     {{"Hive Tyrant", 1, {"Heavy venom cannon", "Monstrous bonesword and lash whip"}}}, x);
}

// `side`'s first unit (the Legionaries in the Overrun tests: models are removed as they are destroyed, so a model's name
// may not find it).
Unit& first_unit(GameState& gs, Side side) {
    for (Unit& u : gs.units) {
        if (u.side == side) return u;
    }
    throw std::logic_error("no unit");
}

// The scenario unit bearing an enhancement (the list's own is named by taking(), D-141).
Json with_enhancement(Json unit, const std::string& name) {
    unit["enhancement"] = Json{{"name", name}};
    return unit;
}

Json first_turn(Json scenario, Side side) {
    scenario["first_turn"] = side == Side::A ? "A" : "B";
    return scenario;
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

template <typename Stop, typename Hook>
void drive(GameState& gs, Stop stop, Hook hook, int guard = 800) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        hook(gs);
        if (stop(gs)) return;
        apply_action_paced(gs, decider(gs), neutral(gs));
    }
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}
template <typename Stop>
void drive(GameState& gs, Stop stop) {
    drive(gs, stop, [](GameState&) {});
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

// The moving side's Movement phase goes on after a move: its next Move Units decision or, its last unit moved, the
// phase's end (the opponent's End of Phase window, 15.08, or the next phase). No rule's move is under way.
bool phase_goes_on(const GameState& gs, Side side) {
    if (gs.flow.move.has_value() || window_at(gs, WindowTiming::AfterMoveEnded, opponent(side))) return false;
    if (deciding<decision::MoveUnits>(gs, side)) return true;
    if (window_pending(gs)) return window_info(gs)->timing == WindowTiming::EndOfPhase;
    return phase_of(gs.flow.stage) != Phase::Movement;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    auto events = apply_action_paced(gs, gs.pending->side, a, none);
    EXPECT_EQ(none.remaining(), 0u);
    return events;
}

std::vector<GameEvent> roll(GameState& gs, std::vector<int> faces) {
    EXPECT_TRUE(roll_pending(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    const auto& d = std::get<decision::RollDice>(gs.pending->kind);
    ScriptedDice dice{std::move(faces)};
    auto events = apply_action_paced(gs, gs.pending->side, action::RollDice{d.roll, d.unit}, dice);
    EXPECT_EQ(dice.remaining(), 0u);
    return events;
}

template <typename E>
E the_one(const std::vector<GameEvent>& events) {
    const auto found = events_of<E>(events);
    EXPECT_EQ(found.size(), 1u);
    return found.empty() ? E{} : found.front();
}

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

RuleStatus status(const GameState& gs, Side side, const std::string& name) {
    for (const InventoryRule& r : gs.army_rules->sides[side_index(side)].rules) {
        if (r.name == name) return r.status;
    }
    return RuleStatus::Engine;  // not listed
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

std::vector<action::UseStratagem> uses_of(const GameState& gs, Side side, Stratagem s) {
    std::vector<action::UseStratagem> out;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == s && !u->discount) out.push_back(*u);  // not M149's discounted twin
    }
    return out;
}

bool offers_rule(const GameState& gs, Side side, const std::string& rule) {
    if (!gs.pending || gs.pending->side != side) return false;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && record_name(gs, u->record) == rule) return true;
    }
    return false;
}

action::UseRule use_rule(const GameState& gs, const std::string& rule, UnitId unit) {
    return action::UseRule{record_index(gs, rule), 0, 0, {}, unit};
}

// Every model of `unit` proposed `dx_in`, `dy_in` inches from where it stands (one straight line each), the models
// furthest along that way first (03.01: no proposal ends on a model of the unit that has not moved yet).
void propose_all(GameState& gs, UnitId unit, float dx_in, float dy_in) {
    std::vector<std::pair<float, std::pair<ModelId, Position>>> to;
    for (const Model& m : gs.find_unit(unit)->models) {
        to.push_back({m.position.x * dx_in + m.position.y * dy_in,
                      {m.id, Position{m.position.x + in(dx_in), m.position.y + in(dy_in), 0.0f}}});
    }
    std::stable_sort(to.begin(), to.end(), [](const auto& l, const auto& r) { return l.first > r.first; });
    for (const auto& entry : to) paced(gs, action::ProposeModelMove{entry.second.first, {entry.second.second}});
}

// `unit`'s Normal move of `dy_in` straight north (its Movement phase's Move Units decision).
std::vector<GameEvent> normal_move(GameState& gs, UnitId unit, float dy_in, MoveType type = MoveType::Normal) {
    paced(gs, action::StartMove{unit, type});
    if (roll_pending(gs)) roll(gs, {1});  // an Advance roll
    propose_all(gs, unit, 0.0f, dy_in);
    return paced(gs, action::CommitUnitMove{});
}

float front_y_in(const GameState& gs, UnitId unit) {
    float y = 1e9f;
    for (const Model& m : gs.find_unit(unit)->models) y = std::min(y, m.position.y);
    return mm_to_inches(y);
}

// The battle of `a` against `b` with the stock lists' army rules (CSM side A, Tyranids side B), the Termagants
// (or the first Side B unit) in a row at (20", 30") going north and the first Side A unit `gap_in` south of them.
struct Facing {
    GameState gs;
    UnitId a;
    UnitId b;
};

Facing facing(Json scenario, Side first, const std::string& a_type, const std::string& b_type, float gap_in) {
    Facing s{build(first_turn(std::move(scenario), first)), {}, {}};
    Unit& b = unit_with(s.gs, Side::B, b_type);
    Unit& a = unit_with(s.gs, Side::A, a_type);
    row_at(b, 20, 30, +1);
    row_below(a, b.models.front(), gap_in);
    s.a = a.id;
    s.b = b.id;
    return s;
}

// `side`'s Move Units decision in battle round 1 (the windows on the way declined).
void to_move_units(GameState& gs, Side side) {
    start_game_paced(gs);
    drive(gs, [side](const GameState& g) { return deciding<decision::MoveUnits>(g, side); });
}

// A focus of hatred (Focus of Hatred's selection) on `unit`, as its Command phase would have made it.
void set_focus(GameState& gs, UnitId unit) {
    ActiveRuleEffect e;
    e.record = record_index(gs, "Focus of Hatred");
    e.effect = 0;
    e.side = Side::A;
    e.name = "focus";
    e.selected = {unit};
    e.until = RuleLifetime::UntilYourNextCommandPhase;
    gs.rule_effects.erase(std::remove_if(gs.rule_effects.begin(), gs.rule_effects.end(),
                                         [](const ActiveRuleEffect& x) { return x.name == "focus"; }),
                          gs.rule_effects.end());
    gs.rule_effects.push_back(e);
}

}  // namespace

// ==== D-152: the records, the reader ====

TEST(D152_Reader, TheStockRulesAreAppliedByTheirRecords) {
    const ArmyList csm = taking(csm_strike_force(), 1, "Eager for Vengeance", "Chaos Lord");
    const GameState gs = build(with_stock_rules(
        small_battle({with_enhancement(chaos_lord(), "Eager for Vengeance"), legionaries()}, {termagants(), hive_tyrant()}),
        csm));
    for (const std::string name : {"MILLENNIA OF EXPERIENCE", "BRINGERS OF DESPAIR", "Eager for Vengeance"}) {
        EXPECT_EQ(status(gs, Side::A, name), RuleStatus::Record) << name;
    }
    for (const std::string name : {"Skulking Horrors", "OVERRUN"}) {
        EXPECT_EQ(status(gs, Side::B, name), RuleStatus::Record) << name;
    }
    // M151 (D-153): Black Crusade (with a hand-written rule), Death Frenzy and Predatory Imperative are applied too.
    EXPECT_EQ(status(gs, Side::A, "BLACK CRUSADE"), RuleStatus::HandWritten);
    EXPECT_EQ(status(gs, Side::B, "DEATH FRENZY"), RuleStatus::Record);
    EXPECT_EQ(status(gs, Side::B, "PREDATORY IMPERATIVE"), RuleStatus::HandWritten);  // Hive Predators' option
    EXPECT_EQ(faction_stratagems(gs, Side::A).size(), 9u);
    EXPECT_EQ(faction_stratagems(gs, Side::B).size(), 6u);
    const GameState tyr = build(with_stock_rules(
        small_battle({legionaries()}, {with_enhancement(hive_tyrant(), "Alien Cunning"), termagants()}),
        csm_strike_force(), taking(tyranids_strike_force(), 4, "Alien Cunning", "Hive Tyrant")));
    EXPECT_EQ(status(tyr, Side::B, "Alien Cunning"), RuleStatus::Record);
}

TEST(D152_Reader, MalformedRecordsAreRefusedWithTheirReason) {
    const auto refused = [](const Json& j, const std::string& needle) {
        try {
            (void)parse_rule_record(j, "test record");
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find(needle), std::string::npos) << e.what();
            return;
        }
        ADD_FAILURE() << "accepted; expected: " << needle;
    };
    const Json skulking = read_json_file(repo_root() / "data/rules/tyranids/skulking_horrors.json");
    Json j = skulking;
    j["effects"][0]["do"][0]["move"]["up_to"] = 0;
    refused(j, "a move is of 1\" or more");
    j = skulking;
    j["effects"][0]["do"][0]["move"]["type"] = "advance";
    refused(j, "the move read is a Normal move");
    j = skulking;
    j["effects"][0]["when"].erase("units");
    refused(j, "D-152");
    j = skulking;
    j["effects"][0]["when"]["phase"] = "shooting";
    refused(j, "an ends_move trigger is the Movement phase's");
    j = skulking;
    j["effects"][0]["when"]["moves"] = Json::array({"charge"});
    refused(j, "a move is \"normal\", \"advance\" or \"fall_back\"");
    const Json cunning = read_json_file(repo_root() / "data/rules/tyranids/alien_cunning.json");
    j = cunning;
    j["effects"][0]["do"][0]["redeploy"]["units"]["side"] = "enemy";
    refused(j, "units \"from your army\"");
    j = cunning;
    j["effects"][0]["do"][0]["redeploy"]["up_to"] = 0;
    refused(j, "up to 1 or more units");
    const Json overrun = read_json_file(repo_root() / "data/rules/tyranids/overrun.json");
    j = overrun;
    j["effects"][0]["do"][0]["consolidation"] = Json{{"end_engaged", true}};
    refused(j, "\"end_engaged\" is the extra distance's condition");
    j = overrun;
    j["target"].erase("about_to_consolidate");
    refused(j, "D-152");
    const Json eager = read_json_file(repo_root() / "data/rules/chaos_chaos_space_marines/eager_for_vengeance.json");
    j = eager;
    j["effects"][0]["do"][0]["eligible"]["shoot"] = Json::array({"charged"});
    refused(j, "a move is \"advanced\" or \"fell_back\"");
    // M160 (D-166, M1): a Charge roll's modifier without a target is now read (of every Charge roll made for the unit);
    // a target still goes only with the value "charge".
    j = eager;
    j["effects"][0]["do"][2]["modify"]["value"] = "advance";
    refused(j, "\"charge_target\" goes with the value \"charge\"");
    j = eager;
    j["effects"][0]["who"] = "bearer";
    refused(j, "D-152 (own decision)");
    const Json millennia =
        read_json_file(repo_root() / "data/rules/chaos_chaos_space_marines/millennia_of_experience.json");
    j = millennia;
    j["when"]["on"] = "start_of_phase";  // its "units" names the unit that ended its move
    refused(j, "D-150: \"units\"");
}

TEST(D152_Json, TheNewFieldsRoundTripAndAreWrittenOnlyWhenSet) {
    // The flow's new fields.
    MoveInProgress mv;
    mv.unit = UnitId{3};
    mv.type = MoveType::Normal;
    EXPECT_FALSE(Json(mv).contains("rule_move_in"));
    EXPECT_FALSE(Json(mv).contains("instead_of_consolidation"));
    mv.rule_move_in = 4;
    mv.instead_of_consolidation = true;
    EXPECT_EQ(Json(mv).get<MoveInProgress>(), mv);
    FlowState flow;
    EXPECT_FALSE(Json(flow).contains("ended_move"));
    flow.ended_move = EndedMove{UnitId{2}, MoveType::Advance};
    EXPECT_EQ(Json(flow).get<FlowState>(), flow);
    flow.ended_move = EndedMove{UnitId{2}, std::nullopt};  // an ingress or disembark set-up
    EXPECT_EQ(Json(flow).get<FlowState>(), flow);
    StratagemWindow w;
    EXPECT_FALSE(Json(w).contains("moved"));
    w.timing = WindowTiming::AfterMoveEnded;
    w.moved = MoveType::FallBack;
    EXPECT_EQ(Json(w).get<StratagemWindow>(), w);
    RuleResolution r;
    EXPECT_FALSE(Json(r).contains("distance"));
    EXPECT_FALSE(Json(r).contains("redeployed"));
    EXPECT_FALSE(Json(r).contains("redeploying"));
    r.distance = 5;
    r.redeployed = {UnitId{4}};
    r.redeploying = UnitId{6};
    EXPECT_EQ(Json(r).get<RuleResolution>(), r);
    // The actions, the decision and the events.
    action::StartConsolidation plain{UnitId{2}, {UnitId{5}}};
    EXPECT_FALSE(Json(GameAction{plain}).contains("normal_move"));
    action::StartConsolidation instead{UnitId{2}, {}, std::nullopt};
    instead.normal_move = true;
    for (const GameAction& a : {GameAction{instead}, GameAction{action::Redeploy{std::nullopt, false}},
                                GameAction{action::Redeploy{UnitId{7}, true}}}) {
        EXPECT_EQ(Json(a).get<GameAction>(), a);
    }
    const PendingDecision d{Side::B, decision::Redeploy{3, {UnitId{1}, UnitId{2}}, 2, true}};
    EXPECT_EQ(Json(d).get<PendingDecision>(), d);
    const GameEvent redeployed = event::UnitRedeployed{UnitId{7}, Side::B, true, false};
    EXPECT_EQ(Json(redeployed).get<GameEvent>(), redeployed);
    event::RuleDiceRolled rolled;
    rolled.rule = "Skulking Horrors";
    rolled.dice = {4};
    EXPECT_FALSE(Json(GameEvent{rolled}).contains("move_in"));
    rolled.move_in = 4;
    EXPECT_EQ(Json(GameEvent{rolled}).get<GameEvent>(), GameEvent{rolled});
}

TEST(D152_ArmyRulesOff, NoMoveIsWatchedAndNoNormalMoveIsCounted) {
    // The same battle with army rules off: no ends_move window, no Normal move recorded (09.05.01's flag), no Redeploy.
    Facing s = facing(small_battle({legionaries()}, {termagants()}), Side::A, "Aspiring Champion", "Termagants", 12.0f);
    EXPECT_FALSE(s.gs.army_rules);
    to_move_units(s.gs, Side::A);
    normal_move(s.gs, s.a, 5.0f);
    EXPECT_FALSE(s.gs.find_unit(s.a)->phase_flags.made_normal_move);
    EXPECT_FALSE(s.gs.flow.ended_move.has_value());
    EXPECT_FALSE(window_at(s.gs, WindowTiming::AfterMoveEnded, Side::B));
    EXPECT_TRUE(phase_goes_on(s.gs, Side::A)) << describe(s.gs, *s.gs.pending);
}

// ==== Skulking Horrors (Termagants): a Normal move of up to D6" in the opponent's Movement phase ====

TEST(AR_SkulkingHorrors, AnEnemyUnitEndingAMoveWithin8InchesLetsTheTermagantsMakeANormalMoveOfUpToD6) {
    Facing s = facing(with_stock_rules(small_battle({legionaries()}, {termagants()})), Side::A, "Aspiring Champion",
                     "Termagants", 12.0f);
    to_move_units(s.gs, Side::A);
    const float start_y = front_y_in(s.gs, s.b);
    normal_move(s.gs, s.a, 5.0f);  // ends 7" from the Termagants
    ASSERT_TRUE(window_at(s.gs, WindowTiming::AfterMoveEnded, Side::B)) << describe(s.gs, *s.gs.pending);
    EXPECT_EQ(window_info(s.gs)->unit, std::optional<UnitId>(s.a));
    ASSERT_TRUE(offers_rule(s.gs, Side::B, "Skulking Horrors"));
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(legal_actions(s.gs, Side::B).front()));
    paced(s.gs, use_rule(s.gs, "Skulking Horrors", s.b));
    // Its D6 (the rule's player's roll, D-095), then the Termagants' Normal move of up to that many inches.
    ASSERT_TRUE(roll_pending(s.gs));
    EXPECT_EQ(s.gs.pending->side, Side::B);
    const auto rolled = roll(s.gs, {4});
    EXPECT_EQ(the_one<event::RuleDiceRolled>(rolled).move_in, 4);
    ASSERT_TRUE(deciding<decision::MoveModels>(s.gs, Side::B));
    ASSERT_TRUE(s.gs.flow.move.has_value());
    EXPECT_EQ(s.gs.flow.move->type, MoveType::Normal);
    EXPECT_EQ(s.gs.flow.move->rule_move_in, std::optional<int>(4));
    const ModelId first = s.gs.find_unit(s.b)->models.front().id;
    EXPECT_NEAR(max_move_distance_mm(s.gs, first).value(), in(4.0f), 0.01f);
    // App 03.01.04: "up to" 4" is the maximum distance.
    const Model& m = s.gs.find_unit(s.b)->models.front();
    EXPECT_FALSE(
        validate_action(s.gs, Side::B, action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y + in(4.5f), 0}}})
            .ok());
    propose_all(s.gs, s.b, 0.0f, 3.5f);
    const auto committed = paced(s.gs, action::CommitUnitMove{});
    EXPECT_EQ(the_one<event::UnitMoveCommitted>(committed).unit, s.b);
    EXPECT_NEAR(front_y_in(s.gs, s.b), start_y + 3.5f, 0.01f);
    EXPECT_TRUE(s.gs.find_unit(s.b)->phase_flags.made_normal_move);
    // The Termagants' player's move is over: Side A's Movement phase goes on.
    EXPECT_TRUE(phase_goes_on(s.gs, Side::A)) << describe(s.gs, *s.gs.pending);
}

TEST(AR_SkulkingHorrors, NotOfferedBeyond8InchesInItsOwnTurnOrWhileEngaged) {
    {  // 9" away
        Facing s = facing(with_stock_rules(small_battle({legionaries()}, {termagants()})), Side::A, "Aspiring Champion",
                         "Termagants", 12.0f);
        to_move_units(s.gs, Side::A);
        normal_move(s.gs, s.a, 3.0f);
        EXPECT_FALSE(window_at(s.gs, WindowTiming::AfterMoveEnded, Side::B));
        EXPECT_TRUE(phase_goes_on(s.gs, Side::A));
    }
    {  // "In your opponent's Movement phase": not after a friendly unit's move in its own
        Facing s = facing(with_stock_rules(small_battle({legionaries()}, {termagants(), genestealers()})), Side::B,
                         "Aspiring Champion", "Termagants", 12.0f);
        Unit& st = unit_with(s.gs, Side::B, "Genestealer");
        row_at(st, 40, 30, +1);
        to_move_units(s.gs, Side::B);
        normal_move(s.gs, st.id, -5.0f);
        EXPECT_FALSE(offers_rule(s.gs, Side::B, "Skulking Horrors"));
    }
    {  // "if this unit is not within Engagement Range of one or more enemy units"
        Facing s = facing(with_stock_rules(small_battle({legionaries(), chaos_lord()}, {termagants()})), Side::A,
                         "Aspiring Champion", "Termagants", 1.0f);
        Unit& lord = unit_with(s.gs, Side::A, "Chaos Lord");
        row_at(lord, 30, 22, -1);
        const UnitId lid = lord.id;
        to_move_units(s.gs, Side::A);
        normal_move(s.gs, lid, 3.0f);  // ends about 6" from the Termagants, which are engaged with the Legionaries
        EXPECT_FALSE(window_at(s.gs, WindowTiming::AfterMoveEnded, Side::B));
    }
}

TEST(AR_SkulkingHorrors, TheMoveCannotEndEngagedAndIsKeptUntilItEndsLegally) {
    Facing s = facing(with_stock_rules(small_battle({legionaries()}, {termagants()})), Side::A, "Aspiring Champion",
                     "Termagants", 12.0f);
    to_move_units(s.gs, Side::A);
    normal_move(s.gs, s.a, 6.0f);  // 6" from the Termagants
    paced(s.gs, use_rule(s.gs, "Skulking Horrors", s.b));
    roll(s.gs, {6});
    // Every Termagant 5.5" south: within 1" of the Legionaries, engaged: 09.05's Normal move ends unengaged.
    propose_all(s.gs, s.b, 0.0f, -5.5f);
    const auto reverted = paced(s.gs, action::CommitUnitMove{});
    const auto back = the_one<event::UnitMoveReverted>(reverted);
    ASSERT_FALSE(back.reasons.empty());
    EXPECT_NE(back.reasons.front().find("09.05"), std::string::npos) << back.reasons.front();
    // The rule's move is still to be made, with the same distance (as D-018's charge move).
    ASSERT_TRUE(deciding<decision::MoveModels>(s.gs, Side::B));
    EXPECT_EQ(s.gs.flow.move->rule_move_in, std::optional<int>(6));
    propose_all(s.gs, s.b, 0.0f, 2.0f);
    paced(s.gs, action::CommitUnitMove{});
    EXPECT_TRUE(phase_goes_on(s.gs, Side::A));
}

TEST(R09_05_01_OneNormalMoveInAPhase, ASecondTriggerInTheSamePhaseOffersNoMove) {
    Facing s = facing(with_stock_rules(small_battle({legionaries(), chaos_lord()}, {termagants()})), Side::A,
                     "Aspiring Champion", "Termagants", 12.0f);
    Unit& lord = unit_with(s.gs, Side::A, "Chaos Lord");
    row_at(lord, 14, 20, -1);
    const UnitId lid = lord.id;
    to_move_units(s.gs, Side::A);
    normal_move(s.gs, s.a, 5.0f);
    paced(s.gs, use_rule(s.gs, "Skulking Horrors", s.b));
    roll(s.gs, {2});
    propose_all(s.gs, s.b, 0.0f, 1.0f);
    paced(s.gs, action::CommitUnitMove{});
    ASSERT_TRUE(deciding<decision::MoveUnits>(s.gs, Side::A));
    // The Chaos Lord ends its move within 8" of the Termagants too: they made their Normal move this phase.
    EXPECT_NE(rule_move_problem(s.gs, *s.gs.find_unit(s.b)).value_or("").find("09.05.01"), std::string::npos);
    normal_move(s.gs, lid, 6.0f);
    EXPECT_FALSE(window_at(s.gs, WindowTiming::AfterMoveEnded, Side::B));
    EXPECT_TRUE(phase_goes_on(s.gs, Side::A));
}

TEST(R09_05_01_OneNormalMoveInAPhase, TheCountEndsWithThePhase) {
    Facing s = facing(with_stock_rules(small_battle({legionaries()}, {termagants()})), Side::A, "Aspiring Champion",
                     "Termagants", 12.0f);
    to_move_units(s.gs, Side::A);
    normal_move(s.gs, s.a, 1.0f);
    EXPECT_TRUE(s.gs.find_unit(s.a)->phase_flags.made_normal_move);
    drive(s.gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Shooting; });
    EXPECT_FALSE(s.gs.find_unit(s.a)->phase_flags.made_normal_move);
}

// ==== Millennia of Experience (Veterans of the Long War): a Normal move of up to 6" ====

TEST(AR_MillenniaOfExperience, JustAfterAnEnemyUnitEndsANormalMoveAUnitWithin8InchesMovesUpTo6) {
    Facing s = facing(with_stock_rules(small_battle({legionaries()}, {genestealers()})), Side::B, "Aspiring Champion",
                     "Genestealer", 14.0f);
    to_move_units(s.gs, Side::B);
    s.gs.command_points = {2, 2};
    const Stratagem millennia = stratagem_named(s.gs, Side::A, "MILLENNIA OF EXPERIENCE");
    normal_move(s.gs, s.b, -7.0f);  // the Genestealers end 7" from the Legionaries
    ASSERT_TRUE(window_at(s.gs, WindowTiming::AfterMoveEnded, Side::A)) << describe(s.gs, *s.gs.pending);
    const std::vector<action::UseStratagem> uses = uses_of(s.gs, Side::A, millennia);
    ASSERT_EQ(uses.size(), 1u);
    EXPECT_EQ(uses.front().unit, s.a);
    const auto used = paced(s.gs, uses.front());
    EXPECT_EQ(the_one<event::StratagemUsed>(used).cost, 1);
    EXPECT_EQ(s.gs.command_points[0], 1);
    ASSERT_TRUE(deciding<decision::MoveModels>(s.gs, Side::A));
    EXPECT_EQ(s.gs.flow.move->rule_move_in, std::optional<int>(6));
    propose_all(s.gs, s.a, 0.0f, -6.0f);  // away
    paced(s.gs, action::CommitUnitMove{});
    EXPECT_TRUE(phase_goes_on(s.gs, Side::B)) << describe(s.gs, *s.gs.pending);
}

TEST(AR_MillenniaOfExperience, ItsTargetIsWithin8InchesOfThatUnitAndUnengaged) {
    Facing s = facing(with_stock_rules(small_battle({legionaries(), chaos_lord()}, {genestealers()})), Side::B,
                     "Aspiring Champion", "Genestealer", 14.0f);
    Unit& lord = unit_with(s.gs, Side::A, "Chaos Lord");
    row_at(lord, 50, 10, -1);  // far away
    const UnitId lid = lord.id;
    to_move_units(s.gs, Side::B);
    s.gs.command_points = {2, 2};
    const Stratagem millennia = stratagem_named(s.gs, Side::A, "MILLENNIA OF EXPERIENCE");
    normal_move(s.gs, s.b, -7.0f);
    ASSERT_TRUE(window_at(s.gs, WindowTiming::AfterMoveEnded, Side::A));
    EXPECT_NE(refusal(s.gs, Side::A, action::UseStratagem{millennia, lid, std::nullopt}).find("8\""), std::string::npos);
    // Not after an Advance roll's ... a unit that remains stationary ends no move; with no CP none is offered.
    s.gs.command_points = {0, 2};
    EXPECT_TRUE(uses_of(s.gs, Side::A, millennia).empty());
}

// ==== App 07.02.01: a rule's move triggers no other phase-locked rule ====

TEST(R07_02_01_OutOfPhaseRules, ARuleMoveFiresNoEndsMoveRule) {
    // The Termagants' Skulking Horrors move in Side A's Movement phase ends near the Legionaries: Millennia of
    // Experience ("your opponent's Movement phase") is not offered for it, nor is anything else.
    Facing s = facing(with_stock_rules(small_battle({legionaries()}, {termagants()})), Side::A, "Aspiring Champion",
                     "Termagants", 12.0f);
    to_move_units(s.gs, Side::A);
    s.gs.command_points = {3, 3};
    normal_move(s.gs, s.a, 5.0f);
    paced(s.gs, use_rule(s.gs, "Skulking Horrors", s.b));
    roll(s.gs, {3});
    propose_all(s.gs, s.b, 0.0f, -2.0f);  // toward
    paced(s.gs, action::CommitUnitMove{});
    EXPECT_FALSE(s.gs.flow.ended_move.has_value());
    EXPECT_FALSE(window_at(s.gs, WindowTiming::AfterMoveEnded, Side::A));
    EXPECT_TRUE(phase_goes_on(s.gs, Side::A));
}

// ==== Overrun (Invasion Fleet): +3" to a consolidation, or a Normal move of up to 6" instead ====

namespace {

// Side B's Consolidate decision: the Genestealers engaged with ten Legionaries from the start (both fight), the Hive
// Tyrant (SYNAPSE) behind them, a Chaos Lord far away, CP 2 each.
GameState overrun_step() {
    GameState gs =
        build(with_stock_rules(small_battle({ten_legionaries(), chaos_lord()}, {genestealers(), hive_tyrant()})));
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& st = unit_with(gs, Side::B, "Genestealer");
    row_at(unit_with(gs, Side::A, "Chaos Lord"), 50, 8, -1);  // far away: Side A is not wiped out with the Legionaries
    row_at(legion, 20, 30, +1);
    row_below(st, legion.models.front(), 1.0f);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 20, 22, -1);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Consolidate>(g, Side::B); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Fight) g.command_points = {2, 2};
          });
    return gs;
}

}  // namespace

TEST(AR_Overrun, JustBeforeAUnitConsolidatesItMovesAnExtra3InchesEndingEngaged) {
    GameState gs = overrun_step();
    const UnitId stealers = unit_with(gs, Side::B, "Genestealer").id;
    const UnitId tyrant = unit_with(gs, Side::B, "Hive Tyrant").id;
    const Stratagem overrun = stratagem_named(gs, Side::B, "OVERRUN");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::B, overrun);
    ASSERT_EQ(uses.size(), 1u);  // the Genestealers fought; the Hive Tyrant was not eligible to fight
    EXPECT_EQ(uses.front().unit, stealers);
    EXPECT_NE(refusal(gs, Side::B, action::UseStratagem{overrun, tyrant, std::nullopt}).find("12.08"), std::string::npos);
    EXPECT_FALSE(record_consolidation(gs, *gs.find_unit(stealers)).has_value());
    paced(gs, uses.front());
    EXPECT_EQ(gs.command_points[1], 1);
    const std::optional<RecordConsolidation> c = record_consolidation(gs, *gs.find_unit(stealers));
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->add, 3);
    // The consolidation's maximum distance is 6".
    ASSERT_TRUE(deciding<decision::Consolidate>(gs, Side::B));
    const GameAction start = [&] {
        for (const GameAction& a : legal_actions(gs, Side::B)) {
            const auto* x = std::get_if<action::StartConsolidation>(&a);
            if (x != nullptr && x->unit == stealers && !x->normal_move) return a;
        }
        return GameAction{action::EndConsolidations{}};
    }();
    ASSERT_TRUE(std::holds_alternative<action::StartConsolidation>(start));
    paced(gs, start);
    ASSERT_TRUE(deciding<decision::MoveModels>(gs, Side::B));
    const ModelId first = gs.find_unit(stealers)->models.front().id;
    EXPECT_NEAR(max_move_distance_mm(gs, first).value(), in(6.0f), 0.01f);
    const Model& m = gs.find_unit(stealers)->models.back();
    EXPECT_NE(refusal(gs, Side::B, action::ProposeModelMove{m.id, {Position{m.position.x, m.position.y - in(6.5f), 0}}})
                  .find("maximum distance"),
              std::string::npos);
}

TEST(R12_08_ConsolidationMove, OverrunsExtraDistanceNeedsTheUnitToEndEngaged) {
    GameState gs = overrun_step();
    const UnitId stealers = unit_with(gs, Side::B, "Genestealer").id;
    const Stratagem overrun = stratagem_named(gs, Side::B, "OVERRUN");
    paced(gs, uses_of(gs, Side::B, overrun).front());
    // The Legionaries taken off the battlefield (destroyed in the fight), an objective 3" behind the Genestealers:
    // an Objective Consolidation of more than 3" that ends unengaged is refused (12.08, D-152).
    first_unit(gs, Side::A).models.clear();  // destroyed: no model left
    const Unit& st = *gs.find_unit(stealers);
    float low = 1e9f;
    float xs = 0.0f;
    for (const Model& x : st.models) {
        low = std::min(low, x.position.y);
        xs += x.position.x;
    }
    xs /= static_cast<float>(st.models.size());
    Mission mission;
    mission.objectives.push_back(
        ObjectiveArea{"Behind", Position{xs, low - in(3.0f) - 20.0f, 0.0f}, in(1.57f), {1, 1}, std::nullopt, std::nullopt});
    gs.mission = mission;
    gs.result_rule = ResultRule::Mission;
    for (Unit& u : gs.units) {
        if (u.points == 0) u.points = 50;
    }
    gs.pending = compute_decision(gs);
    ASSERT_TRUE(deciding<decision::Consolidate>(gs, Side::B)) << describe(gs, *gs.pending);
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    const auto it = std::find_if(legal.begin(), legal.end(), [&](const GameAction& a) {
        const auto* x = std::get_if<action::StartConsolidation>(&a);
        return x != nullptr && x->unit == stealers && x->objective.has_value();
    });
    ASSERT_NE(it, legal.end()) << describe(gs, *gs.pending) << "\n" << Json(legal).dump();
    paced(gs, *it);
    propose_all(gs, stealers, 0.0f, -4.0f);
    const auto reverted = paced(gs, action::CommitUnitMove{});
    const auto back = events_of<event::UnitMoveReverted>(reverted);
    ASSERT_EQ(back.size(), 1u);
    const bool cited = std::any_of(back.front().reasons.begin(), back.front().reasons.end(),
                                   [](const std::string& r) { return r.find("12.08 (D-152)") != std::string::npos; });
    EXPECT_TRUE(cited);
}

TEST(AR_Overrun, WithinSynapseRangeAndUnengagedTheUnitCanMakeANormalMoveOf6Instead) {
    GameState gs = overrun_step();
    const UnitId stealers = unit_with(gs, Side::B, "Genestealer").id;
    const Stratagem overrun = stratagem_named(gs, Side::B, "OVERRUN");
    paced(gs, uses_of(gs, Side::B, overrun).front());
    // Engaged: no Normal move instead.
    action::StartConsolidation instead{stealers, {}, std::nullopt};
    instead.normal_move = true;
    EXPECT_NE(refusal(gs, Side::B, instead).find("09.05"), std::string::npos) << refusal(gs, Side::B, instead);
    // The Legionaries 2.5" away (fallen back, say): the Genestealers (within 6" of the Hive Tyrant) are unengaged, and
    // still Consolidate (an Engaging Consolidation: an enemy unit within 3").
    Unit& legion = first_unit(gs, Side::A);
    float gap = 1e9f;
    for (const Model& x : legion.models) {
        for (const Model& y : gs.find_unit(stealers)->models) {
            gap = std::min(gap, std::hypot(x.position.x - y.position.x, x.position.y - y.position.y) -
                                    (x.base.diameter_mm + y.base.diameter_mm) / 2.0f);
        }
    }
    for (Model& x : legion.models) x.position.y += in(2.5f) - gap;
    gs.pending = compute_decision(gs);
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_NE(std::find(legal.begin(), legal.end(), GameAction{instead}), legal.end())
        << describe(gs, *gs.pending) << "\n" << Json(legal).dump();
    paced(gs, instead);
    ASSERT_TRUE(deciding<decision::MoveModels>(gs, Side::B));
    EXPECT_EQ(gs.flow.move->type, MoveType::Normal);
    EXPECT_EQ(gs.flow.move->rule_move_in, std::optional<int>(6));
    EXPECT_NEAR(max_move_distance_mm(gs, gs.find_unit(stealers)->models.front().id).value(), in(6.0f), 0.01f);
    propose_all(gs, stealers, 5.5f, 0.0f);
    const auto committed = paced(gs, action::CommitUnitMove{});
    EXPECT_EQ(the_one<event::UnitMoveCommitted>(committed).move_type, MoveType::Normal);
    // It counts as the unit's consolidation (12.07); app 09.05.01's count holds until the end of the phase.
    EXPECT_TRUE(gs.find_unit(stealers)->phase_flags.consolidated);
    if (phase_of(gs.flow.stage) == Phase::Fight) EXPECT_TRUE(gs.find_unit(stealers)->phase_flags.made_normal_move);
}

// ==== Bringers of Despair (Veterans of the Long War): Fights First (12.04) ====

TEST(AR_BringersOfDespair, AUnitEngagedWithTheFocusOfHatredHasFightsFirstUntilTheEndOfThePhase) {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {genestealers(), termagants()})));
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& st = unit_with(gs, Side::B, "Genestealer");
    row_at(legion, 20, 30, +1);
    row_below(st, legion.models.front(), 1.0f);
    row_at(unit_with(gs, Side::B, "Termagants"), 40, 40, -1);
    const UnitId lid = legion.id;
    const UnitId stealers = st.id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return g.flow.stage == Stage::StartOfFightPhase && window_pending(g); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Charge) g.command_points = {2, 2};
          });
    // The focus on the Termagants: the Legionaries are not engaged with it.
    set_focus(gs, gants);
    gs.pending = compute_decision(gs);
    const Stratagem bringers = stratagem_named(gs, Side::A, "BRINGERS OF DESPAIR");
    EXPECT_NE(refusal(gs, Side::A, action::UseStratagem{bringers, lid, std::nullopt}).find("focus"), std::string::npos)
        << refusal(gs, Side::A, action::UseStratagem{bringers, lid, std::nullopt});
    // The focus on the Genestealers.
    set_focus(gs, stealers);
    gs.pending = compute_decision(gs);
    ASSERT_TRUE(window_at(gs, WindowTiming::StartOfPhase, Side::A)) << describe(gs, *gs.pending);
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, bringers);
    ASSERT_EQ(uses.size(), 1u);
    EXPECT_FALSE(has_fights_first(*gs.find_unit(lid)));
    paced(gs, uses.front());
    EXPECT_TRUE(has_fights_first(*gs.find_unit(lid)));
    // 12.04: the Fights First step: the Legionaries are selected to fight first (Side B's units have no Fights First).
    drive(gs, [](const GameState& g) { return g.pending && std::holds_alternative<decision::SelectUnitToFight>(g.pending->kind); });
    EXPECT_EQ(gs.pending->side, Side::A);
    // Until the end of the phase.
    drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Fight; });
    EXPECT_FALSE(has_fights_first(*gs.find_unit(lid)));
}

TEST(R12_04_FightsFirst, AGrantedFightsFirstHoldsOnlyWhileEveryModelHasIt) {
    // 24.13: "while every model in a unit has this ability"; a grant is written into each model (Model::granted).
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {termagants()})));
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_FALSE(has_fights_first(legion));
    GrantedRule g;
    g.record = record_index(gs, "BRINGERS OF DESPAIR");
    g.ability = make_ability_text("Fights First", "");
    for (std::size_t i = 0; i + 1 < legion.models.size(); ++i) legion.models[i].granted.push_back(g);
    EXPECT_FALSE(has_fights_first(legion));
    legion.models.back().granted.push_back(g);
    EXPECT_TRUE(has_fights_first(legion));
}

// ==== Eager for Vengeance (Veterans of the Long War): eligible to shoot and charge after falling back ====

namespace {

// Side A's Movement phase: the Chaos Lord bearing Eager for Vengeance (or not) engaged with the Termagants, its Fall
// Back move made (an Ordered Retreat, 6" south).
GameState fell_back(bool eager) {
    const ArmyList csm =
        eager ? taking(csm_strike_force(), 1, "Eager for Vengeance", "Chaos Lord") : csm_strike_force();
    GameState gs = build(with_stock_rules(
        small_battle({eager ? with_enhancement(chaos_lord(), "Eager for Vengeance") : chaos_lord()}, {termagants()}), csm));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& lord = unit_with(gs, Side::A, "Chaos Lord");
    row_at(gants, 20, 30, +1);
    row_below(lord, gants.models.front(), 1.0f);
    const UnitId lid = lord.id;
    to_move_units(gs, Side::A);
    paced(gs, action::StartMove{lid, MoveType::FallBack, FallBackMode::OrderedRetreat});
    propose_all(gs, lid, 0.0f, -6.0f);
    paced(gs, action::CommitUnitMove{});
    return gs;
}

}  // namespace

TEST(R10_02_SelectUnitToShoot, AUnitThatFellBackIsEligibleToShootOnlyWithARuleSayingSo) {
    GameState without = fell_back(false);
    const Unit& plain = unit_with(without, Side::A, "Chaos Lord");
    ASSERT_TRUE(plain.turn_flags.fell_back);
    EXPECT_NE(unit_shoot_problem(without, plain).value_or("").find("made a fall-back move this turn"), std::string::npos)
        << unit_shoot_problem(without, plain).value_or("");
    GameState with = fell_back(true);
    const Unit& bearer = unit_with(with, Side::A, "Chaos Lord");
    EXPECT_TRUE(record_eligible_after(with, bearer, false, MoveType::FallBack));
    EXPECT_FALSE(record_eligible_after(with, bearer, false, MoveType::Advance));
    EXPECT_EQ(unit_shoot_problem(with, bearer), std::nullopt);
}

TEST(R11_02_DeclareCharge, AUnitThatFellBackCanDeclareAChargeOnlyWithARuleSayingSo) {
    GameState without = fell_back(false);
    EXPECT_NE(declare_charge_problem(without, unit_with(without, Side::A, "Chaos Lord")).value_or("").find("11.02"),
              std::string::npos);
    GameState with = fell_back(true);
    EXPECT_EQ(declare_charge_problem(with, unit_with(with, Side::A, "Chaos Lord")), std::nullopt);
}

TEST(AR_EagerForVengeance, PlusOneToHitTheFocusAfterFallingBackAndToTheChargeRollAtIt) {
    GameState gs = fell_back(true);
    const Unit& lord = unit_with(gs, Side::A, "Chaos Lord");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const AttackContext shooting{AttackType::Shooting};
    // No focus (Focus of Hatred's selection in the Command phase is taken away), then the Termagants as the focus.
    gs.rule_effects.erase(std::remove_if(gs.rule_effects.begin(), gs.rule_effects.end(),
                                         [](const ActiveRuleEffect& x) { return x.name == "focus"; }),
                          gs.rule_effects.end());
    const int before = attack_profile(gs, lord.models.front(), "Plasma pistol", gants, shooting).hit_modifier;
    set_focus(gs, gants.id);
    EXPECT_EQ(attack_profile(gs, lord.models.front(), "Plasma pistol", gants, shooting).hit_modifier, before + 1);
    // The charge: +1 when the focus is one of its targets.
    EXPECT_EQ(record_charge_bonus(gs, lord, {gants.id}), 1);
    EXPECT_EQ(record_charge_bonus(gs, lord, {}), 0);
    // Without falling back, the hit roll is not modified (the charge bonus holds either way).
    GameState other = gs;
    other.find_unit(lord.id)->turn_flags.fell_back = false;
    EXPECT_EQ(attack_profile(other, lord.models.front(), "Plasma pistol", gants, shooting).hit_modifier, before);
    EXPECT_EQ(record_charge_bonus(other, *other.find_unit(lord.id), {gants.id}), 1);
}

// ==== Alien Cunning (Invasion Fleet): redeploying after deployment (app 03.02.03) ====

namespace {

GameState cunning_battle() {
    const ArmyList tyr = taking(tyranids_strike_force(), 4, "Alien Cunning", "Hive Tyrant");
    return build(with_stock_rules(
        small_battle({legionaries()}, {with_enhancement(hive_tyrant(), "Alien Cunning"), termagants(), genestealers()}),
        csm_strike_force(), tyr));
}

}  // namespace

TEST(AR_AlienCunning, AfterBothArmiesAreDeployedUpTo3TyranidsUnitsAreRedeployed) {
    GameState gs = cunning_battle();
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Redeploy>(g, Side::B); });
    EXPECT_EQ(gs.flow.stage, Stage::Redeploy);
    const auto& d = std::get<decision::Redeploy>(gs.pending->kind);
    EXPECT_EQ(record_name(gs, d.record), "Alien Cunning");
    EXPECT_EQ(d.candidates.size(), 3u);
    EXPECT_EQ(d.left, 3);
    EXPECT_TRUE(d.reserves);
    // "up to": stopping is listed first.
    EXPECT_EQ(legal_actions(gs, Side::B).front(), GameAction(action::Redeploy{std::nullopt, false}));
    const UnitId lid = unit_with(gs, Side::A, "Aspiring Champion").id;
    EXPECT_NE(refusal(gs, Side::B, action::Redeploy{lid, false}).find("03.02.03"), std::string::npos);
    // The Termagants removed from the battlefield, then deployed again with every normal rule.
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const auto removed = paced(gs, action::Redeploy{gants, false});
    EXPECT_EQ(the_one<event::UnitRedeployed>(removed).unit, gants);
    EXPECT_EQ(gs.find_unit(gants), nullptr);
    ASSERT_TRUE(deciding<decision::DeployUnits>(gs, Side::B));
    // A set-up outside the deployment zone is refused (03.02).
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    const auto tmpl = std::find_if(legal.begin(), legal.end(),
                                   [](const GameAction& a) { return std::holds_alternative<action::DeployUnit>(a); });
    ASSERT_NE(tmpl, legal.end());
    action::DeployUnit bad = std::get<action::DeployUnit>(*tmpl);
    ASSERT_EQ(bad.unit, gants);
    const Unit& waiting = *std::find_if(gs.undeployed.begin(), gs.undeployed.end(), [&](const Unit& u) { return u.id == gants; });
    bad.models.clear();
    for (std::size_t i = 0; i < waiting.models.size(); ++i) {
        bad.models.push_back(ModelPlacement{waiting.models[i].id, at(5.0f + 1.5f * static_cast<float>(i % 5),
                                                                          20.0f + 1.5f * static_cast<float>(i / 5))});
    }
    EXPECT_FALSE(validate_action(gs, Side::B, bad).ok());
    action::DeployUnit good = bad;
    for (std::size_t i = 0; i < good.models.size(); ++i) {
        good.models[i].position = at(5.0f + 1.5f * static_cast<float>(i % 5), 40.0f + 1.5f * static_cast<float>(i / 5));
    }
    expect_valid(gs, Side::B, good);
    paced(gs, good);
    ASSERT_NE(gs.find_unit(gants), nullptr);
    // Then the Genestealers into strategic reserves ("regardless of how many units are already in Strategic Reserves").
    ASSERT_TRUE(deciding<decision::Redeploy>(gs, Side::B));
    EXPECT_EQ(std::get<decision::Redeploy>(gs.pending->kind).left, 2);
    const UnitId stealers = unit_with(gs, Side::B, "Genestealer").id;
    const auto to_reserves = paced(gs, action::Redeploy{stealers, true});
    EXPECT_TRUE(the_one<event::UnitRedeployed>(to_reserves).reserves);
    EXPECT_NE(find_in_reserves(gs, stealers), nullptr);
    // Stop: the battle goes on (battle round 1).
    ASSERT_TRUE(deciding<decision::Redeploy>(gs, Side::B));
    paced(gs, action::Redeploy{std::nullopt, false});
    EXPECT_NE(gs.flow.stage, Stage::Redeploy);
    drive(gs, [](const GameState& g) { return g.flow.battle_round >= 1; });
}

TEST(R03_02_03_Redeployments, WithoutARuleThatRedeploysThereIsNoRedeployStep) {
    GameState gs = build(with_stock_rules(small_battle({legionaries()}, {hive_tyrant(), termagants()})));
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return g.flow.battle_round >= 1 && g.flow.stage != Stage::Redeploy; });
    EXPECT_FALSE(std::holds_alternative<decision::Redeploy>(gs.pending->kind));
}
