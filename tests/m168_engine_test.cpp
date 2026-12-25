// M168 (D-174): the engine forms of the long tail, played: a Feel No Pain a record grants (read through the state),
// [BLAST]'s fewer than five, a selection taken up to N times, a keyword granted while within another unit's aura
// (Neurocytes), retaliation (Brutal Attrition: each melee attack allocated a die, rolled once the attacking unit has
// resolved its attacks), a Deadly Demise made automatic by a stratagem (Corrosive Viscera), a rule that destroys one of
// its own models (Malign Sacrifice) and a choice settled by dice (Creations of Bile's two D6).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/load_error.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

// Every die rolls `face`.
class Always final : public DiceSource {
public:
    explicit Always(int face) : face_(face) {}
    [[nodiscard]] int roll_d6() override { return face_; }

private:
    int face_;
};

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json dark_apostle(float x = 26.0f) {
    return unit_json("chaos_chaos_space_marines/dark_apostle.json",
                     {{"Dark Apostle", 1, {"Accursed crozius", "Bolt pistol"}}, {"Dark Disciple", 2, {"Close combat weapon"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json neurogaunts(float x = 20.0f) {
    return unit_json("tyranids/neurogaunts.json",
                     {{"Neurogaunt Nodebeast", 1, {"Chitinous claws and teeth"}}, {"Neurogaunt", 10, {"Chitinous claws and teeth"}}},
                     x);
}
Json neurotyrant(float x = 30.0f) {
    return unit_json("tyranids/neurotyrant.json", {{"Neurotyrant", 1, {"Neurotyrant claws and lashes", "Psychic scream"}}}, x);
}
Json haruspex(float x = 30.0f) {
    return unit_json("tyranids/haruspex.json", {{"Haruspex", 1, {"Grasping tongue", "Shovelling claws", "Ravenous maw"}}}, x);
}
Json carnifex(float x = 30.0f, int count = 1) {
    return unit_json("tyranids/carnifexes.json",
                     {{"Carnifex", count, {"Chitinous claws and teeth", "Carnifex scything talons", "Carnifex extra scything talons"}}},
                     x);
}
Json chaos_lord(float x = 26.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Daemon hammer", "Plasma pistol"}}}, x);
}

// The stock list with `units` added (its inventory then lists their datasheets' rules) and `detachments`.
ArmyList with_units(ArmyList list, const std::vector<Json>& units, const std::vector<std::string>& detachments) {
    for (const Json& u : units) {
        ArmyUnit au;
        au.unit_file = u.at("unit_file").get<std::string>();
        for (const Json& m : u.at("models")) {
            au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                               m.at("weapons").get<std::vector<std::string>>()});
        }
        list.units.push_back(au);
    }
    if (!detachments.empty()) list.roster->detachments = detachments;
    return list;
}

// Side A Chaos Space Marines (the stock list's rules with `detachment`), side B the stock Tyranids.
GameState csm_battle(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b,
                     Side first = Side::A) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = first == Side::A ? "A" : "B";
    const std::vector<std::string> d = detachment.empty() ? std::vector<std::string>{} : std::vector<std::string>{detachment};
    return build(with_stock_rules(std::move(scenario), with_units(csm_strike_force(), a, d), csm_strike_force()));
}

// Side A Tyranids (the stock list's rules with `detachment`), side B the stock Chaos Space Marines.
GameState tyranid_battle(const std::string& detachment, const std::vector<Json>& a, const std::vector<Json>& b,
                         Side first = Side::A) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = first == Side::A ? "A" : "B";
    const std::vector<std::string> d = detachment.empty() ? std::vector<std::string>{} : std::vector<std::string>{detachment};
    return build(with_stock_rules(std::move(scenario), with_units(tyranids_strike_force(), a, d), csm_strike_force()));
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

ActiveRuleEffect& in_force(GameState& gs, const std::string& name, std::optional<UnitId> unit, std::uint32_t effect = 0,
                           Side side = Side::A) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = effect;
    x.side = side;
    x.unit = unit;
    gs.rule_effects.push_back(x);
    return gs.rule_effects.back();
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
        if (u != nullptr && u->stratagem == s && !u->discount) out.push_back(*u);
    }
    return out;
}

// The neutral answer, paced: a window declined, a pre-battle ability skipped, a unit remaining stationary, every other
// decision its first listed answer.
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

// The face each roll is made with (by its kind and its roller), or none for the state's own dice.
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

}  // namespace

// ==== Feel No Pain read through the state (24.12) ====

TEST(D174_FeelNoPain, AblativeCarapaceGivesTheHarvesterFeelNoPain5PlusForThePhase) {
    // Side B's Shooting phase (its turn): five Legionaries 10" from a Haruspex (Assimilation Swarm) shoot their boltguns
    // at it; once the targets are selected side A uses ABLATIVE CARAPACE on it.
    GameState gs = tyranid_battle("Assimilation Swarm", {haruspex(), termagants(50.0f)}, {legionaries()}, Side::B);
    Unit& h = unit_with(gs, Side::A, "Haruspex");
    row_at(h, 20, 20);
    row_at(unit_with(gs, Side::A, "Termagants"), 50, 4);
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(l, 18, 20 + 10.0f + 3.5f, +1);
    const UnitId harvester = h.id;
    EXPECT_EQ(unit_feel_no_pain(gs, h), std::nullopt);  // the Haruspex has none of its own
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    gs.command_points = {3, 3};
    const Unit& shooter = unit_with(gs, Side::B, "Aspiring Champion");
    action::Shoot a{shooter.id, ShootingType::Normal, {}};
    for (const Model& m : shooter.models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Boltgun") a.shots.push_back(ShotDeclaration{m.id, i, 0, harvester});
        }
    }
    (void)step(gs, a);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::AfterTargetsSelected, Side::A); });
    const Stratagem carapace = stratagem_named(gs, Side::A, "ABLATIVE CARAPACE");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, carapace);
    ASSERT_EQ(uses.size(), 1u);
    (void)step(gs, uses.front());
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(harvester)), std::optional<int>(5));
    // Its 4+ holds only while it is within range of an objective marker it controls (none here): a conditional grant.
    const Model& hm = gs.find_unit(harvester)->models.front();
    EXPECT_EQ(std::count_if(hm.granted.begin(), hm.granted.end(), [](const GrantedRule& g) { return g.effect.has_value(); }),
              1);
    // Every hit and wound a 6, every save a 1, every Feel No Pain roll a 5: no wound is lost.
    const int before = wounds_left(*gs.find_unit(harvester));
    drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Shooting; },
          [](RollKind k, Side) -> std::optional<int> {
              if (k == RollKind::Hit || k == RollKind::Wound) return 6;
              if (k == RollKind::Save) return 1;
              if (k == RollKind::FeelNoPain) return 5;
              return std::nullopt;
          });
    EXPECT_EQ(wounds_left(*gs.find_unit(harvester)), before);
    // The phase over, the grant ended with its entry.
    EXPECT_EQ(unit_feel_no_pain(gs, *gs.find_unit(harvester)), std::nullopt);
}

