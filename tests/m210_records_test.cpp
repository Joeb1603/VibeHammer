// M210 (D-240): the Astra Militarum long tail (D-230's cases LA1-LA5): a unit that joins another and counts as part of it
// (Loyal Protector, LA1), a bodyguard unit two Leader units can lead (Unit Composition, LA2), enemy units shot at while
// engaged and models paid for the wounds (CALLOUS SACRIFICE, LA3), and the Deathstrike's target marker and its missile that
// selects no target (LA4). LA5 (the Aegis Defence Line) is out: D-240.

#include "support/astra_fixtures.hpp"

#include <map>
#include <utility>

#include "core/data/attachment.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/model/unit_join.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/transports.hpp"

using namespace astra;
using wh40k::test::at;
using wh40k::test::weapon_index;

namespace {

const std::vector<std::string>& m210_files() {
    static const std::vector<std::string> files{"callous_sacrifice", "deathstrike_missile", "loyal_protector_nork_deddog",
                                                "loyal_protector_ogryn_bodyguard", "unit_composition"};
    return files;
}

// The Loyal Protector's own rule, as a roster's scenario writes it (its record's muster part).
Json protector_join() { return record_json("loyal_protector_ogryn_bodyguard").at("muster").at("join"); }
Json two_leaders() { return record_json("unit_composition").at("muster").at("leaders"); }
Json joining(Json unit) {
    unit["joins"] = protector_join();
    unit.erase("formation");
    return unit;
}
Json joined(Json unit, int to) { return attached(joining(std::move(unit)), to); }
Json led_by_two(Json unit) {
    unit["leaders"] = two_leaders();
    return unit;
}

const Unit& side_a(const GameState& gs) {
    for (const Unit& u : gs.units) {
        if (u.side == Side::A) return u;
    }
    throw std::logic_error("no unit of side A");
}

std::string build_refusal(const std::vector<Json>& a) {
    try {
        (void)battle(a);
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

const Faction& am_faction() { return *find_faction(factions().all, kAM); }

std::vector<ArmyProblem> problems_of(const ArmyList& l) { return army_problems(l, am_faction(), factions().resolve); }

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

// The neutral answer to the pending decision, its dice the game's own.
void step(GameState& gs) { (void)apply_action_paced(gs, decider(gs), neutral(gs)); }

template <class E>
std::vector<E> events_of(const std::vector<GameEvent>& events) {
    std::vector<E> out;
    for (const GameEvent& e : events) {
        if (const auto* x = std::get_if<E>(&e)) out.push_back(*x);
    }
    return out;
}

}  // namespace

// ==== The survey ====

TEST(D240_Survey, EveryM210RowButTheAegisDefenceLinesIsAppliedByItsRecord) {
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
    int applied = 0;
    std::set<std::string> out;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M210") continue;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        if (name == "Deployment" || name == "Emplacement Platform") {  // LA5: its datasheet doesn't load (D-240): no key
            EXPECT_EQ(it, status.end());
            out.insert(name);
            continue;
        }
        ASSERT_NE(it, status.end());
        for (const std::string& s : it->second) EXPECT_EQ(s, "record");
        ++applied;
    }
    EXPECT_EQ(applied, 5);
    EXPECT_EQ(out.size(), 2u);
}

TEST(D240_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    for (const std::string& file : m210_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    }
}

// ==== LA1: Loyal Protector ====

TEST(AR_LoyalProtector, TheModelJoinsACommandSquadLeadingAUnitAndCountsAsPartOfIt) {
    const Json troops = am("cadian_shock_troops", 20.0f);
    const Json squad = attached(am("cadian_command_squad", 20.0f), 0);
    const GameState gs = battle({troops, squad, joined(am("ogryn_bodyguard", 20.0f), 1)});
    const Unit& u = side_a(gs);
    ASSERT_EQ(std::count_if(gs.units.begin(), gs.units.end(), [](const Unit& x) { return x.side == Side::A; }), 1);
    ASSERT_EQ(u.models.size(), 16u);
    EXPECT_EQ(u.starting_strength, 16);  // "its Starting Strength is increased accordingly"
    ASSERT_EQ(u.attached.size(), 2u);
    EXPECT_EQ(u.attached[0].role, AttachedRole::Leader);
    EXPECT_EQ(u.attached[1].role, AttachedRole::Joined);
    EXPECT_EQ(u.attached[1].joined_to, std::optional<std::uint32_t>(0));
    // "This model then counts as part of that COMMAND SQUAD": no bodyguard model, so the unit's T is the troops' (19.02).
    const Model& ogryn = u.models.back();
    EXPECT_EQ(ogryn.type_name, "Ogryn Bodyguard");
    EXPECT_EQ(leading_part_of(u, ogryn.id), &u.attached[0]);
    EXPECT_FALSE(is_bodyguard_model(u, ogryn.id));
    EXPECT_EQ(target_toughness(gs, u), 3);
    // It keeps its own datasheet's keywords and abilities (19.03, 19.04).
    EXPECT_TRUE(model_has_keyword(u, ogryn, "Loyal Protector"));
    EXPECT_FALSE(model_has_keyword(u, u.models.front(), "Loyal Protector"));
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    // 05.03: the CHARACTER models' groups come after the Shock Troops', the Ogryn's own among them.
    const auto groups = create_allocation_groups(u);
    ASSERT_GE(groups.size(), 3u);
    EXPECT_FALSE(groups.front().character);
    EXPECT_TRUE(groups.back().character);
    EXPECT_TRUE(std::any_of(groups.begin(), groups.end(), [&ogryn](const AllocationGroup& g) {
        return g.character && g.models == std::vector<ModelId>{ogryn.id};
    }));
    const std::string name = attached_unit_name(u);
    EXPECT_TRUE(has(name, "Ogryn Bodyguard")) << name;
}

