// M149 (D-151): faction stratagems as data (15.01): the Stratagem id (the core ten as before, a faction stratagem as its
// record), a record's CP, WHEN, TARGET and EFFECT, 15.01's limits on every stratagem, 15.01.01's cost changes (Lord of
// Chaos, Will of the Hive Mind), healing (app 02.02.04) and returning models (app 01.02.03), Fleshy Curse's table (a
// psychic attack, 22.03), and the stock detachments' nine stratagems (Veterans of the Long War, Cabal of Chaos,
// Invasion Fleet). A test-only stratagem (tests/data/rules/d151_mend.json) heals a unit of several models.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const AttackContext kShooting{AttackType::Shooting};

Json legionaries(float x = 30.0f, bool flamer = false) {
    if (flamer) {
        return unit_json("chaos_chaos_space_marines/legionaries.json",
                         {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                          {"Legionary w/ boltgun", 3, {"Boltgun", "Bolt pistol", "Close combat weapon"}},
                          {"Legionary w/ other weapon", 1, {"Flamer", "Bolt pistol", "Close combat weapon"}}},
                         x);
    }
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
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
Json chaos_lord(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_lord.json", {{"Chaos Lord", 1, {"Plasma pistol", "Astartes chainblade"}}},
                     x);
}
Json sorcerer(float x = 40.0f) {
    return unit_json("chaos_chaos_space_marines/sorcerer.json", {{"Sorcerer", 1, {"Bolt pistol", "Infernal Gaze", "Force weapon"}}},
                     x);
}

// The stock CSM list with a Sorcerer in it (its inventory then lists the Sorcerer's rules).
ArmyList csm_with_sorcerer() {
    ArmyList list = csm_strike_force();
    ArmyUnit s;
    s.unit_file = "data/units/chaos_chaos_space_marines/sorcerer.json";
    list.units.push_back(s);
    return list;
}

// M151 (D-153): without M151's rules (Hyper Adaptations' choice at the start of the first battle round, Black
// Crusade's window at the start of the Movement phase, ...), so these tests play as they did before M151.
Json battle(const std::vector<Json>& a, const std::vector<Json>& b) {
    return without_records(with_stock_rules(small_battle(a, b), csm_with_sorcerer()), m151_rule_names());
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

action::Shoot fire(const GameState& gs, UnitId shooter, const std::string& weapon, UnitId target) {
    const Unit& u = *gs.find_unit(shooter);
    action::Shoot a{shooter, ShootingType::Normal, {}};
    for (const Model& m : u.models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == weapon) a.shots.push_back(ShotDeclaration{m.id, i, 0, target});
        }
    }
    return a;
}

Json first_turn(Json scenario, Side side) {
    scenario["first_turn"] = side == Side::A ? "A" : "B";
    return scenario;
}

struct Pair {
    GameState gs;
    UnitId unit;
    UnitId target;
};

Pair placed(Json scenario, Side side, const std::string& unit, const std::string& target, float gap_in) {
    Pair p{build(first_turn(std::move(scenario), side)), {}, {}};
    Unit& t = unit_with(p.gs, opponent(side), target);
    Unit& a = unit_with(p.gs, side, unit);
    row_at(t, 20, 30, +1);
    row_below(a, t.models.front(), gap_in);
    p.unit = a.id;
    p.target = t.id;
    return p;
}

// `side`'s Shoot decision, the CP set to `cp` (both sides).
Pair shoot_step(Json scenario, Side side, const std::string& shooter, const std::string& target, int cp,
                float gap_in = 8.0f) {
    Pair p = placed(std::move(scenario), side, shooter, target, gap_in);
    start_game_paced(p.gs);
    drive(p.gs, [side](const GameState& gs) { return deciding<decision::Shoot>(gs, side); });
    p.gs.command_points = {cp, cp};
    return p;
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

// The legal answers of `side` that use stratagem `s` (`plain`: those without a 15.01.01 cost change).
std::vector<action::UseStratagem> uses_of(const GameState& gs, Side side, Stratagem s, bool plain = false) {
    std::vector<action::UseStratagem> out;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == s && (!plain || !u->discount)) out.push_back(*u);
    }
    return out;
}

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

std::vector<ActiveRuleEffect> entries(const GameState& gs, const std::string& rule) {
    std::vector<ActiveRuleEffect> out;
    for (const ActiveRuleEffect& x : gs.rule_effects) {
        if (record_name(gs, x.record) == rule) out.push_back(x);
    }
    return out;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

std::optional<int> fnp(const GameState& gs, UnitId unit) {
    const Unit& u = *gs.find_unit(unit);
    return model_feel_no_pain(u, u.models.front());
}

// Windows declined (a Dark Pact on selection, ...) until `stop(gs)`.
template <typename Stop>
void decline_until(GameState& gs, Stop stop) {
    for (int i = 0; i < 8 && window_pending(gs) && !stop(gs); ++i) paced(gs, action::DeclineStratagems{});
}

action::OrderCasualties in_unit_order(const GameState& gs) {
    const UnitId target = std::get<decision::OrderCasualties>(gs.pending->kind).target;
    return action::OrderCasualties{target, model_ids(*find_unit_anywhere(gs, target))};
}

}  // namespace

// ==== D-151: the id, the reader, the inventory ====

TEST(D151_Ids, TheCoreTenKeepTheirJsonAndAFactionStratagemIsItsRecord) {
    EXPECT_EQ(Json(Stratagem::CommandReroll), Json("CommandReroll"));
    EXPECT_EQ(Json(Stratagem::Smokescreen), Json("Smokescreen"));
    EXPECT_TRUE(is_core_stratagem(Stratagem::Smokescreen));
    const Stratagem s = record_stratagem(7);
    EXPECT_FALSE(is_core_stratagem(s));
    EXPECT_EQ(stratagem_record(s), std::optional<std::uint32_t>(7));
    EXPECT_EQ(stratagem_record(Stratagem::CommandReroll), std::nullopt);
    EXPECT_EQ(Json(s), Json("record:7"));
    EXPECT_EQ(Json("record:7").get<Stratagem>(), s);
    for (const char* bad : {"record:", "record:x", "record:123456", "Explosive"}) {
        EXPECT_THROW((void)Json(bad).get<Stratagem>(), std::exception) << bad;
    }
    // A core answer writes no new key; a faction answer its further targets and its cost change.
    const Json core = GameAction{action::UseStratagem{Stratagem::CommandReroll, UnitId{1}, std::size_t{0}}};
    EXPECT_FALSE(core.contains("also"));
    EXPECT_FALSE(core.contains("discount"));
    action::UseStratagem f{s, UnitId{3}, std::nullopt};
    f.also = {UnitId{4}};
    f.discount = RuleBlockRef{2, 0, 0};
    const GameAction g = f;
    EXPECT_EQ(Json(g).get<GameAction>(), g);
    const GameEvent used = event::StratagemUsed{Side::A, s, UnitId{3}, 0, 2, std::nullopt, "ENDLESS SWARM", {UnitId{4}},
                                                "Will of the Hive Mind"};
    EXPECT_EQ(Json(used).get<GameEvent>(), used);
    const GameEvent core_used = event::StratagemUsed{Side::A, Stratagem::Explosives, UnitId{3}, 1, 0};
    EXPECT_FALSE(Json(core_used).contains("name"));
    for (const GameEvent& e : {GameEvent{event::ModelHealed{"INFERNAL VIGOUR", UnitId{2}, ModelId{5}, 3}},
                               GameEvent{event::ModelReturned{"ENDLESS SWARM", UnitId{2}, ModelId{5}, Position{1, 2, 0},
                                                              0.0f, 1, false}}}) {
        EXPECT_EQ(Json(e).get<GameEvent>(), e);
    }
}

