// M208 (D-238): the records of the Astra Militarum texts whose cases M203 and M204 built (33 rows of D-230's survey):
// each played or read on an Astra Militarum battle of its own detachment, with the three small forms they needed (a
// TRANSPORT's passengers disembarking, a stratagem's trigger that lasts, a keyword given while the WARLORD is of a kind).

#include "support/astra_fixtures.hpp"

#include <map>
#include <utility>

#include "core/data/record_attachments.hpp"
#include "core/geometry/oval.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/stratagem_targets.hpp"
#include "core/state/deployment.hpp"
#include "core/state/mission.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"

using namespace astra;
using wh40k::test::weapon_index;

namespace {

const std::vector<std::string>& m208_files() {
    static const std::vector<std::string> files{
        "airborne_insertion",  "artillery_support",      "bold_leadership",       "ceaseless_cannonade",
        "courageous_diversion", "death_mask_of_ollanius", "designated_targets",    "embarking",
        "embarking_krieg",     "engine_of_wrath",        "fields_of_fire",        "fiery_vengeance",
        "final_duty",          "fire_zone_purge",        "furious_fusillade",     "guerrilla_honours",
        "hasty_extraction",    "imposing_arrival",       "jungle_fighters",       "keywords_armoured_infantry",
        "keywords_steel_hammer", "master_manoeuvrist",   "minefield",             "move_out",
        "remorseless_barrage", "scouting_outriders",     "servo_sentry",          "smoke_grenades",
        "stalwart_protector",  "sump_smog_screen",       "tough_to_kill",         "tripwires",
        "vanguard_honours"};
    return files;
}

Json riding(Json unit, int transport) {
    unit["embarked_in"] = transport;
    unit.erase("formation");
    return unit;
}
Json in_reserves(Json unit) {
    unit["reserves"] = true;
    unit["points"] = 100;
    unit.erase("formation");
    return unit;
}

// The first model of `type` in the unit, wherever the unit is.
const Model& of_type(const Unit& u, const std::string& type) {
    for (const Model& m : u.models) {
        if (m.type_name == type) return m;
    }
    throw std::logic_error("no " + type + " in " + u.name);
}

// Every model of `u` round the first model of `t`, each `gap_in` from it.
void around(Unit& u, const Unit& t, float gap_in) {
    const Model& tm = t.models.front();
    const float r = std::max(tm.base.diameter_mm, tm.base.length_mm) / 2.0f + u.models.front().base.diameter_mm / 2.0f + in(gap_in);
    for (std::size_t k = 0; k < u.models.size(); ++k) {
        u.models[k].position = point_around(tm.position, r, 360.0 / static_cast<double>(u.models.size()) * static_cast<double>(k));
    }
}

int hit_mod(const GameState& gs, const Model& m, const std::string& weapon, const Unit& target, const AttackContext& c) {
    return attack_profile(gs, m, weapon, target, c).hit_modifier;
}

// Whether one model's attacks at `target` have the benefit of cover, as a unit's shooting is made (10.04).
bool cover_of(const GameState& gs, const Unit& shooter, const Model& m, UnitId target) {
    const std::vector<ShotDeclaration> shots{ShotDeclaration{m.id, weapon_index(m, weapon_named(m, WeaponKind::Ranged)), 0, target}};
    return make_weapon_selections(gs, shooter, ShootingType::Normal, shots).at(0).benefit_of_cover;
}

detail::Trigger moment(RecordTrigger kind, std::optional<UnitId> unit = {}) {
    detail::Trigger t;
    t.kind = kind;
    t.unit = unit;
    return t;
}

// The trigger fired, and its first window (or decision) pending.
bool fired(GameState& gs, const detail::Trigger& t) {
    std::vector<GameEvent> events;
    if (!detail::fire_trigger(gs, t, events)) return false;
    for (int i = 0; i < 20 && !detail::triggered_rule_decision(gs) && !gs.flow.window; ++i) detail::triggered_rule_progress(gs, events);
    gs.pending = compute_decision(gs);
    return true;
}

int triggers(const GameState& gs, const detail::Trigger& t, const std::string& name) {
    const std::uint32_t r = record_index(gs, name);
    int n = 0;
    for (const TriggeredRule& x : detail::triggered_rules(gs, t)) n += x.record == r ? 1 : 0;
    return n;
}

// The pending roll, of `kind`.
bool rolling(const GameState& gs, RollKind kind) {
    const auto* r = gs.pending ? std::get_if<decision::RollDice>(&gs.pending->kind) : nullptr;
    return r != nullptr && r->roll == kind;
}
std::vector<GameEvent> roll(GameState& gs, std::vector<int> dice) {
    ScriptedDice d{std::move(dice)};
    auto events = apply_action_paced(gs, decider(gs), neutral(gs), d);
    EXPECT_EQ(d.remaining(), 0u);
    return events;
}
int wounds_of(const Unit& u) {
    int n = 0;
    for (const Model& m : u.models) n += m.wounds_remaining;
    return n;
}

// A window of `timing` where side A chooses.
bool window_at(const GameState& gs, WindowTiming timing, Side side = Side::A) {
    return window_pending(gs) && gs.pending->side == side && window_info(gs)->timing == timing;
}

}  // namespace

// ==== The survey: every M208 row is applied ====

TEST(D238_Survey, EveryM208RowIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch45_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> status;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != survey.at("catalogue")) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
        }
    }
    int rows = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record").get<std::string>() != "M208") continue;
        ++rows;
        SCOPED_TRACE(row.at("name").get<std::string>());
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        ASSERT_NE(it, status.end());
        for (const std::string& s : it->second) EXPECT_EQ(s, "record");
    }
    EXPECT_EQ(rows, 33);
}

TEST(D238_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m208_files().size(), 33u);
    for (const std::string& file : m208_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_TRUE(r.not_in_play.empty());
    }
}

// ==== Transports ====

TEST(AR_Embarking, AHeavyWeaponsTeamTakesTwoSpacesAndItsWeaponsCountAsTwoModels) {
    const GameState gs = battle({riding(am("cadian_heavy_weapons_squad", 10.0f), 1), am("chimera", 40.0f)});
    const Unit& t = *std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.name == "Chimera"; });
    const Unit& squad = gs.embarked.at(0).unit;
    ASSERT_EQ(squad.models.size(), 3u);
    for (const Model& m : squad.models) {
        EXPECT_EQ(model_spaces(*t.transport, squad, m, &gs, &t), 2);
        EXPECT_EQ(firing_deck_weight(gs, t, m.id), 2);
    }
}

TEST(AR_Embarking, KriegsGunnersTakeTwoSpacesAndItsFireCoordinatorOne) {
    const GameState gs = battle({riding(am("krieg_heavy_weapons_squad", 10.0f), 1), am("chimera", 40.0f)});
    const Unit& t = *std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.name == "Chimera"; });
    const Unit& squad = gs.embarked.at(0).unit;
    int spaces = 0;
    for (const Model& m : squad.models) {
        const int n = m.type_name == "Fire Coordinator" ? 1 : 2;
        EXPECT_EQ(model_spaces(*t.transport, squad, m, &gs, &t), n) << m.type_name;
        EXPECT_EQ(firing_deck_weight(gs, t, m.id), n) << m.type_name;
        spaces += n;
    }
    EXPECT_EQ(spaces, 7);
}

// The Valkyrie with two units embarked, at the end of the opponent's Movement phase.
TEST(AR_AirborneInsertion, ItsUnitsDisembarkOneAfterAnotherAtTheEndOfTheOpponentsMovementPhase) {
    GameState gs = battle({riding(am("cadian_command_squad", 10.0f), 2), riding(am("cadian_castellan", 10.0f), 2), am("valkyrie", 30.0f)});
    const UnitId plane = place(gs, "Valkyrie", 30, 14);
    place(gs, "Termagants", 20, 41, Side::B);
    ASSERT_EQ(gs.embarked.size(), 2u);
    start_game_paced(gs);
    drive(gs, [&](const GameState& g) {
        return turn_of(g) == Side::B && window_at(g, WindowTiming::EndOfPhase) && offered(g, "Airborne Insertion", plane);
    });
    EXPECT_EQ(phase_of(gs.flow.stage), Phase::Movement);
    // Its own Movement phase: not offered.
    paced(gs, *offered(gs, "Airborne Insertion", plane));
    int out = 0;
    std::set<std::uint32_t> units;
    while (deciding<decision::DisembarkSetUp>(gs, Side::A) && out < 5) {
        EXPECT_EQ(Json(gs).get<GameState>(), gs);
        const UnitId u = std::get<decision::DisembarkSetUp>(gs.pending->kind).unit;
        units.insert(u.v);
        const std::optional<action::DeployUnit> spot = propose_disembark(gs, u, gs.flow.disembark->mode);
        ASSERT_TRUE(spot.has_value());
        paced(gs, *spot);
        ++out;
    }
    EXPECT_EQ(units.size(), 2u);
    EXPECT_TRUE(gs.embarked.empty());
    EXPECT_FALSE(gs.flow.rule_running.has_value());
}

// "One or more units": a unit may stay embarked.
TEST(AR_AirborneInsertion, AUnitMayStayEmbarked) {
    GameState gs = battle({riding(am("cadian_command_squad", 10.0f), 2), riding(am("cadian_castellan", 10.0f), 2), am("valkyrie", 30.0f)});
    const UnitId plane = place(gs, "Valkyrie", 30, 14);
    place(gs, "Termagants", 20, 41, Side::B);
    start_game_paced(gs);
    drive(gs, [&](const GameState& g) {
        return turn_of(g) == Side::B && window_at(g, WindowTiming::EndOfPhase) && offered(g, "Airborne Insertion", plane);
    });
    paced(gs, *offered(gs, "Airborne Insertion", plane));
    ASSERT_TRUE(deciding<decision::DisembarkSetUp>(gs, Side::A));
    std::optional<GameAction> stay;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (!std::holds_alternative<action::DeployUnit>(a)) stay = a;
    }
    ASSERT_TRUE(stay.has_value());
    paced(gs, *stay);
    ASSERT_TRUE(deciding<decision::DisembarkSetUp>(gs, Side::A)) << describe(gs, *gs.pending);
    const UnitId second = std::get<decision::DisembarkSetUp>(gs.pending->kind).unit;
    paced(gs, propose_disembark(gs, second, gs.flow.disembark->mode).value());
    EXPECT_EQ(gs.embarked.size(), 1u);
}