TEST(D174_FeelNoPain, NullNodulesHoldsFromTheAttackItIsUsedOnNotForThoseBefore) {
    // Codex on PR 125: a Carnifex with Null Nodules (Crusher Stampede) is shot by a balefire tome ([PSYCHIC], A2, D1):
    // its player declines the first attack's allocation and uses it on the second. Every hit and wound a 6, every save
    // a 1, every Feel No Pain roll a 5: the first attack's wound is lost, the second's is not (the batch's damage is
    // replayed from its start, and the grant holds only from the attack it was used on).
    Json carnifex_json = carnifex(30.0f);
    carnifex_json["enhancement"] = Json{{"name", "Null Nodules"}, {"model", "Carnifex"}};
    ArmyList list = with_units(tyranids_strike_force(), {carnifex_json}, {"Crusher Stampede"});
    bool taken = false;
    for (ArmyUnit& u : list.units) {
        if (u.unit_file == "data/units/tyranids/carnifexes.json") {
            u.enhancement = ArmyEnhancement{"Null Nodules", "Crusher Stampede", std::string("Carnifex")};
            taken = true;
        }
    }
    ASSERT_TRUE(taken);
    const Json tome = unit_json("chaos_chaos_space_marines/legionaries.json",
                                {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                                 {"Legionary w/ boltgun", 3, {"Boltgun", "Bolt pistol", "Close combat weapon"}},
                                 {"Legionary w/ balefire tome", 1, {"Balefire tome", "Bolt pistol", "Close combat weapon"}}},
                                30.0f);
    Json scenario = small_battle({carnifex_json, termagants(50.0f)}, {tome});
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "B";
    GameState gs = build(with_stock_rules(std::move(scenario), list, csm_strike_force()));
    Unit& c = unit_with(gs, Side::A, "Carnifex");
    row_at(c, 20, 20);
    row_at(unit_with(gs, Side::A, "Termagants"), 50, 4);
    const UnitId carnifex_id = c.id;
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(l, 18, 20 + 10.0f + 3.5f, +1);
    const UnitId shooter = l.id;
    const std::uint32_t nodules = record_index(gs, "Null Nodules");
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    action::Shoot a{shooter, ShootingType::Normal, {}};
    for (const Model& m : gs.find_unit(shooter)->models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Balefire tome") a.shots.push_back(ShotDeclaration{m.id, i, 0, carnifex_id});
        }
    }
    ASSERT_EQ(a.shots.size(), 1u);
    (void)step(gs, a);
    const Faces faces = [](RollKind k, Side) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return 6;
        if (k == RollKind::Save) return 1;
        if (k == RollKind::FeelNoPain) return 5;
        return std::nullopt;
    };
    const int before = wounds_left(*gs.find_unit(carnifex_id));
    const auto allocated = [](const GameState& g) { return window_at(g, WindowTiming::AttackAllocated, Side::A); };
    drive(gs, allocated, faces);
    (void)step(gs, action::DeclineStratagems{}, faces);  // the first attack
    drive(gs, allocated, faces);
    action::UseRule use;
    for (const GameAction& x : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseRule>(&x);
        if (u != nullptr && u->record == nodules) use = *u;
    }
    ASSERT_EQ(use.record, nodules);
    (void)step(gs, use, faces);  // the second attack
    drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Shooting; }, faces);
    EXPECT_EQ(wounds_left(*gs.find_unit(carnifex_id)), before - 1);
}

// ==== [BLAST]'s fewer than five (24.04) and a selection taken up to N times ====

TEST(D174_Blast, PreservationImperativeCountsTheUnitAsFewerThanFiveModels) {
    GameState gs = tyranid_battle("Unending Swarm", {termagants()}, {legionaries()});
    const Unit& t = unit_with(gs, Side::A, "Termagants");
    EXPECT_FALSE(record_blast_fewer(gs, t));
    in_force(gs, "PRESERVATION IMPERATIVE", t.id);
    EXPECT_TRUE(record_blast_fewer(gs, *gs.find_unit(t.id)));
    // Not another unit's.
    EXPECT_FALSE(record_blast_fewer(gs, unit_with(gs, Side::B, "Aspiring Champion")));
}

TEST(D174_Selection, RegeneratingMonstrosityLetsItsUnitBeRegeneratedTwice) {
    Json harvester = haruspex();
    harvester["enhancement"] = Json{{"name", "Regenerating Monstrosity"}, {"model", "Haruspex"}};
    ArmyList list = with_units(tyranids_strike_force(), {harvester}, {"Assimilation Swarm"});
    bool taken = false;
    for (ArmyUnit& u : list.units) {
        if (u.unit_file == "data/units/tyranids/haruspex.json") {
            u.enhancement = ArmyEnhancement{"Regenerating Monstrosity", "Assimilation Swarm", std::string("Haruspex")};
            taken = true;
        }
    }
    ASSERT_TRUE(taken);
    Json scenario = small_battle({harvester, termagants()}, {legionaries()});
    scenario["points_limit"] = 2000;
    GameState gs = build(with_stock_rules(std::move(scenario), list, csm_strike_force()));
    EXPECT_EQ(record_selection_times(gs, unit_with(gs, Side::A, "Haruspex"), "regenerated"), 2);
    EXPECT_EQ(record_selection_times(gs, unit_with(gs, Side::A, "Termagants"), "regenerated"), 1);
    EXPECT_EQ(record_selection_times(gs, unit_with(gs, Side::A, "Haruspex"), "other"), 1);
}

TEST(D174_BrutalExample, TheBodyguardModelIsDestroyedOnceTheOverwatchAttacksAreResolved) {
    // Codex on PR 125 (D-174 section 5): a Traitor Enforcer leading Traitor Guardsmen uses Fire Overwatch for 0CP at the
    // end of side B's Movement phase. Its unit's Dark Pact (selected to shoot) is offered first and declined; its snap
    // shots are made with every model; only then is one Bodyguard model destroyed.
    const Json guard = unit_json("chaos_chaos_space_marines/traitor_guardsmen_squad.json",
                                 {{"Traitor Sergeant", 1, {"Close combat weapon", "Corrupted pistol"}},
                                  {"Guardsman w/ lasgun", 9, {"Lasgun", "Close combat weapon"}}},
                                 20.0f);
    Json enforcer = unit_json("chaos_chaos_space_marines/traitor_enforcer.json",
                              {{"Traitor Enforcer", 1, {"Power fist", "Bolt pistol"}}, {"Traitor Ogryn", 1, {"Ogryn weapons"}}},
                              40.0f);
    enforcer["attached_to"] = 0;
    enforcer.erase("formation");
    GameState gs = csm_battle("Pactbound Zealots", {guard, enforcer}, {termagants(20.0f)}, Side::B);
    Unit& unit = unit_with(gs, Side::A, "Traitor Enforcer");
    ASSERT_EQ(unit.attached.size(), 1u);
    row_at(unit, 14, 16);
    const UnitId id = unit.id;
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 14, 30, +1);
    const UnitId gants = t.id;
    const std::size_t models = unit.models.size();
    start_game_paced(gs);
    gs.command_points = {3, 3};
    const auto free_overwatch = [](const GameState& g) -> std::optional<action::UseStratagem> {
        if (!g.pending || g.pending->side != Side::A || !window_pending(g)) return std::nullopt;
        for (const GameAction& a : legal_actions(g, Side::A)) {
            const auto* u = std::get_if<action::UseStratagem>(&a);
            if (u != nullptr && u->stratagem == Stratagem::FireOverwatch && u->discount) return *u;
        }
        return std::nullopt;
    };
    drive(gs, [&](const GameState& g) { return free_overwatch(g).has_value(); });
    const int cp = gs.command_points[0];
    (void)step(gs, *free_overwatch(gs));
    EXPECT_EQ(gs.command_points[0], cp);
    ASSERT_TRUE(deciding<decision::SnapShoot>(gs, Side::A)) << pending_text(gs);
    EXPECT_EQ(gs.find_unit(id)->models.size(), models);
    action::Shoot a{id, ShootingType::Snap, {}};
    for (const Model& m : gs.find_unit(id)->models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Lasgun") a.shots.push_back(ShotDeclaration{m.id, i, 0, gants});
        }
    }
    ASSERT_EQ(a.shots.size(), 9u);
    (void)step(gs, a);
    const auto hit_roll = [](const GameState& g) {
        const auto* r = g.pending ? std::get_if<decision::RollDice>(&g.pending->kind) : nullptr;
        return r != nullptr && r->roll == RollKind::Hit && g.pending->side == Side::A;
    };
    drive(gs, hit_roll);  // the Dark Pact's window declined first
    EXPECT_EQ(gs.find_unit(id)->models.size(), models);
    EXPECT_EQ(gs.flow.attack.value().selections.size(), 9u);
    drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Movement; });
    EXPECT_EQ(gs.find_unit(id)->models.size(), models - 1);
}