TEST(AR_LoyalProtector, JoinedToACommandSquadOnItsOwnTheyAreOneUnitThatIsNoAttachedUnit) {
    const GameState gs = battle({am("cadian_command_squad", 20.0f), joined(am("ogryn_bodyguard", 20.0f), 0)});
    const Unit& u = side_a(gs);
    EXPECT_EQ(u.models.size(), 6u);
    EXPECT_EQ(u.starting_strength, 6);
    EXPECT_FALSE(is_attached(u));  // 19.01: nobody leads it
    ASSERT_EQ(u.attached.size(), 1u);
    EXPECT_FALSE(u.attached[0].joined_to.has_value());
    EXPECT_TRUE(is_bodyguard_model(u, u.models.back().id));
    EXPECT_EQ(target_toughness(gs, u), 6);  // 05.02: no bodyguard unit, so the highest of its models'
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

TEST(AR_LoyalProtector, WithNoCommandSquadItTakesNoPartAndCountsAsDestroyed) {
    const Json ogryn = joining(am("ogryn_bodyguard", 30.0f));
    const GameState gs = battle({am("cadian_shock_troops", 20.0f), ogryn});
    const auto it = std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& u) { return u.name == "Ogryn Bodyguard"; });
    ASSERT_NE(it, gs.units.end());
    EXPECT_TRUE(it->models.empty());
    EXPECT_TRUE(is_destroyed(*it));
    EXPECT_EQ(it->starting_strength, 1);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    // It is set up nowhere.
    Json placed = ogryn;
    placed["formation"] = am("ogryn_bodyguard", 30.0f).at("formation");
    EXPECT_TRUE(has(build_refusal({am("cadian_shock_troops", 20.0f), placed}), "takes no part"));
    Json reserves = ogryn;
    reserves["reserves"] = true;
    EXPECT_TRUE(has(build_refusal({am("cadian_shock_troops", 20.0f), reserves}), "takes no part"));
}

TEST(AR_LoyalProtector, ItMustJoinOneCommandSquadAndEachHasOneAtMost) {
    const Json squad = am("cadian_command_squad", 20.0f);
    // "must join one COMMAND SQUAD unit from your army".
    EXPECT_TRUE(has(build_refusal({squad, joining(am("ogryn_bodyguard", 30.0f))}), "must join"));
    // "a COMMAND SQUAD cannot have more than one LOYAL PROTECTOR model joined to it".
    EXPECT_TRUE(has(build_refusal({squad, joined(am("ogryn_bodyguard", 30.0f), 0), joined(am("nork_deddog", 40.0f), 0)}),
                    "at most one LOYAL PROTECTOR"));
    // A second one is left with no COMMAND SQUAD to join: it takes no part.
    const GameState gs = battle({squad, joined(am("ogryn_bodyguard", 30.0f), 0), joining(am("nork_deddog", 40.0f))});
    EXPECT_EQ(side_a(gs).models.size(), 6u);
    EXPECT_TRUE(is_destroyed(unit_at(gs, gs.units[1].id)));
    // Only a COMMAND SQUAD.
    EXPECT_TRUE(has(build_refusal({am("cadian_shock_troops", 20.0f), joined(am("ogryn_bodyguard", 30.0f), 0)}),
                    "it joins a COMMAND SQUAD unit"));
    // Without the rule (its record), it is neither a leader nor a support unit.
    EXPECT_TRUE(has(build_refusal({squad, attached(am("ogryn_bodyguard", 30.0f), 0)}), "19.01"));
}

TEST(AR_LoyalProtector, ItEmbarksWhereItsUnitCanTakingTheSpaceOfThreeModels) {
    // The Taurox Prime: 12 MILITARUM TEMPESTUS INFANTRY or INFANTRY CHARACTER models, no rule of its own for OGRYN models.
    Json squad = am("militarum_tempestus_command_squad", 20.0f);
    squad.erase("formation");
    squad["embarked_in"] = 2;
    const GameState gs = battle({squad, joined(am("ogryn_bodyguard", 20.0f), 0), am("taurox_prime", 40.0f)});
    ASSERT_EQ(gs.embarked.size(), 1u);
    const Unit& u = gs.embarked.front().unit;
    ASSERT_EQ(u.models.size(), 6u);
    EXPECT_EQ(spaces_used(gs, gs.embarked.front().transport), 8);  // 5 + 3
    Unit taurox = *gs.find_unit(gs.embarked.front().transport);
    const auto refusal_at = [&](int capacity) {
        taurox.transport->capacity = capacity;
        return capacity_problem(taurox, u, 0, &gs).value_or(std::string());
    };
    EXPECT_EQ(refusal_at(8), std::string());
    EXPECT_NE(refusal_at(7), std::string());
    // "it can embark within any TRANSPORT that unit can embark within": a TRANSPORT of MILITARUM TEMPESTUS models alone.
    taurox.transport->any_of = {{"Militarum Tempestus", "Infantry"}};
    EXPECT_EQ(refusal_at(8), std::string());
    // Not where the COMMAND SQUAD itself can't.
    taurox.transport->any_of = {{"Ogryn"}};
    EXPECT_NE(refusal_at(12), std::string());
}

TEST(AR_LoyalProtector, TheOfficersOfTheUnitItIsInHaveFeelNoPain4WhileItIsThere) {
    // The Ogryn Bodyguard rule (M206, D-236), in play now that the model can be in an OFFICER's unit.
    GameState gs = battle({led_by_two(am("cadian_shock_troops", 20.0f)), attached(am("cadian_command_squad", 20.0f), 0),
                           joined(am("ogryn_bodyguard", 20.0f), 1), attached(am("cadian_castellan", 20.0f), 0)});
    const auto of = [&gs](const std::string& type) {
        const Unit& u = side_a(gs);
        for (const Model& m : u.models) {
            if (m.type_name == type) return model_feel_no_pain(gs, u, m);
        }
        throw std::logic_error("no " + type);
    };
    EXPECT_EQ(of("Cadian Commander"), std::optional<int>(4));
    EXPECT_EQ(of("Cadian Castellan"), std::optional<int>(4));  // "one or more OFFICER models ... in the same unit"
    EXPECT_EQ(of("Shock Trooper"), std::nullopt);
    EXPECT_EQ(of("Ogryn Bodyguard"), std::optional<int>(6));
    Unit& u = unit_at(gs, side_a(gs).id);
    std::erase_if(u.models, [](const Model& m) { return m.type_name == "Ogryn Bodyguard"; });
    EXPECT_EQ(of("Cadian Commander"), std::nullopt);
}