TEST(AR_VanguardHonours, TheBearersUnitDisembarksAfterItsTransportAdvancedAndCannotCharge) {
    for (const bool rule : {true, false}) {
        SCOPED_TRACE(rule);
        Json castellan = am("cadian_castellan", 10.0f);
        if (rule) castellan = bearing(castellan, "Vanguard Honours", "Cadian Castellan", "Mechanised Assault");
        GameState gs = battle({riding(castellan, 1), am("chimera", 30.0f)}, {termagants()}, "Mechanised Assault");
        const UnitId t = place(gs, "Chimera", 30, 14);
        const UnitId rider = gs.embarked.at(0).unit.id;
        gs = at_stage(gs, Stage::MoveUnits, Side::A);
        unit_at(gs, t).turn_flags.advanced = true;
        EXPECT_EQ(disembark_problem(gs, rider).has_value(), !rule);
        if (rule) {
            EXPECT_EQ(required_disembark_mode(gs, rider), DisembarkMode::Rapid);  // moved, no charge
        }
    }
}

namespace {
// An INFANTRY OFFICER's unit within 3" of a Chimera, at the end of a phase of side B's turn.
struct Lift {
    GameState gs;
    UnitId squad;
    UnitId chimera;
};
Lift lift(const std::string& enhancement, const std::string& detachment, float gap_in,
          const std::vector<std::string>& without = {}) {
    Json castellan = am("cadian_castellan", 10.0f);
    if (!enhancement.empty()) castellan = bearing(castellan, enhancement, "Cadian Castellan", detachment);
    const Json scenario =
        battle_json({castellan, am("chimera", 30.0f), riding(am("kasrkin", 50.0f), 1)}, {termagants()}, detachment);
    Lift l{build(wh40k::test::without_records(scenario, without)), {}, {}};
    l.chimera = place(l.gs, "Chimera", 30, 14);
    l.squad = unit_with(l.gs, Side::A, "Cadian Castellan").id;
    around(unit_at(l.gs, l.squad), unit_at(l.gs, l.chimera), gap_in);
    place(l.gs, "Termagants", 20, 41, Side::B);
    return l;
}
}  // namespace

TEST(AR_MasterManoeuvrist, TheBearersUnitEmbarksAtTheEndOfTheOpponentsFightPhase) {
    for (const float gap : {2.0f, 5.0f}) {
        SCOPED_TRACE(gap);
        Lift l = lift("Master Manoeuvrist", "Armoured Infantry", gap);
        start_game_paced(l.gs);
        const auto embark = [](const GameState& g) { return deciding<decision::Embark>(g, Side::A); };
        drive(l.gs, [&](const GameState& g) {
            return (turn_of(g) == Side::B && embark(g)) || g.flow.battle_round == 2;
        });
        ASSERT_EQ(embark(l.gs), gap < 3.0f);
        if (gap > 3.0f) continue;
        EXPECT_EQ(phase_of(l.gs.flow.stage), Phase::Fight);
        paced(l.gs, action::Embark{l.squad, l.chimera});
        EXPECT_NE(find_embarked(l.gs, l.squad), nullptr);
    }
}

TEST(AR_MoveOut, AnUnengagedUnitWithin3OfATransportEmbarksAtTheEndOfTheOpponentsTurn) {
    Lift l = lift("", "Mechanised Assault", 2.0f);
    start_game_paced(l.gs);
    l.gs.command_points = {5, 5};
    drive(l.gs, [&](const GameState& g) {
        return turn_of(g) == Side::B && window_at(g, WindowTiming::EndOfTurn) && use_on(g, "MOVE OUT", l.squad);
    });
    paced(l.gs, *use_on(l.gs, "MOVE OUT", l.squad));
    ASSERT_TRUE(deciding<decision::Embark>(l.gs, Side::A)) << describe(l.gs, *l.gs.pending);
    paced(l.gs, action::Embark{l.squad, l.chimera});
    EXPECT_NE(find_embarked(l.gs, l.squad), nullptr);
}

TEST(AR_BoldLeadership, TheObjectiveTheUnitOrItsTransportIsInRangeOfIsSecured) {
    for (const bool embarked : {false, true}) {
        SCOPED_TRACE(embarked);
        Json castellan = bearing(am("cadian_castellan", 10.0f), "Bold Leadership", "Cadian Castellan", "Mechanised Assault");
        if (embarked) castellan = riding(castellan, 1);
        GameState gs = battle({castellan, am("chimera", 30.0f), riding(am("kasrkin", 50.0f), 1)}, {termagants()}, "Mechanised Assault");
        place(gs, "Chimera", embarked ? 30.0f : 50.0f, 14);
        if (!embarked) place(gs, "Cadian Castellan", 30, 14);
        place(gs, "Termagants", 20, 41, Side::B);
        Mission m;
        m.name = "M208 test";
        m.objectives.push_back(wh40k::test::objective_area("Hold", wh40k::test::at(30, 14), 6.0f));
        m.objectives.push_back(wh40k::test::objective_area("Far", wh40k::test::at(4, 30), 6.0f));
        gs.mission = m;
        start_game_paced(gs);
        drive(gs, [](const GameState& g) { return phase_of(g.flow.stage) == Phase::Movement && turn_of(g) == Side::A; });
        ASSERT_EQ(gs.mission->objectives[0].controller, std::optional<Side>(Side::A));
        EXPECT_EQ(gs.mission->objectives[0].secured_by, std::optional<Side>(Side::A));
        EXPECT_FALSE(gs.mission->objectives[1].secured_by.has_value());
    }
}

TEST(AR_SmokeGrenades, CoverAndStealthWhileWhollyWithin3OfATransport) {
    for (const float gap : {1.0f, 6.0f}) {
        SCOPED_TRACE(gap);
        Lift l = lift("Smoke Grenades", "Mechanised Assault", gap);
        const Unit& squad = unit_at(l.gs, l.squad);
        const bool near = gap < 3.0f;
        EXPECT_EQ(has_stealth(l.gs, squad), near);
        EXPECT_EQ(record_cover(l.gs, squad), near);
    }
}

// ==== The unit's state ====

TEST(AR_JungleFighters, MeleeAttacksWoundOnPlusOneWhenTheUnitChargedOrWasCharged) {
    GameState gs = battle({am("catachan_jungle_fighters", 20.0f)});
    const UnitId id = place(gs, "Jungle Fighter", 20, 10);
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const auto wound = [&](const GameState& g, const std::string& weapon, const AttackContext& c) {
        return attack_profile(g, of_type(unit_at(g, id), "Jungle Fighter"), weapon, gants, c).wound_modifier;
    };
    EXPECT_EQ(wound(gs, "Close combat weapon", kFighting), 0);
    GameState charged = gs;
    unit_at(charged, id).turn_flags.made_charge_move = true;
    EXPECT_EQ(wound(charged, "Close combat weapon", kFighting), 1);
    EXPECT_EQ(wound(charged, "Lasgun", kShooting), 0);
    GameState was = gs;
    unit_at(was, id).turn_flags.was_charged = true;
    EXPECT_EQ(wound(was, "Close combat weapon", kFighting), 1);
}

TEST(AR_DeathMaskOfOllanius, ABattleShockedUnitLosesOneOcInsteadOfAll) {
    for (const bool rule : {true, false}) {
        SCOPED_TRACE(rule);
        Json castellan = am("cadian_castellan", 30.0f);
        if (rule) castellan = bearing(castellan, "Death Mask of Ollanius", "Cadian Castellan", "Combined Arms");
        GameState gs = battle({attached(castellan, 1), am("cadian_shock_troops", 20.0f)});
        Unit& u = unit_with(gs, Side::A, "Shock Trooper Sergeant");
        const auto oc = [&] { return model_objective_control(gs, u, of_type(u, "Shock Trooper")).value; };
        const int base = oc();
        ASSERT_GT(base, 1);
        u.battle_shocked = true;
        EXPECT_EQ(oc(), rule ? base - 1 : 0);
    }
}

TEST(AR_KeywordsArmouredInfantry, ASquadronOfLessThan13WoundsWithoutArtilleryIsAnArmouredSkirmisher) {
    GameState gs = battle({am("armoured_sentinels", 20.0f), am("chimera", 30.0f), am("leman_russ_battle_tank", 40.0f),
                           am("basilisk", 10.0f), am("cadian_shock_troops", 50.0f), riding(am("kasrkin", 50.0f), 1)},
                          {termagants()}, "Armoured Infantry");
    const auto skirmisher = [&](const std::string& type) { return has_keyword(unit_with(gs, Side::A, type), "ARMOURED SKIRMISHER"); };
    EXPECT_TRUE(skirmisher("Armoured Sentinel"));
    EXPECT_TRUE(skirmisher("Chimera"));                 // W 11
    EXPECT_FALSE(skirmisher("Leman Russ Battle Tank"));  // W 13
    EXPECT_FALSE(skirmisher("Basilisk"));                // ARTILLERY
    EXPECT_FALSE(skirmisher("Shock Trooper"));           // no SQUADRON
}

// M205's records read the keyword: Omnissian Unguents, COMBINED FIRE and MOBILE FIREBASE now have their units.
TEST(AR_KeywordsArmouredInfantry, TheDetachmentsOtherRulesFindTheirUnits) {
    GameState gs = battle({am("armoured_sentinels", 20.0f), am("leman_russ_battle_tank", 40.0f)}, {termagants()}, "Armoured Infantry");
    const UnitId walkers = place(gs, "Armoured Sentinel", 20, 14);
    const UnitId tank = place(gs, "Leman Russ Battle Tank", 40, 14);
    const Stratagem firebase = stratagem_named(gs, "MOBILE FIREBASE");
    gs = at_stage(gs, Stage::MoveUnits, Side::A);
    unit_at(gs, walkers).turn_flags.advanced = true;
    unit_at(gs, tank).turn_flags.advanced = true;
    StratagemMoment m;
    m.timing = WindowTiming::AfterMoveEnded;
    m.unit = walkers;
    m.move = MoveType::Advance;
    const std::vector<UnitId> w{walkers};
    const std::vector<UnitId> t{tank};
    EXPECT_EQ(faction_stratagem_problem(gs, Side::A, firebase, m, w, std::nullopt).value_or(""), "");
    m.unit = tank;
    EXPECT_NE(faction_stratagem_problem(gs, Side::A, firebase, m, t, std::nullopt).value_or(""), "");
}