TEST(D174_Selection, AUnitRegeneratedIsNotRegeneratedAgainThatPhase) {
    // Codex on PR 125: "A unit can only be regenerated once per phase" (Feed the Swarm and Reclaim Biomass: the
    // selection "regenerated", D-174 section 3). Two Haruspexes (Assimilation Swarm) in side A's Command phase, Termagants
    // within 6" of both: the first Haruspex's Feed the Swarm regenerates the Termagants; the second's selection leaves
    // them out. The effect's choice is unnamed, so its entry keeps the selection's name.
    GameState gs = tyranid_battle("Assimilation Swarm", {termagants(10.0f), haruspex(30.0f), haruspex(50.0f)}, {legionaries()});
    std::vector<UnitId> harvesters;
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.models.front().type_name == "Haruspex") harvesters.push_back(u.id);
    }
    ASSERT_EQ(harvesters.size(), 2u);
    Unit& t = unit_with(gs, Side::A, "Termagants");
    const UnitId gants = t.id;
    row_at(t, 26, 20, +1);
    row_at(*gs.find_unit(harvesters[0]), 18, 21);
    row_at(*gs.find_unit(harvesters[1]), 37, 21);
    const std::uint32_t feed = record_index(gs, "Feed the Swarm");
    const auto use_by = [feed](const GameState& g, UnitId h) -> std::optional<action::UseRule> {
        if (!g.pending || g.pending->side != Side::A) return std::nullopt;
        for (const GameAction& a : legal_actions(g, Side::A)) {
            const auto* u = std::get_if<action::UseRule>(&a);
            if (u != nullptr && u->record == feed && u->unit == h) return *u;
        }
        return std::nullopt;
    };
    const auto candidates = [](const GameState& g) {
        const auto* d = g.pending ? std::get_if<decision::SelectRuleTargets>(&g.pending->kind) : nullptr;
        return d != nullptr ? d->candidates : std::vector<UnitId>{};
    };
    start_game_paced(gs);
    drive(gs, [&](const GameState& g) { return use_by(g, harvesters[0]).has_value(); });
    (void)step(gs, *use_by(gs, harvesters[0]));
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << pending_text(gs);
    const std::vector<UnitId> first = candidates(gs);
    ASSERT_NE(std::find(first.begin(), first.end(), gants), first.end());
    (void)step(gs, action::SelectRuleTargets{{gants}});
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << pending_text(gs);
    (void)step(gs, action::ChooseRuleOption{0});  // Regain wounds
    const bool kept = std::any_of(gs.rule_effects.begin(), gs.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        return x.record == feed && x.name == "regenerated" && std::find(x.selected.begin(), x.selected.end(), gants) !=
                                                                    x.selected.end();
    });
    EXPECT_TRUE(kept);
    drive(gs, [&](const GameState& g) { return use_by(g, harvesters[1]).has_value(); });
    (void)step(gs, *use_by(gs, harvesters[1]));
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << pending_text(gs);
    const std::vector<UnitId> second = candidates(gs);
    EXPECT_FALSE(second.empty());
    EXPECT_EQ(std::find(second.begin(), second.end(), gants), second.end());
}

// ==== A keyword granted while within another unit's aura (Neurocytes) ====

TEST(D174_Neurocytes, NeurogauntsAreASourceOfSynapseOnlyWithinAnotherUnitsSynapseRange) {
    GameState gs = tyranid_battle("", {neurogaunts(8.0f), neurotyrant(30.0f), termagants(50.0f)}, {legionaries()});
    Unit& gaunts = unit_with(gs, Side::A, "Neurogaunt");
    Unit& tyrant = unit_with(gs, Side::A, "Neurotyrant");
    Unit& t = unit_with(gs, Side::A, "Termagants");
    row_at(gaunts, 30, 20);
    row_at(t, 30, 26);  // within 6" of the Neurogaunts' front rank
    // The Neurotyrant far away: the Neurogaunts are not within its Synapse Range, so they are no source of it.
    row_at(tyrant, 2, 2);
    EXPECT_FALSE(in_rule_aura(gs, Side::A, "Synapse", t));
    // The Neurotyrant within 6" of the Neurogaunts (and more than 6" from the Termagants): they are SYNAPSE now.
    row_at(tyrant, 30, 14);
    ASSERT_GT(unit_distance(tyrant, t).value(), in(6.0f));
    EXPECT_TRUE(in_rule_aura(gs, Side::A, "Synapse", t));
    // Another Neurogaunts unit is no source for them ("excluding NEUROGAUNT units").
    row_at(tyrant, 2, 2);
    EXPECT_FALSE(in_rule_aura(gs, Side::A, "Synapse", gaunts));
}

TEST(D174_Neurocytes, TwoNeurogauntsUnitsAreNoSourceForEachOther) {
    GameState gs = tyranid_battle("", {neurogaunts(8.0f), neurogaunts(24.0f), neurotyrant(40.0f)}, {legionaries()});
    std::vector<UnitId> gaunts;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Neurogaunts") gaunts.push_back(u.id);
    }
    ASSERT_EQ(gaunts.size(), 2u);
    row_at(*gs.find_unit(gaunts[0]), 30, 20);
    row_at(*gs.find_unit(gaunts[1]), 30, 24);  // within 6" of each other
    row_at(unit_with(gs, Side::A, "Neurotyrant"), 2, 2);
    EXPECT_FALSE(in_rule_aura(gs, Side::A, "Synapse", *gs.find_unit(gaunts[0])));
    EXPECT_FALSE(in_rule_aura(gs, Side::A, "Synapse", *gs.find_unit(gaunts[1])));
}

TEST(D174_Neurocytes, AKeywordGrantedWithinAnAuraNamesItsOwnUnitInNotFrom) {
    // A record whose "not_from" doesn't name the unit is refused when the game is built (it would be its own source).
    Json scenario = small_battle({neurogaunts(8.0f)}, {legionaries()});
    scenario["points_limit"] = 2000;
    Json built = with_stock_rules(std::move(scenario), with_units(tyranids_strike_force(), {neurogaunts(8.0f)}, {}),
                                  csm_strike_force());
    bool found = false;
    for (Json& r : built.at("army_rules").at("records")) {
        if (r.contains("effects") && r.at("effects").front().contains("while") &&
            r.at("effects").front().at("while").contains("in_aura")) {
            r["effects"][0]["while"]["in_aura"]["not_from"] = {"TERMAGANTS"};
            found = true;
        }
    }
    ASSERT_TRUE(found);
    EXPECT_THROW((void)build(built), DataError);
}

// ==== Retaliation (Brutal Attrition): dice counted while its entry holds, rolled once the attacks are resolved ====

namespace {

// Side B's Fight phase (its turn, battle round 1): five Termagants 0.5" from five Legionaries (Fellhammer Siege-host),
// a second Termagants unit far away; side B selects the first Termagants to fight.
// With `legion_models` fewer than five, the Legionaries keep that many (the Aspiring Champion first) and a Chaos Lord of
// side A stands far away, so that their destruction doesn't end the battle.
GameState termagants_fight(bool use, std::size_t legion_models = 5) {
    std::vector<Json> a{legionaries()};
    if (legion_models < 5) a.push_back(chaos_lord(50.0f));
    GameState gs = csm_battle("Fellhammer Siege-host", a, {termagants(10.0f), termagants(40.0f)}, Side::B);
    Unit& t = unit_with(gs, Side::B, "Termagants");
    t.models.resize(5);
    row_at(t, 20, 30, +1);
    Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
    l.models.resize(legion_models);
    row_below(l, t.models.front(), 0.5f);
    if (legion_models < 5) row_at(unit_with(gs, Side::A, "Chaos Lord"), 50, 4);
    for (Unit& u : gs.units) {
        if (u.side == Side::B && u.id != t.id) row_at(u, 45, 40, +1);
    }
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::SelectUnitToFight>(g, Side::B); });
    gs.command_points = {3, 3};
    const UnitId gants = t.id;
    (void)step(gs, action::SelectToFight{gants, FightType::Normal});
    drive(gs, [](const GameState& g) {
        return window_at(g, WindowTiming::AfterTargetsSelected, Side::A) || deciding<decision::SelectUnitToFight>(g, Side::A);
    });
    EXPECT_TRUE(window_at(gs, WindowTiming::AfterTargetsSelected, Side::A)) << pending_text(gs);
    if (!window_at(gs, WindowTiming::AfterTargetsSelected, Side::A)) return gs;
    const Stratagem attrition = stratagem_named(gs, Side::A, "BRUTAL ATTRITION");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, attrition);
    EXPECT_EQ(uses.size(), 1u);
    if (use && !uses.empty()) {
        (void)step(gs, uses.front());
    } else {
        (void)step(gs, action::DeclineStratagems{});
    }
    return gs;
}