TEST(D151_Reader, TheStockStratagemsAndCostRulesAreAppliedByTheirRecords) {
    const GameState gs = build(with_stock_rules(small_battle({legionaries(), chaos_lord(50.0f)}, {termagants(), hive_tyrant()}),
                                                csm_with_sorcerer()));
    const auto status = [&gs](Side side, const std::string& name) {
        for (const InventoryRule& r : gs.army_rules->sides[side_index(side)].rules) {
            if (r.name == name) return r.status;
        }
        return RuleStatus::Engine;  // not listed
    };
    for (const std::string name : {"LET THE GALAXY BURN", "CONTEMPTUOUS DISREGARD", "ENDLESS IRE", "INFERNAL VIGOUR",
                                   "FLESHY CURSE", "WREATHED IN WARPFLAME", "Lord of Chaos"}) {
        EXPECT_EQ(status(Side::A, name), RuleStatus::Record) << name;
    }
    for (const std::string name : {"ADRENAL SURGE", "RAPID REGENERATION", "ENDLESS SWARM", "Will of the Hive Mind"}) {
        EXPECT_EQ(status(Side::B, name), RuleStatus::Record) << name;
    }
    // M150 (D-152) applies Bringers of Despair, Millennia of Experience and Overrun (D152_Reader); M151 (D-153) Black
    // Crusade (with a hand-written rule), Death Frenzy and Predatory Imperative (D153_Reader).
    EXPECT_EQ(status(Side::A, "BLACK CRUSADE"), RuleStatus::HandWritten);
    EXPECT_EQ(status(Side::B, "DEATH FRENZY"), RuleStatus::Record);
    EXPECT_EQ(status(Side::B, "PREDATORY IMPERATIVE"), RuleStatus::HandWritten);  // Hive Predators' option
    EXPECT_EQ(faction_stratagems(gs, Side::A).size(), 9u);
    EXPECT_EQ(faction_stratagems(gs, Side::B).size(), 6u);
    const Stratagem ire = stratagem_named(gs, Side::A, "ENDLESS IRE");
    EXPECT_EQ(stratagem_base_cost(gs, ire, std::nullopt), 2);
    EXPECT_EQ(faction_stratagem_record(gs, ire)->stratagem->when.on.front(), RecordTrigger::Destroyed);
}

TEST(D151_Reader, MalformedStratagemRecordsAreRefusedWithTheirReason) {
    const Json ire = read_json_file(repo_root() / "data/rules/chaos_chaos_space_marines/endless_ire.json");
    const auto refused = [](const Json& j, const std::string& needle) {
        try {
            (void)parse_rule_record(j, "test record");
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find(needle), std::string::npos) << e.what();
            return;
        }
        ADD_FAILURE() << "accepted; expected: " << needle;
    };
    Json j = ire;
    j.erase("cp");
    refused(j, "a stratagem has its CP cost");
    j = ire;
    j["target"]["units"]["side"] = "enemy";
    refused(j, "targets units of its player's army");
    j = ire;
    j["target"]["the_trigger_unit"] = true;
    refused(j, "the trigger's unit is a unit's moment's");
    j = ire;
    j["effects"][0]["when"] = Json{{"on", "command_phase"}};
    refused(j, "test record effect 1");
    j = ire;
    j["effects"][0]["do"] = Json::array({Json{{"cp", Json{{"stratagem_cost", -1}}}}});
    refused(j, "stratagem_targets");
}

// ==== 15.01: the limits on every stratagem ====

TEST(R15_01_UsingStratagems, NotEnoughCPTheSameStratagemTwiceABattleShockedUnitAndATargetOutsideItsFilterAreRefused) {
    Pair p = shoot_step(battle({legionaries(30.0f, true), sorcerer(50.0f)}, {termagants()}), Side::A, "Aspiring Champion",
                        "Termagants", 0);
    const Stratagem burn = stratagem_named(p.gs, Side::A, "LET THE GALAXY BURN");
    const action::UseStratagem on_legion{burn, p.unit, std::nullopt};
    EXPECT_TRUE(uses_of(p.gs, Side::A, burn).empty());
    EXPECT_EQ(refusal(p.gs, Side::A, on_legion), "15.01: Side A has 0 CP; LET THE GALAXY BURN costs 1CP");
    p.gs.command_points = {3, 0};
    const UnitId sorc = unit_with(p.gs, Side::A, "Sorcerer").id;
    const std::vector<action::UseStratagem> uses = uses_of(p.gs, Side::A, burn);
    ASSERT_EQ(uses.size(), 2u);  // each HERETIC ASTARTES unit not yet selected to shoot, in unit order
    EXPECT_EQ(uses[0].unit, p.unit);
    EXPECT_EQ(uses[1].unit, sorc);
    // A battle-shocked unit (01.07) and an enemy unit are refused.
    p.gs.find_unit(sorc)->battle_shocked = true;
    EXPECT_NE(refusal(p.gs, Side::A, action::UseStratagem{burn, sorc, std::nullopt}).find("01.07"), std::string::npos);
    EXPECT_EQ(uses_of(p.gs, Side::A, burn).size(), 1u);
    p.gs.find_unit(sorc)->battle_shocked = false;
    EXPECT_NE(refusal(p.gs, Side::A, action::UseStratagem{burn, p.target, std::nullopt}).find("15.01"), std::string::npos);
    // Further targets are a faction stratagem's "up to" only; a core stratagem takes none.
    action::UseStratagem two = on_legion;
    two.also = {sorc};
    EXPECT_FALSE(validate_action(p.gs, Side::A, two).ok());
    const auto events = paced(p.gs, on_legion);
    EXPECT_EQ(the_one<event::StratagemUsed>(events).cp_left, 2);
    EXPECT_EQ(p.gs.command_points[0], 2);
    // The same stratagem again in the phase, on another unit: refused (15.01).
    EXPECT_EQ(refusal(p.gs, Side::A, action::UseStratagem{burn, sorc, std::nullopt}),
              "15.01: Side A has already used LET THE GALAXY BURN this phase");
    EXPECT_TRUE(uses_of(p.gs, Side::A, burn).empty());
    // A unit targeted by a stratagem this phase can't be by another (15.01): Explosives at the Legionaries.
    EXPECT_NE(refusal(p.gs, Side::A, action::UseStratagem{Stratagem::Explosives, p.unit, std::nullopt})
                  .find("has already been targeted by a stratagem"),
              std::string::npos);
}