TEST(AR_LoyalProtector, ARosterJoinsItWithItsRulesCheckedAndWritesThemIntoTheBattle) {
    ArmyList l = list_with({am("cadian_shock_troops", 20.0f), am("cadian_command_squad", 20.0f), am("ogryn_bodyguard", 20.0f)},
                           "Combined Arms");
    const auto reasons = [](const ArmyList& list) {
        std::string out;
        for (const ArmyProblem& p : problems_of(list)) out += (p.unit ? std::to_string(*p.unit) : std::string("-")) + " " + p.reason + "\n";
        return out;
    };
    // Unjoined while it could join: a problem; joined: none.
    EXPECT_TRUE(has(reasons(l), "3 19.01 (D-240): Ogryn Bodyguard must join")) << reasons(l);
    l.units[2].attached_to = 1;
    l.units[3].attached_to = 2;
    EXPECT_EQ(reasons(l), std::string());
    // "This model cannot be selected as your WARLORD and cannot be given Enhancements".
    ArmyList bad = l;
    bad.units[3].enhancement = ArmyEnhancement{"Grand Strategist", "Combined Arms", "Ogryn Bodyguard"};
    EXPECT_TRUE(has(reasons(bad), "cannot be given Enhancements")) << reasons(bad);
    bad = l;
    bad.roster->warlord = ArmyWarlord{3, "Ogryn Bodyguard"};
    EXPECT_NE(reasons(bad), std::string());
    // With no COMMAND SQUAD in the army it is legal, and takes no part.
    ArmyList none = l;
    none.units.erase(none.units.begin() + 2);
    none.units[2].attached_to.reset();
    EXPECT_EQ(reasons(none), std::string());

    const auto battle_of = [](const ArmyList& a) {
        ArmyList mine = a;
        ArmyList theirs = tyranids_strike_force();
        Json scenario = custom_battle_scenario(mine, theirs, Side::A, factions().all, factions().resolve);
        add_army_rules(scenario, mine, theirs, factions().all, factions().resolve);
        return build_game_state(scenario, factions().resolve);
    };
    const GameState gs = battle_of(l);
    const auto it = std::find_if(gs.units.begin(), gs.units.end(), [](const Unit& x) { return x.name == "Cadian Shock Troops"; });
    ASSERT_NE(it, gs.units.end());
    const Unit& u = *it;
    EXPECT_EQ(u.models.size(), 16u);
    EXPECT_EQ(u.starting_strength, 16);
    const GameState without = battle_of(none);
    EXPECT_TRUE(std::any_of(without.units.begin(), without.units.end(), [](const Unit& x) {
        return x.name == "Ogryn Bodyguard" && x.models.empty() && x.points > 0;  // its points are spent (D-240)
    }));
}

// ==== LA2: Unit Composition ====

TEST(AR_UnitComposition, TwoLeaderUnitsLeadOneBodyguardUnitOneCommandSquadAtMost) {
    const Json troops = led_by_two(am("cadian_shock_troops", 20.0f));
    const Json squad = attached(am("cadian_command_squad", 20.0f), 0);
    const Json castellan = attached(am("cadian_castellan", 20.0f), 0);
    const GameState gs = battle({troops, castellan, squad});
    const Unit& u = side_a(gs);
    ASSERT_EQ(u.models.size(), 16u);
    EXPECT_EQ(u.starting_strength, 16);
    ASSERT_EQ(u.attached.size(), 2u);
    EXPECT_EQ(u.attached[0].role, AttachedRole::Leader);
    EXPECT_EQ(u.attached[1].role, AttachedRole::Leader);
    EXPECT_NE(u.attached[0].name, u.attached[1].name);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    // "up to two Leader units", "no more than one of those units is a COMMAND SQUAD unit".
    EXPECT_TRUE(has(build_refusal({troops, castellan, squad, castellan}), "up to 2"));
    EXPECT_TRUE(has(build_refusal({troops, squad, squad}), "no more than one of its leader units can be a COMMAND SQUAD"));
    // Without the rule, one (24.22).
    EXPECT_TRUE(has(build_refusal({am("cadian_shock_troops", 20.0f), castellan, squad}), "already has a leader unit"));
}

TEST(AR_UnitComposition, ARosterReadsItFromTheDatasheetsRecord) {
    ArmyList l = list_with({am("cadian_shock_troops", 20.0f), am("cadian_command_squad", 20.0f), am("kasrkin", 20.0f),
                            am("cadian_castellan", 20.0f)},
                           "Combined Arms");
    l.units[0].attached_to = 1;  // the Castellan and the Command Squad with the Shock Troops
    l.units[2].attached_to = 1;
    EXPECT_EQ(problems_of(l), std::vector<ArmyProblem>{});
    // The Kasrkin have no such rule: one leader unit.
    l.units[0].attached_to = 3;
    l.units[4].attached_to = 3;
    const auto problems = problems_of(l);
    ASSERT_FALSE(problems.empty());
    EXPECT_TRUE(has(problems.front().reason, "24.22")) << problems.front().reason;
}

// ==== LA3: CALLOUS SACRIFICE ====