// The Termagants' hit and wound rolls 6s, the Legionaries' saves 1s; side A's rule rolls `rule_face`.
Faces termagants_wound(int rule_face) {
    return [rule_face](RollKind k, Side s) -> std::optional<int> {
        if ((k == RollKind::Hit || k == RollKind::Wound) && s == Side::B) return 6;
        if ((k == RollKind::Hit || k == RollKind::Wound) && s == Side::A) return 1;
        if (k == RollKind::Save) return 1;
        if (k == RollKind::RuleRoll && s == Side::A) return rule_face;
        return std::nullopt;
    };
}

}  // namespace

TEST(D174_Retaliation, BrutalAttritionsDiceAreMortalWoundsOnTheAttackingUnit) {
    GameState gs = termagants_fight(true);
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    const int legion_before = wounds_left(*gs.find_unit(legion));
    // The five Termagants' attacks wound; once they are resolved, a D6 for each (all 6s): a mortal wound each.
    const std::vector<GameEvent> events =
        drive(gs, [gants](const GameState& g) {
            const Unit* t = find_unit_anywhere(g, gants);
            return t == nullptr || is_destroyed(*t) || deciding<decision::SelectUnitToFight>(g, Side::A);
        }, termagants_wound(6));
    EXPECT_LT(wounds_left(*gs.find_unit(legion)), legion_before);
    const Unit* t = find_unit_anywhere(gs, gants);
    EXPECT_TRUE(t == nullptr || is_destroyed(*t)) << (t ? t->models.size() : 0u);
    EXPECT_FALSE(events_of<event::MortalWoundsInflicted>(events).empty());
    EXPECT_TRUE(gs.flow.retaliations.empty());
}

TEST(D174_Retaliation, OnlyTheAttacksAllocatedCountNotThoseLostOnceTheUnitIsDestroyed) {
    // Codex on PR 125 (05.04): the Aspiring Champion alone (2 W): the first two of the five Termagants' attacks
    // destroy it and the other three are lost, never allocated: two dice (both 6s), two mortal wounds.
    GameState gs = termagants_fight(true, 1);
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    const std::vector<GameEvent> events = drive(gs, [](const GameState& g) {
        return phase_of(g.flow.stage) != Phase::Fight || deciding<decision::SelectUnitToFight>(g, Side::A);
    }, termagants_wound(6));
    const Unit* l = find_unit_anywhere(gs, legion);
    EXPECT_TRUE(l == nullptr || is_destroyed(*l));
    EXPECT_FALSE(events_of<event::MortalWoundsInflicted>(events).empty());
    EXPECT_EQ(gs.find_unit(gants)->models.size(), 3u);  // five dice before the fix: all five destroyed
    EXPECT_TRUE(gs.flow.retaliations.empty());
}

TEST(D174_Retaliation, ItsDiceFailingOrTheStratagemDeclinedNoMortalWounds) {
    for (const bool use : {true, false}) {
        SCOPED_TRACE(use);
        GameState gs = termagants_fight(use);
        const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
        const std::vector<GameEvent> events = drive(gs, [](const GameState& g) {
            return deciding<decision::SelectUnitToFight>(g, Side::A);
        }, termagants_wound(3));  // under 4+ when used
        EXPECT_EQ(gs.find_unit(gants)->models.size(), 5u);
        EXPECT_TRUE(events_of<event::MortalWoundsInflicted>(events).empty());
    }
}

// ==== A Deadly Demise made automatic (Corrosive Viscera, 24.08) ====

namespace {

// Side B's Shooting phase (its turn): five Legionaries 4" from a Carnifex left with 1 wound (Crusher Stampede); the
// Legionaries shoot their boltguns at it, every hit and wound a 6 and the save a 1, until the Carnifex is destroyed and
// side A's window before its Deadly Demise opens (or the D6 is due).
// With `carnifexes` 2 the first is left with 1 wound and only one Legionary shoots (two boltgun shots): the first
// Carnifex is destroyed, the second loses 1 wound and its unit stays on the battlefield. With `shocked` the Carnifex
// unit is battle-shocked (01.07).
GameState carnifex_destroyed(int carnifexes = 1, bool shocked = false) {
    // A second unit of side A far away, so that the Carnifex's destruction doesn't end the battle.
    GameState gs = tyranid_battle("Crusher Stampede", {carnifex(30.0f, carnifexes), termagants(50.0f)}, {legionaries()},
                                  Side::B);
    Unit& c = unit_with(gs, Side::A, "Carnifex");
    row_at(c, 20, 20);
    row_at(unit_with(gs, Side::A, "Termagants"), 50, 4);
    c.models.front().wounds_remaining = 1;
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(l, 18, 20 + 4.0f + 3.5f, +1);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    gs.command_points = {3, 3};
    unit_with(gs, Side::A, "Carnifex").battle_shocked = shocked;
    const Unit& shooter = unit_with(gs, Side::B, "Aspiring Champion");
    action::Shoot a{shooter.id, ShootingType::Normal, {}};
    for (const Model& m : shooter.models) {
        if (carnifexes > 1 && !a.shots.empty()) break;
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Boltgun") a.shots.push_back(ShotDeclaration{m.id, i, 0, c.id});
        }
    }
    (void)step(gs, a);
    const Faces lethal = [](RollKind k, Side) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return 6;
        if (k == RollKind::Save) return 1;
        return std::nullopt;
    };
    drive(gs, [](const GameState& g) {
        return window_at(g, WindowTiming::BeforeDeadlyDemise, Side::A) ||
               (roll_pending(g) && roll_dice_info(g)->roll == RollKind::DeadlyDemise);
    }, lethal);
    return gs;
}

}  // namespace

TEST(D174_Destroyer, BroodguardImpulseOnAUnitJustDestroyedSelectsTheDestroyer) {
    // Codex on PR 125: the stratagem's effect is resolved although its TARGET was just destroyed: the unit that
    // destroyed it is selected (its "destroyer"), and TYRANIDS units' attacks against it gain +1 to wound.
    GameState gs = tyranid_battle("Assimilation Swarm",
                                  {unit_json("tyranids/pyrovores.json", {{"Pyrovore", 1, {"Flamespurt", "Chitin-barbed limbs"}}},
                                             30.0f),
                                   termagants(50.0f)},
                                  {legionaries()}, Side::B);
    Unit& p = unit_with(gs, Side::A, "Pyrovore");
    row_at(p, 20, 20);
    row_at(unit_with(gs, Side::A, "Termagants"), 50, 4);
    p.models.front().wounds_remaining = 1;
    const UnitId pyrovores = p.id;
    Unit& l = unit_with(gs, Side::B, "Aspiring Champion");
    row_at(l, 18, 20 + 4.0f + 3.5f, +1);
    const UnitId legion = l.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    gs.command_points = {3, 3};
    const Unit& shooter = *gs.find_unit(legion);
    action::Shoot a{shooter.id, ShootingType::Normal, {}};
    for (const Model& m : shooter.models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Boltgun") a.shots.push_back(ShotDeclaration{m.id, i, 0, pyrovores});
        }
    }
    (void)step(gs, a);
    const Faces lethal = [](RollKind k, Side) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return 6;
        if (k == RollKind::Save) return 1;
        if (k == RollKind::DeadlyDemise) return 1;
        return std::nullopt;
    };
    const Stratagem impulse = stratagem_named(gs, Side::A, "BROODGUARD IMPULSE");
    drive(gs, [impulse](const GameState& g) {
        return window_at(g, WindowTiming::AfterDestroyed, Side::A) && !uses_of(g, Side::A, impulse).empty();
    }, lethal);
    ASSERT_TRUE(is_destroyed(*gs.find_unit(pyrovores)));
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, impulse);
    ASSERT_EQ(uses.size(), 1u);
    (void)step(gs, uses.front());
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << pending_text(gs);
    EXPECT_EQ(std::get<decision::SelectRuleTargets>(gs.pending->kind).candidates, std::vector<UnitId>{legion});
    (void)step(gs, action::SelectRuleTargets{{legion}});
    const auto entry = std::find_if(gs.rule_effects.begin(), gs.rule_effects.end(),
                                    [](const ActiveRuleEffect& x) { return x.name == "brood_prey"; });
    ASSERT_NE(entry, gs.rule_effects.end());
    EXPECT_EQ(entry->selected, std::vector<UnitId>{legion});
}