TEST(R15_01_UsingStratagems, ACoreStratagemUsedThisPhaseStillLeavesAFactionOneAndTheUnitIsAffected) {
    // 15.01: "the same Stratagem" only: Explosives used at the Sorcerer (GRENADES), Let the Galaxy Burn at the
    // Legionaries; the Sorcerer is then affected (15.01.02), so Let the Galaxy Burn can't target it.
    Pair p = shoot_step(battle({legionaries(30.0f, true), sorcerer(50.0f)}, {termagants()}), Side::A, "Aspiring Champion",
                        "Termagants", 3, 4.0f);
    const UnitId sorc = unit_with(p.gs, Side::A, "Sorcerer").id;
    p.gs.find_unit(sorc)->models.front().position = Position{in(14.0f), in(26.0f), 0.0f};  // the Termagants within 8"
    const Stratagem burn = stratagem_named(p.gs, Side::A, "LET THE GALAXY BURN");
    ASSERT_TRUE(validate_action(p.gs, Side::A, action::UseStratagem{Stratagem::Explosives, sorc, std::nullopt}).ok())
        << refusal(p.gs, Side::A, action::UseStratagem{Stratagem::Explosives, sorc, std::nullopt});
    // The Shoot decision lists Explosives first, then the faction stratagems (D-151).
    const std::vector<GameAction> legal = legal_actions(p.gs, Side::A);
    const auto first_faction = std::find_if(legal.begin(), legal.end(), [burn](const GameAction& a) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        return u != nullptr && u->stratagem == burn;
    });
    const auto first_explosives = std::find_if(legal.begin(), legal.end(), [](const GameAction& a) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        return u != nullptr && u->stratagem == Stratagem::Explosives;
    });
    EXPECT_LT(first_explosives - legal.begin(), first_faction - legal.begin());
    paced(p.gs, action::UseStratagem{Stratagem::Explosives, sorc, std::nullopt});
    // Explosives' own steps run (its model and enemy unit, its roll); declined back to the Shoot decision.
    drive(p.gs, [](const GameState& gs) { return deciding<decision::Shoot>(gs, Side::A); });
    EXPECT_NE(refusal(p.gs, Side::A, action::UseStratagem{burn, sorc, std::nullopt}).find("already been targeted"),
              std::string::npos);
    EXPECT_TRUE(refusal(p.gs, Side::A, action::UseStratagem{burn, p.unit, std::nullopt}).empty());
}

TEST(R15_01_02_AffectedByAStratagem, EachUnitSelectedAsItsTargetIsAffected) {
    // Endless Swarm at two Termagants units within Synapse range: each is its target ("your unit", app 15.01.03), each
    // rolls its D3+3 and returns its own models, and neither can be targeted by another stratagem this phase.
    GameState gs = build(first_turn(battle({legionaries()}, {termagants(10.0f), termagants(30.0f), hive_tyrant()}), Side::B));
    std::vector<UnitId> gants;
    for (Unit& u : gs.units) {
        if (u.side != Side::B || u.name != "Termagants") continue;
        gants.push_back(u.id);
        row_at(u, gants.size() == 1 ? 10.0f : 20.0f, 30.0f, -1);
        u.destroyed_models.push_back(u.models.back());
        u.models.pop_back();
    }
    ASSERT_EQ(gants.size(), 2u);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 16, 34, -1);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::B); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {0, 1};
          });
    const Stratagem swarm = stratagem_named(gs, Side::B, "ENDLESS SWARM");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::B, swarm, true);
    ASSERT_EQ(uses.size(), 3u);  // each alone, then both (each within Synapse range)
    EXPECT_EQ(uses[0].unit, gants[0]);
    EXPECT_EQ(uses[1].unit, gants[1]);
    EXPECT_EQ(uses[2].unit, gants[0]);
    EXPECT_EQ(uses[2].also, (std::vector<UnitId>{gants[1]}));
    const auto events = paced(gs, uses[2]);
    EXPECT_EQ(the_one<event::StratagemUsed>(events).also, (std::vector<UnitId>{gants[1]}));
    for (const UnitId g : gants) EXPECT_NE(std::find(gs.stratagems[1].targeted_this_phase.begin(), gs.stratagems[1].targeted_this_phase.end(), g), gs.stratagems[1].targeted_this_phase.end());
    for (const UnitId g : gants) {
        ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
        EXPECT_EQ(roll_dice_info(gs)->unit, g);
        roll(gs, {1});
        ASSERT_TRUE(deciding<decision::ReturnModel>(gs, Side::B));
        EXPECT_EQ(std::get<decision::ReturnModel>(gs.pending->kind).unit, g);
        paced(gs, legal_actions(gs, Side::B)[1]);  // its one destroyed model returns
        EXPECT_EQ(gs.find_unit(g)->models.size(), 10u);
    }
    EXPECT_FALSE(deciding<decision::ReturnModel>(gs, Side::B));
}

// ==== Let the Galaxy Burn (Veterans of the Long War): your Shooting phase, a unit not selected to shoot ====

TEST(AR_LetTheGalaxyBurn, ItsRangedWeaponsIgnoreCoverAndItsTorrentWeaponsMakeSixAttacks) {
    Pair p = shoot_step(battle({legionaries(30.0f, true)}, {termagants()}), Side::A, "Aspiring Champion", "Termagants", 1,
                        4.0f);
    const Stratagem burn = stratagem_named(p.gs, Side::A, "LET THE GALAXY BURN");
    const UnitId legion = p.unit;
    const UnitId gants = p.target;
    const auto flamer_batch = [legion, gants](const GameState& gs) {
        const Model& flamer = model_of(*const_cast<GameState&>(gs).find_unit(legion), "Legionary w/ other weapon");
        const WeaponSelection sel = select_weapon_target(gs, flamer.id, weapon_index(flamer, "Flamer"), 0, gants);
        return gather_attack_batches(gs, std::vector<WeaponSelection>{sel}, kShooting).at(0);
    };
    EXPECT_FALSE(flamer_batch(p.gs).random_attacks.empty());  // D6 attacks
    const std::vector<action::UseStratagem> uses = uses_of(p.gs, Side::A, burn);
    ASSERT_EQ(uses.size(), 1u);
    EXPECT_EQ(uses.front().unit, legion);
    const auto events = paced(p.gs, uses.front());
    const event::StratagemUsed used = the_one<event::StratagemUsed>(events);
    EXPECT_EQ(used.name, "LET THE GALAXY BURN");
    EXPECT_EQ(used.cost, 1);
    EXPECT_EQ(used.cp_left, 0);
    EXPECT_TRUE(deciding<decision::Shoot>(p.gs, Side::A));  // no step: the Shoot decision again
    EXPECT_EQ(flamer_batch(p.gs).attack_dice, 6);           // A 6 instead of D6
    EXPECT_TRUE(flamer_batch(p.gs).random_attacks.empty());
    const Unit& u = *p.gs.find_unit(legion);
    const Model& champion = u.models.front();
    EXPECT_TRUE(weapon_abilities(p.gs, u, champion, weapon_of(champion, "Boltgun")).has<ability::IgnoresCover>());
    EXPECT_FALSE(weapon_abilities(p.gs, u, champion, weapon_of(champion, "Close combat weapon")).has<ability::IgnoresCover>());
    // Until the end of the phase.
    drive(p.gs, [](const GameState& gs) { return phase_of(gs.flow.stage) == Phase::Charge; });
    EXPECT_TRUE(entries(p.gs, "LET THE GALAXY BURN").empty());
}

TEST(AR_LetTheGalaxyBurn, AUnitSelectedToShootThisPhaseIsNotItsTarget) {
    Pair p = shoot_step(battle({legionaries(30.0f, true)}, {termagants()}), Side::A, "Aspiring Champion", "Termagants", 2,
                        4.0f);
    const Stratagem burn = stratagem_named(p.gs, Side::A, "LET THE GALAXY BURN");
    p.gs.find_unit(p.unit)->phase_flags.selected_to_shoot = true;
    EXPECT_TRUE(uses_of(p.gs, Side::A, burn).empty());
    EXPECT_NE(refusal(p.gs, Side::A, action::UseStratagem{burn, p.unit, std::nullopt}).find("selected to shoot"),
              std::string::npos);
}

// ==== Wreathed in Warpflame (Cabal of Chaos): a HERETIC ASTARTES PSYKER unit selected to shoot ====