namespace {

// Side A's Cadian Shock Troops engaged with a Carnifex, a Leman Russ behind them; side B's Termagants far off. In side A's
// first Shooting phase, CALLOUS SACRIFICE not yet used.
struct Combat {
    GameState gs;
    UnitId troops, tank, fex, gants;
};
Combat combat() {
    Combat c{battle({am("cadian_shock_troops", 15.0f), am("leman_russ_battle_tank", 40.0f)}, {carnifex(15.0f), termagants(45.0f)},
                    "Siege Regiment"),
             {}, {}, {}, {}};
    c.tank = place(c.gs, "Leman Russ Battle Tank", 30, 6);
    c.troops = place(c.gs, "Shock Trooper Sergeant", 10, 20);
    c.fex = place(c.gs, "Carnifex", 12, 23, Side::B);
    c.gants = place(c.gs, "Termagants", 40, 40, Side::B);
    start_game_paced(c.gs);
    drive(c.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    c.gs.command_points = {3, 3};
    return c;
}

const std::string kCannon = "Leman Russ battle cannon";
const std::string kSacrifice = "CALLOUS SACRIFICE";

action::Shoot tank_shot(const GameState& gs, UnitId tank, const std::string& weapon, UnitId target) {
    const Model& m = unit_at(gs, tank).models.front();
    return action::Shoot{tank, ShootingType::Normal, {ShotDeclaration{m.id, weapon_index(m, weapon), 0, target}}};
}

}  // namespace

TEST(AR_CallousSacrifice, ItTargetsAPlatoonUnitEngagedWithAnEnemyUnit) {
    Combat c = combat();
    ASSERT_TRUE(is_engaged(c.gs, unit_at(c.gs, c.troops)));
    EXPECT_TRUE(use_on(c.gs, kSacrifice, c.troops).has_value());
    EXPECT_FALSE(use_on(c.gs, kSacrifice, c.tank).has_value());  // no PLATOON unit
    GameState apart = c.gs;
    row_at(unit_at(apart, c.fex), 40, 35);
    EXPECT_FALSE(use_on(apart, kSacrifice, c.troops).has_value());  // "within Engagement Range of one or more enemy units"
}

TEST(AR_CallousSacrifice, TheEnemyUnitsEngagedWithItAloneCanBeSelectedAsTargets) {
    Combat c = combat();
    const auto cannon = [&](const GameState& gs) { return refusal(gs, Side::A, tank_shot(gs, c.tank, kCannon, c.fex)); };
    EXPECT_TRUE(has(cannon(c.gs), "17.03")) << cannon(c.gs);  // [BLAST] at an engaged MONSTER
    paced(c.gs, use_on(c.gs, kSacrifice, c.troops).value());
    ASSERT_TRUE(deciding<decision::Shoot>(c.gs, Side::A));
    EXPECT_EQ(cannon(c.gs), std::string());
    // 17.03's penalty is no matter of selecting targets: it stays.
    EXPECT_TRUE(engagement_lifted(c.gs, unit_at(c.gs, c.fex), false));
    // Engaged with another unit of side A too, the Carnifex is no target again.
    GameState both = c.gs;
    row_at(unit_at(both, c.tank), 14, 28);
    if (is_engaged(both, unit_at(both, c.tank))) EXPECT_FALSE(engagement_lifted(both, unit_at(both, c.fex), false));
    // Until the end of the phase.
    drive(c.gs, [](const GameState& g) { return deciding<decision::Charge>(g, Side::A); });
    EXPECT_FALSE(engagement_lifted(c.gs, unit_at(c.gs, c.fex), false));
}

TEST(AR_CallousSacrifice, AnInfantryUnitEngagedWithItCanBeTargeted) {
    Combat c = combat();
    row_at(unit_at(c.gs, c.gants), 10, 22);  // 04.02: an engaged unit that is no MONSTER or VEHICLE is no target
    row_at(unit_at(c.gs, c.fex), 45, 40);
    ASSERT_TRUE(is_engaged(c.gs, unit_at(c.gs, c.gants)));
    const auto cannon = [&](const GameState& gs) { return refusal(gs, Side::A, tank_shot(gs, c.tank, kCannon, c.gants)); };
    EXPECT_TRUE(has(cannon(c.gs), "04.02")) << cannon(c.gs);
    paced(c.gs, use_on(c.gs, kSacrifice, c.troops).value());
    EXPECT_EQ(cannon(c.gs), std::string());
    // Its own shooting stays close-quarters shooting (10.06): the lift is about targets, not its shooting type.
    EXPECT_EQ(eligible_shooting_types(c.gs, unit_at(c.gs, c.troops)), std::vector<ShootingType>{ShootingType::CloseQuarters});
}

TEST(AR_CallousSacrifice, OneModelIsDestroyedForEach4PlusOnceTheAttacksAreResolved) {
    Combat c = combat();
    paced(c.gs, use_on(c.gs, kSacrifice, c.troops).value());
    const std::size_t before = unit_at(c.gs, c.troops).models.size();
    const int wounds = unit_at(c.gs, c.fex).models.front().wounds_remaining;
    paced(c.gs, tank_shot(c.gs, c.tank, kCannon, c.fex));
    int lost = 0;
    bool rolled = false;
    std::size_t at_roll = 0;
    for (int i = 0; i < 80 && c.gs.pending && !deciding<decision::Shoot>(c.gs, Side::A); ++i) {
        if (rolling(c.gs, RollKind::RuleRoll)) {
            // "after the attacking unit has finished making its attacks": one D6 per wound lost.
            EXPECT_FALSE(rolled);
            rolled = true;
            at_roll = unit_at(c.gs, c.troops).models.size();
            lost = wounds - unit_at(c.gs, c.fex).models.front().wounds_remaining;
            ASSERT_GT(lost, 2);
            ASSERT_EQ(roll_dice_info(c.gs)->dice, lost);
            std::vector<int> dice(static_cast<std::size_t>(lost), 3);
            dice[0] = 4;
            dice[1] = 6;
            roll(c.gs, dice);
            continue;
        }
        if (rolling(c.gs, RollKind::RandomAttacks)) {
            roll(c.gs, {6});
            continue;
        }
        if (const auto info = roll_dice_info(c.gs); info && (rolling(c.gs, RollKind::Hit) || rolling(c.gs, RollKind::Wound))) {
            roll(c.gs, std::vector<int>(static_cast<std::size_t>(info->dice), 5));
            continue;
        }
        if (const auto info = roll_dice_info(c.gs); info && rolling(c.gs, RollKind::Save)) {
            std::vector<int> dice(static_cast<std::size_t>(info->dice), 6);
            dice[0] = 1;
            roll(c.gs, dice);
            continue;
        }
        step(c.gs);
    }
    ASSERT_TRUE(rolled);
    EXPECT_EQ(at_roll, before);
    EXPECT_EQ(unit_at(c.gs, c.troops).models.size(), before - 2);
}

TEST(AR_CallousSacrifice, WithoutItNoWoundIsRolledFor) {
    Combat c = combat();
    paced(c.gs, tank_shot(c.gs, c.tank, "Lascannon", c.fex));
    const std::size_t before = unit_at(c.gs, c.troops).models.size();
    for (int i = 0; i < 80 && c.gs.pending && !deciding<decision::Shoot>(c.gs, Side::A); ++i) {
        ASSERT_FALSE(rolling(c.gs, RollKind::RuleRoll));
        step(c.gs);
    }
    EXPECT_EQ(unit_at(c.gs, c.troops).models.size(), before);
}

// ==== LA4: the Deathstrike ====

namespace {

const std::string kMissile = "Deathstrike Missile";

// The Deathstrike at (20, 6); side B's Termagants and a Carnifex far north, a second Termagants unit within 6" of the
// first; side A's Cadian Shock Troops near them. At side A's first Shoot decision.
struct Launch {
    GameState gs;
    UnitId strike, troops, near, other, fex;
};
Launch launch(bool marked) {
    Launch l{battle({am("deathstrike", 20.0f), am("cadian_shock_troops", 40.0f)}, {termagants(10.0f), termagants(25.0f), carnifex(50.0f)}),
             {}, {}, {}, {}, {}};
    l.strike = place(l.gs, "Deathstrike", 20, 6);
    l.troops = place(l.gs, "Shock Trooper Sergeant", 18, 28);
    std::vector<UnitId> gants;
    for (const Unit& u : l.gs.units) {
        if (u.side == Side::B && u.models.front().type_name == "Termagants") gants.push_back(u.id);
    }
    l.near = gants.at(0);
    l.other = gants.at(1);
    row_at(unit_at(l.gs, l.near), 18, 33);
    row_at(unit_at(l.gs, l.other), 40, 40);
    l.fex = place(l.gs, "Carnifex", 20, 37, Side::B);
    if (marked) l.gs.markers.push_back(RuleMarker{Side::A, "Deathstrike Target marker", at(20, 33), 40.0f, l.strike});
    start_game_paced(l.gs);
    drive(l.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    return l;
}
action::Shoot fire(const GameState& gs, UnitId unit, const std::string& weapon, UnitId target) {
    const Model& m = unit_at(gs, unit).models.front();
    return action::Shoot{unit, ShootingType::Normal, {ShotDeclaration{m.id, weapon_index(m, weapon), 0, target}}};
}
const RuleMarker* marker_of(const GameState& gs, UnitId unit) { return target_marker(gs, unit_at(gs, unit)); }

}  // namespace

TEST(AR_DeathstrikeMissile, SelectedToShootItPlacesItsMarkerAnywhereThenMovesItElsewhere) {
    Launch l = launch(false);
    EXPECT_EQ(marker_of(l.gs, l.strike), nullptr);
    paced(l.gs, fire(l.gs, l.strike, "Heavy bolter", l.near));  // "in addition to resolving this model's ranged attacks"
    ASSERT_TRUE(offered(l.gs, kMissile).has_value());
    paced(l.gs, *offered(l.gs, kMissile));
    ASSERT_TRUE(deciding<decision::PlaceMarker>(l.gs, Side::A));
    paced(l.gs, action::PlaceMarker{at(45, 40)});  // in the opponent's deployment zone, over its models
    ASSERT_NE(marker_of(l.gs, l.strike), nullptr);
    EXPECT_EQ(marker_of(l.gs, l.strike)->position, at(45, 40));
    EXPECT_EQ(Json(l.gs).get<GameState>(), l.gs);
    drive(l.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A) && !g.flow.attack; });