TEST(D174_DeadlyDemise, CorrosiveViscerasMortalWoundsNeedNoRoll) {
    GameState gs = carnifex_destroyed();
    ASSERT_TRUE(window_at(gs, WindowTiming::BeforeDeadlyDemise, Side::A)) << pending_text(gs);
    const UnitId legion = unit_with(gs, Side::B, "Aspiring Champion").id;
    const int before = wounds_left(*gs.find_unit(legion));
    const Stratagem viscera = stratagem_named(gs, Side::A, "CORROSIVE VISCERA");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, viscera);
    ASSERT_EQ(uses.size(), 1u);
    std::vector<GameEvent> events = step(gs, uses.front());
    // No D6 for the Deadly Demise: its 1 mortal wound on each unit within 6" at once.
    for (int i = 0; i < 40 && gs.pending && wounds_left(*gs.find_unit(legion)) == before; ++i) {
        ASSERT_FALSE(roll_pending(gs) && roll_dice_info(gs)->roll == RollKind::DeadlyDemise) << pending_text(gs);
        const std::vector<GameEvent> e = step(gs, neutral(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_EQ(wounds_left(*gs.find_unit(legion)), before - 1);
    // Recorded as a 6 (D-174), with no roll made.
    const auto rolled = events_of<event::DeadlyDemiseRolled>(events);
    ASSERT_EQ(rolled.size(), 1u);
    EXPECT_EQ(rolled.front().roll, 6);
}

TEST(D174_DeadlyDemise, CorrosiveVisceraTargetsAModelWhoseUnitIsStillOnTheBattlefield) {
    // The self-review's fix: "that TYRANIDS MONSTER model" is the one destroyed; its unit can still have models.
    GameState gs = carnifex_destroyed(2);
    ASSERT_TRUE(window_at(gs, WindowTiming::BeforeDeadlyDemise, Side::A)) << pending_text(gs);
    const Unit& c = unit_with(gs, Side::A, "Carnifex");
    ASSERT_EQ(c.models.size(), 1u);
    ASSERT_FALSE(is_destroyed(c));
    const Stratagem viscera = stratagem_named(gs, Side::A, "CORROSIVE VISCERA");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, viscera);
    ASSERT_EQ(uses.size(), 1u);
    EXPECT_EQ(uses.front().unit, c.id);
    const UnitId legion = unit_with(gs, Side::B, "Aspiring Champion").id;
    const int before = wounds_left(*gs.find_unit(legion));
    std::vector<GameEvent> events = step(gs, uses.front());
    for (int i = 0; i < 40 && gs.pending && wounds_left(*gs.find_unit(legion)) == before; ++i) {
        ASSERT_FALSE(roll_pending(gs) && roll_dice_info(gs)->roll == RollKind::DeadlyDemise) << pending_text(gs);
        const std::vector<GameEvent> e = step(gs, neutral(gs));
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_EQ(wounds_left(*gs.find_unit(legion)), before - 1);
}

TEST(D174_DeadlyDemise, ABattleShockedUnitIsNoTargetEvenForAModelJustDestroyed) {
    // Codex on PR 125 (01.07): "even though it was just destroyed" waives only the destruction: no window, the D6.
    for (const int carnifexes : {1, 2}) {
        SCOPED_TRACE(carnifexes);
        GameState gs = carnifex_destroyed(carnifexes, true);
        EXPECT_FALSE(window_at(gs, WindowTiming::BeforeDeadlyDemise, Side::A)) << pending_text(gs);
        EXPECT_TRUE(roll_pending(gs) && roll_dice_info(gs)->roll == RollKind::DeadlyDemise) << pending_text(gs);
    }
}

TEST(D174_DeadlyDemise, CorrosiveVisceraIsYourOpponentsShootingPhaseOrTheFightPhase) {
    // Codex on PR 125: its WHEN's Shooting phase is the opponent's (a listed phase's own player); the Fight phase either.
    GameState gs = tyranid_battle("Crusher Stampede", {carnifex(30.0f), termagants(50.0f)}, {legionaries()});
    const Stratagem viscera = stratagem_named(gs, Side::A, "CORROSIVE VISCERA");
    StratagemMoment m;
    m.timing = WindowTiming::BeforeDeadlyDemise;
    m.unit = unit_with(gs, Side::A, "Carnifex").id;
    const auto when_in = [&](Stage stage, Side turn) {
        gs.flow.stage = stage;
        gs.flow.battle_round = 1;
        gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
        return faction_when_problem(gs, Side::A, viscera, m);
    };
    EXPECT_TRUE(when_in(Stage::Shoot, Side::A).has_value());  // its own Shooting phase: not
    EXPECT_EQ(when_in(Stage::Shoot, Side::B), std::nullopt);
    EXPECT_EQ(when_in(Stage::Fight, Side::A), std::nullopt);
    EXPECT_EQ(when_in(Stage::Fight, Side::B), std::nullopt);
    EXPECT_TRUE(when_in(Stage::Charge, Side::B).has_value());
}

TEST(D174_DeadlyDemise, DeclinedTheD6IsRolledAsBefore) {
    GameState gs = carnifex_destroyed();
    ASSERT_TRUE(window_at(gs, WindowTiming::BeforeDeadlyDemise, Side::A)) << pending_text(gs);
    (void)step(gs, action::DeclineStratagems{});
    drive(gs, [](const GameState& g) { return roll_pending(g) && roll_dice_info(g)->roll == RollKind::DeadlyDemise; });
}

// ==== A rule that destroys one of its own models (Malign Sacrifice) ====

TEST(D174_DestroyModel, MalignSacrificeDestroysADarkDiscipleForItsMortalWounds) {
    GameState gs = csm_battle("", {dark_apostle()}, {termagants(10.0f), termagants(40.0f)});
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 20, 30, +1);
    Unit& apostle = unit_with(gs, Side::A, "Dark Apostle");
    row_below(apostle, t.models.front(), 0.5f);
    for (Unit& u : gs.units) {
        if (u.side == Side::B && u.id != t.id) row_at(u, 45, 40, +1);
    }
    const UnitId gants = t.id;
    const UnitId unit = apostle.id;
    const std::uint32_t sacrifice = record_index(gs, "Malign Sacrifice");
    start_game_paced(gs);
    // The start of side A's Fight phase: its window offers Malign Sacrifice.
    drive(gs, [sacrifice](const GameState& g) {
        if (!window_pending(g) || g.pending->side != Side::A || phase_of(g.flow.stage) != Phase::Fight) return false;
        const WindowInfo w = *window_info(g);
        return std::any_of(w.rule_options.begin(), w.rule_options.end(),
                           [sacrifice](const RuleOption& o) { return o.ref.record == sacrifice; });
    });
    action::UseRule use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == sacrifice) use = *u;
    }
    ASSERT_EQ(use.record, sacrifice);
    const std::size_t gants_before = gs.find_unit(gants)->models.size();
    (void)step(gs, use);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << pending_text(gs);
    (void)step(gs, action::SelectRuleTargets{{gants}});
    ASSERT_TRUE(roll_pending(gs)) << pending_text(gs);
    (void)step(gs, neutral(gs), [](RollKind, Side) { return std::optional<int>(3); });  // 2-5: 1 mortal wound
    drive(gs, [unit](const GameState& g) { return models_of(*g.find_unit(unit), "Dark Disciple") < 2u; });
    EXPECT_EQ(models_of(*gs.find_unit(unit), "Dark Disciple"), 1u);
    EXPECT_EQ(models_of(*gs.find_unit(unit), "Dark Apostle"), 1u);
    EXPECT_EQ(gs.find_unit(gants)->models.size(), gants_before - 1);
}

// ==== A choice settled by dice (Creations of Bile) ====