TEST(AR_WreathedInWarpflame, APsykerUnitSelectedToShootGainsIgnoresCoverForThePhase) {
    Pair p = shoot_step(battle({sorcerer(30.0f), legionaries(10.0f)}, {termagants()}), Side::A, "Sorcerer", "Termagants", 1);
    const Stratagem flame = stratagem_named(p.gs, Side::A, "WREATHED IN WARPFLAME");
    EXPECT_FALSE(validate_action(p.gs, Side::A, action::UseStratagem{flame, p.unit, std::nullopt}).ok());  // not yet
    paced(p.gs, fire(p.gs, p.unit, "Bolt pistol", p.target));
    ASSERT_TRUE(window_at(p.gs, WindowTiming::AfterSelectedToShoot, Side::A)) << describe(p.gs, *p.gs.pending);
    const std::vector<action::UseStratagem> uses = uses_of(p.gs, Side::A, flame);
    ASSERT_EQ(uses.size(), 1u);  // the unit selected to shoot (its WHEN's unit), not the Legionaries
    EXPECT_EQ(uses.front().unit, p.unit);
    EXPECT_EQ(legal_actions(p.gs, Side::A).front(), GameAction{action::DeclineStratagems{}});
    paced(p.gs, uses.front());
    const Unit& u = *p.gs.find_unit(p.unit);
    const Model& m = u.models.front();
    EXPECT_TRUE(weapon_abilities(p.gs, u, m, weapon_of(m, "Bolt pistol")).has<ability::IgnoresCover>());
    ASSERT_EQ(entries(p.gs, "WREATHED IN WARPFLAME").size(), 1u);
    EXPECT_EQ(entries(p.gs, "WREATHED IN WARPFLAME").front().until, RuleLifetime::Phase);
}

// ==== Fleshy Curse (Cabal of Chaos): start of your Shooting phase, a D6 table, a psychic attack (22.03) ====

TEST(AR_FleshyCurse, SelectsAVisibleEnemyWithin12AndRollsOnItsTable) {
    for (const int face : {1, 3, 5}) {
        SCOPED_TRACE(face);
        GameState gs = build(battle({sorcerer(30.0f)}, {termagants(), genestealers()}));
        Unit& g = unit_with(gs, Side::B, "Termagants");
        const UnitId gants = g.id;
        row_at(g, 20, 30, +1);
        row_below(unit_with(gs, Side::A, "Sorcerer"), g.models.front(), 6.0f);
        row_at(unit_with(gs, Side::B, "Genestealer"), 50, 42, -1);  // more than 12" away
        start_game_paced(gs);
        drive(gs, [](const GameState& x) { return window_at(x, WindowTiming::StartOfPhase, Side::A); },
              [](GameState& x) {
                  if (phase_of(x.flow.stage) == Phase::Movement) x.command_points = {1, 0};
              });
        ASSERT_EQ(gs.flow.stage, Stage::StartOfShootingPhase);
        const Stratagem curse = stratagem_named(gs, Side::A, "FLESHY CURSE");
        const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, curse);
        ASSERT_EQ(uses.size(), 1u);
        paced(gs, uses.front());
        ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << describe(gs, *gs.pending);
        EXPECT_EQ(std::get<decision::SelectRuleTargets>(gs.pending->kind).candidates, (std::vector<UnitId>{gants}));
        paced(gs, action::SelectRuleTargets{{gants}});
        ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
        EXPECT_EQ(roll_dice_info(gs)->dice, 1);
        const auto rolled = roll(gs, {face});
        EXPECT_EQ(events_of<event::RuleDiceRolled>(rolled).front().dice, (std::vector<int>{face}));
        int owed = 1;
        if (face != 1) {
            ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
            EXPECT_EQ(roll_dice_info(gs)->expression, face <= 4 ? "D3" : "2D3");
            roll(gs, face <= 4 ? std::vector<int>{6} : std::vector<int>{6, 6});  // D3: 3 each
            owed = face <= 4 ? 3 : 6;
        }
        ASSERT_TRUE(deciding<decision::OrderCasualties>(gs, Side::B)) << describe(gs, *gs.pending);
        const auto inflicted = paced(gs, in_unit_order(gs));
        EXPECT_EQ(the_one<event::MortalWoundsInflicted>(inflicted).result.models_destroyed, owed);  // W1 each
    }
}

TEST(R22_03_PsychicAbilities, FleshyCursesMortalWoundsAreAPsychicAttack) {
    const RuleRecord r = parse_rule_record(
        read_json_file(repo_root() / "data/rules/chaos_chaos_space_marines/fleshy_curse.json"), "fleshy_curse");
    const auto& table = std::get<RecordRollStep>(r.effects[0].steps[1]).table;
    ASSERT_EQ(table.size(), 3u);
    for (const RecordTableRow& row : table) {
        ASSERT_TRUE(row.mortal_wounds.has_value());  // M159 (D-165): a row may hold blocks or nothing instead
        EXPECT_TRUE(row.mortal_wounds->psychic);
    }
    EXPECT_EQ(table[1].from, 2);
    EXPECT_EQ(table[1].to, 4);
    EXPECT_EQ(table[2].mortal_wounds->amount, parse_dice_expr("2D3"));
    // A table that misses a face, or repeats one, is refused.
    Json j = r.json;
    j["effects"][0]["do"][1]["roll"]["table"][2]["from"] = 6;
    EXPECT_THROW((void)parse_rule_record(j, "fleshy_curse"), DataError);
    j["effects"][0]["do"][1]["roll"]["table"][2]["from"] = 4;
    EXPECT_THROW((void)parse_rule_record(j, "fleshy_curse"), DataError);
}

TEST(R22_03_PsychicAbilities, FeelNoPainAgainstPsychicAttacksAppliesToFleshyCurse) {
    GameState gs = build(battle({sorcerer(30.0f)}, {termagants()}));
    Unit& g = unit_with(gs, Side::B, "Termagants");
    const UnitId gants = g.id;
    row_at(g, 20, 30, +1);
    g.abilities.push_back(make_ability_text("Feel No Pain 5+ against psychic attacks", "Test only (M149, D-151)."));
    row_below(unit_with(gs, Side::A, "Sorcerer"), g.models.front(), 6.0f);
    start_game_paced(gs);
    drive(gs, [](const GameState& x) { return window_at(x, WindowTiming::StartOfPhase, Side::A); },
          [](GameState& x) {
              if (phase_of(x.flow.stage) == Phase::Movement) x.command_points = {1, 0};
          });
    paced(gs, uses_of(gs, Side::A, stratagem_named(gs, Side::A, "FLESHY CURSE")).front());
    paced(gs, action::SelectRuleTargets{{gants}});
    roll(gs, {1});  // one mortal wound
    paced(gs, in_unit_order(gs));
    ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
    EXPECT_EQ(roll_dice_info(gs)->roll, RollKind::FeelNoPain);
    const auto rolled = roll(gs, {5});
    EXPECT_TRUE(events_of<event::ModelDestroyed>(rolled).empty());  // ignored
}

// ==== Contemptuous Disregard and Rapid Regeneration: just after an enemy unit has selected its targets ====