    // Its next Shooting phase: the marker moves, elsewhere; it stays one marker.
    drive(l.gs, [](const GameState& g) { return g.flow.battle_round == 2 && deciding<decision::Shoot>(g, Side::A); });
    paced(l.gs, action::Shoot{l.strike, ShootingType::Normal, {}});  // with no weapon: its marker alone
    ASSERT_TRUE(offered(l.gs, kMissile).has_value());
    paced(l.gs, *offered(l.gs, kMissile));
    ASSERT_TRUE(deciding<decision::PlaceMarker>(l.gs, Side::A));
    EXPECT_NE(refusal(l.gs, Side::A, action::PlaceMarker{at(45, 40)}), std::string());  // "anywhere else"
    EXPECT_NE(refusal(l.gs, Side::A, action::PlaceMarker{at(-3, 40)}), std::string());
    const auto events = paced(l.gs, action::PlaceMarker{at(20, 33)});
    EXPECT_EQ(l.gs.markers.size(), 1u);
    EXPECT_EQ(marker_of(l.gs, l.strike)->position, at(20, 33));
    const auto changes = events_of<event::MarkerChanged>(events);
    ASSERT_EQ(changes.size(), 2u);
    EXPECT_TRUE(changes[0].removed);
    EXPECT_FALSE(changes[1].removed);
    // It has been selected to shoot: not again this phase.
    drive(l.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A) && !g.flow.attack; });
    EXPECT_NE(refusal(l.gs, Side::A, action::Shoot{l.strike, ShootingType::Normal, {}}), std::string());
}

TEST(AR_DeathstrikeMissile, AUnitWithoutTheRuleOrWithItsMissileShotShootsNothing) {
    Launch l = launch(true);
    EXPECT_EQ(refusal(l.gs, Side::A, action::Shoot{l.strike, ShootingType::Normal, {}}), std::string());
    EXPECT_TRUE(has(refusal(l.gs, Side::A, action::Shoot{l.troops, ShootingType::Normal, {}}), "D-016"));
    Weapon& w = unit_at(l.gs, l.strike).models.front().weapons.at(weapon_index(unit_at(l.gs, l.strike).models.front(), kMissile));
    w.one_shot_spent = true;  // "if it has not shot with its Deathstrike missile this battle"
    EXPECT_NE(refusal(l.gs, Side::A, action::Shoot{l.strike, ShootingType::Normal, {}}), std::string());
    paced(l.gs, fire(l.gs, l.strike, "Heavy bolter", l.near));
    EXPECT_FALSE(offered(l.gs, kMissile).has_value());
}

TEST(AR_DeathstrikeMissile, ItsMissileHitsEachUnitWithin6OfItsMarkerAndSelectsNoTarget) {
    Launch l = launch(true);
    const action::Shoot shot = fire(l.gs, l.strike, kMissile, l.near);
    EXPECT_EQ(refusal(l.gs, Side::A, shot), std::string());
    // The units within 6" of the marker's centre: an enemy unit beyond it names no attack.
    EXPECT_NE(refusal(l.gs, Side::A, fire(l.gs, l.strike, kMissile, l.other)), std::string());
    const auto shots = resolved_shots(l.gs, unit_at(l.gs, l.strike), shot.shots);
    std::vector<UnitId> hit;
    for (const ShotDeclaration& d : shots) hit.push_back(d.target);
    EXPECT_EQ(hit, (std::vector<UnitId>{l.near, l.fex, l.troops}));  // enemies first, then side A's own

    const auto before = [&](UnitId u) { return unit_at(l.gs, u).models.size(); };
    const std::size_t gants = before(l.near);
    const std::size_t troops = before(l.troops);
    paced(l.gs, shot);
    EXPECT_FALSE(offered(l.gs, kMissile).has_value());  // no marker moved in the phase the missile is shot
    int volleys = 0;
    std::vector<int> attacks;
    for (int i = 0; i < 200 && l.gs.pending && !deciding<decision::Shoot>(l.gs, Side::A); ++i) {
        if (rolling(l.gs, RollKind::RandomAttacks)) {
            ++volleys;
            roll(l.gs, {3, 4});  // 2D6, for each unit on its own
            continue;
        }
        const auto info = roll_dice_info(l.gs);
        if (info && rolling(l.gs, RollKind::Hit)) {
            attacks.push_back(info->dice);
            roll(l.gs, std::vector<int>(static_cast<std::size_t>(info->dice), 5));
            continue;
        }
        step(l.gs);
    }
    EXPECT_EQ(volleys, 3);
    EXPECT_EQ(attacks, (std::vector<int>{9, 7, 9}));  // [BLAST]: one more for every five models of each target
    EXPECT_LT(before(l.near), gants);
    EXPECT_LT(before(l.troops), troops);  // "each unit": its own side's too
    const Model& m = unit_at(l.gs, l.strike).models.front();
    EXPECT_TRUE(m.weapons.at(weapon_index(m, kMissile)).one_shot_spent);
}