TEST(AR_FireZonePurge, WithATempestusOfficerWarlordScionsAreBattlelineWithOneMoreOc) {
    // Muster Armies: BATTLELINE while the Warlord's datasheet is a MILITARUM TEMPESTUS OFFICER's.
    const RuleRecord rec = parse_rule_record(record_json("fire_zone_purge"), "test");
    ASSERT_TRUE(rec.muster.has_value());
    const std::vector<const RecordMuster*> muster{&*rec.muster};
    ArmyList list = list_with({am("militarum_tempestus_command_squad", 20.0f), am("tempestus_scions", 30.0f), am("kasrkin", 40.0f)},
                              "Bridgehead Strike");
    std::vector<Datasheet> keep;
    keep.reserve(list.units.size());
    for (const ArmyUnit& u : list.units) keep.push_back(factions().resolve(u.unit_file));
    std::vector<const Datasheet*> sheets;
    for (const Datasheet& d : keep) sheets.push_back(&d);
    EXPECT_TRUE(muster_gains(muster, list, 2, sheets).empty());  // the Castellan is the Warlord
    list.roster->warlord = ArmyWarlord{1, "Tempestor Prime"};
    EXPECT_EQ(muster_gains(muster, list, 2, sheets).keywords, std::vector<std::string>{"BATTLELINE"});
    EXPECT_TRUE(muster_gains(muster, list, 3, sheets).empty());  // Kasrkin
    list.roster->warlord.reset();
    EXPECT_TRUE(muster_gains(muster, list, 2, sheets).empty());

    for (const bool warlord : {false, true}) {
        SCOPED_TRACE(warlord);
        GameState gs = battle({am("militarum_tempestus_command_squad", 20.0f), am("tempestus_scions", 30.0f)}, {termagants()},
                              "Bridgehead Strike");
        Unit& command = unit_with(gs, Side::A, "Tempestor Prime");
        for (Model& m : command.models) m.warlord = warlord && m.type_name == "Tempestor Prime";
        const Unit& scions = unit_with(gs, Side::A, "Tempestor");
        const Model& m = scions.models.front();
        EXPECT_EQ(model_objective_control(gs, scions, m).value, model_objective_control(scions, m).value + (warlord ? 1 : 0));
        EXPECT_EQ(model_objective_control(gs, command, command.models.front()).value,
                  model_objective_control(command, command.models.front()).value);
    }
}

// The battle built from the list gives the units the keyword too (the scenario's "gains").
TEST(AR_FireZonePurge, TheBattleBuiltFromTheListGivesTheScionsBattleline) {
    for (const bool tempestus : {false, true}) {
        SCOPED_TRACE(tempestus);
        std::vector<Json> units{am("tempestus_scions", 30.0f)};
        if (tempestus) units.push_back(am("militarum_tempestus_command_squad", 20.0f));  // it must be the Warlord's (25.04)
        ArmyList list = list_with(units, "Bridgehead Strike");
        if (tempestus) list.roster->warlord = ArmyWarlord{2, "Tempestor Prime"};
        const Json scenario = custom_battle_scenario(list, tyranids_strike_force(), Side::A, factions().all, factions().resolve);
        const Json& scions = scenario.at("sides").at("A").at("units").at(1);
        ASSERT_EQ(scions.contains("gains"), tempestus);
        if (tempestus) {
            EXPECT_EQ(scions.at("gains").at("keywords"), Json::array({"BATTLELINE"}));
        }
    }
}

TEST(AR_FireZonePurge, AUnitSetUpThisTurnShootsWithPlusOneToHit) {
    GameState gs = battle({am("tempestus_scions", 30.0f), am("cadian_shock_troops", 20.0f)}, {termagants()}, "Bridgehead Strike");
    Unit& scions = unit_with(gs, Side::A, "Tempestor");
    Unit& troops = unit_with(gs, Side::A, "Shock Trooper Sergeant");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const auto mod = [&](const Unit& u, WeaponKind k) {
        const Model& m = u.models.front();
        return hit_mod(gs, m, weapon_named(m, k), gants, k == WeaponKind::Ranged ? kShooting : kFighting);
    };
    EXPECT_EQ(mod(scions, WeaponKind::Ranged), 0);
    scions.turn_flags.set_up_this_turn = true;
    troops.turn_flags.set_up_this_turn = true;
    EXPECT_EQ(mod(scions, WeaponKind::Ranged), 1);
    EXPECT_EQ(mod(scions, WeaponKind::Melee), 0);
    EXPECT_EQ(mod(troops, WeaponKind::Ranged), 0);  // not MILITARUM TEMPESTUS
}

TEST(AR_DesignatedTargets, ScoutSentinelsAndSmokeInfantryHaveSignalFlaresOnce) {
    GameState gs = battle({am("scout_sentinels", 20.0f), am("cadian_recon_squad", 30.0f), am("cadian_shock_troops", 40.0f),
                           attached(am("cadian_castellan", 30.0f), 2)},
                          {termagants()}, "Designation Force");
    const std::uint32_t flares = granted_rule_index(gs.army_rules->records, "Signal Flares").value();
    const auto n = [&](const std::string& type) {
        const Unit& u = unit_with(gs, Side::A, type);
        int k = 0;
        for (const RecordAttachment& a : gs.army_rules->attachments) {
            if (a.record != flares || a.unit != std::optional<UnitId>(u.id)) continue;
            ++k;
            EXPECT_TRUE(a.models.empty() || a.models.size() == u.models.size());
        }
        return k;
    };
    EXPECT_EQ(n("Scout Sentinel"), 1);
    EXPECT_EQ(n("Recon Sergeant"), 1);
    EXPECT_EQ(n("Shock Trooper"), 0);
}

// ==== Siege Regiment ====

namespace {

// Side A's Death Korps and Artillery Team, side B's two Termagants units more than 12" away and a Carnifex within 12"
// of the Death Korps, at the start of the first battle round.
struct Siege {
    GameState gs;
    UnitId korps;
    UnitId team;
    UnitId carnifex;
    std::vector<UnitId> far;
};
Siege siege() {
    Siege s{battle({am("death_korps_of_krieg", 20.0f), am("artillery_team", 40.0f)},
                   {termagants(10.0f), termagants(30.0f), termagants(50.0f), termagants(56.0f), astra::carnifex()}, "Siege Regiment"),
            {}, {}, {}, {}};
    s.korps = place(s.gs, "Death Korps Trooper", 20, 10);
    s.team = place(s.gs, "Artillery Team", 40, 10);
    s.carnifex = unit_with(s.gs, Side::B, "Carnifex").id;
    unit_at(s.gs, s.carnifex).models.front().position = wh40k::test::at(20, 18);
    float x = 2.0f;
    for (Unit& u : s.gs.units) {
        if (u.side != Side::B || u.id == s.carnifex) continue;
        row_at(u, x, 41);
        x += 14.5f;
        s.far.push_back(u.id);
    }
    start_game_paced(s.gs);
    drive(s.gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A); });
    return s;
}

const ActiveRuleEffect* entry(const GameState& gs, const std::string& name) {
    const std::uint32_t r = record_index(gs, name);
    for (const ActiveRuleEffect& x : gs.rule_effects) {
        if (x.record == r) return &x;
    }
    return nullptr;
}

}  // namespace

TEST(AR_ArtillerySupport, CreepingBarrageShakesAtMostThreeFarUnitsOnFives) {
    Siege s = siege();
    EXPECT_EQ(s.gs.flow.battle_round, 1);
    paced(s.gs, action::ChooseRuleOption{0});
    drive(s.gs, [](const GameState& g) { return rolling(g, RollKind::RuleRoll); });
    int rolled = 0;
    while (s.gs.pending && rolling(s.gs, RollKind::RuleRoll) && rolled < 10) {
        const int n = roll_dice_info(s.gs)->dice;
        roll(s.gs, std::vector<int>(static_cast<std::size_t>(n), 5));
        rolled += n;
    }
    EXPECT_EQ(rolled, 4);  // the Carnifex is within 12"
    const ActiveRuleEffect* x = entry(s.gs, "Artillery Support");
    ASSERT_NE(x, nullptr);
    ASSERT_EQ(x->selected.size(), 3u);  // Strike Force
    EXPECT_TRUE(std::find(x->selected.begin(), x->selected.end(), s.carnifex) == x->selected.end());
    const Unit& shaken = unit_at(s.gs, x->selected.front());
    const Unit& calm = unit_at(s.gs, s.carnifex);
    EXPECT_FLOAT_EQ(model_move(s.gs, shaken, shaken.models.front()).value_mm,
                    model_move(shaken, shaken.models.front()).value_mm - inches_to_mm(2.0f));
    EXPECT_FLOAT_EQ(model_move(s.gs, calm, calm.models.front()).value_mm, model_move(calm, calm.models.front()).value_mm);
    EXPECT_EQ(record_charge_bonus(s.gs, shaken, {s.korps}), -2);
    EXPECT_EQ(record_charge_bonus(s.gs, calm, {s.korps}), 0);
    drive(s.gs, [](const GameState& g) { return g.flow.battle_round == 2 && deciding<decision::ChooseRuleOption>(g, Side::A); });
    const ActiveRuleEffect* next = entry(s.gs, "Artillery Support");
    EXPECT_TRUE(next == nullptr || next->selected.empty());  // each battle round again
}