TEST(AR_ContemptuousDisregard, TheAttacksAtItsTargetWorsenAPBy1UntilTheAttackingUnitHasFinished) {
    Pair p = shoot_step(battle({legionaries()}, {hive_tyrant()}), Side::B, "Hive Tyrant", "Aspiring Champion", 1);
    const Stratagem disregard = stratagem_named(p.gs, Side::A, "CONTEMPTUOUS DISREGARD");
    const UnitId tyrant = p.unit;
    const UnitId legion = p.target;
    const auto ap = [tyrant, legion](const GameState& gs) {
        return attack_profile(gs, gs.find_unit(tyrant)->models.front(), "Heavy venom cannon", *gs.find_unit(legion), kShooting)
            .armour_penetration;
    };
    const int before = ap(p.gs);
    paced(p.gs, fire(p.gs, tyrant, "Heavy venom cannon", legion));
    decline_until(p.gs, [](const GameState& gs) { return window_at(gs, WindowTiming::AfterTargetsSelected, Side::A); });
    ASSERT_TRUE(window_at(p.gs, WindowTiming::AfterTargetsSelected, Side::A)) << describe(p.gs, *p.gs.pending);
    EXPECT_TRUE(p.gs.flow.deferred_shooting.has_value());  // the attacks wait
    const std::vector<action::UseStratagem> uses = uses_of(p.gs, Side::A, disregard);
    ASSERT_EQ(uses.size(), 1u);
    EXPECT_EQ(uses.front().unit, legion);
    paced(p.gs, uses.front());
    EXPECT_EQ(ap(p.gs), before + 1) << before;  // AP -2 worsened to -1
    ASSERT_EQ(entries(p.gs, "CONTEMPTUOUS DISREGARD").size(), 1u);
    EXPECT_EQ(entries(p.gs, "CONTEMPTUOUS DISREGARD").front().until, RuleLifetime::Attacks);
    drive(p.gs, [](const GameState& gs) { return deciding<decision::Shoot>(gs, Side::B); });
    EXPECT_TRUE(entries(p.gs, "CONTEMPTUOUS DISREGARD").empty());  // the attacking unit has finished
    EXPECT_EQ(ap(p.gs), before);
}

TEST(AR_ContemptuousDisregard, OnlyAUnitTheAttacksTargetIsItsTarget) {
    Pair p = shoot_step(battle({legionaries(), chaos_lord(50.0f)}, {hive_tyrant()}), Side::B, "Hive Tyrant",
                        "Aspiring Champion", 1);
    const Stratagem disregard = stratagem_named(p.gs, Side::A, "CONTEMPTUOUS DISREGARD");
    paced(p.gs, fire(p.gs, p.unit, "Heavy venom cannon", p.target));
    decline_until(p.gs, [](const GameState& gs) { return window_at(gs, WindowTiming::AfterTargetsSelected, Side::A); });
    ASSERT_TRUE(window_at(p.gs, WindowTiming::AfterTargetsSelected, Side::A));
    const UnitId lord = unit_with(p.gs, Side::A, "Chaos Lord").id;
    EXPECT_NE(refusal(p.gs, Side::A, action::UseStratagem{disregard, lord, std::nullopt}).find("TARGET"), std::string::npos);
    for (const action::UseStratagem& u : uses_of(p.gs, Side::A, disregard)) EXPECT_EQ(u.unit, p.target);
}

TEST(AR_RapidRegeneration, FeelNoPain6PlusOr5PlusWithinSynapseRangeUntilTheEndOfThePhase) {
    for (const bool synapse : {false, true}) {
        SCOPED_TRACE(synapse);
        Pair p = shoot_step(battle({legionaries()}, {termagants(), hive_tyrant()}), Side::A, "Aspiring Champion",
                            "Termagants", 1);
        Unit& tyrant = unit_with(p.gs, Side::B, "Hive Tyrant");
        const Model& gant = p.gs.find_unit(p.target)->models.back();
        if (synapse) {
            tyrant.models.front().position = Position{gant.position.x + in(3.0f), gant.position.y + in(3.0f), 0.0f};
        } else {
            row_at(tyrant, 55, 42, -1);
        }
        const Stratagem regen = stratagem_named(p.gs, Side::B, "RAPID REGENERATION");
        EXPECT_EQ(fnp(p.gs, p.target), std::nullopt);
        paced(p.gs, fire(p.gs, p.unit, "Boltgun", p.target));
        decline_until(p.gs, [](const GameState& gs) { return window_at(gs, WindowTiming::AfterTargetsSelected, Side::B); });
        ASSERT_TRUE(window_at(p.gs, WindowTiming::AfterTargetsSelected, Side::B)) << describe(p.gs, *p.gs.pending);
        const std::vector<action::UseStratagem> uses = uses_of(p.gs, Side::B, regen, true);
        ASSERT_EQ(uses.size(), 1u);
        paced(p.gs, uses.front());
        EXPECT_EQ(fnp(p.gs, p.target), std::optional<int>(synapse ? 5 : 6));
        drive(p.gs, [](const GameState& gs) { return phase_of(gs.flow.stage) == Phase::Charge; });
        EXPECT_EQ(fnp(p.gs, p.target), std::nullopt);  // until the end of the phase
    }
}

// ==== Endless Ire (Veterans of the Long War): just after your focus of hatred is destroyed ====

TEST(AR_EndlessIre, TheFocusDestroyedACharacterUnitSelectsANewFocusWithin12AndVisible) {
    Json scenario = battle({legionaries(), chaos_lord(50.0f)}, {termagants(), genestealers()});
    add_test_record(scenario, Side::A, "d150_psychic_bolt", {"Legionaries"});
    GameState gs = build(std::move(scenario));
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::SelectRuleTargets>(g, Side::A); });
    Unit& g = unit_with(gs, Side::B, "Termagants");
    g.models.resize(1);
    const UnitId gants = g.id;
    const UnitId stealers = unit_with(gs, Side::B, "Genestealer").id;
    paced(gs, action::SelectRuleTargets{{gants}});  // the focus of hatred
    // The Chaos Lord 8" from the Genestealers.
    Unit& st = *gs.find_unit(stealers);
    row_at(st, 40, 30, +1);
    row_below(unit_with(gs, Side::A, "Chaos Lord"), st.models.front(), 8.0f);
    const UnitId lord = unit_with(gs, Side::A, "Chaos Lord").id;
    drive(gs, [](const GameState& x) { return window_at(x, WindowTiming::StartOfPhase, Side::A); });
    gs.command_points = {2, 0};
    paced(gs, action::UseRule{record_index(gs, "Psychic Bolt"), 0, 0, {}, unit_with(gs, Side::A, "Aspiring Champion").id});
    paced(gs, action::SelectRuleTargets{{gants}});
    roll(gs, {1});
    paced(gs, in_unit_order(gs));
    ASSERT_TRUE(window_at(gs, WindowTiming::AfterDestroyed, Side::A)) << describe(gs, *gs.pending);
    const Stratagem ire = stratagem_named(gs, Side::A, "ENDLESS IRE");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, ire);
    ASSERT_EQ(uses.size(), 2u);  // the Chaos Lord (a CHARACTER unit): 2CP, or 1CP with its Lord of Chaos
    EXPECT_EQ(uses[0].unit, lord);
    EXPECT_FALSE(uses[0].discount.has_value());
    EXPECT_EQ(uses[1].unit, lord);
    ASSERT_TRUE(uses[1].discount.has_value());
    EXPECT_NE(refusal(gs, Side::A, action::UseStratagem{ire, unit_with(gs, Side::A, "Aspiring Champion").id, std::nullopt})
                  .find("TARGET"),
              std::string::npos);
    paced(gs, uses[0]);
    EXPECT_EQ(gs.command_points[0], 0);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_EQ(std::get<decision::SelectRuleTargets>(gs.pending->kind).candidates, (std::vector<UnitId>{stealers}));
    paced(gs, action::SelectRuleTargets{{stealers}});
    const std::vector<ActiveRuleEffect> e = entries(gs, "ENDLESS IRE");
    ASSERT_EQ(e.size(), 1u);
    EXPECT_EQ(e.front().name, "focus");
    EXPECT_EQ(e.front().selected, (std::vector<UnitId>{stealers}));
    EXPECT_EQ(e.front().until, RuleLifetime::UntilYourNextCommandPhase);
    // Focus of Hatred's re-roll reads the new focus: a HERETIC ASTARTES model's attacks at the Genestealers.
    const Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    EXPECT_FALSE(attack_profile(gs, legion.models.front(), "Boltgun", *gs.find_unit(stealers), kShooting).roll_rules.empty());
}