TEST(AR_DeathstrikeMissile, ItsPlayerPicksTheOrderOfTheUnitsButItsOwnIsLast) {
    Launch l = launch(true);
    place(l.gs, "Deathstrike", 20, 24);  // within 6" of its own marker, at (20, 28)
    l.gs.markers.front().position = at(20, 28);
    unit_at(l.gs, l.strike).models.front().wounds_remaining = 1;
    paced(l.gs, fire(l.gs, l.strike, kMissile, l.near));
    const auto target_of = [&](const GameAction& a) {
        return l.gs.flow.attack->batches.at(std::get<action::SelectAttackBatch>(a).batch).target;
    };
    std::vector<UnitId> resolved;
    std::set<std::uint32_t> first;
    for (int i = 0; i < 200 && l.gs.pending && l.gs.flow.attack; ++i) {
        if (deciding<decision::SelectAttackBatch>(l.gs, Side::A)) {
            const std::vector<GameAction> legal = legal_actions(l.gs, Side::A);
            if (first.empty()) {
                for (const GameAction& a : legal) first.insert(target_of(a).v);
            }
            for (const GameAction& a : legal) EXPECT_NE(target_of(a), l.strike);
            resolved.push_back(target_of(legal.back()));
            paced(l.gs, legal.back());  // 04.03: the last listed, side A's own unit
            continue;
        }
        if (l.gs.flow.attack->current) {
            const UnitId t = l.gs.flow.attack->batches.at(l.gs.flow.attack->current->batch).target;
            if (resolved.empty() || !(resolved.back() == t)) resolved.push_back(t);
        }
        const auto info = roll_dice_info(l.gs);
        if (info && (rolling(l.gs, RollKind::Hit) || rolling(l.gs, RollKind::Wound))) {
            roll(l.gs, std::vector<int>(static_cast<std::size_t>(info->dice), 6));
        } else if (info && rolling(l.gs, RollKind::Save)) {
            roll(l.gs, std::vector<int>(static_cast<std::size_t>(info->dice), 1));
        } else {
            step(l.gs);
        }
    }
    EXPECT_EQ(first, (std::set<std::uint32_t>{l.near.v, l.troops.v}));
    ASSERT_EQ(resolved.size(), 3u);
    EXPECT_EQ(resolved, (std::vector<UnitId>{l.troops, l.near, l.strike}));
    EXPECT_FALSE(l.gs.flow.attack.has_value());
    EXPECT_TRUE(is_destroyed(unit_at(l.gs, l.strike)));  // its own missile's: the game goes on
}

TEST(AR_DeathstrikeMissile, OnlyWithItsMarkerRemainingStationaryInItsOwnPhaseTheMarkerNotMovedThisPhase) {
    const Launch l = launch(true);
    const action::Shoot shot = fire(l.gs, l.strike, kMissile, l.near);
    const auto why = [&](auto change) {
        GameState gs = l.gs;
        change(gs);
        return refusal(gs, Side::A, shot);
    };
    EXPECT_TRUE(has(why([](GameState& gs) { gs.markers.clear(); }), "no marker"));
    EXPECT_TRUE(has(why([&](GameState& gs) { unit_at(gs, l.strike).turn_flags.remained_stationary = false; }), "Remain Stationary"));
    EXPECT_TRUE(has(why([&](GameState& gs) { unit_at(gs, l.strike).phase_flags.placed_marker = true; }), "this phase"));
    EXPECT_TRUE(has(why([&](GameState& gs) {
                        Model& m = unit_at(gs, l.strike).models.front();
                        m.weapons.at(weapon_index(m, kMissile)).one_shot_spent = true;
                    }),
                    "24.26"));
    // Out of the marker's reach there is nothing to declare it at.
    EXPECT_NE(why([](GameState& gs) { gs.markers.front().position = at(5, 40); }), std::string());
}

TEST(AR_DeathstrikeMissile, DamagedFromFourWounds) {
    const Launch l = launch(false);
    GameState gs = l.gs;
    const auto mod = [&] {
        return attack_profile(gs, unit_at(gs, l.strike).models.front(), "Heavy bolter", unit_at(gs, l.near), kShooting).hit_modifier;
    };
    unit_at(gs, l.strike).models.front().wounds_remaining = 5;
    EXPECT_EQ(mod(), 0);
    unit_at(gs, l.strike).models.front().wounds_remaining = 4;
    EXPECT_EQ(mod(), -1);
}

// ==== The forms ====

TEST(D240_Forms, RefusalsNameTheirReason) {
    using P = Json::json_pointer;
    const auto edited = [](const std::string& file, const char* pointer, const Json& value) {
        Json j = record_json(file);
        j[P(pointer)] = value;
        return record_refusal(j);
    };
    const auto refused = [&](const std::string& file, const char* pointer, const Json& value) {
        const std::string why = edited(file, pointer, value);
        EXPECT_TRUE(has(why, "D-240")) << pointer << ": " << why;
    };
    // LA1: a join names the units it joins or who leads them, not both, and "must" only when it must.
    refused("loyal_protector_ogryn_bodyguard", "/muster/join", Json::object());
    refused("loyal_protector_ogryn_bodyguard", "/muster/join/led_by", Json{"CRYPTEK"});
    refused("loyal_protector_ogryn_bodyguard", "/muster/join/units", Json::array());
    refused("loyal_protector_ogryn_bodyguard", "/muster/join/must", false);
    refused("loyal_protector_ogryn_bodyguard", "/muster/join/may", true);
    // LA2: from two to four Leader units, an army rule's alone.
    refused("unit_composition", "/muster/leaders/up_to", 1);
    refused("unit_composition", "/muster/leaders/up_to", 5);
    refused("unit_composition", "/muster/leaders/of", Json{"OFFICER"});
    refused("unit_composition", "/muster/join", protector_join());
    // LA3.
    refused("callous_sacrifice", "/effects/0/do/0/targets_unengaged", false);
    refused("callous_sacrifice", "/effects/0/do/1/retaliate/max_dice", 6);
    refused("callous_sacrifice", "/effects/0/do/1/retaliate/per", "wound");
    refused("callous_sacrifice", "/effects/1/do/0/destroy_model/dice", 6);
    refused("callous_sacrifice", "/effects/1/do/0/destroy_model/up_to", 2);
    Json uncounted = record_json("callous_sacrifice");
    uncounted.at("effects")[1].at("do")[0].at("destroy_model").erase("dice");
    EXPECT_NE(record_refusal(uncounted), "accepted");
    // LA4.
    const char* marker = "/effects/0/do/0/place_marker/";
    refused("deathstrike_missile", (std::string(marker) + "replaces").c_str(), false);
    EXPECT_NE(edited("deathstrike_missile", "/effects/0/when/if/unit/one_shot_left", ""), "accepted");
    Json shared = record_json("deathstrike_missile");
    shared.at("effects")[0].at("do")[0].at("place_marker").erase("own");
    EXPECT_TRUE(has(record_refusal(shared), "D-240")) << record_refusal(shared);
}