TEST(AR_ArtillerySupport, IncendiaryBombardmentTakesCoverFromUpToThreeFarUnits) {
    Siege s = siege();
    paced(s.gs, action::ChooseRuleOption{1});
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(s.gs, Side::A)) << describe(s.gs, *s.gs.pending);
    EXPECT_NE(refusal(s.gs, Side::A, action::SelectRuleTargets{{s.carnifex}}), "");
    EXPECT_NE(refusal(s.gs, Side::A, action::SelectRuleTargets{s.far}), "");  // four
    paced(s.gs, action::SelectRuleTargets{{s.far[0], s.far[2]}});
    EXPECT_TRUE(record_no_cover(s.gs, unit_at(s.gs, s.far[0])));
    EXPECT_FALSE(record_no_cover(s.gs, unit_at(s.gs, s.far[1])));
    EXPECT_TRUE(record_no_cover(s.gs, unit_at(s.gs, s.far[2])));
}

TEST(AR_ArtillerySupport, SmokeShellsGiveUpToThreeOfItsUnitsStealthForTheBattleRound) {
    Siege s = siege();
    paced(s.gs, action::ChooseRuleOption{2});
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(s.gs, Side::A)) << describe(s.gs, *s.gs.pending);
    EXPECT_FALSE(has_stealth(s.gs, unit_at(s.gs, s.korps)));
    paced(s.gs, action::SelectRuleTargets{{s.korps}});
    EXPECT_TRUE(has_stealth(s.gs, unit_at(s.gs, s.korps)));
    EXPECT_FALSE(has_stealth(s.gs, unit_at(s.gs, s.team)));
    drive(s.gs, [](const GameState& g) { return g.flow.battle_round == 2 && deciding<decision::ChooseRuleOption>(g, Side::A); });
    EXPECT_FALSE(has_stealth(s.gs, unit_at(s.gs, s.korps)));
}

TEST(AR_FuriousFusillade, OneMoreAttackWithinHalfRange) {
    Siege s = siege();
    s.gs = at_stage(s.gs, Stage::Shoot, Side::A);
    Unit& gants = unit_at(s.gs, s.far[0]);
    const auto attacks = [&](const GameState& g, float y) {
        GameState x = g;
        row_at(unit_at(x, s.far[0]), 20, y, +1);
        const Unit& korps = unit_at(x, s.korps);
        const Model& m = of_type(korps, "Death Korps Trooper");
        const std::vector<WeaponSelection> sels{select_weapon_target(x, m.id, weapon_index(m, "Lasgun"), 0, gants.id)};
        return gather_attack_batches(x, sels, kShooting).at(0).attack_dice;
    };
    const int near = attacks(s.gs, 16);
    const int far = attacks(s.gs, 30);
    in_force(s.gs, "FURIOUS FUSILLADE", s.korps);
    EXPECT_EQ(attacks(s.gs, 16), near + 1);
    EXPECT_EQ(attacks(s.gs, 30), far);
}

TEST(AR_Minefield, EachModelOfAnEnemyUnitThatEndsAChargeRollsADieToAMaximumOfSix) {
    GameState gs = battle({am("death_korps_of_krieg", 20.0f)}, {termagants()}, "Siege Regiment");
    const UnitId korps = place(gs, "Death Korps Trooper", 20, 20);
    const UnitId gants = place(gs, "Termagants", 20, 23, Side::B);
    gs = at_stage(gs, Stage::Charge, Side::B);
    // A use in force for the Death Korps: heard at the end of the enemy unit's Charge move, about that unit.
    detail::Trigger t = moment(RecordTrigger::EndsChargeMove, gants);
    t.move = MoveType::Charge;
    EXPECT_EQ(triggers(gs, t, "MINEFIELD"), 0);
    in_force(gs, "MINEFIELD", korps);
    row_at(unit_at(gs, gants), 20, 21.5f);
    EXPECT_EQ(triggers(gs, t, "MINEFIELD"), 1);
    std::vector<GameEvent> events;
    ASSERT_TRUE(detail::fire_trigger(gs, t, events));
    gs.pending = compute_decision(gs);
    for (int i = 0; i < 20 && gs.pending && !rolling(gs, RollKind::RuleMortalWounds) && !rolling(gs, RollKind::RuleRoll); ++i) {
        paced(gs, neutral(gs));
    }
    ASSERT_TRUE(gs.pending && std::holds_alternative<decision::RollDice>(gs.pending->kind)) << describe(gs, *gs.pending);
    EXPECT_EQ(roll_dice_info(gs)->dice, 10);  // one D6 per model
    const int before = wounds_of(unit_at(gs, gants));
    roll(gs, {5, 5, 5, 5, 6, 6, 5, 5, 1, 2});
    drive(gs, [](const GameState& g) { return !g.flow.rule_running.has_value(); });
    EXPECT_EQ(wounds_of(unit_at(gs, gants)), before - 6);  // eight successes, at most 6
    // Not engaged with the unit: nothing.
    row_at(unit_at(gs, gants), 20, 30);
    EXPECT_EQ(triggers(gs, t, "MINEFIELD"), 0);
}

TEST(AR_Minefield, UsedAtTheStartOfTheOpponentsChargePhaseAndSetOffByACharge) {
    GameState gs = battle({am("death_korps_of_krieg", 20.0f)}, {termagants()}, "Siege Regiment");
    const UnitId korps = place(gs, "Death Korps Trooper", 20, 20);
    const UnitId gants = place(gs, "Termagants", 20, 26, Side::B);
    start_game_paced(gs);
    gs.command_points = {5, 5};
    drive(gs, [&](const GameState& g) { return phase_start(g, Phase::Charge) && turn_of(g) == Side::B && use_on(g, "MINEFIELD", korps); });
    paced(gs, *use_on(gs, "MINEFIELD", korps));
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Charge>(g, Side::B); });
    paced(gs, action::DeclareCharge{gants});
    for (int i = 0; i < 20 && !deciding<decision::SelectChargeTargets>(gs, Side::B); ++i) {
        rolling(gs, RollKind::Charge) ? roll(gs, {6, 6}) : paced(gs, neutral(gs));
    }
    ASSERT_TRUE(deciding<decision::SelectChargeTargets>(gs, Side::B)) << describe(gs, *gs.pending);
    paced(gs, action::StartChargeMove{gants, {korps}});
    ASSERT_TRUE(deciding<decision::MoveModels>(gs, Side::B)) << describe(gs, *gs.pending);
    // Each Termagant straight up to the row before it.
    wh40k::test::TestRng rng{208};
    for (int i = 0; i < 40 && deciding<decision::MoveModels>(gs, Side::B); ++i) {
        if (move_end_problems(gs).empty()) {
            paced(gs, action::CommitUnitMove{});
            break;
        }
        const GameAction a = wh40k::test::random_action(gs, rng);
        if (validate_action(gs, Side::B, a).ok() && !std::holds_alternative<action::ResetUnitMove>(a)) paced(gs, a);
    }
    if (is_engaged(gs, unit_at(gs, gants))) {
        drive(gs, [](const GameState& g) { return rolling(g, RollKind::RuleMortalWounds) || rolling(g, RollKind::RuleRoll); });
        EXPECT_EQ(roll_dice_info(gs)->dice, 10);
    }
}

TEST(AR_RemorselessBarrage, AUnitHitByItsIndirectFireTakesABattleShockTest) {
    const struct {
        std::string weapon;
        bool infantry;
        int modifier;
        bool heard;
    } cases[] = {{"Heavy mortar", true, 0, true},
                 {"Multiple rocket launcher", true, -1, true},
                 {"Multiple rocket launcher", false, 0, true},
                 {"Lasgun", true, 0, false}};
    for (const auto& c : cases) {
        SCOPED_TRACE(c.weapon);
        SCOPED_TRACE(c.infantry);
        Siege s = siege();
        paced(s.gs, action::ChooseRuleOption{2});
        paced(s.gs, action::SelectRuleTargets{{s.korps}});
        s.gs = at_stage(s.gs, Stage::Shoot, Side::A);
        const UnitId target = c.infantry ? s.far[1] : s.carnifex;
        detail::Trigger t = moment(RecordTrigger::HasShot, s.team);
        const Model& gun = unit_at(s.gs, s.team).models.front();
        t.shooters = {gun.id};
        t.hits = {{gun.id, target}};
        t.hit_profiles = {c.weapon};
        t.hit_abilities = {{}};
        if (c.weapon != "Lasgun") t.hit_abilities[0].push_back(ability::IndirectFire{});
        std::vector<GameEvent> events;
        ASSERT_TRUE(detail::fire_trigger(s.gs, t, events));
        s.gs.pending = compute_decision(s.gs);
        if (!c.heard) {  // no weapon of the rule's hit it: no test
            for (int i = 0; i < 20 && (s.gs.flow.rule_running || !s.gs.flow.rule_queue.empty()); ++i) {
                ASSERT_FALSE(rolling(s.gs, RollKind::RuleTest));
                paced(s.gs, neutral(s.gs));
            }
            continue;
        }
        for (int i = 0; i < 20 && s.gs.pending && !rolling(s.gs, RollKind::RuleTest); ++i) paced(s.gs, neutral(s.gs));
        ASSERT_TRUE(rolling(s.gs, RollKind::RuleTest)) << describe(s.gs, *s.gs.pending);
        EXPECT_EQ(std::get<decision::RollDice>(s.gs.pending->kind).unit, target);
        // The unit's Leadership rolled exactly: it passes, unless 1 is subtracted.
        const int need = roll_dice_info(s.gs)->need.value();
        ASSERT_EQ(roll_dice_info(s.gs)->dice, 2);
        roll(s.gs, {6, need - 6});
        EXPECT_EQ(unit_at(s.gs, target).battle_shocked, c.modifier != 0);
        // One test for the unit.
        for (int i = 0; i < 20 && s.gs.flow.rule_running; ++i) {
            ASSERT_FALSE(rolling(s.gs, RollKind::RuleTest));
            paced(s.gs, neutral(s.gs));
        }
    }
}

// ==== Steel Hammer ====