// ==== Infernal Vigour (Cabal of Chaos) and app 02.02.04 ====

TEST(AR_InfernalVigour, InYourCommandPhaseAPsykerUnitHealsD3Plus1Wounds) {
    GameState gs = build(battle({sorcerer(30.0f), legionaries(10.0f)}, {termagants()}));
    Unit& s = unit_with(gs, Side::A, "Sorcerer");
    const int w = s.models.front().wounds_remaining;
    s.models.front().wounds_remaining = 1;
    const UnitId sid = s.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::A); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {1, 0};
          });
    const Stratagem vigour = stratagem_named(gs, Side::A, "INFERNAL VIGOUR");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::A, vigour);
    ASSERT_EQ(uses.size(), 1u);  // the Sorcerer (PSYKER); the Legionaries are not its TARGET
    EXPECT_EQ(uses.front().unit, sid);
    EXPECT_NE(refusal(gs, Side::A, action::UseStratagem{vigour, unit_with(gs, Side::A, "Aspiring Champion").id, std::nullopt})
                  .find("TARGET"),
              std::string::npos);
    paced(gs, uses.front());
    ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3+1");
    const auto events = roll(gs, {6});  // D3: 3, so 4 wounds; the Sorcerer has lost w-1: the excess is lost
    EXPECT_FALSE(events_of<event::ModelHealed>(events).empty());
    EXPECT_EQ(gs.find_unit(sid)->models.front().wounds_remaining, std::min(w, 5));
    EXPECT_FALSE(deciding<decision::ReturnModel>(gs, Side::A));  // a CHARACTER model is not revived
}

TEST(R02_02_04_Healing, EachWoundToAModelOfItsPlayersPickThenADestroyedModelRevivesWithOneWound) {
    Json scenario = battle({legionaries()}, {termagants()});
    add_test_record(scenario, Side::A, "d151_mend", {});
    GameState gs = build(std::move(scenario));
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    const UnitId lid = legion.id;
    const int w = legion.models[1].wounds_remaining;
    ASSERT_EQ(w, 2);
    legion.models[1].wounds_remaining = 1;
    legion.models[2].wounds_remaining = 1;
    const ModelId lost = legion.models[4].id;
    legion.destroyed_models.push_back(legion.models[4]);
    legion.models.erase(legion.models.begin() + 4);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::A); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {1, 0};
          });
    const Stratagem mend = stratagem_named(gs, Side::A, "d151_mend");
    paced(gs, action::UseStratagem{mend, lid, std::nullopt});
    // Two models have lost wounds: its player picks.
    ASSERT_TRUE(deciding<decision::HealWound>(gs, Side::A)) << describe(gs, *gs.pending);
    const auto d = std::get<decision::HealWound>(gs.pending->kind);
    EXPECT_EQ(d.models.size(), 2u);
    EXPECT_NE(refusal(gs, Side::A, action::HealWound{gs.find_unit(lid)->models[0].id}).find("02.02.04"), std::string::npos);
    const auto healed = paced(gs, action::HealWound{d.models.front()});
    // One left wounded: healed without a pick; then a destroyed model (not a CHARACTER) is revived with 1 wound.
    EXPECT_EQ(events_of<event::ModelHealed>(healed).size(), 2u);
    ASSERT_TRUE(deciding<decision::ReturnModel>(gs, Side::A)) << describe(gs, *gs.pending);
    const auto r = std::get<decision::ReturnModel>(gs.pending->kind);
    EXPECT_TRUE(r.revive);
    EXPECT_FALSE(r.optional);
    EXPECT_EQ(r.models, (std::vector<ModelId>{lost}));
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_FALSE(legal.empty());
    EXPECT_FALSE(std::holds_alternative<action::StopReturningModels>(legal.front()));  // a heal is not "up to"
    EXPECT_FALSE(validate_action(gs, Side::A, action::StopReturningModels{}).ok());
    const auto events = paced(gs, legal.front());
    const event::ModelReturned back = the_one<event::ModelReturned>(events);
    EXPECT_TRUE(back.revived);
    EXPECT_EQ(back.wounds_remaining, 1);
    EXPECT_EQ(gs.find_unit(lid)->models.size(), 5u);
    EXPECT_TRUE(gs.find_unit(lid)->destroyed_models.empty());
    for (const Model& m : gs.find_unit(lid)->models) {
        if (m.id != lost) EXPECT_EQ(m.wounds_remaining, w);
    }
}

TEST(R02_02_04_Healing, AModelDestroyedIsKeptOnlyWhileItsSideHasAHealingRule) {
    // Without a heal record (army rules off, or no heal on the side), a destroyed model is not kept: older states and
    // saves are as before.
    for (const bool heal : {false, true}) {
        SCOPED_TRACE(heal);
        // Side B's Endless Swarm (Invasion Fleet) is a heal; without it, B has none.
        Json scenario = battle({legionaries()}, {termagants()});
        if (!heal) scenario = without_records(std::move(scenario), {"ENDLESS SWARM"});
        GameState gs = build(std::move(scenario));
        Pair p{gs, unit_with(gs, Side::A, "Aspiring Champion").id, unit_with(gs, Side::B, "Termagants").id};
        Unit& legion = *p.gs.find_unit(p.unit);
        row_at(*p.gs.find_unit(p.target), 20, 30, +1);
        row_below(legion, p.gs.find_unit(p.target)->models.front(), 8.0f);
        start_game_paced(p.gs);
        drive(p.gs, [](const GameState& x) { return deciding<decision::Shoot>(x, Side::A); });
        p.gs.command_points = {0, 0};
        paced(p.gs, fire(p.gs, p.unit, "Boltgun", p.target));
        drive(p.gs, [](const GameState& x) { return deciding<decision::Shoot>(x, Side::A); },
              [](GameState& x) {
                  if (roll_pending(x)) {
                      const auto& r = std::get<decision::RollDice>(x.pending->kind);
                      ScriptedDice six{std::vector<int>(static_cast<std::size_t>(roll_dice_info(x)->dice), r.roll == RollKind::Save ? 1 : 6)};
                      apply_action_paced(x, x.pending->side, action::RollDice{r.roll, r.unit}, six);
                  }
              });
        const Unit& gants = *p.gs.find_unit(p.target);
        EXPECT_LT(gants.models.size(), 10u);
        EXPECT_EQ(gants.destroyed_models.empty(), !heal);
        if (heal) EXPECT_EQ(gants.models.size() + gants.destroyed_models.size(), 10u);
    }
}

// ==== Endless Swarm (Invasion Fleet) and app 01.02.03 ====

namespace {

// Side B's Command phase (B first): the Termagants (10) with 6 models destroyed, the Hive Tyrant near (Synapse) or far.
GameState swarm_window(bool synapse = true) {
    GameState gs = build(first_turn(battle({legionaries()}, {termagants(), hive_tyrant()}), Side::B));
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(gants, 20, 30, -1);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), synapse ? 20.0f : 55.0f, synapse ? 36.0f : 42.0f, -1);
    for (int i = 0; i < 6; ++i) {
        gants.destroyed_models.push_back(gants.models.back());
        gants.models.pop_back();
    }
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::B); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {0, 1};
              if (roll_pending(g) && roll_dice_info(g)->roll == RollKind::BattleShock) {  // passed (below half-strength)
                  const auto& r = std::get<decision::RollDice>(g.pending->kind);
                  ScriptedDice sixes{std::vector<int>(static_cast<std::size_t>(roll_dice_info(g)->dice), 6)};
                  apply_action_paced(g, g.pending->side, action::RollDice{r.roll, r.unit}, sixes);
              }
          });
    return gs;
}

}  // namespace