// D-210's ruling 4: the Necrons' retinues (LT13) join a unit led by a CRYPTEK with the same form.
TEST(D240_Forms, AUnitCanJoinOneLedByAUnitOfAKeywordOneOfEachKindAtMost) {
    const auto sheet_of = [](const std::string& name, std::vector<std::string> keywords) {
        Datasheet d;
        d.name = name;
        d.keywords = std::move(keywords);
        return d;
    };
    Datasheet warriors = sheet_of("Necron Warriors", {"Infantry"});
    Datasheet cryptek = sheet_of("Plasmancer", {"Infantry", "Character", "Cryptek"});
    cryptek.abilities.push_back(make_ability_text("Leader", ""));
    cryptek.bodyguards = {"Necron Warriors"};
    Datasheet lord = sheet_of("Overlord", {"Infantry", "Character"});
    lord.abilities = cryptek.abilities;
    lord.bodyguards = cryptek.bodyguards;
    Datasheet crawlers = sheet_of("Canoptek Tomb Crawlers", {"Tomb Crawlers"});
    crawlers.joins = parse_unit_join(Json{{"led_by", {"CRYPTEK"}}, {"one_of", {"TOMB CRAWLERS", "CRYPTOTHRALLS"}}}, "test");
    Datasheet thralls = sheet_of("Cryptothralls", {"Infantry"});
    thralls.joins = crawlers.joins;
    using To = std::vector<std::optional<std::size_t>>;
    const auto problems = [](const std::vector<const Datasheet*>& sheets, const To& to) {
        std::string out;
        for (const AttachmentProblem& p : attachment_problems(sheets, to)) out += p.reason + "\n";
        return out;
    };
    EXPECT_EQ(problems({&warriors, &cryptek, &crawlers}, {std::nullopt, 0, 0}), std::string());
    EXPECT_EQ(attached_root(To{std::nullopt, 0, 0}, 2), 0u);
    // It isn't a "must": free, it takes part on its own.
    EXPECT_EQ(problems({&warriors, &cryptek, &crawlers}, {std::nullopt, 0, std::nullopt}), std::string());
    EXPECT_FALSE(takes_no_part(crawlers, false));
    EXPECT_TRUE(has(problems({&warriors, &lord, &crawlers}, {std::nullopt, 0, 0}), "led by a CRYPTEK"));
    EXPECT_TRUE(has(problems({&warriors, &cryptek, &crawlers, &thralls}, {std::nullopt, 0, 0, 0}), "at most one"));
}

TEST(D240_Forms, AJoinedPartsJsonIsCheckedWhenLoaded) {
    const GameState gs = battle({am("cadian_shock_troops", 20.0f), attached(am("cadian_command_squad", 20.0f), 0),
                                 joined(am("ogryn_bodyguard", 20.0f), 1)});
    const Json j = gs;
    ASSERT_EQ(j.at("units")[0].at("attached")[1].at("joined_to"), 0);
    const auto refused = [&j](const Json& value) {
        Json bad = j;
        bad["units"][0]["attached"][1]["joined_to"] = value;
        EXPECT_THROW((void)bad.get<GameState>(), DataError);
    };
    refused(1);  // itself, a joined part
    refused(7);
    Json leader = j;
    leader["units"][0]["attached"][0]["joined_to"] = 1;
    EXPECT_THROW((void)leader.get<GameState>(), DataError);
}

// CALLOUS SACRIFICE counts every wound an enemy model loses this phase, an attack's or not: outside a unit's attacks there
// is no attacking unit to wait for, so its dice are rolled at once (D-240, own decision).
TEST(D240_Forms, WoundsLostOutsideAttacksAreRolledForAtOnceAndEachModelIsItsPlayersChoice) {
    Combat c = combat();
    paced(c.gs, use_on(c.gs, kSacrifice, c.troops).value());
    ASSERT_FALSE(c.gs.flow.attack.has_value());
    const Unit before = unit_at(c.gs, c.fex);
    unit_at(c.gs, c.fex).models.front().wounds_remaining -= 3;
    detail::note_wounds_lost(c.gs, before, {DamageResult{before.models.front().id, 3, 3}});
    ASSERT_TRUE(detail::triggered_rules_pending(c.gs));
    std::vector<GameEvent> events;
    std::optional<PendingDecision> d;
    for (int guard = 0; guard < 10 && !(d = detail::triggered_rule_decision(c.gs)); ++guard) {
        detail::triggered_rule_progress(c.gs, events);
    }
    ASSERT_TRUE(d && std::holds_alternative<decision::RollDice>(d->kind));
    c.gs.pending = d;
    ASSERT_EQ(roll_dice_info(c.gs)->dice, 3);
    const std::size_t models = unit_at(c.gs, c.troops).models.size();
    roll(c.gs, {4, 1, 5});
    // "one model from your unit is destroyed": its player's choice by model type, once for each success.
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(c.gs, Side::A));
    EXPECT_EQ(Json(c.gs).get<GameState>(), c.gs);
    std::set<std::string> labels;
    for (const GameAction& a : legal_actions(c.gs, Side::A)) {
        const auto* x = std::get_if<action::ChooseRuleOption>(&a);
        ASSERT_NE(x, nullptr);
        labels.insert(rule_option_label(c.gs, record_index(c.gs, kSacrifice), 1, x->option));
    }
    EXPECT_EQ(labels.size(), legal_actions(c.gs, Side::A).size());
    EXPECT_GE(labels.size(), 2u);  // the Sergeant and the Shock Troopers at least
    paced(c.gs, legal_actions(c.gs, Side::A).back());
    EXPECT_EQ(unit_at(c.gs, c.troops).models.size(), models - 1);
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(c.gs, Side::A));
    paced(c.gs, legal_actions(c.gs, Side::A).front());
    EXPECT_EQ(unit_at(c.gs, c.troops).models.size(), models - 2);
    EXPECT_TRUE(deciding<decision::Shoot>(c.gs, Side::A));
}

TEST(D240_Forms, WoundsLostOffTheBattlefieldAreNotCounted) {
    // An embarked unit's hazard rolls (18.04, 18.05): its models keep the places they embarked from.
    Combat c = combat();
    paced(c.gs, use_on(c.gs, kSacrifice, c.troops).value());
    const Unit before = unit_at(c.gs, c.fex);
    const auto it = std::find_if(c.gs.units.begin(), c.gs.units.end(), [&](const Unit& u) { return u.id == c.fex; });
    c.gs.embarked.push_back(EmbarkedUnit{c.tank, *it});
    c.gs.units.erase(it);
    c.gs.embarked.back().unit.models.front().wounds_remaining -= 3;
    detail::note_wounds_lost(c.gs, before, {DamageResult{before.models.front().id, 3, 3}});
    EXPECT_TRUE(c.gs.flow.retaliations.empty());
    EXPECT_FALSE(detail::triggered_rules_pending(c.gs));
}