TEST(D174_OptionDice, CreationsOfBilesTwoD6AreTheAugmentationsThatHold) {
    GameState gs = csm_battle("Creations of Bile", {legionaries()}, {termagants()});
    const UnitId legion = unit_with(gs, Side::A, "Aspiring Champion").id;
    const auto toughness = [legion](const GameState& g) {
        const Unit& u = *g.find_unit(legion);
        return model_toughness(g, u, u.models.front()).value;
    };
    const auto move = [legion](const GameState& g) {
        const Unit& u = *g.find_unit(legion);
        return model_move(g, u, u.models.front()).value_mm;
    };
    const int t_before = toughness(gs);
    const float m_before = move(gs);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A); });
    const auto& choose = std::get<decision::ChooseRuleOption>(gs.pending->kind);
    EXPECT_EQ(choose.options, 7u);
    (void)step(gs, action::ChooseRuleOption{6});  // the seventh: roll two D6
    ASSERT_TRUE(roll_pending(gs)) << pending_text(gs);
    ScriptedDice dice{std::vector<int>{2, 4}};  // Hyperadrenal Infusion and Supracutaneous Chitination
    (void)apply_action_paced(gs, gs.pending->side, neutral(gs), dice);
    EXPECT_EQ(dice.remaining(), 0u);
    drive(gs, [](const GameState& g) { return !roll_pending(g) && !deciding<decision::ChooseRuleOption>(g, Side::A); });
    EXPECT_EQ(toughness(gs), t_before + 1);
    EXPECT_FLOAT_EQ(move(gs), m_before + in(2.0f));
}

// ==== Eye of the Gods used twice on one CHARACTER: its W is added once (the self-review's fix) ====

namespace {

bool eye_offered(const GameState& g) {
    if (!window_pending(g) || g.pending->side != Side::A) return false;
    for (const Stratagem s : faction_stratagems(g, Side::A)) {
        if (stratagem_label(g, s) == "EYE OF THE GODS") return !uses_of(g, Side::A, s).empty();
    }
    return false;
}

}  // namespace

TEST(D174_EyeOfTheGods, ASecondUseOnTheSameCharacterAddsItsWoundOnce) {
    // A Chaos Lord (Pactbound Zealots) engaged with two one-model Termagants units, a third far away. In side A's
    // Fight phase it destroys one and uses EYE OF THE GODS; in side B's it destroys the other and uses it again.
    GameState gs = csm_battle("Pactbound Zealots", {chaos_lord()}, {termagants(10.0f), termagants(25.0f), termagants(45.0f)});
    Unit& lord = unit_with(gs, Side::A, "Chaos Lord");
    Model& l = lord.models.front();
    l.position = Position{in(20.0f), in(20.0f), 0.0f};
    std::vector<UnitId> gants;
    for (Unit& u : gs.units) {
        if (u.side == Side::B) gants.push_back(u.id);
    }
    ASSERT_EQ(gants.size(), 3u);
    for (std::size_t i = 0; i < 2; ++i) {
        Unit& t = *gs.find_unit(gants[i]);
        t.models.resize(1);
        const float gap = l.base.diameter_mm / 2.0f + t.models.front().base.diameter_mm / 2.0f + in(0.3f);
        t.models.front().position = i == 0 ? Position{l.position.x, l.position.y + gap, 0.0f}
                                           : Position{l.position.x + gap, l.position.y, 0.0f};
    }
    row_at(*gs.find_unit(gants[2]), 45, 40, +1);
    const UnitId id = lord.id;
    const int w0 = l.characteristics.wounds;
    const Faces lord_wins = [](RollKind k, Side s) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return s == Side::A ? 6 : 1;
        if (k == RollKind::Save) return 1;
        return std::nullopt;
    };
    start_game_paced(gs);
    for (int use = 1; use <= 2; ++use) {
        SCOPED_TRACE(use);
        drive(gs, [](const GameState& g) { return eye_offered(g); }, lord_wins, 3000);
        ASSERT_TRUE(eye_offered(gs)) << pending_text(gs);
        gs.command_points = {3, 3};
        const Stratagem eye = stratagem_named(gs, Side::A, "EYE OF THE GODS");
        const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, eye);
        ASSERT_EQ(uses.size(), 1u);
        (void)step(gs, uses.front());
        const Model& m = gs.find_unit(id)->models.front();
        EXPECT_EQ(m.characteristics.wounds, w0 + 1);
        EXPECT_EQ(m.wounds_remaining, w0 + 1);
    }
}

TEST(D174_EyeOfTheGods, ItsTargetIsOneCharacterModelOfTheUnit) {
    // Codex on PR 125: Legionaries led by a Chaos Lord with a Master of Executions (19.01: a leader and a support
    // unit) destroy a one-model Termagants unit: the stratagem is offered once per CHARACTER model, and its effect is
    // the selected model's alone (19.04).
    Json lord = chaos_lord();
    lord["attached_to"] = 0;
    lord.erase("formation");
    Json moe = unit_json("chaos_chaos_space_marines/master_of_executions.json",
                         {{"Master of Executions", 1, {"Axe of dismemberment", "Bolt pistol"}}}, 30.0f);
    moe["attached_to"] = 0;
    moe.erase("formation");
    GameState gs = csm_battle("Pactbound Zealots", {legionaries(), lord, moe}, {termagants(10.0f), termagants(45.0f)});
    Unit& unit = unit_with(gs, Side::A, "Chaos Lord");
    ASSERT_EQ(unit.attached.size(), 2u);
    row_at(unit, 20, 20, +1);
    std::vector<UnitId> gants;
    for (Unit& u : gs.units) {
        if (u.side == Side::B) gants.push_back(u.id);
    }
    ASSERT_EQ(gants.size(), 2u);
    Unit& t = *gs.find_unit(gants[0]);
    t.models.resize(1);
    const Model& first = unit.models.front();
    const float gap = first.base.diameter_mm / 2.0f + t.models.front().base.diameter_mm / 2.0f + in(0.3f);
    t.models.front().position = Position{first.position.x, first.position.y - gap, 0.0f};
    row_at(*gs.find_unit(gants[1]), 45, 40, +1);
    const UnitId id = unit.id;
    const auto model_of = [&gs, id](const std::string& type) -> const Model& {
        for (const Model& m : gs.find_unit(id)->models) {
            if (m.type_name == type) return m;
        }
        throw std::logic_error("no " + type);
    };
    const ModelId lord_id = model_of("Chaos Lord").id;
    const ModelId moe_id = model_of("Master of Executions").id;
    const Faces a_wins = [](RollKind k, Side s) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return s == Side::A ? 6 : 1;
        if (k == RollKind::Save) return 1;
        return std::nullopt;
    };
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return eye_offered(g); }, a_wins, 3000);
    ASSERT_TRUE(eye_offered(gs)) << pending_text(gs);
    gs.command_points = {3, 3};
    const Stratagem eye = stratagem_named(gs, Side::A, "EYE OF THE GODS");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, eye);
    std::vector<ModelId> offered;
    for (const action::UseStratagem& u : uses) {
        ASSERT_TRUE(u.model.has_value());
        offered.push_back(*u.model);
    }
    std::sort(offered.begin(), offered.end(), [](ModelId a, ModelId b) { return a.v < b.v; });
    std::vector<ModelId> expected{lord_id, moe_id};
    std::sort(expected.begin(), expected.end(), [](ModelId a, ModelId b) { return a.v < b.v; });
    EXPECT_EQ(offered, expected);
    // Without a model, or with a model that is no CHARACTER, the use is refused.
    action::UseStratagem bare = uses.front();
    bare.model.reset();
    EXPECT_FALSE(validate_action(gs, Side::A, bare).ok());
    action::UseStratagem legionary = uses.front();
    legionary.model = model_of("Aspiring Champion").id;
    EXPECT_FALSE(validate_action(gs, Side::A, legionary).ok());
    const auto toughness = [&gs, id](ModelId m) {
        const Unit& u = *gs.find_unit(id);
        for (const Model& x : u.models) {
            if (x.id == m) return model_toughness(gs, u, x).value;
        }
        return -1;
    };
    const int lord_t = toughness(lord_id);
    const int moe_t = toughness(moe_id);
    const int lord_w = model_of("Chaos Lord").characteristics.wounds;
    const int moe_w = model_of("Master of Executions").characteristics.wounds;
    const auto use = std::find_if(uses.begin(), uses.end(), [moe_id](const action::UseStratagem& u) { return u.model == moe_id; });
    ASSERT_NE(use, uses.end());
    (void)step(gs, *use);
    EXPECT_EQ(toughness(moe_id), moe_t + 1);
    EXPECT_EQ(toughness(lord_id), lord_t);
    EXPECT_EQ(model_of("Master of Executions").characteristics.wounds, moe_w + 1);
    EXPECT_EQ(model_of("Chaos Lord").characteristics.wounds, lord_w);
}