TEST(AR_EndlessSwarm, ReturnsUpToD3Plus3DestroyedModelsSetUpInCoherency) {
    GameState gs = swarm_window();
    const Stratagem swarm = stratagem_named(gs, Side::B, "ENDLESS SWARM");
    const UnitId gid = unit_with(gs, Side::B, "Termagants").id;
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::B, swarm, true);
    ASSERT_EQ(uses.size(), 1u) << refusal(gs, Side::B, action::UseStratagem{swarm, gid, std::nullopt});
    paced(gs, uses.front());
    ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3+3");
    roll(gs, {1});  // D3: 1, so up to 4
    ASSERT_TRUE(deciding<decision::ReturnModel>(gs, Side::B)) << describe(gs, *gs.pending);
    const auto d = std::get<decision::ReturnModel>(gs.pending->kind);
    EXPECT_TRUE(d.optional);
    EXPECT_FALSE(d.revive);
    EXPECT_EQ(d.models.size(), 6u);
    const std::vector<GameAction> legal = legal_actions(gs, Side::B);
    ASSERT_GE(legal.size(), 2u);
    EXPECT_EQ(legal.front(), GameAction{action::StopReturningModels{}});
    // App 01.02.03: in coherency with the models that started the phase on the battlefield; wholly on the battlefield.
    const Model& anchor = gs.find_unit(gid)->models.front();
    EXPECT_NE(refusal(gs, Side::B,
                      action::ReturnModel{d.models.front(), Position{anchor.position.x + in(10.0f), anchor.position.y, 0.0f},
                                          0.0f})
                  .find("01.02.03"),
              std::string::npos);
    EXPECT_NE(refusal(gs, Side::B, action::ReturnModel{d.models.front(), Position{0.0f, 0.0f, 0.0f}, 0.0f}).find("03.02"),
              std::string::npos);
    const auto events = paced(gs, legal[1]);
    const event::ModelReturned back = the_one<event::ModelReturned>(events);
    EXPECT_FALSE(back.revived);
    EXPECT_EQ(back.wounds_remaining, 1);  // its full W
    EXPECT_EQ(gs.find_unit(gid)->models.size(), 5u);
    paced(gs, legal_actions(gs, Side::B)[1]);
    EXPECT_EQ(gs.find_unit(gid)->models.size(), 6u);
    paced(gs, action::StopReturningModels{});  // "up to": no more
    EXPECT_FALSE(deciding<decision::ReturnModel>(gs, Side::B));
    EXPECT_EQ(gs.find_unit(gid)->destroyed_models.size(), 4u);
}

TEST(R01_02_03_ReturningModels, NeverBeyondStartingStrength) {
    GameState gs = swarm_window(false);
    const Stratagem swarm = stratagem_named(gs, Side::B, "ENDLESS SWARM");
    const UnitId gid = unit_with(gs, Side::B, "Termagants").id;
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::B, swarm);
    ASSERT_EQ(uses.size(), 1u) << refusal(gs, Side::B, action::UseStratagem{swarm, gid, std::nullopt});  // one unit
    paced(gs, uses.front());
    roll(gs, {6});  // D3: 3, so up to 6
    for (int i = 0; i < 6; ++i) {
        ASSERT_TRUE(deciding<decision::ReturnModel>(gs, Side::B)) << i;
        paced(gs, legal_actions(gs, Side::B)[1]);
    }
    EXPECT_EQ(gs.find_unit(gid)->models.size(), 10u);  // its starting strength
    EXPECT_TRUE(gs.find_unit(gid)->destroyed_models.empty());
    EXPECT_FALSE(deciding<decision::ReturnModel>(gs, Side::B));
}

TEST(AR_EndlessSwarm, UpToTwoUnitsWithinSynapseRangeOrOneOther) {
    GameState gs = build(first_turn(battle({legionaries()}, {termagants(10.0f), termagants(30.0f), hive_tyrant()}), Side::B));
    std::vector<UnitId> gants;
    for (Unit& u : gs.units) {
        if (u.side != Side::B || u.name != "Termagants") continue;
        gants.push_back(u.id);
        row_at(u, gants.size() == 1 ? 10.0f : 20.0f, 30.0f, -1);
    }
    ASSERT_EQ(gants.size(), 2u);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 16, 34, -1);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::B); },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Command) g.command_points = {0, 1};
          });
    const Stratagem swarm = stratagem_named(gs, Side::B, "ENDLESS SWARM");
    EXPECT_EQ(uses_of(gs, Side::B, swarm, true).size(), 3u);
    // Moved out of Synapse range, a unit is targeted alone.
    for (Model& m : gs.find_unit(gants[1])->models) m.position.x += in(30.0f);
    action::UseStratagem both{swarm, gants[0], std::nullopt};
    both.also = {gants[1]};
    EXPECT_NE(refusal(gs, Side::B, both).find("Synapse"), std::string::npos) << refusal(gs, Side::B, both);
    EXPECT_EQ(uses_of(gs, Side::B, swarm, true).size(), 2u);
    action::UseStratagem three = both;
    three.also = {gants[1], gants[1]};
    EXPECT_FALSE(validate_action(gs, Side::B, three).ok());
}

// ==== Adrenal Surge (Invasion Fleet): the Fight phase, units eligible to fight ====

TEST(AR_AdrenalSurge, AtTheStartOfTheFightPhaseItsUnitsScoreCriticalHitsOn5Plus) {
    GameState gs = build(battle({legionaries()}, {genestealers(), hive_tyrant()}));
    Unit& legion = unit_with(gs, Side::A, "Aspiring Champion");
    Unit& st = unit_with(gs, Side::B, "Genestealer");
    row_at(legion, 20, 30, +1);
    row_below(st, legion.models.front(), 1.0f);
    row_at(unit_with(gs, Side::B, "Hive Tyrant"), 50, 42, -1);
    const UnitId stealers = st.id;
    const UnitId lid = legion.id;
    const UnitId tyrant = unit_with(gs, Side::B, "Hive Tyrant").id;
    start_game_paced(gs);
    drive(gs,
          [](const GameState& g) {
              return window_at(g, WindowTiming::StartOfPhase, Side::B) && g.flow.stage == Stage::StartOfFightPhase;
          },
          [](GameState& g) {
              if (phase_of(g.flow.stage) == Phase::Charge) g.command_points = {0, 2};
          });
    const Stratagem surge = stratagem_named(gs, Side::B, "ADRENAL SURGE");
    const std::vector<action::UseStratagem> uses = uses_of(gs, Side::B, surge);
    ASSERT_EQ(uses.size(), 1u);  // the Genestealers (engaged: eligible to fight); the Hive Tyrant is not
    EXPECT_EQ(uses.front().unit, stealers);
    EXPECT_NE(refusal(gs, Side::B, action::UseStratagem{surge, tyrant, std::nullopt}).find("TARGET"), std::string::npos);
    const AttackContext fighting{AttackType::Fighting};
    EXPECT_EQ(attack_profile(gs, gs.find_unit(stealers)->models.front(), "Genestealers claws and talons", *gs.find_unit(lid),
                             fighting)
                  .critical_hit_on,
              6);
    paced(gs, uses.front());
    EXPECT_EQ(gs.command_points[1], 0);
    EXPECT_EQ(attack_profile(gs, gs.find_unit(stealers)->models.front(), "Genestealers claws and talons", *gs.find_unit(lid),
                             fighting)
                  .critical_hit_on,
              5);
}