TEST(AR_CeaselessCannonade, SquadronsAndTitanicUnitsShootTheEnemyTheyAreEngagedWithWithoutThePenalty) {
    for (const std::string detachment : {"Steel Hammer", "Combined Arms"}) {
        SCOPED_TRACE(detachment);
        const bool rule = detachment == "Steel Hammer";
        GameState gs = battle({am("leman_russ_battle_tank", 20.0f), am("cadian_shock_troops", 50.0f)}, {termagants()}, detachment);
        const UnitId tank = place(gs, "Leman Russ Battle Tank", 20, 20);
        const UnitId troops = place(gs, "Shock Trooper Sergeant", 50, 8);
        const UnitId gants = place(gs, "Termagants", 20, 30, Side::B);
        Unit& g = unit_at(gs, gants);
        const Model& tm = unit_at(gs, tank).models.front();
        row_at(g, 16, 20.0f + tm.base.diameter_mm / 2.0f / MM_PER_INCH + 1.3f, +1);
        ASSERT_TRUE(is_engaged(gs, unit_at(gs, tank)));
        gs = at_stage(gs, Stage::Shoot, Side::A);
        const Unit& t = unit_at(gs, tank);
        bool blast = false;
        for (const ShotDeclaration& d : shot_options(gs, t, ShootingType::CloseQuarters)) {
            const WeaponProfile& p = t.models.front().weapons.at(d.weapon_index).profiles.at(d.profile_index);
            blast = blast || (d.target == gants && weapon_abilities(gs, t, t.models.front(), p).get<ability::Blast>() != nullptr);
        }
        EXPECT_EQ(blast, rule);
        if (!rule) continue;
        // Another friendly unit engaged with that enemy unit: no longer.
        const std::optional<RecordCloseQuarters> cq = record_close_quarters(gs, t, t.models.front());
        ASSERT_TRUE(cq.has_value());
        EXPECT_TRUE(cq->every_ranged);
        EXPECT_FALSE(record_close_quarters(gs, unit_at(gs, troops), unit_at(gs, troops).models.front()).has_value());
        row_at(unit_at(gs, troops), 16, unit_at(gs, gants).models.front().position.y / MM_PER_INCH + 3.4f, +1);
        blast = false;
        for (const ShotDeclaration& d : shot_options(gs, unit_at(gs, tank), ShootingType::CloseQuarters)) {
            const WeaponProfile& p = t.models.front().weapons.at(d.weapon_index).profiles.at(d.profile_index);
            blast = blast || (d.target == gants && weapon_abilities(gs, t, t.models.front(), p).get<ability::Blast>() != nullptr);
        }
        EXPECT_FALSE(blast);
    }
}

TEST(AR_KeywordsSteelHammer, AnyNumberOfTitanicUnitsBecomeCharacters) {
    const RuleRecord rec = parse_rule_record(record_json("keywords_steel_hammer"), "test");
    ASSERT_TRUE(rec.muster.has_value());
    const std::vector<const RecordMuster*> muster{&*rec.muster};
    ArmyList list = list_with({am("shadowsword", 20.0f), am("baneblade", 30.0f), am("stormlord", 40.0f), am("chimera", 50.0f)}, "Steel Hammer");
    std::vector<Datasheet> keep;
    keep.reserve(list.units.size());
    for (const ArmyUnit& u : list.units) keep.push_back(factions().resolve(u.unit_file));
    std::vector<const Datasheet*> sheets;
    for (const Datasheet& d : keep) sheets.push_back(&d);
    EXPECT_TRUE(selection_problems(list, muster, sheets).empty());
    for (std::size_t i = 1; i <= 3; ++i) list.units[i].selected = {"Keywords"};
    EXPECT_TRUE(selection_problems(list, muster, sheets).empty());
    for (std::size_t i = 1; i <= 3; ++i) {
        EXPECT_EQ(muster_gains(muster, list, i, sheets).keywords, std::vector<std::string>{"CHARACTER"});
    }
    EXPECT_TRUE(muster_gains(muster, list, 4, sheets).empty());
    list.units[4].selected = {"Keywords"};
    EXPECT_FALSE(selection_problems(list, muster, sheets).empty());  // a Chimera is not TITANIC
}

TEST(AR_EngineOfWrath, SixMoreAttacksAndTwoApAtTheSelectedUnitAlone) {
    GameState gs = battle({am("shadowsword", 20.0f)}, {termagants(), carnifex()}, "Steel Hammer");
    const UnitId tank = place(gs, "Shadowsword", 30, 20);
    const Model& tm = unit_at(gs, tank).models.front();
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const UnitId fex = unit_with(gs, Side::B, "Carnifex").id;
    row_at(unit_at(gs, gants), 26, 20.0f + tm.base.diameter_mm / 2.0f / MM_PER_INCH + 1.3f, +1);
    unit_at(gs, fex).models.front().position =
        wh40k::test::at(30, 20.0f - tm.base.diameter_mm / 2.0f / MM_PER_INCH -
                                unit_at(gs, fex).models.front().base.diameter_mm / 2.0f / MM_PER_INCH - 0.8f);
    gs = at_stage(gs, Stage::Fight, Side::A);
    const Model m = unit_at(gs, tank).models.front();
    const std::string tracks = weapon_named(m, WeaponKind::Melee);
    const auto batch = [&](const GameState& g, UnitId target) {
        const std::vector<WeaponSelection> sels{select_weapon_target(g, m.id, weapon_index(m, tracks), 0, target)};
        return gather_attack_batches(g, sels, kFighting).at(0);
    };
    const AttackBatch before = batch(gs, gants);
    const auto targets = [&](const GameState& g) {
        std::set<std::uint32_t> out;
        for (const MeleeDeclaration& d : melee_options(g, unit_at(g, tank))) {
            for (const MeleeTarget& x : d.targets) out.insert(x.unit.v);
        }
        return out;
    };
    EXPECT_EQ(targets(gs).size(), 2u);
    in_force(gs, "ENGINE OF WRATH", tank);
    gs.rule_effects.back().selected = {gants};
    gs.rule_effects.back().name = "engine_of_wrath";
    const AttackBatch after = batch(gs, gants);
    EXPECT_EQ(after.attack_dice, before.attack_dice + 6);
    EXPECT_EQ(after.profile.armour_penetration, before.profile.armour_penetration - 2);
    EXPECT_EQ(targets(gs), std::set<std::uint32_t>{gants.v});
}

TEST(AR_ImposingArrival, ATitanicUnitArrivesWithin8OfAnEdgeAndMoreThan6FromEnemies) {
    GameState gs = battle({in_reserves(am("shadowsword", 20.0f)), am("cadian_shock_troops", 50.0f)}, {termagants()}, "Steel Hammer");
    ASSERT_EQ(gs.reserves.size(), 1u);
    const UnitId tank = gs.reserves.front().id;
    place(gs, "Shock Trooper Sergeant", 50, 8);
    place(gs, "Termagants", 20, 41, Side::B);
    start_game_paced(gs);
    gs.command_points = {5, 5};
    const ArrivalRules plain = arrival_rules(gs, *find_in_reserves(gs, tank));
    EXPECT_FLOAT_EQ(plain.edge_mm, kIngressEdgeMm);
    bool first_round = false;
    drive(gs, [&](const GameState& g) {
        const bool offers = window_pending(g) && g.pending->side == Side::A && use_on(g, "IMPOSING ARRIVAL", tank).has_value();
        first_round = first_round || (offers && g.flow.battle_round == 1);
        return offers && g.flow.battle_round == 2;
    });
    EXPECT_FALSE(first_round);
    paced(gs, *use_on(gs, "IMPOSING ARRIVAL", tank));
    const ArrivalRules r = arrival_rules(gs, *find_in_reserves(gs, tank));
    EXPECT_FLOAT_EQ(r.edge_mm, inches_to_mm(8.0f));
    EXPECT_FLOAT_EQ(r.keep_away_mm, inches_to_mm(6.0f));
    // 8" deep: the Shadowsword (180 mm across) does not fit within 6" of an edge.
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    const std::optional<action::DeployUnit> spot = propose_set_up(gs, tank);
    ASSERT_TRUE(spot.has_value());
    paced(gs, *spot);
    EXPECT_TRUE(gs.reserves.empty());
}

// ==== Combined Arms ====

TEST(AR_FieldsOfFire, ARegimentAndASquadronImproveTheirApAgainstOneSelectedUnit) {
    GameState gs = battle({am("cadian_shock_troops", 20.0f), am("leman_russ_battle_tank", 40.0f), am("kasrkin", 50.0f)},
                          {termagants(), carnifex()});
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 20, 12);
    const UnitId tank = place(gs, "Leman Russ Battle Tank", 34, 14);
    const UnitId kasrkin = place(gs, "Kasrkin Trooper", 46, 12);
    const UnitId gants = place(gs, "Termagants", 20, 30, Side::B);
    const UnitId fex = unit_with(gs, Side::B, "Carnifex").id;
    unit_at(gs, fex).models.front().position = wh40k::test::at(40, 32);
    start_game_paced(gs);
    gs.command_points = {5, 5};
    drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    std::optional<action::UseStratagem> use;
    for (const action::UseStratagem& u : uses_of(gs, "FIELDS OF FIRE")) {
        EXPECT_EQ(u.also.size(), 1u);
        if (u.unit == std::optional<UnitId>(troops) && u.also == std::vector<UnitId>{tank}) use = u;
    }
    ASSERT_TRUE(use.has_value());
    const auto ap = [&](const GameState& g, UnitId u, UnitId target) {
        const Model& m = unit_at(g, u).models.back();
        return attack_profile(g, m, weapon_named(m, WeaponKind::Ranged), unit_at(g, target), kShooting).armour_penetration;
    };
    const GameState before = gs;
    paced(gs, *use);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << describe(gs, *gs.pending);
    paced(gs, action::SelectRuleTargets{{gants}});
    ASSERT_TRUE(deciding<decision::Shoot>(gs, Side::A)) << describe(gs, *gs.pending);  // one selection for both
    EXPECT_EQ(ap(gs, troops, gants), ap(before, troops, gants) - 1);
    EXPECT_EQ(ap(gs, tank, gants), ap(before, tank, gants) - 1);
    EXPECT_EQ(ap(gs, troops, fex), ap(before, troops, fex));
    EXPECT_EQ(ap(gs, kasrkin, gants), ap(before, kasrkin, gants));
    EXPECT_EQ(before.command_points[0] - gs.command_points[0], 1);
}