// ==== D174_Replay: tests/replays/m168_malign_sacrifice.json (army rules on, a rule that destroys its own model) ====

namespace {

std::filesystem::path m168_path() { return repo_root() / "tests/replays/m168_malign_sacrifice.json"; }

// A Dark Apostle with two Dark Disciples 0.5" from ten Termagants (a second Termagants unit far away), seed 168.
GameState m168_initial() {
    GameState gs = csm_battle("", {dark_apostle()}, {termagants(10.0f), termagants(40.0f)});
    Unit& t = unit_with(gs, Side::B, "Termagants");
    row_at(t, 20, 30, +1);
    row_below(unit_with(gs, Side::A, "Dark Apostle"), t.models.front(), 0.5f);
    for (Unit& u : gs.units) {
        if (u.side == Side::B && u.id != t.id) row_at(u, 45, 40, +1);
    }
    gs.dice.seed = 168;
    return gs;
}

// At the start of side A's Fight phase the Dark Apostle's unit uses Malign Sacrifice on the Termagants; every other
// answer neutral (every roll made, every other window declined, every unit stationary). It stops once the Dark Disciple
// is destroyed.
Match m168_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId unit = unit_with(copy, Side::A, "Dark Apostle").id;
    const UnitId gants = unit_with(copy, Side::B, "Termagants").id;
    const std::uint32_t sacrifice = record_index(copy, "Malign Sacrifice");
    bool used = false;
    bool selected = false;
    for (int guard = 0; guard < 800 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (selected && models_of(*gs.find_unit(unit), "Dark Disciple") < 2u) break;
        GameAction a = neutral(gs);
        if (!used && window_pending(gs) && gs.pending->side == Side::A) {
            for (const GameAction& l : legal_actions(gs, Side::A)) {
                const auto* u = std::get_if<action::UseRule>(&l);
                if (u != nullptr && u->record == sacrifice) {
                    a = *u;
                    used = true;
                }
            }
        } else if (used && !selected && deciding<decision::SelectRuleTargets>(gs, Side::A)) {
            a = action::SelectRuleTargets{{gants}};
            selected = true;
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(used);
    EXPECT_TRUE(selected);
    return match;
}

}  // namespace

TEST(D174_Replay, TheM168ReplayPlaysMalignSacrifice) {
    const Replay saved = load_replay(m168_path());
    EXPECT_EQ(saved.format, kReplayFormatMissionSequence);  // written before format 9 (D-199)
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    ASSERT_TRUE(r.final_state.army_rules);
    GameState end = r.final_state;
    EXPECT_EQ(models_of(unit_with(end, Side::A, "Dark Apostle"), "Dark Disciple"), 1u);
    const Match match = m168_match(m168_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m168_malign_sacrifice.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D174_Replay.DISABLED_RegenerateM168Replay
TEST(D174_Replay, DISABLED_RegenerateM168Replay) {
    const Match match = m168_match(m168_initial());
    Replay replay = match.to_replay(
        "M168 (D-174): a battle with army rules on: a Dark Apostle with two Dark Disciples 0.5\" from ten Termagants, "
        "seed 168. At the start of side A's Fight phase the unit uses Malign Sacrifice on the Termagants (a D6: on a 2-5 "
        "one mortal wound, on a 6 D3), then one Dark Disciple is destroyed; every other answer neutral; it stops once "
        "it is destroyed.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m168_path());
}

// ==== Singular Purpose's objective marker (Codex on PR 125) ====

namespace {

// The Norn Assimilator on an objective marker ("Under the Norn"), another marker far away ("Far"), five Legionaries
// far off; started and driven to Singular Purpose's choice at the start of the first battle round (every other choice
// its first listed answer).
GameState singular_purpose_choice(const std::string& detachment = "") {
    const Json norn = unit_json("tyranids/norn_assimilator.json",
                                {{"Norn Assimilator", 1, {"Monstrous scything talons", "Toxinjecter harpoon"}}}, 30.0f);
    GameState gs = tyranid_battle(detachment, {norn, termagants(50.0f)}, {legionaries(10.0f)});
    Unit& n = unit_with(gs, Side::A, "Norn Assimilator");
    row_at(n, 30, 6);
    Mission mission;
    mission.objectives.push_back(objective_area("Under the Norn", n.models.front().position, 3.0f));
    mission.objectives.push_back(objective_area("Far", Position{in(50.0f), in(22.0f), 0.0f}, 3.0f));
    gs.mission = mission;
    const std::uint32_t purpose = record_index(gs, "Singular Purpose");
    start_game_paced(gs);
    drive(gs, [purpose](const GameState& g) {
        const auto* c = g.pending ? std::get_if<decision::ChooseRuleOption>(&g.pending->kind) : nullptr;
        return c != nullptr && c->record == purpose;
    });
    return gs;
}

}  // namespace

TEST(D174_SingularPurpose, TheObjectiveMarkerChosenGivesFeelNoPainAndOc15WithinItsRange) {
    // The choice's options: an enemy unit, then each objective marker (D-174). The entry keeps the choice's name, read
    // by the passive effect's "objective": {"chosen": "singular_purpose"} (before the fix the selection's name, so never).
    for (const std::uint32_t option : {1u, 2u}) {
        SCOPED_TRACE(option);
        GameState gs = singular_purpose_choice();
        ASSERT_TRUE(gs.pending.has_value());
        (void)step(gs, action::ChooseRuleOption{option});
        const Unit& n = unit_with(gs, Side::A, "Norn Assimilator");
        const Model& m = n.models.front();
        const bool here = option == 1;  // "Under the Norn"
        EXPECT_EQ(unit_feel_no_pain(gs, n), here ? std::optional<int>(5) : std::nullopt);
        const std::optional<int> oc = objective_control_characteristic(gs, n, m);
        ASSERT_TRUE(oc.has_value());
        EXPECT_EQ(*oc == 15, here) << *oc;
    }
}

TEST(D174_SingularPurpose, AnEnemyUnitChosenIsTheSelectionItsReRollsRead) {
    GameState gs = singular_purpose_choice();
    ASSERT_TRUE(gs.pending.has_value());
    (void)step(gs, action::ChooseRuleOption{0});
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << pending_text(gs);
    const UnitId legion = unit_with(gs, Side::B, "Aspiring Champion").id;
    (void)step(gs, action::SelectRuleTargets{{legion}});
    const Unit& n = unit_with(gs, Side::A, "Norn Assimilator");
    const auto entry = std::find_if(gs.rule_effects.begin(), gs.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        return x.unit == std::optional<UnitId>(n.id) && x.name == "singular_purpose";
    });
    ASSERT_NE(entry, gs.rule_effects.end());
    EXPECT_EQ(entry->selected, std::vector<UnitId>{legion});
    EXPECT_EQ(unit_feel_no_pain(gs, n), std::nullopt);  // no objective marker chosen
}

TEST(D174_SingularPurpose, ProteanPurposeReplacesTheChoiceAndKeepsThePassiveFeelNoPain) {
    // Codex on PR 125: Protean Purpose replaces Singular Purpose's entry, whose ended grants are stripped; the Feel No
    // Pain its passive effect grants (written when the game is built) is no grant of the replaced entry's, so it stays.
    GameState gs = singular_purpose_choice("Talons of the Norn Queen");
    ASSERT_TRUE(gs.pending.has_value());
    (void)step(gs, action::ChooseRuleOption{1});  // "Under the Norn"
    const UnitId norn = unit_with(gs, Side::A, "Norn Assimilator").id;
    ASSERT_EQ(unit_feel_no_pain(gs, *gs.find_unit(norn)), std::optional<int>(5));
    std::uint32_t protean = 0;
    bool found = false;
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        const auto& effects = gs.army_rules->records[i].effects;
        if (!effects.empty() && effects.front().replaces == "Singular Purpose") {
            protean = i;
            found = true;
        }
    }
    ASSERT_TRUE(found);
    drive(gs, [protean](const GameState& g) {
        if (!window_pending(g) || g.pending->side != Side::A) return false;
        const WindowInfo w = *window_info(g);
        return std::any_of(w.rule_options.begin(), w.rule_options.end(),
                           [protean](const RuleOption& o) { return o.ref.record == protean; });
    });
    action::UseRule use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == protean) use = *u;
    }
    ASSERT_EQ(use.record, protean);
    (void)step(gs, use);
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << pending_text(gs);
    (void)step(gs, action::ChooseRuleOption{1});  // "Under the Norn" again
    const Unit& n = *gs.find_unit(norn);
    EXPECT_EQ(unit_feel_no_pain(gs, n), std::optional<int>(5));
    const std::optional<int> oc = objective_control_characteristic(gs, n, n.models.front());
    ASSERT_TRUE(oc.has_value());
    EXPECT_EQ(*oc, 15);
    const std::size_t entries = static_cast<std::size_t>(
        std::count_if(gs.rule_effects.begin(), gs.rule_effects.end(), [&](const ActiveRuleEffect& x) {
            return x.unit == std::optional<UnitId>(norn) && x.name == "singular_purpose";
        }));
    EXPECT_EQ(entries, 1u);  // the replaced entry is gone
}