// ==== 15.01.01: Lord of Chaos and Will of the Hive Mind ====

TEST(R15_01_01_ModifyingCPCost, NeverBelow0CPAndOnlyForThatUse) {
    Pair p = shoot_step(battle({chaos_lord(30.0f)}, {termagants()}), Side::A, "Chaos Lord", "Termagants", 0);
    const Stratagem burn = stratagem_named(p.gs, Side::A, "LET THE GALAXY BURN");
    const std::vector<action::UseStratagem> uses = uses_of(p.gs, Side::A, burn);
    ASSERT_EQ(uses.size(), 1u);
    const std::uint32_t lord_rule = uses.front().discount.value().record;
    EXPECT_EQ(discounted_cost(p.gs, 1, uses.front().discount), 0);
    EXPECT_EQ(discounted_cost(p.gs, 2, uses.front().discount), 1);
    EXPECT_EQ(discounted_cost(p.gs, 0, uses.front().discount), 0);  // never below 0CP
    EXPECT_TRUE(stratagem_discounts(p.gs, Side::A, 0, {p.unit}).empty());  // nothing to take off
    EXPECT_NE(discount_problem(p.gs, Side::A, 0, {p.unit}, RuleBlockRef{lord_rule, 0, 0}).value_or("").find("15.01.01"),
              std::string::npos);
    paced(p.gs, uses.front());
    EXPECT_EQ(p.gs.command_points[0], 0);
    EXPECT_EQ(stratagem_base_cost(p.gs, burn, std::nullopt), 1);  // the next use costs 1CP again
}

TEST(AR_LordOfChaos, TakesACPOffAStratagemTargetingItsUnitOncePerBattleRound) {
    Pair p = shoot_step(battle({chaos_lord(30.0f), legionaries(10.0f, true)}, {termagants()}), Side::A, "Chaos Lord",
                        "Termagants", 0);
    const Stratagem burn = stratagem_named(p.gs, Side::A, "LET THE GALAXY BURN");
    const std::vector<action::UseStratagem> uses = uses_of(p.gs, Side::A, burn);
    ASSERT_EQ(uses.size(), 1u);  // 0 CP: only at the Chaos Lord's unit, its cost changed to 0
    EXPECT_EQ(uses.front().unit, p.unit);
    ASSERT_TRUE(uses.front().discount.has_value());
    EXPECT_EQ(record_name(p.gs, uses.front().discount->record), "Lord of Chaos");
    // Not for another unit.
    action::UseStratagem other{burn, unit_with(p.gs, Side::A, "Aspiring Champion").id, std::nullopt};
    other.discount = uses.front().discount;
    EXPECT_NE(refusal(p.gs, Side::A, other).find("15.01.01"), std::string::npos);
    const auto events = paced(p.gs, uses.front());
    const event::StratagemUsed used = the_one<event::StratagemUsed>(events);
    EXPECT_EQ(used.cost, 0);
    EXPECT_EQ(used.discount, "Lord of Chaos");
    EXPECT_EQ(p.gs.command_points[0], 0);
    ASSERT_EQ(p.gs.rule_uses.size(), 1u);
    EXPECT_EQ(p.gs.rule_uses.front().limit, RuleLimit::OncePerBattleRound);
    EXPECT_FALSE(p.gs.rule_uses.front().unit.has_value());  // one unit from the army, once per battle round
    // Used twice in a round: refused (Explosives at the Chaos Lord's unit with it).
    action::UseStratagem again{Stratagem::Explosives, unit_with(p.gs, Side::A, "Aspiring Champion").id, std::nullopt};
    again.discount = uses.front().discount;
    EXPECT_NE(refusal(p.gs, Side::A, again).find("15.01.01"), std::string::npos);
    EXPECT_EQ(best_discount(p.gs, Side::A), 0);
    // The next battle round it can be used again.
    drive(p.gs, [](const GameState& gs) { return gs.flow.battle_round == 2; });
    EXPECT_EQ(best_discount(p.gs, Side::A), 1);
}

TEST(AR_WillOfTheHiveMind, ForATyranidsUnitWithin12OfTheModelOncePerBattleRound) {
    for (const float gap : {6.0f, 20.0f}) {
        SCOPED_TRACE(gap);
        Pair p = shoot_step(battle({legionaries()}, {termagants(), hive_tyrant()}), Side::A, "Aspiring Champion",
                            "Termagants", 0);
        Unit& tyrant = unit_with(p.gs, Side::B, "Hive Tyrant");
        const Model& gant = p.gs.find_unit(p.target)->models.back();
        tyrant.models.front().position = Position{gant.position.x + in(gap), gant.position.y + in(2.0f), 0.0f};
        paced(p.gs, fire(p.gs, p.unit, "Boltgun", p.target));
        decline_until(p.gs, [](const GameState& gs) { return window_pending(gs) && gs.pending->side == Side::B; });
        const Stratagem regen = stratagem_named(p.gs, Side::B, "RAPID REGENERATION");
        if (gap > 12.0f) {
            EXPECT_FALSE(window_pending(p.gs));  // 0 CP and no cost change in reach: no window (D-151)
            EXPECT_FALSE(p.gs.flow.deferred_shooting.has_value());
            continue;
        }
        ASSERT_TRUE(window_at(p.gs, WindowTiming::AfterTargetsSelected, Side::B)) << describe(p.gs, *p.gs.pending);
        const std::vector<action::UseStratagem> uses = uses_of(p.gs, Side::B, regen);
        ASSERT_EQ(uses.size(), 1u);
        EXPECT_EQ(record_name(p.gs, uses.front().discount->record), "Will of the Hive Mind");
        paced(p.gs, uses.front());
        EXPECT_EQ(p.gs.command_points[1], 0);
        ASSERT_EQ(p.gs.rule_uses.size(), 1u);
        EXPECT_EQ(p.gs.rule_uses.front().limit, RuleLimit::OncePerBattleRound);
        EXPECT_EQ(best_discount(p.gs, Side::B), 0);  // used: the next stratagem this round costs its full CP
    }
}

// ==== D-151: off, the bot's side of it, and a save with a faction stratagem's effect running ====

TEST(D151_Off, WithoutArmyRulesThereAreNoFactionStratagemsAndNoNewWindows) {
    GameState gs = build(small_battle({legionaries(), chaos_lord(50.0f)}, {termagants(), hive_tyrant()}));
    EXPECT_TRUE(faction_stratagems(gs, Side::A).empty());
    EXPECT_EQ(best_discount(gs, Side::A), 0);
    EXPECT_FALSE(validate_action(gs, Side::A, action::UseStratagem{record_stratagem(0), gs.units.front().id, std::nullopt}).ok());
}

TEST(D151_Save, AStateWithAStratagemsStepRunningAndKeptModelsRoundTrips) {
    GameState gs = swarm_window();
    paced(gs, uses_of(gs, Side::B, stratagem_named(gs, Side::B, "ENDLESS SWARM"), true).front());
    roll(gs, {2});
    paced(gs, legal_actions(gs, Side::B)[1]);
    ASSERT_TRUE(gs.flow.rule_running.has_value());
    EXPECT_GT(gs.flow.rule_running->heal_left, 0);
    EXPECT_FALSE(gs.flow.rule_running->returned.empty());
    const Json j = gs;
    EXPECT_EQ(j.get<GameState>(), gs);
    EXPECT_NE(j.dump().find("destroyed_models"), std::string::npos);
    EXPECT_EQ(Json(*gs.pending).get<PendingDecision>(), *gs.pending);
}