namespace {
// Side B's Termagants alone shoot at side A's Shock Trooper with a tank (or a recon squad) between them.
UnitId line_up(GameState& gs, const std::string& screen, const std::string& behind) {
    const UnitId target = unit_with(gs, Side::A, behind).id;
    unit_at(gs, target).models.resize(1);
    unit_at(gs, target).models.front().position = wh40k::test::at(20, 10);
    unit_with(gs, Side::A, screen).models.front().position = wh40k::test::at(20, 16);
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    gants.models.resize(1);
    gants.models.front().position = wh40k::test::at(20, 24);
    return target;
}
}  // namespace

TEST(AR_StalwartProtector, InfantryBehindTheVehicleHaveTheBenefitOfCover) {
    GameState gs = battle({am("cadian_shock_troops", 20.0f), am("chimera", 40.0f), riding(am("kasrkin", 50.0f), 1)});
    const UnitId target = line_up(gs, "Chimera", "Shock Trooper Sergeant");
    const UnitId tank = unit_with(gs, Side::A, "Chimera").id;
    gs = at_stage(gs, Stage::Shoot, Side::B);
    const Unit gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_FALSE(cover_of(gs, gants, gants.models.front(), target));
    in_force(gs, "STALWART PROTECTOR", tank);
    EXPECT_TRUE(cover_of(gs, gants, gants.models.front(), target));
    unit_at(gs, tank).models.front().position = wh40k::test::at(40, 16);
    EXPECT_FALSE(cover_of(gs, gants, gants.models.front(), target));
}