TEST(D174_FeelNoPain, AllocatedGrantsRoundTripAndAreOmittedWhenEmpty) {
    // Codex on PR 125: the batch's allocation-time grants (JSON "allocated_grants", omitted when empty).
    BatchInProgress b{1, 2, {}, std::nullopt, std::nullopt};
    EXPECT_FALSE(Json(b).contains("allocated_grants"));
    b.allocated_grants = {AllocatedGrant{7, 1}, AllocatedGrant{9, 3}};
    EXPECT_EQ(Json(b).get<BatchInProgress>(), b);
    EXPECT_EQ(Json(b).at("allocated_grants").size(), 2u);
}

TEST(D174_RaidersDue, TheChargesTargetRuleRoundTripsAndIsOmittedWhenAbsent) {
    // Codex on PR 125: the re-roll a Charge roll was used on that restricts its targets (Raider's Due's "that targets
    // one or more units" of its block's filter; JSON "target_rule", omitted when absent), saved mid-charge.
    ChargeInProgress c{UnitId{4}, std::nullopt};
    EXPECT_FALSE(Json(c).contains("target_rule"));
    EXPECT_EQ(Json(c).get<ChargeInProgress>(), c);
    c.target_rule = RuleBlockRef{12, 1, 0};
    EXPECT_EQ(Json(c).at("target_rule"), Json(RuleBlockRef{12, 1, 0}));
    EXPECT_EQ(Json(c).get<ChargeInProgress>(), c);
    GameState gs = csm_battle("Renegade Raiders", {legionaries()}, {termagants()});
    gs.flow.charge = c;
    const GameState back = Json(gs).get<GameState>();
    EXPECT_EQ(back, gs);
    ASSERT_TRUE(back.flow.charge.has_value());
    EXPECT_EQ(back.flow.charge->target_rule, (RuleBlockRef{12, 1, 0}));
}

TEST(D174_State, EveryNewFlowFieldRoundTripsAndIsOmittedWhenUnset) {
    // Codex on PR 125 (AGENTS.md: a new state field has a populated round-trip test): each of M168's flow fields is
    // omitted from JSON when unset, and set, round-trips in a saved game.
    const AttackFlow attack_plain{};
    EXPECT_FALSE(Json(attack_plain).contains("wounded"));
    const StratagemWindow window_plain{};
    EXPECT_FALSE(Json(window_plain).contains("last_model"));
    EXPECT_FALSE(Json(window_plain).contains("wounded"));
    const SurgeOffer surge_plain{};
    EXPECT_FALSE(Json(surge_plain).contains("step"));
    const TriggeredRule rule_plain{};
    EXPECT_FALSE(Json(rule_plain).contains("about_model"));
    EXPECT_FALSE(Json(rule_plain).contains("count"));
    const RuleResolution running_plain{};
    EXPECT_FALSE(Json(running_plain).contains("faces"));
    EXPECT_FALSE(Json(running_plain).contains("reroll"));
    EXPECT_FALSE(Json(running_plain).contains("doomed"));
    const QueuedRule queued_plain{std::nullopt, TriggeredRule{}};
    EXPECT_FALSE(Json(queued_plain).contains("after_shooting"));
    FlowState flow_plain{};
    flow_plain.feel_no_pain = PendingFeelNoPain{UnitId{1}, 2, {ModelId{3}}};
    flow_plain.deadly_demises.push_back(DeadlyDemiseInProgress{UnitId{1}, Model{}});
    const Json fp = Json(flow_plain);
    EXPECT_FALSE(fp.contains("retaliations"));
    EXPECT_FALSE(fp.at("feel_no_pain").contains("only"));
    EXPECT_FALSE(fp.at("deadly_demises").at(0).contains("offered"));
    EXPECT_FALSE(fp.at("deadly_demises").at(0).contains("automatic"));
    EXPECT_EQ(fp.get<FlowState>(), flow_plain);

    GameState gs = csm_battle("Pactbound Zealots", {legionaries()}, {termagants()});
    const Unit& a = unit_with(gs, Side::A, "Aspiring Champion");
    const Unit& b = unit_with(gs, Side::B, "Termagants");
    const Model last = b.models.front();
    gs.flow.attack = AttackFlow{};
    gs.flow.attack->wounded = {b.id};
    StratagemWindow w;
    w.timing = WindowTiming::BeforeDeadlyDemise;
    w.unit = b.id;
    w.last_model = last;
    w.wounded = {b.id, a.id};
    gs.flow.window = w;
    gs.flow.feel_no_pain = PendingFeelNoPain{b.id, 2, {last.id}, true, last.id};
    DeadlyDemiseInProgress dd{b.id, last};
    dd.offered = true;
    dd.automatic = true;
    gs.flow.deadly_demises.push_back(dd);
    SurgeOffer surge{b.id, 0, std::nullopt, std::nullopt, RuleBlockRef{5, 0, 1}};
    surge.step = true;
    gs.flow.surges.push_back(surge);
    RuleResolution running;
    running.rule.record = 5;
    running.rule.side = Side::B;
    running.rule.unit = b.id;
    running.rule.about_model = last;
    running.rule.count = 3;
    running.faces = {2, 5};
    running.reroll = 2u;
    running.doomed = {last.id};
    gs.flow.rule_running = running;
    gs.flow.retaliations.push_back(RetaliationCount{5, Side::B, b.id, a.id, 4, "character"});
    gs.flow.retaliations.push_back(RetaliationCount{6, Side::B, b.id, a.id, 1, ""});
    QueuedRule price{std::nullopt, TriggeredRule{}};
    price.rule.record = 7;
    price.rule.unit = a.id;
    price.after_shooting = true;
    gs.flow.rule_queue.push_back(price);
    const Json j = Json(gs);
    const Json& f = j.at("flow");
    EXPECT_TRUE(f.at("attack").contains("wounded"));
    EXPECT_EQ(f.at("window").at("timing"), "BeforeDeadlyDemise");
    EXPECT_TRUE(f.at("window").contains("last_model"));
    EXPECT_EQ(f.at("window").at("wounded").size(), 2u);
    EXPECT_TRUE(f.at("feel_no_pain").contains("only"));
    EXPECT_TRUE(f.at("deadly_demises").at(0).at("offered").get<bool>());
    EXPECT_TRUE(f.at("deadly_demises").at(0).at("automatic").get<bool>());
    EXPECT_TRUE(f.at("surges").at(0).at("step").get<bool>());
    EXPECT_EQ(f.at("rule_running").at("rule").at("count"), 3);
    EXPECT_TRUE(f.at("rule_running").at("rule").contains("about_model"));
    EXPECT_EQ(f.at("rule_running").at("faces").size(), 2u);
    EXPECT_EQ(f.at("rule_running").at("reroll"), 2);
    EXPECT_EQ(f.at("rule_running").at("doomed").size(), 1u);
    EXPECT_EQ(f.at("retaliations").size(), 2u);
    EXPECT_EQ(f.at("retaliations").at(0).at("as"), "character");
    EXPECT_FALSE(f.at("retaliations").at(1).contains("as"));
    EXPECT_TRUE(f.at("rule_queue").at(0).at("after_shooting").get<bool>());
    EXPECT_EQ(j.get<GameState>(), gs);
}