TEST(D240_Forms, WoundsAreCountedAttackByAttackWhileTheUnitIsStillEngaged) {
    // One Termagant within Engagement Range of the unit, the others beyond it: "loses a wound while that model's unit is
    // within Engagement Range of your unit" holds until that one is destroyed, its own last wound included.
    const auto counted = [](const std::vector<std::size_t>& destroyed) {
        Combat c = combat();
        Unit& gants = unit_at(c.gs, c.gants);
        row_at(gants, 30, 40);
        gants.models.front().position = at(10, 22);
        row_at(unit_at(c.gs, c.fex), 45, 40);
        EXPECT_TRUE(units_engaged(gants, unit_at(c.gs, c.troops)));
        paced(c.gs, use_on(c.gs, kSacrifice, c.troops).value());
        const Unit before = unit_at(c.gs, c.gants);
        std::vector<DamageResult> steps;
        for (const std::size_t i : destroyed) steps.push_back(DamageResult{before.models.at(i).id, 1, 1, true});
        std::erase_if(unit_at(c.gs, c.gants).models, [&steps](const Model& m) {
            return std::any_of(steps.begin(), steps.end(), [&m](const DamageResult& d) { return d.model == m.id; });
        });
        detail::note_wounds_lost(c.gs, before, steps);
        std::vector<GameEvent> events;
        std::optional<PendingDecision> d;
        for (int guard = 0; guard < 10 && detail::triggered_rules_pending(c.gs) && !d; ++guard) {
            if (!(d = detail::triggered_rule_decision(c.gs))) detail::triggered_rule_progress(c.gs, events);
        }
        c.gs.pending = d;
        const auto info = roll_dice_info(c.gs);
        return info ? info->dice : 0;
    };
    EXPECT_EQ(counted({0, 1, 2}), 1);
    EXPECT_EQ(counted({1, 2, 0, 3}), 3);
}

// ==== D240_Replay: tests/replays/m210_long_tail.json (army rules on: the four rules in one battle) ====

namespace {

std::filesystem::path m210_path() { return repo_root() / "tests/replays/m210_long_tail.json"; }

GameState m210_initial() {
    GameState gs = battle({led_by_two(am("cadian_shock_troops", 15.0f)), attached(am("cadian_castellan", 15.0f), 0),
                           attached(am("cadian_command_squad", 15.0f), 0), joined(am("ogryn_bodyguard", 15.0f), 2),
                           am("leman_russ_battle_tank", 30.0f), am("deathstrike", 45.0f)},
                          {carnifex(15.0f), termagants(45.0f)}, "Siege Regiment");
    place(gs, "Shock Trooper Sergeant", 4, 20);
    place(gs, "Leman Russ Battle Tank", 30, 6);
    place(gs, "Deathstrike", 45, 6);
    place(gs, "Carnifex", 12, 23, Side::B);
    place(gs, "Termagants", 38, 40, Side::B);
    gs.first_turn = Side::A;
    gs.dice.seed = 210;
    return gs;
}

// Side A's first Shooting phase: CALLOUS SACRIFICE on the Shock Troops engaged with the Carnifex, the tank's battle cannon
// at the Carnifex, and the Deathstrike selected to shoot with no weapon to place its marker among the Termagants; its
// second: the missile. Every other answer neutral. It stops at the first decision once the missile's attacks are resolved.
Match m210_match(GameState initial) {
    const auto id_of = [&initial](const std::string& type, Side side) { return unit_with(initial, side, type).id; };
    const UnitId troops = id_of("Shock Trooper Sergeant", Side::A);
    const UnitId tank = id_of("Leman Russ Battle Tank", Side::A);
    const UnitId strike = id_of("Deathstrike", Side::A);
    const UnitId fex = id_of("Carnifex", Side::B);
    const UnitId gants = id_of("Termagants", Side::B);
    Match match(std::move(initial), RollMode::Paced);
    int done = 0;
    for (int guard = 0; guard < 800 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (done == 6 && !gs.flow.attack && !gs.flow.deferred_shooting && !roll_pending(gs) && !window_pending(gs)) break;
        GameAction a = neutral(gs);
        if (deciding<decision::Shoot>(gs, Side::A)) {
            if (done == 0) a = use_on(gs, kSacrifice, troops).value();
            if (done == 1) a = fire(gs, tank, kCannon, fex);
            if (done == 2) a = action::Shoot{strike, ShootingType::Normal, {}};
            if (done == 5 && gs.flow.battle_round == 2) a = fire(gs, strike, kMissile, gants);
            if (done < 3 || (done == 5 && gs.flow.battle_round == 2)) ++done;
        } else if (done == 3 && offered(gs, kMissile, strike)) {
            a = *offered(gs, kMissile, strike);
            ++done;
        } else if (done == 4 && deciding<decision::PlaceMarker>(gs, Side::A)) {
            a = action::PlaceMarker{at(42, 40)};
            ++done;
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_EQ(done, 6);
    return match;
}

}  // namespace

TEST(D240_Replay, TheM210ReplaySacrificesModelsAndLaunchesTheMissile) {
    const Replay saved = load_replay(m210_path());
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const Unit& troops = r.final_state.units.front();
    EXPECT_EQ(troops.attached.size(), 3u);  // two Leader units and the Ogryn that joined the Command Squad
    EXPECT_TRUE(std::any_of(saved.steps.begin(), saved.steps.end(), [](const auto& step) {
        const auto* d = std::get_if<action::RollDice>(&step.action);
        return d != nullptr && d->roll == RollKind::RuleRoll;
    }));
    GameState last = r.final_state;
    const Model& m = unit_with(last, Side::A, "Deathstrike").models.front();
    EXPECT_TRUE(m.weapons.at(weapon_index(m, kMissile)).one_shot_spent);
    EXPECT_FALSE(roll_pending(r.final_state));
    const Match match = m210_match(m210_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m210_long_tail.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D240_Replay.DISABLED_RegenerateM210Replay
TEST(D240_Replay, DISABLED_RegenerateM210Replay) {
    const Match match = m210_match(m210_initial());
    Replay replay = match.to_replay(
        "M210 (D-240): a battle with army rules on: Cadian Shock Troops led by a Cadian Castellan and a Command Squad an Ogryn "
        "Bodyguard joined, engaged with a Carnifex, a Leman Russ and a Deathstrike, against the Carnifex and ten Termagants, "
        "side A first, seed 210. In side A's first Shooting phase CALLOUS SACRIFICE lets the battle cannon fire at the "
        "Carnifex, a model of the Shock Troops' unit destroyed for each 4+ of the wounds it loses, and the Deathstrike shoots "
        "nothing to place its target marker; in its second the Deathstrike Missile is rolled for each unit within 6\" of the "
        "marker. Every other answer neutral; it stops once the missile's attacks are resolved.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m210_path());
}