// Used just after the enemy unit has selected its targets: the cover holds for those attacks (its selections are read
// again once the window has closed).
TEST(AR_StalwartProtector, UsedJustAfterTheTargetsAreSelectedItCoversThoseAttacks) {
    for (const bool use : {false, true}) {
        SCOPED_TRACE(use);
        GameState gs = battle({am("cadian_shock_troops", 20.0f), am("chimera", 40.0f), riding(am("kasrkin", 50.0f), 1)});
        const UnitId target = line_up(gs, "Chimera", "Shock Trooper Sergeant");
        // Seen past the hull's side in part: visible (06.01), not fully.
        unit_at(gs, target).models.front().position = wh40k::test::at(22.7f, 10);
        const UnitId tank = unit_with(gs, Side::A, "Chimera").id;
        const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
        start_game_paced(gs);
        gs.command_points = {5, 5};
        drive(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
        const Model m = unit_at(gs, gants).models.front();
        paced(gs, action::Shoot{gants, ShootingType::Normal, {ShotDeclaration{m.id, weapon_index(m, "Fleshborer"), 0, target}}});
        ASSERT_TRUE(window_at(gs, WindowTiming::AfterTargetsSelected)) << describe(gs, *gs.pending);
        const auto u = use_on(gs, "STALWART PROTECTOR", tank);
        ASSERT_TRUE(u.has_value());
        paced(gs, use ? GameAction(*u) : GameAction(action::DeclineStratagems{}));
        drive(gs, [](const GameState& g) { return rolling(g, RollKind::Hit); });
        ASSERT_TRUE(gs.flow.attack.has_value());
        EXPECT_EQ(gs.flow.attack->selections.front().benefit_of_cover, use);
    }
}

TEST(AR_SumpSmogScreen, TheSmokeUnitAndTheUnitsBehindItHaveTheBenefitOfCover) {
    GameState gs = battle({am("cadian_shock_troops", 20.0f), am("krieg_combat_engineers", 40.0f)}, {termagants()}, "Designation Force");
    const UnitId target = line_up(gs, "Krieg Engineer Watchmaster", "Shock Trooper Sergeant");
    const UnitId recon = unit_with(gs, Side::A, "Krieg Engineer Watchmaster").id;
    unit_at(gs, recon).models.resize(1);
    gs = at_stage(gs, Stage::Shoot, Side::B);
    const Unit gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_FALSE(cover_of(gs, gants, gants.models.front(), target));
    EXPECT_FALSE(cover_of(gs, gants, gants.models.front(), recon));
    in_force(gs, "SUMP-SMOG SCREEN", recon);
    EXPECT_TRUE(cover_of(gs, gants, gants.models.front(), target));
    EXPECT_TRUE(cover_of(gs, gants, gants.models.front(), recon));
}

// ==== Mechanised Assault: HASTY EXTRACTION ====

TEST(AR_HastyExtraction, AChargedInfantryUnitEmbarksAndTheChargerSelectsNewTargets) {
    Lift l = lift("", "Mechanised Assault", 1.0f);
    // The Castellan south of the Chimera, the Termagants 5" south of it.
    const Model& hull = unit_at(l.gs, l.chimera).models.front();
    const float y = 14.0f - hull.base.diameter_mm / 2.0f / MM_PER_INCH - 1.5f;
    unit_at(l.gs, l.chimera).models.front().position = wh40k::test::at(30, 24);
    unit_at(l.gs, l.squad).models.front().position = wh40k::test::at(30, y + 10.0f);
    const UnitId gants = place(l.gs, "Termagants", 26, y + 4.0f, Side::B);
    l.gs = at_stage(l.gs, Stage::Charge, Side::B, 1);
    l.gs.pending = compute_decision(l.gs);
    ASSERT_TRUE(deciding<decision::Charge>(l.gs, Side::B)) << describe(l.gs, *l.gs.pending);
    paced(l.gs, action::DeclareCharge{gants});
    for (int i = 0; i < 20 && !deciding<decision::SelectChargeTargets>(l.gs, Side::B); ++i) {
        rolling(l.gs, RollKind::Charge) ? roll(l.gs, {6, 6}) : paced(l.gs, neutral(l.gs));
    }
    ASSERT_TRUE(deciding<decision::SelectChargeTargets>(l.gs, Side::B)) << describe(l.gs, *l.gs.pending);
    paced(l.gs, action::StartChargeMove{gants, {l.squad}});
    ASSERT_TRUE(window_at(l.gs, WindowTiming::AfterChargeTargetsSelected)) << describe(l.gs, *l.gs.pending);
    const auto use = use_on(l.gs, "HASTY EXTRACTION", l.squad);
    ASSERT_TRUE(use.has_value());
    paced(l.gs, *use);
    ASSERT_TRUE(deciding<decision::Embark>(l.gs, Side::A)) << describe(l.gs, *l.gs.pending);
    EXPECT_EQ(Json(l.gs).get<GameState>(), l.gs);
    paced(l.gs, action::Embark{l.squad, l.chimera});
    EXPECT_NE(find_embarked(l.gs, l.squad), nullptr);
    ASSERT_TRUE(deciding<decision::SelectChargeTargets>(l.gs, Side::B)) << describe(l.gs, *l.gs.pending);
    EXPECT_NE(refusal(l.gs, Side::B, action::StartChargeMove{gants, {l.squad}}), "");
    EXPECT_EQ(refusal(l.gs, Side::B, action::StartChargeMove{gants, {l.chimera}}), "");
}

// ==== Recon Element ====

TEST(AR_GuerrillaHonours, UpToThreeOtherInfantryUnitsRedeployWhileTheBearerIsOnTheBattlefield) {
    for (const bool on : {true, false}) {
        SCOPED_TRACE(on);
        Json castellan = bearing(am("cadian_castellan", 6.0f), "Guerrilla Honours", "Cadian Castellan", "Recon Element");
        if (!on) castellan = riding(castellan, 4);
        GameState gs = battle({castellan, am("cadian_shock_troops", 16.0f), am("kasrkin", 26.0f), am("armoured_sentinels", 36.0f),
                               am("chimera", 50.0f), riding(am("death_korps_of_krieg", 50.0f), 4)},
                              {termagants()}, "Recon Element");
        start_game_paced(gs);
        drive(gs, [](const GameState& g) { return deciding<decision::Redeploy>(g, Side::A) || deciding<decision::MoveUnits>(g, Side::A); });
        ASSERT_EQ(deciding<decision::Redeploy>(gs, Side::A), on);
        if (!on) continue;
        const auto& d = std::get<decision::Redeploy>(gs.pending->kind);
        EXPECT_EQ(d.left, 3);
        std::set<std::uint32_t> units;
        for (const UnitId u : d.candidates) units.insert(u.v);
        EXPECT_EQ(units, (std::set<std::uint32_t>{unit_with(gs, Side::A, "Shock Trooper Sergeant").id.v,
                                                  unit_with(gs, Side::A, "Kasrkin Trooper").id.v}));
        const UnitId troops = unit_with(gs, Side::A, "Shock Trooper Sergeant").id;
        paced(gs, action::Redeploy{troops, true});
        EXPECT_NE(find_in_reserves(gs, troops), nullptr);
    }
}

TEST(AR_Tripwires, AnEnemyInfantryUnitEndingAMoveWithin8OfTheBearersUnitIsStunnedOnA4Plus) {
    Json castellan = attached(bearing(am("cadian_castellan", 30.0f), "Tripwires", "Cadian Castellan", "Recon Element"), 1);
    GameState gs = battle({castellan, am("cadian_shock_troops", 20.0f)}, {termagants(), carnifex()}, "Recon Element");
    const UnitId unit = place(gs, "Shock Trooper Sergeant", 10, 20);
    const UnitId gants = place(gs, "Termagants", 10, 27, Side::B);
    const UnitId fex = unit_with(gs, Side::B, "Carnifex").id;
    unit_at(gs, fex).models.front().position = wh40k::test::at(20, 27);
    gs = at_stage(gs, Stage::MoveUnits, Side::B);
    const auto heard = [&](const GameState& g, UnitId u, MoveType m) {
        detail::Trigger t = moment(RecordTrigger::EndsAnyMove, u);
        t.move = m;
        return triggers(g, t, "Tripwires");
    };
    for (const MoveType m : {MoveType::Normal, MoveType::Advance, MoveType::FallBack, MoveType::Charge}) {
        EXPECT_EQ(heard(gs, gants, m), 1);
    }
    EXPECT_EQ(heard(gs, gants, MoveType::PileIn), 0);
    EXPECT_EQ(heard(gs, fex, MoveType::Normal), 0);  // a MONSTER
    GameState away = gs;
    row_at(unit_at(away, gants), 10, 38, +1);
    EXPECT_EQ(heard(away, gants, MoveType::Normal), 0);
    for (const int die : {3, 4}) {
        SCOPED_TRACE(die);
        GameState g = gs;
        detail::Trigger t = moment(RecordTrigger::EndsAnyMove, gants);
        t.move = MoveType::Normal;
        std::vector<GameEvent> events;
        ASSERT_TRUE(detail::fire_trigger(g, t, events));
        g.pending = compute_decision(g);
        for (int i = 0; i < 20 && g.pending && !rolling(g, RollKind::RuleRoll); ++i) paced(g, neutral(g));
        ASSERT_TRUE(rolling(g, RollKind::RuleRoll));
        roll(g, {die});
        const Unit& stunned = unit_at(g, gants);
        EXPECT_EQ(hit_mod(g, stunned.models.front(), "Fleshborer", unit_at(g, unit), kShooting), die >= 4 ? -1 : 0);
    }
}

// Each unit stunned stays so until the start of the bearer's next turn: neither another unit's roll nor a later failed
// roll of its own ends it.
TEST(AR_Tripwires, AStunnedUnitStaysStunnedWhenAnotherMoveIsRolledFor) {
    Json castellan = attached(bearing(am("cadian_castellan", 30.0f), "Tripwires", "Cadian Castellan", "Recon Element"), 1);
    GameState gs = battle({castellan, am("cadian_shock_troops", 20.0f)}, {termagants(10.0f), termagants(30.0f)}, "Recon Element");
    const UnitId unit = place(gs, "Shock Trooper Sergeant", 10, 20);
    std::vector<UnitId> gants;
    for (Unit& u : gs.units) {
        if (u.side != Side::B) continue;
        row_at(u, 10, gants.empty() ? 26.0f : 15.0f, gants.empty() ? +1 : -1);
        gants.push_back(u.id);
    }
    ASSERT_EQ(gants.size(), 2u);
    gs = at_stage(gs, Stage::MoveUnits, Side::B);
    const auto moved = [&](UnitId u, MoveType type, int die) {
        detail::Trigger t = moment(RecordTrigger::EndsAnyMove, u);
        t.move = type;
        std::vector<GameEvent> events;
        ASSERT_TRUE(detail::fire_trigger(gs, t, events));
        gs.pending = compute_decision(gs);
        for (int i = 0; i < 20 && gs.pending && !rolling(gs, RollKind::RuleRoll); ++i) paced(gs, neutral(gs));
        ASSERT_TRUE(rolling(gs, RollKind::RuleRoll));
        roll(gs, {die});
    };
    const auto stunned = [&](UnitId u) {
        return hit_mod(gs, unit_at(gs, u).models.front(), "Fleshborer", unit_at(gs, unit), kShooting) == -1;
    };
    moved(gants[0], MoveType::Normal, 4);
    EXPECT_TRUE(stunned(gants[0]));
    EXPECT_FALSE(stunned(gants[1]));
    moved(gants[1], MoveType::Normal, 3);
    EXPECT_TRUE(stunned(gants[0]));
    EXPECT_FALSE(stunned(gants[1]));
    moved(gants[1], MoveType::Charge, 5);
    EXPECT_TRUE(stunned(gants[0]));
    EXPECT_TRUE(stunned(gants[1]));
    moved(gants[0], MoveType::Charge, 1);
    EXPECT_TRUE(stunned(gants[0]));
    EXPECT_TRUE(stunned(gants[1]));
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

TEST(AR_ScoutingOutriders, AnUnengagedWalkerWhollyWithin10OfAnEdgeGoesIntoStrategicReserves) {
    GameState gs = battle({am("armoured_sentinels", 20.0f), am("attilan_rough_riders", 30.0f), am("cadian_shock_troops", 40.0f)},
                          {termagants()}, "Recon Element");
    const UnitId walker = place(gs, "Armoured Sentinel", 5, 5);
    const UnitId riders = place(gs, "Rough Rider Sergeant", 25, 22);  // not within 10" of an edge
    place(gs, "Shock Trooper Sergeant", 40, 5);
    place(gs, "Termagants", 20, 41, Side::B);
    start_game_paced(gs);
    gs.command_points = {5, 5};
    drive(gs, [&](const GameState& g) { return window_at(g, WindowTiming::EndOfTurn) && turn_of(g) == Side::B; });
    ASSERT_TRUE(use_on(gs, "SCOUTING OUTRIDERS", walker).has_value());
    EXPECT_FALSE(use_on(gs, "SCOUTING OUTRIDERS", riders).has_value());
    EXPECT_EQ(uses_of(gs, "SCOUTING OUTRIDERS").size(), 1u);
    paced(gs, *use_on(gs, "SCOUTING OUTRIDERS", walker));
    EXPECT_NE(find_in_reserves(gs, walker), nullptr);
}

TEST(AR_CourageousDiversion, FeelNoPain6AndMinusOneToHitForModelsClosestToTheUnit) {
    GameState gs = battle({am("cadian_shock_troops", 20.0f), am("chimera", 40.0f), riding(am("kasrkin", 50.0f), 1)}, {termagants()}, "Recon Element");
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 20, 12);
    const UnitId tank = place(gs, "Chimera", 22, 5);
    const UnitId gants = place(gs, "Termagants", 20, 22, Side::B);
    start_game_paced(gs);
    gs.command_points = {5, 5};
    drive(gs, [&](const GameState& g) { return phase_start(g, Phase::Shooting) && turn_of(g) == Side::B; });
    row_at(unit_at(gs, gants), 20, 22);
    const auto use = use_on(gs, "COURAGEOUS DIVERSION", troops);
    ASSERT_TRUE(use.has_value());
    EXPECT_FALSE(use_on(gs, "COURAGEOUS DIVERSION", tank).has_value());
    const Model m = unit_at(gs, gants).models.front();
    EXPECT_EQ(unit_feel_no_pain(gs, unit_at(gs, troops)), std::nullopt);
    paced(gs, *use);
    EXPECT_EQ(unit_feel_no_pain(gs, unit_at(gs, troops)), std::optional<int>(6));
    EXPECT_EQ(hit_mod(gs, m, "Fleshborer", unit_at(gs, troops), kShooting), -1);
    EXPECT_EQ(hit_mod(gs, m, "Fleshborer", unit_at(gs, tank), kShooting), -1);  // the closest target is still the unit
    row_at(unit_at(gs, troops), 50, 5);
    EXPECT_EQ(hit_mod(gs, m, "Fleshborer", unit_at(gs, tank), kShooting), 0);
}

// ==== Shooting and death ====

TEST(AR_FinalDuty, AGunnerShootsBeforeItIsRemovedWhileTheFireCoordinatorLives) {
    GameState gs = battle({am("krieg_heavy_weapons_squad", 20.0f)});
    const UnitId squad = place(gs, "Fire Coordinator", 20, 10);
    const UnitId gants = place(gs, "Termagants", 20, 20, Side::B);
    gs = at_stage(gs, Stage::Shoot, Side::B);
    AttackFlow f;
    f.attacker = gants;
    gs.flow.attack = f;
    const Unit before = unit_at(gs, squad);
    const auto gunner = std::find_if(before.models.begin(), before.models.end(), [](const Model& m) { return m.type_name != "Fire Coordinator"; });
    ASSERT_NE(gunner, before.models.end());
    GameState g = gs;
    std::erase_if(unit_at(g, squad).models, [&](const Model& m) { return m.id == gunner->id; });
    ASSERT_TRUE(detail::queue_fight_on_death(g, before, *gunner));
    EXPECT_TRUE(g.flow.fights_on_death.front().shoot);
    EXPECT_EQ(g.flow.fights_on_death.front().on, 3);
    EXPECT_FALSE(detail::queue_fight_on_death(g, before, of_type(before, "Fire Coordinator")));
    // The Fire Coordinator destroyed before it: removed at once.
    Unit without = before;
    std::erase_if(without.models, [](const Model& m) { return m.type_name == "Fire Coordinator"; });
    GameState h = gs;
    unit_at(h, squad).models = without.models;
    EXPECT_FALSE(detail::queue_fight_on_death(h, without, *gunner));
}

TEST(AR_ToughToKill, DreirIsSetBackUpWithD3WoundsTheFirstTime) {
    GameState gs = battle({am("lord_marshal_dreir", 20.0f), am("death_riders", 40.0f)});
    const UnitId id = place(gs, "Lord Marshal Dreir", 20, 10);
    gs = at_stage(gs, Stage::Shoot, Side::B);
    const Unit before = unit_at(gs, id);
    const Model dreir = before.models.front();
    unit_at(gs, id).models.clear();
    detail::queue_set_back_up(gs, before, dreir);
    ASSERT_EQ(gs.flow.set_back_ups.size(), 1u);
    ScriptedDice dice{2, 6};
    std::vector<GameEvent> events;
    detail::make_set_back_up_roll(gs, dice, events);
    ASSERT_EQ(unit_at(gs, id).models.size(), 1u);
    EXPECT_EQ(unit_at(gs, id).models.front().wounds_remaining, 3);
    unit_at(gs, id).models.clear();
    detail::queue_set_back_up(gs, before, dreir);
    EXPECT_TRUE(gs.flow.set_back_ups.empty());  // only the first time
}

TEST(AR_ServoSentry, TheTempestorAquilonShootsWithItsSentryWeaponAfterADeepStrike) {
    GameState gs = battle({am("tempestus_aquilons", 20.0f), am("cadian_shock_troops", 40.0f)});
    const UnitId id = place(gs, "Tempestor Aquilon", 20, 20);
    const UnitId gants = place(gs, "Termagants", 20, 30, Side::B);
    gs = at_stage(gs, Stage::MoveUnits, Side::A, 2);
    detail::Trigger t = moment(RecordTrigger::SetUp, id);
    t.how = RecordSetUp::Reserves;
    EXPECT_EQ(triggers(gs, t, "Servo-sentry"), 0);
    t.how = RecordSetUp::DeepStrike;
    EXPECT_EQ(triggers(gs, t, "Servo-sentry"), 1);
    ASSERT_TRUE(fired(gs, t));
    const auto use = offered(gs, "Servo-sentry", id);
    ASSERT_TRUE(use.has_value()) << describe(gs, *gs.pending);
    row_at(unit_at(gs, gants), 20, 26, +1);
    paced(gs, *use);
    ASSERT_TRUE(deciding<decision::RuleShoot>(gs, Side::A)) << describe(gs, *gs.pending);
    const std::vector<ShotDeclaration> shots = shot_options(gs, unit_at(gs, id), ShootingType::Normal);
    ASSERT_FALSE(shots.empty());
    for (const ShotDeclaration& d : shots) {
        const Model* m = find_model(unit_at(gs, id), d.model);
        ASSERT_NE(m, nullptr);
        EXPECT_EQ(m->type_name, "Tempestor Aquilon");
        EXPECT_TRUE(has(m->weapons.at(d.weapon_index).name, "Sentry")) << m->weapons.at(d.weapon_index).name;
    }
    paced(gs, action::Shoot{id, ShootingType::Normal, {shots.front()}});
    EXPECT_TRUE(gs.flow.attack.has_value());
}

TEST(AR_FieryVengeance, OneAvengerShootsAtTheFlyingUnitThatDestroyedAFriendlyUnitNearIt) {
    const Json gargoyles = unit_json("library_tyranids/gargoyles.json", {{"Gargoyles", 10, {}}}, 40.0f);
    Json flyers = gargoyles;
    {
        const Json s = read_json_file(repo_root() / "data/units/library_tyranids/gargoyles.json");
        flyers["models"] = Json::array({{{"type", s.at("model_types")[0].at("name")}, {"count", 10},
                                         {"weapons", s.at("model_types")[0].at("default_weapons")}}});
    }
    GameState gs = battle({in_reserves(am("avenger_strike_fighter", 20.0f)), am("cadian_castellan", 30.0f), am("cadian_shock_troops", 50.0f)},
                          {termagants(), flyers});
    // The Avenger (AIRCRAFT) starts in strategic reserves (23.01): on the battlefield for the test.
    if (!gs.reserves.empty()) {
        gs.units.insert(gs.units.begin(), gs.reserves.front());
        gs.reserves.clear();
    }
    const UnitId plane = place(gs, "Avenger Strike Fighter", 20, 14);
    const UnitId officer = place(gs, "Cadian Castellan", 24, 14);
    place(gs, "Shock Trooper Sergeant", 50, 5);
    const UnitId walkers = place(gs, "Termagants", 40, 40, Side::B);
    const UnitId gargs = unit_with(gs, Side::B, flyers["models"][0]["type"].get<std::string>()).id;
    row_at(unit_at(gs, gargs), 20, 26, +1);
    gs = at_stage(gs, Stage::Shoot, Side::B);
    const auto avenged = [&](GameState& g, UnitId by) {
        const Unit dead = unit_at(g, officer);
        unit_at(g, officer).models.clear();
        detail::Trigger t = moment(RecordTrigger::Destroyed, officer);
        t.other = by;
        t.victim = dead.models.front();
        return fired(g, t) && offered(g, "Fiery Vengeance", plane).has_value();
    };
    GameState no = gs;
    EXPECT_FALSE(avenged(no, walkers));  // the Termagants can't FLY
    GameState far = gs;
    row_at(unit_at(far, officer), 40, 14);
    EXPECT_FALSE(avenged(far, gargs));
    GameState own = at_stage(gs, Stage::Shoot, Side::A);
    EXPECT_FALSE(avenged(own, gargs));  // the opponent's Shooting phase alone
    ASSERT_TRUE(avenged(gs, gargs));
    paced(gs, *offered(gs, "Fiery Vengeance", plane));
    if (deciding<decision::SelectRuleTargets>(gs, Side::A)) paced(gs, action::SelectRuleTargets{{gargs}});
    ASSERT_TRUE(deciding<decision::RuleShoot>(gs, Side::A)) << describe(gs, *gs.pending);
    ASSERT_TRUE(gs.flow.rule_shooter.has_value());
    EXPECT_EQ(gs.flow.rule_shooter->unit, plane);
    // Its shots at that unit alone.
    int at_it = 0;
    for (const ShotDeclaration& d : shot_options(gs, unit_at(gs, plane), ShootingType::Normal)) {
        const std::string why = refusal(gs, Side::A, action::Shoot{plane, ShootingType::Normal, {d}});
        EXPECT_EQ(why.empty(), d.target == gargs) << why;
        at_it += d.target == gargs;
    }
    EXPECT_GT(at_it, 0);
}

// ==== The milestone's own forms ====

TEST(D238_Forms, PassengersDisembarkFromTheRulesTransportAlone) {
    Json j = record_json("airborne_insertion");
    EXPECT_EQ(record_refusal(j), "accepted");
    j["effects"][0]["do"][0]["disembark"] = {{"passengers", false}};
    EXPECT_NE(record_refusal(j), "accepted");
    j["effects"][0]["do"][0]["disembark"] = {{"passengers", true}, {"mode", "rapid"}};
    EXPECT_NE(record_refusal(j), "accepted");
}

TEST(D238_Forms, AStratagemsLastingTriggerNeedsALifetimeAndAnEnemysCharge) {
    Json j = record_json("minefield");
    EXPECT_EQ(record_refusal(j), "accepted");
    Json bad = j;
    bad["effects"][0]["decision"] = "optional";
    EXPECT_TRUE(has(record_refusal(bad), "D-238")) << record_refusal(bad);
    bad = j;
    bad["effects"][0]["when"]["units"]["side"] = "friendly";
    EXPECT_TRUE(has(record_refusal(bad), "D-165")) << record_refusal(bad);
    bad = j;
    bad["effects"][0]["when"] = {{"on", "start_of_turn"}};
    EXPECT_NE(record_refusal(bad), "accepted");
}

TEST(D238_Forms, AKeywordOfTheMusterWhileTheWarlordIsOfAKind) {
    Json j = record_json("fire_zone_purge");
    EXPECT_EQ(record_refusal(j), "accepted");
    j["muster"]["keywords"][0]["if_warlord"] = {{"side", "enemy"}};
    EXPECT_NE(record_refusal(j), "accepted");
}

// ==== D238_Replay: tests/replays/m208_hasty_extraction.json (army rules on: a charge target embarks) ====

namespace {


std::filesystem::path m208_path() { return repo_root() / "tests/replays/m208_hasty_extraction.json"; }

// A Cadian Castellan 1" from a Chimera with Kasrkin aboard, ten Termagants 5" from the Castellan; side B first, seed 211.
GameState m208_initial() {
    // The rules M209 and M210 apply are left out: the file is the game M208 recorded.
    std::vector<std::string> later = wh40k::test::m209_rule_names();
    later.insert(later.end(), wh40k::test::m210_rule_names().begin(), wh40k::test::m210_rule_names().end());
    Lift l = lift("", "Mechanised Assault", 1.0f, later);
    const Model& hull = unit_at(l.gs, l.chimera).models.front();
    unit_at(l.gs, l.chimera).models.front().position = wh40k::test::at(30, 24);
    unit_at(l.gs, l.squad).models.front().position =
        wh40k::test::at(30, 24.0f - hull.base.diameter_mm / 2.0f / MM_PER_INCH - 1.5f);
    place(l.gs, "Termagants", 26, 24.0f - hull.base.diameter_mm / 2.0f / MM_PER_INCH - 7.5f, Side::B);
    l.gs.first_turn = Side::B;
    l.gs.dice.seed = 211;
    return l.gs;
}

// In side B's first Charge phase the Termagants declare a charge at the Castellan; just after they select it, side A uses
// HASTY EXTRACTION and the Castellan embarks; every other answer neutral. It stops at the new choice of charge targets.
Match m208_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    const GameState& start = match.state();
    const UnitId squad = [&] {
        GameState copy = start;
        return unit_with(copy, Side::A, "Cadian Castellan").id;
    }();
    const UnitId gants = [&] {
        GameState copy = start;
        return unit_with(copy, Side::B, "Termagants").id;
    }();
    bool used = false;
    for (int guard = 0; guard < 800 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        GameAction a = neutral(gs);
        if (deciding<decision::SelectChargeTargets>(gs, Side::B)) {
            if (used) break;
            a = action::StartChargeMove{gants, {squad}};
        } else if (deciding<decision::Charge>(gs, Side::B)) {
            a = action::DeclareCharge{gants};
        } else if (window_at(gs, WindowTiming::AfterChargeTargetsSelected)) {
            const std::optional<action::UseStratagem> use = use_on(gs, "HASTY EXTRACTION", squad);
            if (use) {
                a = *use;
                used = true;
            }
        } else if (const auto* e = std::get_if<decision::Embark>(&gs.pending->kind)) {
            a = action::Embark{e->unit, transports_to_embark(gs, e->unit).at(0)};
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(used);
    return match;
}

}  // namespace

TEST(D238_Replay, TheM208ReplayEmbarksAChargeTarget) {
    const Replay saved = load_replay(m208_path());
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    EXPECT_TRUE(deciding<decision::SelectChargeTargets>(r.final_state, Side::B));
    ASSERT_EQ(r.final_state.embarked.size(), 2u);  // the Kasrkin, and the Castellan since the charge
    const Match match = m208_match(m208_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m208_hasty_extraction.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D238_Replay.DISABLED_RegenerateM208Replay
TEST(D238_Replay, DISABLED_RegenerateM208Replay) {
    const Match match = m208_match(m208_initial());
    Replay replay = match.to_replay(
        "M208 (D-238): a battle with army rules on (Mechanised Assault): a Cadian Castellan beside a Chimera with Kasrkin "
        "aboard against ten Termagants, side B first, seed 211. In side B's first Charge phase the Termagants select the "
        "Castellan as their charge target; side A uses HASTY EXTRACTION, the Castellan embarks within the Chimera and the "
        "Termagants select their charge targets again; every other answer neutral; it stops there.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m208_path());
}
