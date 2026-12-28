// M209 (D-239): the Astra Militarum hulls' datasheet abilities and the squads' wargear abilities (the 50 rows of D-230's
// survey), each played or read on an Astra Militarum battle, with the seven small forms they needed: the penalty of
// shooting in close quarters alone (F1), a rule of the attacking unit's own just after it selects a named weapon's targets
// and the units that join one (F2), a roll's modifier for friendly models nearby (F3), one embarked OFFICER per Command
// phase (F4), a unit with two models of a type (F5), a TRANSPORT's own selection (F6) and an embark within N" of a
// selected unit (F7).

#include "support/astra_fixtures.hpp"

#include <map>
#include <utility>

#include "core/rules/characteristics.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/stratagem_targets.hpp"
#include "core/state/mission.hpp"
#include "core/state/transports.hpp"

using namespace astra;
using wh40k::test::at;
using wh40k::test::weapon_index;

namespace {

const std::vector<std::string>& m209_files() {
    static const std::vector<std::string> files{
        "alchemyk_counteragents",
        "armour_obliteration",
        "armoured_spearhead",
        "banehammer",
        "close_quarters_warfare",
        "close_range_titan_killer",
        "concussive_wave",
        "damaged_1_4_wounds_remaining",
        "damaged_1_8_wounds_remaining",
        "death_befitting_an_officer",
        "death_korps_of_krieg_medi_pack",
        "earthshaker_rounds",
        "feel_no_pain_alchemyk_counteragents",
        "flak_battery",
        "flush_them_out",
        "furious_barrage",
        "gung_ho_executioners",
        "line_breaker",
        "medi_pack",
        "medi_pack_tempestus",
        "melta_mine",
        "mobile_command_vehicle",
        "mount_up",
        "orders_leman_russ_commander",
        "orders_not_in_play",
        "orders_not_in_play_armoured",
        "rapid_deployment_taurox",
        "regimental_standard",
        "remote_mine",
        "rolling_fortress",
        "slabshield_bullgryn_squad",
        "slabshield_ogryn_bodyguard",
        "suppression_bombardment",
        "tank_killer",
        "titan_killer_shadowsword",
        "transport_support",
        "tremor_quake",
        "urban_warfare",
        "vox_caster",
        "vox_caster_cadian_recon_squad",
        "vox_net",
        "withering_hail"};
    return files;
}

// The survey's rows no record of the milestone applies: their datasheets don't load (no sourced footprint: Rogal Dorn Battle
// Tank and Commander, Cyclops, Hippogriff, Centaur RSV, Aegis Defence Line), or the fetch tool drops the option (Brute Shield:
// D-179's options told apart by their weapons). D-239 lists them.
const std::set<std::string>& waiting() {
    static const std::set<std::string> names{"Ablative Plating",    "Called Shots",         "Compact",
                                             "Convoy Escort Vehicle", "Damaged: 1-6 Wounds Remaining", "Defence Line",
                                             "Demolition Charges",  "Rapid Strike Vehicle", "Reinforced Cover",
                                             "Unstable Payload",    "Brute Shield"};
    return names;
}

Json riding(Json unit, int transport) {
    unit["embarked_in"] = transport;
    unit.erase("formation");
    return unit;
}

// `n` of the unit's models of a type it has several of being `type` models instead.
Json with_types(Json unit, const std::string& type, int n) {
    const Json s = read_json_file(repo_root() / unit.at("unit_file").get<std::string>());
    for (Json& g : unit.at("models")) {
        if (g.at("count").get<int>() <= n) continue;
        for (const Json& t : s.at("model_types")) {
            if (t.at("name") != type) continue;
            g["count"] = g.at("count").get<int>() - n;
            unit.at("models").push_back({{"type", type}, {"count", n}, {"weapons", t.at("default_weapons")}});
            return unit;
        }
    }
    throw std::logic_error("no models to be a " + type);
}

// The first model of `type` in the unit.
const Model& of_type(const Unit& u, const std::string& type) {
    for (const Model& m : u.models) {
        if (m.type_name == type) return m;
    }
    throw std::logic_error("no " + type + " in " + u.name);
}

int hit_mod(const GameState& gs, UnitId unit, const std::string& weapon, UnitId target, const AttackContext& c = kShooting) {
    return attack_profile(gs, unit_at(gs, unit).models.front(), weapon, unit_at(gs, target), c).hit_modifier;
}

// The first model of `unit` has shot `target` with `weapon`, hitting it.
detail::Trigger has_shot(const GameState& gs, UnitId unit, const std::string& weapon, const std::vector<UnitId>& targets) {
    detail::Trigger t;
    t.kind = RecordTrigger::HasShot;
    t.unit = unit;
    const ModelId m = unit_at(gs, unit).models.front().id;
    t.shooters = {m};
    for (const UnitId x : targets) {
        t.hits.emplace_back(m, x);
        t.hit_profiles.push_back(weapon);
        t.hit_abilities.emplace_back();
        t.aimed.emplace_back(m, x);
        t.aimed_profiles.push_back(weapon);
        t.targets.push_back(x);
        t.targeted.push_back(unit_at(gs, x));
    }
    return t;
}

// Fires `t` and resolves the rules it triggers with exactly these dice (a selection: its first answer).
void run(GameState& gs, const detail::Trigger& t, std::vector<int> faces) {
    std::vector<GameEvent> events;
    ASSERT_TRUE(detail::fire_trigger(gs, t, events));
    std::erase_if(gs.flow.rule_queue, [](const QueuedRule& q) { return q.offer.has_value(); });
    ScriptedDice dice{std::move(faces)};
    for (int guard = 0; guard < 80 && detail::triggered_rules_pending(gs); ++guard) {
        const auto d = detail::triggered_rule_decision(gs);
        if (!d) {
            detail::triggered_rule_progress(gs, events);
            continue;
        }
        if (const auto* r = std::get_if<decision::RollDice>(&d->kind)) {
            detail::make_rule_roll(gs, r->roll, dice, events);
            continue;
        }
        gs.pending = d;
        (void)apply_action_paced(gs, d->side, wh40k::test::neutral_action(gs), dice);
    }
    EXPECT_FALSE(detail::triggered_rules_pending(gs));
    EXPECT_EQ(dice.remaining(), 0u);
}

// Whether `t` leaves the game as it was: no die rolled, no unit selected.
bool idle(GameState gs, const detail::Trigger& t) {
    const auto before = gs.rule_effects.size();
    const auto units = gs.units;
    run(gs, t, {});
    // (A "who": "selected" effect that selected no unit holds for none.)
    return gs.units == units && std::none_of(gs.rule_effects.begin() + static_cast<std::ptrdiff_t>(before), gs.rule_effects.end(),
                                             [](const ActiveRuleEffect& e) { return !e.selected.empty(); });
}

int wounds_of(const Unit& u) {
    int n = 0;
    for (const Model& m : u.models) n += m.wounds_remaining;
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

bool window_at(const GameState& gs, WindowTiming timing, Side side = Side::A) {
    return window_pending(gs) && gs.pending->side == side && window_info(gs)->timing == timing;
}

// One hull of `file` at (20, 10) and side B's Termagants and Carnifex north of it, in side A's Shooting phase.
struct Range {
    GameState gs;
    UnitId tank;
    UnitId gants;
    UnitId fex;
};
Range range(const std::string& file, float gap_y = 34.0f) {
    const Json hull = am(file, 20.0f);
    Range r{battle({hull}, {termagants(20.0f), carnifex(45.0f)}), {}, {}, {}};
    r.tank = place(r.gs, hull.at("models")[0].at("type").get<std::string>(), 20, 10);
    r.gants = place(r.gs, "Termagants", 18, gap_y, Side::B);
    r.fex = place(r.gs, "Carnifex", 40, gap_y, Side::B);
    r.gs = at_stage(r.gs, Stage::Shoot, Side::A);
    return r;
}

}  // namespace

// ==== The survey: every M209 row of a datasheet that loads is applied ====

TEST(D239_Survey, EveryM209RowOfADatasheetThatLoadsIsAppliedByItsRecord) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch45_survey.json");
    const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> status;
    std::set<std::pair<std::string, std::string>> named;  // hash and name (another unit's rule can have the same text)
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue") != survey.at("catalogue")) continue;
        for (const Json& r : entry.at("rules")) {
            status[{r.at("hash").get<std::string>(), r.at("key").at("kind").get<std::string>()}].push_back(
                r.at("status").get<std::string>());
            named.emplace(r.at("hash").get<std::string>(), r.at("name").get<std::string>());
        }
    }
    int rows = 0;
    int left = 0;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M209") continue;
        ++rows;
        const std::string name = row.at("name").get<std::string>();
        SCOPED_TRACE(name);
        const auto it = status.find({row.at("hash").get<std::string>(), row.at("kind").get<std::string>()});
        if (waiting().contains(name)) {
            ++left;
            // Its datasheet doesn't load (or its option is dropped): no key.
            EXPECT_FALSE(named.contains({row.at("hash").get<std::string>(), name}));
            continue;
        }
        ASSERT_NE(it, status.end());
        for (const std::string& s : it->second) EXPECT_TRUE(s == "record" || s == "hand_written" || s == "not_in_play") << s;
    }
    EXPECT_EQ(rows, 50);
    EXPECT_EQ(left, 11);
}

TEST(D239_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    EXPECT_EQ(m209_files().size(), 42u);
    for (const std::string& file : m209_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
        EXPECT_EQ(r.crucible, file.rfind("orders_not_in_play", 0) == 0);
    }
}

// ==== Damaged ====

TEST(AR_Damaged1To4WoundsRemaining, MinusOneToHitFromFourWounds) {
    for (const std::string file : {"basilisk", "hellhound", "hydra", "leman_russ_battle_tank", "leman_russ_demolisher",
                                   "leman_russ_eradicator", "leman_russ_executioner", "leman_russ_exterminator",
                                   "leman_russ_punisher", "leman_russ_vanquisher", "leman_russ_commander", "manticore"}) {
        SCOPED_TRACE(file);
        Range r = range(file);
        EXPECT_TRUE(find_record(r.gs, "Damaged: 1-4 Wounds Remaining").has_value());
        Unit& t = unit_at(r.gs, r.tank);
        const std::string gun = weapon_named(t.models.front(), WeaponKind::Melee);
        const int oc = model_objective_control(r.gs, t, t.models.front()).value;
        t.models.front().wounds_remaining = 5;
        EXPECT_EQ(hit_mod(r.gs, r.tank, gun, r.gants, kFighting), 0);
        t.models.front().wounds_remaining = 4;
        EXPECT_EQ(hit_mod(r.gs, r.tank, gun, r.gants, kFighting), -1);
        EXPECT_EQ(model_objective_control(r.gs, t, t.models.front()).value, oc);
    }
}

TEST(AR_Damaged1To8WoundsRemaining, FourLessOcAndMinusOneToHitFromEightWounds) {
    for (const std::string file :
         {"baneblade", "banehammer", "banesword", "doomhammer", "hellhammer", "shadowsword", "stormlord", "stormsword"}) {
        SCOPED_TRACE(file);
        Range r = range(file);
        Unit& t = unit_at(r.gs, r.tank);
        const std::string gun = weapon_named(t.models.front(), WeaponKind::Melee);
        t.models.front().wounds_remaining = 9;
        EXPECT_EQ(hit_mod(r.gs, r.tank, gun, r.gants, kFighting), 0);
        EXPECT_EQ(model_objective_control(r.gs, t, t.models.front()).value, 8);
        t.models.front().wounds_remaining = 8;
        EXPECT_EQ(hit_mod(r.gs, r.tank, gun, r.gants, kFighting), -1);
        EXPECT_EQ(model_objective_control(r.gs, t, t.models.front()).value, 4);
    }
}

// ==== The Leman Russes ====

TEST(AR_ArmouredSpearhead, OnesRerolledAndAnyHitRollAtAUnitOnAnObjectiveItsPlayerDoesntControl) {
    Range r = range("leman_russ_battle_tank");
    const std::uint32_t rec = record_index(r.gs, "Armoured Spearhead");
    const auto effects = [&](UnitId target) {
        std::set<std::uint32_t> out;
        const AttackProfile p =
            attack_profile(r.gs, unit_at(r.gs, r.tank).models.front(), "Leman Russ battle cannon", unit_at(r.gs, target), kShooting);
        for (const RuleBlockRef& x : p.roll_rules) {
            if (x.record == rec) out.insert(x.effect);
        }
        return out;
    };
    EXPECT_EQ(effects(r.gants), std::set<std::uint32_t>{0});
    Mission m;
    m.objectives.push_back(
        ObjectiveArea{"centre", unit_at(r.gs, r.gants).models.front().position, inches_to_mm(3.0f)});
    r.gs.mission = m;
    EXPECT_EQ(effects(r.gants), (std::set<std::uint32_t>{0, 1}));
    EXPECT_EQ(effects(r.fex), std::set<std::uint32_t>{0});
    r.gs.mission->objectives.front().controller = Side::A;
    EXPECT_EQ(effects(r.gants), std::set<std::uint32_t>{0});
}

TEST(AR_UrbanWarfare, OneLessDamageFromRangedAttacksWhileItHasTheBenefitOfCover) {
    Range r = range("leman_russ_eradicator");
    for (const UnitId id : {r.gants, r.fex}) {  // every weapon of D 2, so that a point less shows
        for (Weapon& w : unit_at(r.gs, id).models.front().weapons) w.profiles.front().damage = DiceExpr::fixed(2);
    }
    const Model& fex = unit_at(r.gs, r.fex).models.front();
    const Model& gant = unit_at(r.gs, r.gants).models.front();
    const Unit& tank = unit_at(r.gs, r.tank);
    const auto covered = [](WeaponSelection& s) { s.benefit_of_cover = true; };
    const auto damage = [&](const Model& m, const std::string& w, const AttackContext& c, bool cover) {
        return attack_profile(r.gs, m, w, tank, c, cover ? +covered : nullptr).damage;
    };
    EXPECT_EQ(damage(gant, "Fleshborer", kShooting, false), DiceExpr::fixed(2));
    EXPECT_EQ(damage(gant, "Fleshborer", kShooting, true), DiceExpr::fixed(1));
    EXPECT_EQ(damage(fex, "Carnifex scything talons", kFighting, true), DiceExpr::fixed(2));
}

TEST(AR_LineBreaker, ItsDemolisherCannonShootsTheEngagedEnemyWithoutThePenalty) {
    Range r = range("leman_russ_demolisher");
    const auto cq = record_close_quarters(r.gs, unit_at(r.gs, r.tank), unit_at(r.gs, r.tank).models.front());
    ASSERT_TRUE(cq.has_value());
    EXPECT_EQ(cq->weapons, std::vector<std::string>{"Demolisher battle cannon"});
    EXPECT_TRUE(cq->no_hit_penalty);
    // The [BLAST] cannon may target the unit it is engaged with (10.06 bars it), and no ranged attack of the model has the
    // penalty (its second sentence: every weapon).
    Unit& g = unit_at(r.gs, r.gants);
    const Model& tm = unit_at(r.gs, r.tank).models.front();
    row_at(g, 16, tm.position.y / MM_PER_INCH + tm.base.diameter_mm / 2.0f / MM_PER_INCH + 1.3f, +1);
    ASSERT_TRUE(is_engaged(r.gs, unit_at(r.gs, r.tank)));
    std::set<std::string> guns;
    for (const ShotDeclaration& d : shot_options(r.gs, unit_at(r.gs, r.tank), ShootingType::CloseQuarters)) {
        if (d.target == r.gants) guns.insert(tm.weapons.at(d.weapon_index).name);
    }
    EXPECT_TRUE(guns.contains("Demolisher battle cannon"));
    std::map<std::string, int> mods;
    for (const std::string w : {"Demolisher battle cannon", "Lascannon"}) {
        const std::vector<ShotDeclaration> shots{ShotDeclaration{tm.id, weapon_index(tm, w), 0, r.gants}};
        const auto sels = make_weapon_selections(r.gs, unit_at(r.gs, r.tank), ShootingType::CloseQuarters, shots);
        mods[w] = sels.at(0).hit_modifier;
    }
    EXPECT_EQ(mods["Demolisher battle cannon"], 0);
    EXPECT_EQ(mods["Lascannon"], 0);
}

TEST(AR_GungHoExecutioners, PlusOneToHitAUnitBelowHalfStrength) {
    Range r = range("leman_russ_executioner");
    EXPECT_EQ(hit_mod(r.gs, r.tank, "Executioner plasma cannon", r.gants), 0);
    unit_at(r.gs, r.gants).models.resize(4);
    EXPECT_EQ(hit_mod(r.gs, r.tank, "Executioner plasma cannon", r.gants), 1);
    EXPECT_EQ(hit_mod(r.gs, r.tank, "Lascannon", r.gants), 0);
}

TEST(AR_TankKiller, WoundRerollsAgainstMonstersAndVehiclesWithTheVanquisherCannon) {
    Range r = range("leman_russ_vanquisher");
    const std::uint32_t rec = record_index(r.gs, "Tank-killer");
    const Model& m = unit_at(r.gs, r.tank).models.front();
    EXPECT_TRUE(rolls_with(attack_profile(r.gs, m, "Vanquisher battle cannon", unit_at(r.gs, r.fex), kShooting), rec));
    EXPECT_FALSE(rolls_with(attack_profile(r.gs, m, "Vanquisher battle cannon", unit_at(r.gs, r.gants), kShooting), rec));
    EXPECT_FALSE(rolls_with(attack_profile(r.gs, m, "Lascannon", unit_at(r.gs, r.fex), kShooting), rec));
}

TEST(AR_WitheringHail, OneMoreApForEveryAstraMilitarumAttackAtTheUnitOncePerUnit) {
    GameState gs = battle({am("leman_russ_exterminator", 20.0f), am("cadian_shock_troops", 40.0f)}, {termagants(), carnifex()});
    const UnitId tank = place(gs, "Leman Russ Exterminator", 20, 10);
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 40, 10);
    const UnitId gants = place(gs, "Termagants", 20, 30, Side::B);
    const UnitId fex = place(gs, "Carnifex", 40, 30, Side::B);
    gs = at_stage(gs, Stage::Shoot, Side::A);
    // Its effect for the army holds from the start of the Shooting phase.
    in_force(gs, "Withering Hail", tank, 1);
    gs.rule_effects.back().unit.reset();
    const auto ap = [&](UnitId unit, UnitId target) {
        const Model& m = unit_at(gs, unit).models.back();
        return attack_profile(gs, m, weapon_named(m, WeaponKind::Ranged), unit_at(gs, target), kShooting).armour_penetration;
    };
    const int before = ap(troops, gants);
    EXPECT_TRUE(idle(gs, has_shot(gs, tank, "Lascannon", {gants})));
    run(gs, has_shot(gs, tank, "Exterminator autocannon", {gants}), {});
    EXPECT_EQ(ap(troops, gants), before - 1);
    EXPECT_EQ(ap(tank, gants), ap(tank, fex) - 1);
    // The same enemy unit only once per phase.
    EXPECT_TRUE(idle(gs, has_shot(gs, tank, "Exterminator autocannon", {gants})));
}

// ==== After this model has shot ====

TEST(AR_EarthshakerRounds, AnInfantryUnitHitLosesTwoInchesOfMoveAndChargeUntilTheNextShootingPhase) {
    Range r = range("basilisk");
    const auto move = [&] {
        const Unit& g = unit_at(r.gs, r.gants);
        return model_move(r.gs, g, g.models.front()).value_mm / MM_PER_INCH;
    };
    const float before = move();
    EXPECT_TRUE(idle(r.gs, has_shot(r.gs, r.tank, "Earthshaker cannon", {r.fex})));
    EXPECT_TRUE(idle(r.gs, has_shot(r.gs, r.tank, "Heavy bolter", {r.gants})));
    run(r.gs, has_shot(r.gs, r.tank, "Earthshaker cannon", {r.gants}), {});
    EXPECT_FLOAT_EQ(move(), before - 2.0f);
    EXPECT_EQ(record_charge_bonus(r.gs, unit_at(r.gs, r.gants), {r.tank}), -2);
    ASSERT_EQ(r.gs.rule_effects.size(), 1u);
    EXPECT_EQ(r.gs.rule_effects.front().until, RuleLifetime::UntilYourNextShootingPhase);
}

TEST(AR_FlushThemOut, TheUnitHitCannotHaveTheBenefitOfCover) {
    Range r = range("hellhound");
    const Unit& tank = unit_at(r.gs, r.tank);
    const Model& m = tank.models.front();
    const WeaponProfile& gun = wh40k::test::weapon_of(m, "Heavy flamer");
    EXPECT_FALSE(record_denies_cover(r.gs, tank, m, gun, unit_at(r.gs, r.gants)));
    run(r.gs, has_shot(r.gs, r.tank, "Heavy flamer", {r.gants}), {});
    EXPECT_TRUE(record_denies_cover(r.gs, tank, m, gun, unit_at(r.gs, r.gants)));
    EXPECT_FALSE(record_denies_cover(r.gs, tank, m, gun, unit_at(r.gs, r.fex)));
}

TEST(AR_FuriousBarrage, OneLessOcToAMinimumOfOneForAUnitThatIsNoMonsterOrVehicle) {
    Range r = range("manticore");
    EXPECT_TRUE(idle(r.gs, has_shot(r.gs, r.tank, "Storm eagle rockets", {r.fex})));
    EXPECT_TRUE(idle(r.gs, has_shot(r.gs, r.tank, "Heavy bolter", {r.gants})));
    const auto oc = [&] { return model_objective_control(r.gs, unit_at(r.gs, r.gants), unit_at(r.gs, r.gants).models.front()).value; };
    const int before = oc();
    run(r.gs, has_shot(r.gs, r.tank, "Storm eagle rockets", {r.gants}), {});
    EXPECT_EQ(oc(), std::max(1, before - 1));
}

TEST(AR_SuppressionBombardment, MinusOneToHitForTheSuppressedUnitsAttacks) {
    Range r = range("wyvern");
    EXPECT_TRUE(idle(r.gs, has_shot(r.gs, r.tank, "Wyvern quad stormshard mortar", {r.fex})));
    EXPECT_EQ(hit_mod(r.gs, r.gants, "Fleshborer", r.tank), 0);
    run(r.gs, has_shot(r.gs, r.tank, "Wyvern quad stormshard mortar", {r.gants}), {});
    EXPECT_EQ(hit_mod(r.gs, r.gants, "Fleshborer", r.tank), -1);
    EXPECT_EQ(hit_mod(r.gs, r.gants, "Chitinous claws and teeth", r.tank, kFighting), -1);
}

TEST(AR_FlakBattery, HitRerollsAgainstUnitsThatFly) {
    Range r = range("hydra");
    const std::uint32_t rec = record_index(r.gs, "Flak Battery");
    const auto rerolls = [&] {
        const Model& m = unit_at(r.gs, r.tank).models.front();
        return rolls_with(attack_profile(r.gs, m, "Hydra autocannon", unit_at(r.gs, r.gants), kShooting), rec);
    };
    EXPECT_FALSE(rerolls());
    unit_at(r.gs, r.gants).keywords.push_back("Fly");
    EXPECT_TRUE(rerolls());
}

// ==== The super-heavies ====

TEST(AR_RollingFortress, AstraMilitarumModelsBehindTheBanebladeHaveTheBenefitOfCover) {
    GameState gs = battle({am("cadian_shock_troops", 20.0f), am("baneblade", 40.0f)});
    const UnitId target = place(gs, "Shock Trooper Sergeant", 20, 8);
    const UnitId tank = unit_with(gs, Side::A, "Baneblade").id;
    unit_at(gs, target).models.resize(1);
    unit_at(gs, target).models.front().position = at(20, 8);
    unit_at(gs, tank).models.front().position = at(20, 16);
    const UnitId gants = place(gs, "Termagants", 20, 28, Side::B);
    unit_at(gs, gants).models.resize(1);
    unit_at(gs, gants).models.front().position = at(20, 28);
    gs = at_stage(gs, Stage::Shoot, Side::B);
    const auto cover = [&](UnitId t) {
        const Unit& g = unit_at(gs, gants);
        const std::vector<ShotDeclaration> shots{
            ShotDeclaration{g.models.front().id, weapon_index(g.models.front(), "Fleshborer"), 0, t}};
        return make_weapon_selections(gs, g, ShootingType::Normal, shots).at(0).benefit_of_cover;
    };
    EXPECT_TRUE(cover(target));
    EXPECT_FALSE(cover(tank));  // it isn't fully visible because of itself
    unit_at(gs, tank).models.front().position = at(45, 16);
    EXPECT_FALSE(cover(target));
}

TEST(AR_CloseQuartersWarfare, NoPenaltyWhileEngagedAndNoOtherWeaponMayShoot) {
    Range r = range("hellhammer");
    Unit& g = unit_at(r.gs, r.gants);
    const Model& tm = unit_at(r.gs, r.tank).models.front();
    row_at(g, 16, tm.position.y / MM_PER_INCH + tm.base.diameter_mm / 2.0f / MM_PER_INCH + 1.3f, +1);
    ASSERT_TRUE(is_engaged(r.gs, unit_at(r.gs, r.tank)));
    std::set<std::string> guns;
    for (const ShotDeclaration& d : shot_options(r.gs, unit_at(r.gs, r.tank), ShootingType::CloseQuarters)) {
        if (d.target == r.gants) guns.insert(tm.weapons.at(d.weapon_index).name);
    }
    EXPECT_TRUE(guns.contains("Lascannon"));
    EXPECT_FALSE(guns.contains("Hellhammer cannon"));  // [BLAST]: 10.06 still bars it
    const auto modifier = [&](const GameState& gs) {
        const std::vector<ShotDeclaration> shots{ShotDeclaration{tm.id, weapon_index(tm, "Lascannon"), 0, r.gants}};
        return make_weapon_selections(gs, unit_at(gs, r.tank), ShootingType::CloseQuarters, shots).at(0).hit_modifier;
    };
    EXPECT_EQ(modifier(r.gs), 0);
    GameState plain = r.gs;
    plain.army_rules.reset();
    EXPECT_EQ(modifier(plain), -1);
}

TEST(AR_CloseRangeTitanKiller, MonstersAndVehiclesAreAlwaysWithinHalfRangeOfTheMagmaCannon) {
    Range r = range("doomhammer", 40.0f);
    const Model& m = unit_at(r.gs, r.tank).models.front();
    const auto half = [&](const std::string& w, UnitId t) {
        return select_weapon_target(r.gs, m.id, weapon_index(m, w), 0, t).target_within_half_range;
    };
    EXPECT_TRUE(half("Magma cannon", r.fex));
    EXPECT_FALSE(half("Magma cannon", r.gants));
    EXPECT_FALSE(half("Lascannon", r.fex));
}

TEST(AR_TitanKiller, DevastatingWoundsForTheVolcanoCannonAgainstMonstersAndVehicles) {
    Range r = range("shadowsword");
    const Model& m = unit_at(r.gs, r.tank).models.front();
    const auto devastating = [&](const std::string& w, UnitId t) {
        return has_kind<ability::DevastatingWounds>(attack_profile(r.gs, m, w, unit_at(r.gs, t), kShooting));
    };
    EXPECT_TRUE(devastating("Volcano cannon", r.fex));
    EXPECT_FALSE(devastating("Volcano cannon", r.gants));
    EXPECT_FALSE(devastating("Lascannon", r.fex));
}

TEST(AR_ArmourObliteration, AModelTheQuakeCannonDestroysSuffersItsDeadlyDemiseOnA3Plus) {
    Range r = range("banesword");
    const Unit& fex = unit_at(r.gs, r.fex);
    EXPECT_EQ(record_deadly_demise_need(r.gs, fex, fex.models.front(), r.tank, "Quake cannon"), 3);
    EXPECT_EQ(record_deadly_demise_need(r.gs, fex, fex.models.front(), r.tank, "Lascannon"), 6);
}

namespace {
// The Banehammer at (30, 10) and two units of Termagants with a Carnifex within 3" of the first, a third unit far away.
struct Quake {
    GameState gs;
    UnitId tank, near, other, far, fex;
};
Quake quake(const std::string& file = "banehammer") {
    Quake q{battle({am(file, 30.0f)}, {termagants(10.0f), termagants(25.0f), termagants(40.0f), carnifex(50.0f)}), {}, {}, {}, {}, {}};
    q.tank = place(q.gs, am(file, 30.0f).at("models")[0].at("type").get<std::string>(), 26, 10);
    std::vector<UnitId> gants;
    for (const Unit& u : q.gs.units) {
        if (u.side == Side::B && u.models.front().type_name == "Termagants") gants.push_back(u.id);
    }
    q.near = gants.at(0);
    q.other = gants.at(1);
    q.far = gants.at(2);
    row_at(unit_at(q.gs, q.near), 24, 34, +1);
    row_at(unit_at(q.gs, q.other), 24, 39, +1);
    row_at(unit_at(q.gs, q.far), 48, 34, +1);
    q.fex = place(q.gs, "Carnifex", 19, 35, Side::B);
    return q;
}
}  // namespace

TEST(AR_TremorQuake, TheTargetAndEachEnemyInfantryUnitWithin3OfItTestBeforeTheAttacks) {
    for (const bool cannon : {true, false}) {
        SCOPED_TRACE(cannon);
        Quake q = quake();
        start_game_paced(q.gs);
        drive(q.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
        const Model m = unit_at(q.gs, q.tank).models.front();
        paced(q.gs, action::Shoot{q.tank, ShootingType::Normal,
                                  {ShotDeclaration{m.id, weapon_index(m, cannon ? "Tremor cannon" : "Lascannon"), 0, q.near}}});
        std::vector<UnitId> tested;
        for (int i = 0; i < 30 && q.gs.pending && !rolling(q.gs, RollKind::Hit) && !rolling(q.gs, RollKind::RandomAttacks); ++i) {
            if (rolling(q.gs, RollKind::RuleTest)) {
                tested.push_back(std::get<decision::RollDice>(q.gs.pending->kind).unit);
                roll(q.gs, {1, 1});
            } else {
                paced(q.gs, neutral(q.gs));
            }
        }
        ASSERT_TRUE(q.gs.flow.attack.has_value());  // its attacks are still to be made
        const std::vector<UnitId> both{q.near, q.other};
        EXPECT_EQ(tested, cannon ? both : std::vector<UnitId>{});
        EXPECT_EQ(unit_at(q.gs, q.other).battle_shocked, cannon);
        EXPECT_FALSE(unit_at(q.gs, q.fex).battle_shocked);  // within 3", no INFANTRY
        EXPECT_FALSE(unit_at(q.gs, q.far).battle_shocked);
    }
}

namespace {
// Every die rolls `face`.
class OneFace final : public DiceSource {
public:
    explicit OneFace(int face) : face_(face) {}
    [[nodiscard]] int roll_d6() override { return face_; }

private:
    int face_;
};
}  // namespace

// 04.03.03: a weapon whose target is gone selects a new one, and the rule is made "just after selecting a target" for it.
TEST(AR_TremorQuake, ANewTargetSelectedForTheCannonTestsToo) {
    Quake q = quake();
    unit_at(q.gs, q.near).models.resize(1);
    start_game_paced(q.gs);
    drive(q.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    const Model m = unit_at(q.gs, q.tank).models.front();
    paced(q.gs, action::Shoot{q.tank, ShootingType::Normal,
                              {ShotDeclaration{m.id, weapon_index(m, "Lascannon"), 0, q.near},
                               ShotDeclaration{m.id, weapon_index(m, "Tremor cannon"), 0, q.near}}});
    std::vector<UnitId> tested;
    bool moved = false;
    for (int i = 0; i < 80 && q.gs.pending && !(moved && q.gs.flow.attack && rolling(q.gs, RollKind::RandomAttacks)); ++i) {
        GameAction a = neutral(q.gs);
        if (const auto* d = std::get_if<decision::SelectAttackBatch>(&q.gs.pending->kind); d != nullptr && !moved) {
            for (const GameAction& x : legal_actions(q.gs, q.gs.pending->side)) {  // the lascannon first
                const auto* s = std::get_if<action::SelectAttackBatch>(&x);
                if (s == nullptr) continue;
                const AttackBatch& b = q.gs.flow.attack->batches[s->batch];
                const std::size_t w = q.gs.flow.attack->selections[b.selections.front()].weapon_index;
                if (w == weapon_index(m, "Lascannon")) a = x;
            }
        }
        if (std::holds_alternative<decision::RetargetAttacks>(q.gs.pending->kind)) {
            EXPECT_TRUE(is_destroyed(unit_at(q.gs, q.near)));
            tested.clear();  // only what the new target brings
            for (const GameAction& x : legal_actions(q.gs, Side::A)) {
                const auto* r = std::get_if<action::RetargetAttacks>(&x);
                if (r != nullptr && r->retargets.size() == 1 && r->retargets.front().target == q.far) a = x;
            }
            ASSERT_TRUE(std::holds_alternative<action::RetargetAttacks>(a));
            moved = true;
        }
        if (rolling(q.gs, RollKind::RuleTest)) tested.push_back(std::get<decision::RollDice>(q.gs.pending->kind).unit);
        OneFace dice{rolling(q.gs, RollKind::Hit) || rolling(q.gs, RollKind::Wound) ? 6 : 1};
        apply_action_paced(q.gs, decider(q.gs), a, dice);
    }
    ASSERT_TRUE(moved);
    ASSERT_TRUE(q.gs.flow.attack.has_value());  // the cannon's attacks are still to be made
    EXPECT_EQ(tested, std::vector<UnitId>{q.far});
    EXPECT_TRUE(unit_at(q.gs, q.far).battle_shocked);
}

TEST(AR_ConcussiveWave, OneDieForTheTargetAndEveryOtherUnitWithin3) {
    Quake q = quake("stormsword");
    q.gs = at_stage(q.gs, Stage::Shoot, Side::A);
    const int near = wounds_of(unit_at(q.gs, q.near));
    const int other = wounds_of(unit_at(q.gs, q.other));
    const int fex = wounds_of(unit_at(q.gs, q.fex));
    EXPECT_TRUE(idle(q.gs, has_shot(q.gs, q.tank, "Lascannon", {q.near})));
    // The first unit: a 5, D3 = 2; the second: a 4; the Carnifex (any unit): a 6, D3 = 3.
    run(q.gs, has_shot(q.gs, q.tank, "Stormsword siege cannon", {q.near}), {5, 3, 4, 6, 5});
    EXPECT_EQ(wounds_of(unit_at(q.gs, q.near)), near - 2);
    EXPECT_EQ(wounds_of(unit_at(q.gs, q.other)), other);
    EXPECT_EQ(wounds_of(unit_at(q.gs, q.fex)), fex - 3);
}

// 04.03.03: a target the siege cannon selected first and lost before its attacks was selected for it all the same: the units
// near it roll too, and those near its new target.
TEST(AR_ConcussiveWave, AFirstTargetReplacedByANewOneCountsToo) {
    Quake q = quake("stormsword");
    unit_at(q.gs, q.near).models.resize(1);
    start_game_paced(q.gs);
    drive(q.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    const int fex = wounds_of(unit_at(q.gs, q.fex));  // within 3" of the first target alone
    const Model m = unit_at(q.gs, q.tank).models.front();
    paced(q.gs, action::Shoot{q.tank, ShootingType::Normal,
                              {ShotDeclaration{m.id, weapon_index(m, "Lascannon"), 0, q.near},
                               ShotDeclaration{m.id, weapon_index(m, "Stormsword siege cannon"), 0, q.near}}});
    bool moved = false;
    int waves = 0;
    const auto shooting = [](const GameState& g) {
        return g.flow.attack || g.flow.deferred_shooting || g.flow.rule_running || !g.flow.rule_queue.empty();
    };
    for (int i = 0; i < 200 && q.gs.pending && shooting(q.gs); ++i) {
        GameAction a = neutral(q.gs);
        if (const auto* d = std::get_if<decision::SelectAttackBatch>(&q.gs.pending->kind); d != nullptr && !moved) {
            for (const GameAction& x : legal_actions(q.gs, q.gs.pending->side)) {  // the lascannon first
                const auto* s = std::get_if<action::SelectAttackBatch>(&x);
                if (s == nullptr) continue;
                const AttackBatch& b = q.gs.flow.attack->batches[s->batch];
                if (q.gs.flow.attack->selections[b.selections.front()].weapon_index == weapon_index(m, "Lascannon")) a = x;
            }
        }
        if (std::holds_alternative<decision::RetargetAttacks>(q.gs.pending->kind)) {
            for (const GameAction& x : legal_actions(q.gs, Side::A)) {
                const auto* r = std::get_if<action::RetargetAttacks>(&x);
                if (r != nullptr && r->retargets.size() == 1 && r->retargets.front().target == q.far) a = x;
            }
            ASSERT_TRUE(std::holds_alternative<action::RetargetAttacks>(a));
            moved = true;
        }
        const bool wave = rolling(q.gs, RollKind::RuleRoll);
        waves += wave ? 1 : 0;
        OneFace dice{wave || rolling(q.gs, RollKind::Hit) || rolling(q.gs, RollKind::Wound) ? 6 : 1};
        apply_action_paced(q.gs, decider(q.gs), a, dice);
    }
    ASSERT_TRUE(moved);
    EXPECT_FALSE(q.gs.flow.attack.has_value());
    EXPECT_GE(waves, 2);  // the new target, and the Carnifex near the first one
    EXPECT_EQ(wounds_of(unit_at(q.gs, q.fex)), fex - 1);  // D3: 1
}

// ==== The Leman Russ Commander ====

TEST(AR_OrdersOfALemanRussCommander, TwoOrdersToSquadronsWithin12) {
    GameState gs = battle({am("leman_russ_commander", 30.0f), am("leman_russ_battle_tank", 20.0f), am("hellhound", 45.0f),
                           am("cadian_shock_troops", 10.0f)});
    const UnitId officer = place(gs, "Leman Russ Commander", 30, 10);
    place(gs, "Leman Russ Battle Tank", 20, 10);  // the gap of 5" and more: beyond 6", within 12"
    const UnitId tank = unit_with(gs, Side::A, "Leman Russ Battle Tank").id;
    unit_at(gs, tank).models.front().position = at(18, 10);
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 28, 4);
    const Unit& o = unit_at(gs, officer);
    EXPECT_EQ(orders_left(gs, o, o.models.front()), 2);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return command_rules(g); });
    const auto use = offered(gs, "Voice Of Command", officer);
    ASSERT_TRUE(use.has_value());
    paced(gs, *use);
    const auto* d = std::get_if<decision::ChooseRuleOption>(&gs.pending->kind);
    ASSERT_NE(d, nullptr);
    std::string all;
    for (std::uint32_t i = 0; i < d->options; ++i) all += rule_option_label(gs, d->record, d->effect, i) + "\n";
    EXPECT_TRUE(has(all, "(unit " + std::to_string(tank.v) + ")")) << all;
    EXPECT_FALSE(has(all, "(unit " + std::to_string(troops.v) + ")")) << all;
}

// M207's Calm Under Fire (D-237) with the Commander's own Orders line: each turn, an Order it issues to a SQUADRON unit
// affects another one near it too.
TEST(AR_CalmUnderFire, TheLemanRussCommandersOrderAffectsAnotherSquadronToo) {
    const std::string detachment = "Hammer of the Emperor";
    GameState gs = battle({bearing(am("leman_russ_commander", 30.0f), "Calm Under Fire", "Leman Russ Commander", detachment),
                           am("leman_russ_battle_tank", 20.0f), am("hellhound", 40.0f)},
                          {termagants()}, detachment);
    const UnitId officer = place(gs, "Leman Russ Commander", 30, 12);
    const UnitId tank = place(gs, "Leman Russ Battle Tank", 24, 12);
    const UnitId hound = place(gs, "Hellhound", 37, 12);
    place(gs, "Termagants", 20, 41, Side::B);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return command_rules(g); });
    const auto use = offered(gs, "Voice Of Command", officer);
    ASSERT_TRUE(use.has_value());
    paced(gs, *use);
    const auto* d = std::get_if<decision::ChooseRuleOption>(&gs.pending->kind);
    ASSERT_NE(d, nullptr);
    std::optional<std::uint32_t> pick;
    for (std::uint32_t i = 0; i < d->options; ++i) {
        const std::string label = rule_option_label(gs, d->record, d->effect, i);
        if (!pick && has(label, "Move! Move! Move!") && has(label, "(unit " + std::to_string(tank.v) + ")")) pick = i;
    }
    ASSERT_TRUE(pick.has_value());
    paced(gs, action::ChooseRuleOption{*pick});
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << describe(gs, *gs.pending);
    paced(gs, action::SelectRuleTargets{{hound}});
    for (const UnitId u : {tank, hound}) EXPECT_EQ(unit_orders(gs, unit_at(gs, u)).size(), 1u);
}

TEST(AR_DeathBefittingAnOfficer, DestroyedInTheShootingPhaseItShootsItsDestroyerFirst) {
    Range r = range("leman_russ_commander");
    GameState& gs = r.gs;
    gs.flow.turn_in_round = 1;  // side B's turn
    AttackFlow f;
    f.attacker = r.gants;
    gs.flow.attack = f;
    const Unit before = unit_at(gs, r.tank);
    unit_at(gs, r.tank).models.clear();
    ASSERT_TRUE(detail::queue_fight_on_death(gs, before, before.models.front()));
    EXPECT_EQ(gs.flow.fights_on_death.front().on, 2);
    gs.flow.attack.reset();
    std::vector<GameEvent> events;
    detail::settle_fight_on_death(gs, 2, events);
    ASSERT_TRUE(gs.flow.rule_shooter.has_value());
    EXPECT_EQ(gs.flow.rule_shooter->target, r.gants);
    EXPECT_FALSE(gs.flow.rule_shooter->any_target);
    gs.pending = detail::rule_shoot_decision(gs);
    ASSERT_TRUE(gs.pending.has_value());
    const Model& m = before.models.front();
    const auto shot = [&](UnitId t) {
        return action::Shoot{r.tank, ShootingType::Normal, {ShotDeclaration{m.id, weapon_index(m, "Lascannon"), 0, t}}};
    };
    EXPECT_EQ(refusal(gs, Side::A, shot(r.gants)), "");
    EXPECT_NE(refusal(gs, Side::A, shot(r.fex)), "");
    // Not in the Fight phase.
    GameState fight = range("leman_russ_commander").gs;
    fight.flow.stage = Stage::Fight;
    fight.flow.turn_in_round = 1;
    fight.flow.attack = f;
    EXPECT_FALSE(detail::queue_fight_on_death(fight, before, before.models.front()));
}

// ==== Transports ====

namespace {
// A Chimera with a Cadian Command Squad and a Krieg Command Squad aboard, a Leman Russ and Shock Troops near it.
struct Command {
    GameState gs;
    UnitId chimera, troops, first, second;
};
Command command() {
    Command c{battle({am("chimera", 30.0f), am("cadian_shock_troops", 20.0f), riding(am("cadian_castellan", 0), 0),
                      riding(am("cadian_command_squad", 0), 0)}),
              {}, {}, {}, {}};
    c.chimera = place(c.gs, "Chimera", 30, 10);
    c.troops = place(c.gs, "Shock Trooper Sergeant", 22, 10);
    place(c.gs, "Termagants", 20, 41, Side::B);
    c.first = c.gs.embarked.at(0).unit.id;
    c.second = c.gs.embarked.at(1).unit.id;
    return c;
}
std::vector<std::string> labels(const GameState& gs) {
    std::vector<std::string> out;
    const auto* d = gs.pending ? std::get_if<decision::ChooseRuleOption>(&gs.pending->kind) : nullptr;
    for (std::uint32_t i = 0; d != nullptr && i < d->options; ++i) out.push_back(rule_option_label(gs, d->record, d->effect, i));
    return out;
}
}  // namespace

TEST(AR_MobileCommandVehicle, OneEmbarkedOfficerIssuesItsOrdersEachCommandPhase) {
    Command c = command();
    start_game_paced(c.gs);
    drive(c.gs, [](const GameState& g) { return command_rules(g); });
    ASSERT_TRUE(offered(c.gs, "Voice Of Command", c.first).has_value());
    ASSERT_TRUE(offered(c.gs, "Voice Of Command", c.second).has_value());
    paced(c.gs, *offered(c.gs, "Voice Of Command", c.first));
    ASSERT_FALSE(labels(c.gs).empty());
    EXPECT_TRUE(has(labels(c.gs).front(), "(unit " + std::to_string(c.troops.v) + ")")) << labels(c.gs).front();
    paced(c.gs, action::ChooseRuleOption{0});
    ASSERT_EQ(c.gs.orders_issued.size(), 1u);
    EXPECT_EQ(c.gs.orders_issued.front().through, std::optional<UnitId>(c.chimera));
    EXPECT_EQ(Json(c.gs).get<GameState>(), c.gs);
    // The other OFFICER aboard: no more this phase, through this TRANSPORT.
    drive(c.gs, [](const GameState& g) { return g.pending.has_value() && labels(g).empty(); });
    EXPECT_FALSE(command_rules(c.gs) && offered(c.gs, "Voice Of Command", c.second).has_value());
    // Next battle round: either again.
    drive(c.gs, [](const GameState& g) { return command_rules(g, 2); });
    EXPECT_TRUE(offered(c.gs, "Voice Of Command", c.second).has_value());
}

TEST(AR_MobileCommandVehicle, WithoutTheRuleAnEmbarkedOfficerIssuesNone) {
    GameState gs = battle({am("taurox", 30.0f), am("cadian_shock_troops", 20.0f), riding(am("cadian_castellan", 0), 0)});
    place(gs, "Taurox", 30, 10);
    place(gs, "Shock Trooper Sergeant", 24, 10);
    place(gs, "Termagants", 20, 41, Side::B);
    start_game_paced(gs);
    bool seen = false;
    drive(gs, [&](const GameState& g) {
        seen = seen || (command_rules(g) && offered(g, "Voice Of Command").has_value());
        return phase_of(g.flow.stage) == Phase::Movement;
    });
    EXPECT_FALSE(seen);
}

TEST(AR_RapidDeployment, TheTauroxsUnitsMakeAShockDisembarkAfterItAdvanced) {
    GameState gs = battle({am("taurox", 30.0f), riding(am("cadian_castellan", 0), 0)});
    const UnitId taurox = place(gs, "Taurox", 30, 10);
    place(gs, "Termagants", 20, 41, Side::B);
    const UnitId rider = gs.embarked.front().unit.id;
    start_game_paced(gs);
    const auto move_units = [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); };
    drive(gs, move_units);
    const action::StartDisembark shock{rider, DisembarkMode::Shock};
    EXPECT_NE(refusal(gs, Side::A, shock), "");
    paced(gs, action::StartMove{taurox, MoveType::Advance, std::nullopt});
    drive(gs, move_units);
    ASSERT_TRUE(unit_at(gs, taurox).turn_flags.advanced);
    EXPECT_EQ(refusal(gs, Side::A, shock), "");
    EXPECT_NE(refusal(gs, Side::A, action::StartDisembark{rider, DisembarkMode::Rapid}), "");
}

TEST(AR_Banehammer, ItsTransportCapacityIsTheDatasheets) {
    const GameState gs = battle({am("banehammer", 30.0f), riding(am("kasrkin", 0), 0)});
    EXPECT_NE(find_embarked(gs, gs.embarked.at(0).unit.id), nullptr);
    EXPECT_TRUE(find_record(gs, "Banehammer").has_value());
}

TEST(AR_TransportSupport, UnitsThatDisembarkedFromTheTauroxPrimeRerollHitsAtTheUnitItHit) {
    GameState gs = battle({am("taurox_prime", 20.0f), am("taurox_prime", 45.0f), riding(am("tempestus_scions", 0), 0),
                           riding(am("tempestus_scions", 0), 1)},
                          {termagants(), carnifex()});
    std::vector<UnitId> trucks;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A) trucks.push_back(u.id);
    }
    ASSERT_EQ(trucks.size(), 2u);
    unit_at(gs, trucks[0]).models.front().position = at(15, 8);
    unit_at(gs, trucks[1]).models.front().position = at(45, 8);
    // Each one's passengers have disembarked this turn.
    std::vector<UnitId> scions;
    while (!gs.embarked.empty()) {
        Unit u = gs.embarked.front().unit;
        u.turn_flags.disembarked_from = gs.embarked.front().transport;
        gs.embarked.erase(gs.embarked.begin());
        row_at(u, scions.empty() ? 12.0f : 42.0f, 14);
        scions.push_back(u.id);
        gs.units.push_back(u);
    }
    const UnitId gants = place(gs, "Termagants", 20, 28, Side::B);
    const UnitId fex = place(gs, "Carnifex", 40, 28, Side::B);
    gs = at_stage(gs, Stage::Shoot, Side::A);
    const std::uint32_t rec = record_index(gs, "Transport Support");
    const auto rerolls = [&](UnitId unit, UnitId target) {
        const Model& m = unit_at(gs, unit).models.front();
        return rolls_with(attack_profile(gs, m, weapon_named(m, WeaponKind::Ranged), unit_at(gs, target), kShooting), rec);
    };
    // Its effect for the army holds from the start of the Shooting phase.
    in_force(gs, "Transport Support", trucks[0], 1);
    gs.rule_effects.back().unit.reset();
    EXPECT_FALSE(rerolls(scions[0], gants));
    run(gs, has_shot(gs, trucks[0], "Storm bolter", {gants}), {});
    EXPECT_TRUE(rerolls(scions[0], gants));
    EXPECT_FALSE(rerolls(scions[0], fex));
    EXPECT_FALSE(rerolls(scions[1], gants));  // from the other TRANSPORT
    // That TRANSPORT's own selection is its own passengers'.
    run(gs, has_shot(gs, trucks[1], "Storm bolter", {fex}), {});
    EXPECT_TRUE(rerolls(scions[1], fex));
    EXPECT_FALSE(rerolls(scions[0], fex));
    // "Until the end of the phase": a TRANSPORT destroyed since doesn't end it.
    std::erase_if(gs.units, [&](const Unit& u) { return u.id == trucks[0]; });
    EXPECT_TRUE(rerolls(scions[0], gants));
    // The rule has the engine keep which TRANSPORT each unit disembarked from.
    EXPECT_TRUE(gs.army_rules->records.at(rec).reads_disembarked_from);
}

namespace {
// The Stormlord at (30, 14) and Shock Troops `gap_in` from it, at the end of side B's first Movement phase.
struct Mount {
    GameState gs;
    UnitId lord, troops;
};
Mount mount(float y, bool aboard = false) {
    std::vector<Json> a{am("stormlord", 30.0f), am("cadian_shock_troops", 10.0f)};
    if (aboard) a.push_back(riding(am("cadian_castellan", 0), 0));
    Mount m{battle(a), {}, {}};
    m.lord = place(m.gs, "Stormlord", 26, 17);
    m.troops = place(m.gs, "Shock Trooper Sergeant", 27, y);
    place(m.gs, "Termagants", 20, 41, Side::B);
    start_game_paced(m.gs);
    drive(m.gs, [](const GameState& g) {
        return (turn_of(g) == Side::B && phase_of(g.flow.stage) == Phase::Movement && window_at(g, WindowTiming::EndOfPhase)) ||
               (turn_of(g) == Side::B && phase_of(g.flow.stage) == Phase::Shooting);
    });
    return m;
}
bool mount_offered(const GameState& gs) { return window_pending(gs) && offered(gs, "Mount Up!").has_value(); }
}  // namespace

TEST(AR_MountUp, AnInfantryUnitWhollyWithin6EmbarksAtTheEndOfTheOpponentsMovementPhase) {
    Mount m = mount(9.5f);  // beyond 3", wholly within 6"
    const Unit& t = unit_at(m.gs, m.troops);
    ASSERT_TRUE(rule_embark_problem(m.gs, t.id, m.lord, 3).has_value());
    ASSERT_TRUE(mount_offered(m.gs)) << describe(m.gs, *m.gs.pending);
    paced(m.gs, *offered(m.gs, "Mount Up!"));
    for (int i = 0; i < 10 && find_embarked(m.gs, m.troops) == nullptr && m.gs.pending; ++i) {
        if (std::holds_alternative<decision::Embark>(m.gs.pending->kind)) {
            paced(m.gs, action::Embark{m.troops, m.lord});
        } else {
            paced(m.gs, neutral(m.gs));
        }
    }
    EXPECT_NE(find_embarked(m.gs, m.troops), nullptr);
}

TEST(AR_MountUp, NotBeyond6NorWithAUnitAboard) {
    EXPECT_FALSE(mount_offered(mount(3.0f).gs));
    EXPECT_FALSE(mount_offered(mount(9.5f, true).gs));
}

// ==== Wargear ====

TEST(AR_RegimentalStandard, OneMoreOcInTheBearersUnit) {
    for (const std::string file : {"cadian_command_squad", "krieg_command_squad", "militarum_tempestus_command_squad"}) {
        SCOPED_TRACE(file);
        Json squad = am(file, 30.0f);
        if (file[0] == 'm') squad = with_type(squad, "Tempestus Scion w/ Regimental Standard");
        const GameState gs = battle({squad});
        const Unit& u = gs.units.front();
        ASSERT_TRUE(find_record(gs, "Regimental Standard").has_value());
        for (const Model& m : u.models) {
            EXPECT_EQ(model_objective_control(gs, u, m).value, m.characteristics.objective_control.value_or(0) + 1) << m.type_name;
        }
    }
}

TEST(AR_AlchemykCounteragents, FeelNoPain6AgainstMortalWoundsForTheUnit) {
    const GameState gs = battle({am("krieg_command_squad", 30.0f)});
    const Unit& u = gs.units.front();
    WoundOrigin mortal;
    mortal.mortal_wound = true;
    for (const Model& m : u.models) {
        EXPECT_EQ(model_feel_no_pain(gs, u, m, mortal), std::optional<int>(6)) << m.type_name;
        EXPECT_EQ(model_feel_no_pain(gs, u, m), std::nullopt) << m.type_name;
    }
}

TEST(AR_Slabshield, FourOrSevenWoundsForTheBearer) {
    // The default Bullgryn carries one; the Ogryn Bodyguard's replaces its huge knife.
    Json guard = am("ogryn_bodyguard", 40.0f);
    const GameState gs = battle({am("bullgryn_squad", 20.0f), guard});
    guard["models"][0]["weapons"] = Json::array({"Close combat weapon", "Ripper gun"});
    const GameState shielded = battle({am("bullgryn_squad", 20.0f), guard});
    const auto wounds = [](const GameState& g, const std::string& type) {
        for (const Unit& u : g.units) {
            for (const Model& m : u.models) {
                if (m.type_name == type) return std::pair{wounds_characteristic(u, m), m.wounds_remaining};
            }
        }
        throw std::logic_error("no " + type);
    };
    EXPECT_EQ(wounds(gs, "Bullgryn"), (std::pair{4, 4}));
    EXPECT_EQ(wounds(gs, "Ogryn Bodyguard"), (std::pair{6, 6}));
    EXPECT_EQ(wounds(shielded, "Ogryn Bodyguard"), (std::pair{7, 7}));
}

namespace {
// The squad's rule at the start of side A's Command phase, with `lost` of its models destroyed.
struct Medic {
    GameState gs;
    UnitId squad;
};
Medic medic(const std::vector<Json>& units, const std::vector<std::string>& destroyed) {
    Medic m{battle(units), {}};
    m.squad = m.gs.units.front().id;
    row_at(unit_at(m.gs, m.squad), 25, 12);
    place(m.gs, "Termagants", 20, 41, Side::B);
    start_game_paced(m.gs);
    drive(m.gs, [](const GameState& g) { return phase_start(g, Phase::Command, Side::A) || g.flow.battle_round == 2; });
    // The models destroyed, as 05.04.06 removes them (kept to be returned, D-151).
    for (const std::string& type : destroyed) {
        const Unit before = unit_at(m.gs, m.squad);
        const Model gone = of_type(before, type);
        std::erase_if(unit_at(m.gs, m.squad).models, [&](const Model& x) { return x.id == gone.id; });
        unit_at(m.gs, m.squad).destroyed_models.push_back(gone);
    }
    return m;
}
// Uses the rule with a D3 of `face`: the types of the models it can return first, and how many models it returned.
std::pair<std::set<std::string>, int> healed(Medic& m, const std::string& rule, int face) {
    std::set<std::string> types;
    const auto use = offered(m.gs, rule);
    EXPECT_TRUE(use.has_value());
    if (!use) return {types, 0};
    const int before = static_cast<int>(unit_at(m.gs, m.squad).models.size());
    paced(m.gs, *use);
    for (int i = 0; i < 20 && m.gs.pending && m.gs.flow.rule_running; ++i) {
        if (std::holds_alternative<decision::RollDice>(m.gs.pending->kind)) {
            roll(m.gs, {face});
            continue;
        }
        std::optional<GameAction> back;
        if (const auto* d = std::get_if<decision::ReturnModel>(&m.gs.pending->kind)) {
            for (const Model& x : unit_at(m.gs, m.squad).destroyed_models) {
                if (std::find(d->models.begin(), d->models.end(), x.id) != d->models.end()) types.insert(x.type_name);
            }
            for (const GameAction& a : legal_actions(m.gs, decider(m.gs))) {
                if (!back && std::holds_alternative<action::ReturnModel>(a)) back = a;
            }
        }
        paced(m.gs, back ? *back : neutral(m.gs));
    }
    return {types, static_cast<int>(unit_at(m.gs, m.squad).models.size()) - before};
}
}  // namespace

// The command squad's own models are CHARACTERs (its datasheet's keyword): the squad it leads gets its models back.
TEST(AR_MediPack, UpToD3PlatoonModelsReturnNoCharacters) {
    Medic m = medic({am("cadian_shock_troops", 30.0f), attached(am("cadian_command_squad", 30.0f), 0)},
                    {"Shock Trooper", "Shock Trooper", "Cadian Veteran Guardsman w/ Master vox"});
    const auto [types, back] = healed(m, "Medi-pack", 5);  // D3: 3, two models to return
    EXPECT_EQ(back, 2);
    EXPECT_EQ(types, std::set<std::string>{"Shock Trooper"});
}

TEST(AR_MediPack, TheTempestusCommandSquadReturnsTheTempestusScionsItLeads) {
    const Json medics = with_type(am("militarum_tempestus_command_squad", 30.0f), "Tempestus Scion w/ Medi-pack");
    Medic m = medic({am("tempestus_scions", 30.0f), attached(medics, 0)}, {"Tempestus Scion", "Tempestor", "Tempestor Prime"});
    const auto [types, back] = healed(m, "Medi-pack", 5);  // D3: 3, two models to return
    EXPECT_EQ(back, 2);
    EXPECT_EQ(types, (std::set<std::string>{"Tempestus Scion", "Tempestor"}));
}

TEST(AR_DeathKorpsOfKriegMediPack, D3TroopersAndOneMoreWithTwoMediPacks) {
    const std::string pack = "Death Korps Trooper w/ Death Korps medi-pack";
    const std::vector<std::string> lost{"Death Korps Trooper", "Death Korps Trooper", "Death Korps Trooper",
                                        "Death Korps Watchmaster"};
    for (const int packs : {1, 2}) {
        SCOPED_TRACE(packs);
        Medic m = medic({with_types(am("death_korps_of_krieg", 30.0f), pack, packs)}, lost);
        const auto [types, back] = healed(m, "Death Korps of Krieg Medi-pack", 1);  // D3: 1
        EXPECT_EQ(back, packs);
        EXPECT_EQ(types, std::set<std::string>{"Death Korps Trooper"});  // never the Watchmaster
    }
}

// One medi-pack left as the rule is used: a D3, even where the second medi-pack is among the models returned.
TEST(AR_DeathKorpsOfKriegMediPack, ReturningTheSecondMediPackReturnsNoMore) {
    const std::string pack = "Death Korps Trooper w/ Death Korps medi-pack";
    Medic m = medic({with_types(am("death_korps_of_krieg", 30.0f), pack, 2)},
                    {pack, "Death Korps Trooper", "Death Korps Trooper", "Death Korps Trooper", "Death Korps Trooper"});
    const auto [types, back] = healed(m, "Death Korps of Krieg Medi-pack", 5);  // D3: 3
    EXPECT_TRUE(types.contains(pack));
    const auto& models = unit_at(m.gs, m.squad).models;
    EXPECT_EQ(std::count_if(models.begin(), models.end(), [&](const Model& x) { return x.type_name == pack; }), 2);
    EXPECT_EQ(back, 3);
}

namespace {
// The bearer's squad with an enemy unit `gap_in` from the bearer.
struct Mine {
    GameState gs;
    UnitId squad, enemy;
};
Mine mine(const std::string& file, const std::string& bearer, float gap_in, Stage stage, Side turn = Side::A) {
    Mine m{battle({with_type(am(file, 30.0f), bearer)}, {termagants()}), {}, {}};
    Unit& u = unit_with(m.gs, Side::A, bearer);
    m.squad = u.id;
    std::rotate(u.models.begin(), std::find_if(u.models.begin(), u.models.end(), [&](const Model& x) { return x.type_name == bearer; }),
                u.models.end());
    row_at(u, 25, 12);
    m.enemy = unit_with(m.gs, Side::B, "Termagants").id;
    const Model& b = unit_at(m.gs, m.squad).models.front();
    row_at(unit_at(m.gs, m.enemy), 25, (b.position.y + b.base.diameter_mm) / MM_PER_INCH + gap_in, +1);
    m.gs = at_stage(m.gs, stage, turn);
    return m;
}
detail::Trigger start_of_phase() {
    detail::Trigger t;
    t.kind = RecordTrigger::StartOfPhase;
    return t;
}
}  // namespace

TEST(AR_RemoteMine, OnA3PlusAVisibleUnitWithin9SuffersD3MortalWoundsOncePerBattle) {
    int before = 0;
    const auto used = [&](float gap) {
        Mine m = mine("krieg_combat_engineers", "Krieg Combat Engineer w/ Remote mine", gap, Stage::NotStarted);
        start_game_paced(m.gs);
        drive(m.gs, [](const GameState& g) { return phase_start(g, Phase::Shooting) || g.flow.battle_round == 2; });
        const auto use = offered(m.gs, "Remote mine");
        EXPECT_TRUE(use.has_value());
        if (use) paced(m.gs, *use);
        return m;
    };
    // Beyond 9": no unit to select, so nothing suffers its wounds.
    Mine far = used(10.0f);
    EXPECT_FALSE(deciding<decision::SelectRuleTargets>(far.gs, Side::A));
    before = wounds_of(unit_at(far.gs, far.enemy));
    Mine m = used(6.0f);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(m.gs, Side::A));
    EXPECT_EQ(wounds_of(unit_at(m.gs, m.enemy)), before);
    paced(m.gs, action::SelectRuleTargets{{m.enemy}});
    ASSERT_TRUE(rolling(m.gs, RollKind::RuleRoll)) << describe(m.gs, *m.gs.pending);
    roll(m.gs, {3});
    ASSERT_TRUE(rolling(m.gs, RollKind::RuleMortalWounds)) << describe(m.gs, *m.gs.pending);
    roll(m.gs, {4});  // D3: 2
    for (int i = 0; i < 10 && m.gs.flow.rule_running; ++i) paced(m.gs, neutral(m.gs));
    EXPECT_EQ(wounds_of(unit_at(m.gs, m.enemy)), before - 2);
    // Once per battle for the bearer, either form.
    EXPECT_FALSE(window_pending(m.gs) && offered(m.gs, "Remote mine").has_value());
    m.gs = at_stage(m.gs, Stage::Shoot, Side::A, 2);
    EXPECT_TRUE(triggered_effects(m.gs, start_of_phase(), record_index(m.gs, "Remote mine")).empty());
}

// The FORTIFICATION keyword as the datasheets have it: the 2D3 form selects such a unit, the D3 form doesn't.
TEST(AR_RemoteMine, AFortificationSuffers2D3) {
    for (const bool fortification : {false, true}) {
        for (const std::uint32_t effect : {0u, 1u}) {
            SCOPED_TRACE(effect);
            Mine m = mine("krieg_combat_engineers", "Krieg Combat Engineer w/ Remote mine", 6.0f, Stage::NotStarted);
            if (fortification) unit_at(m.gs, m.enemy).keywords.push_back("Fortification");
            start_game_paced(m.gs);
            drive(m.gs, [](const GameState& g) { return phase_start(g, Phase::Shooting) || g.flow.battle_round == 2; });
            auto use = offered(m.gs, "Remote mine");
            ASSERT_TRUE(use.has_value());
            use->effect = effect;
            paced(m.gs, *use);
            EXPECT_EQ(deciding<decision::SelectRuleTargets>(m.gs, Side::A), fortification == (effect == 1));
        }
    }
}

TEST(AR_MeltaMine, AtTheStartOfAnyPhaseWithin3OfTheBearer) {
    const std::string bearer = [] {
        const Json s = read_json_file(repo_root() / sheet("kasrkin"));
        for (const Json& t : s.at("model_types")) {
            const std::string n = t.at("name").get<std::string>();
            if (has(n, "elta mine")) return n;
        }
        return std::string();
    }();
    ASSERT_FALSE(bearer.empty());
    // Side A's rule at the start of any phase, in either player's turn, for either form.
    for (const Side turn : {Side::A, Side::B}) {
        for (const Stage stage : {Stage::Shoot, Stage::Charge}) {
            const Mine near = mine("kasrkin", bearer, 2.5f, stage, turn);
            EXPECT_EQ(triggered_effects(near.gs, start_of_phase(), record_index(near.gs, "Melta mine")), (std::set<std::uint32_t>{0, 1}));
        }
    }
    for (const float gap : {2.5f, 4.0f}) {
        SCOPED_TRACE(gap);
        Mine m = mine("kasrkin", bearer, gap, Stage::NotStarted);
        start_game_paced(m.gs);
        drive(m.gs, [](const GameState& g) { return phase_start(g, Phase::Command) || g.flow.battle_round == 2; });
        const auto use = offered(m.gs, "Melta mine");
        ASSERT_TRUE(use.has_value());
        const int before = wounds_of(unit_at(m.gs, m.enemy));
        paced(m.gs, *use);
        ASSERT_EQ(deciding<decision::SelectRuleTargets>(m.gs, Side::A), gap < 3.0f);
        if (gap > 3.0f) continue;
        paced(m.gs, action::SelectRuleTargets{{m.enemy}});
        roll(m.gs, {2});
        roll(m.gs, {6});  // D3: 3
        for (int i = 0; i < 10 && m.gs.flow.rule_running; ++i) paced(m.gs, neutral(m.gs));
        EXPECT_EQ(wounds_of(unit_at(m.gs, m.enemy)), before - 3);
    }
}

namespace {
// Shock Troops with a vox-caster (at (25, 12)), an officer's unit `gap_in` east of them, side A's stratagem targeting them.
GameState vox(const std::string& officer, float x, std::vector<int> faces, int& cp) {
    std::vector<Json> a{with_type(am("cadian_shock_troops", 25.0f), "Shock Trooper w/ Vox Caster")};
    if (!officer.empty()) a.push_back(am(officer, 45.0f));
    GameState gs = battle(a);
    Unit& u = unit_with(gs, Side::A, "Shock Trooper w/ Vox Caster");
    const UnitId squad = u.id;
    row_at(u, 20, 12);
    if (!officer.empty()) {
        for (Unit& o : gs.units) {
            if (o.side == Side::A && o.id != squad) row_at(o, x, 12);
        }
    }
    gs = at_stage(gs, Stage::Shoot, Side::A);
    detail::Trigger t;
    t.kind = RecordTrigger::StratagemTargets;
    t.unit = squad;
    cp = gs.command_points[0];
    run(gs, t, std::move(faces));
    cp = gs.command_points[0] - cp;
    return gs;
}
}  // namespace

TEST(AR_VoxCaster, OneCpBackOnA5PlusOrA4PlusWithAnOfficerWithin6) {
    int gained = 0;
    (void)vox("", 0, {4}, gained);
    EXPECT_EQ(gained, 0);
    (void)vox("", 0, {5}, gained);
    EXPECT_EQ(gained, 1);
    (void)vox("cadian_castellan", 32, {4}, gained);  // the OFFICER keyword
    EXPECT_EQ(gained, 1);
    (void)vox("cadian_command_squad", 32, {4}, gained);  // the Cadian Commander, the model OFFICER
    EXPECT_EQ(gained, 1);
    (void)vox("cadian_castellan", 50, {4}, gained);
    EXPECT_EQ(gained, 0);
    (void)vox("leman_russ_battle_tank", 32, {4}, gained);  // no OFFICER
    EXPECT_EQ(gained, 0);
}

TEST(AR_VoxCaster, HeardWhenAStratagemOfItsPlayerTargetsTheUnit) {
    GameState gs = battle({with_type(am("cadian_shock_troops", 25.0f), "Shock Trooper w/ Vox Caster")}, {termagants()});
    const UnitId squad = place(gs, "Shock Trooper w/ Vox Caster", 20, 12);
    detail::Trigger t;
    t.kind = RecordTrigger::StratagemTargets;
    t.unit = squad;
    EXPECT_EQ(triggered_effects(gs, t, record_index(gs, "Vox-caster")), std::set<std::uint32_t>{0});
    t.unit = unit_with(gs, Side::B, "Termagants").id;
    EXPECT_TRUE(triggered_effects(gs, t, record_index(gs, "Vox-caster")).empty());
}

// ==== The forms ====

TEST(D239_Forms, RefusalsNameTheirReason) {
    const auto edited = [](const std::string& file, const Json::json_pointer& at_ptr, const Json& value) {
        Json j = record_json(file);
        j[at_ptr] = value;
        return record_refusal(j);
    };
    using P = Json::json_pointer;
    // F1: the penalty alone, never an empty weapon list or nothing at all.
    EXPECT_TRUE(has(edited("close_quarters_warfare", P("/effects/0/do/0/close_quarters"), Json::object()), "D-175"));
    EXPECT_NE(edited("close_quarters_warfare", P("/effects/0/do/0/close_quarters/weapons"), Json::array()), "accepted");
    // A destroying weapon's Deadly Demise and a TRANSPORT's "one_officer" range: read of the whole unit.
    EXPECT_TRUE(has(edited("armour_obliteration", P("/effects/0/who"), "this_model"), "D-239"));
    EXPECT_TRUE(has(edited("mobile_command_vehicle", P("/effects/0/who"), "this_model"), "D-239"));
    // F2: "others" with a named weapon's targets and a distance, and units of keywords; a targets_selected rule of a unit's
    // own only with such a selection.
    const P units("/effects/0/do/0/select/units");
    Json quake_units = record_json("tremor_quake").at(units);
    Json no_weapon = quake_units;
    no_weapon.erase("weapons");
    EXPECT_NE(edited("tremor_quake", units, no_weapon), "accepted");
    Json no_range = quake_units;
    no_range.erase("within_in");
    EXPECT_TRUE(has(edited("tremor_quake", units, no_range), "D-239"));
    Json shocked = quake_units;
    shocked["others"]["battle_shocked"] = true;
    EXPECT_TRUE(has(edited("tremor_quake", units, shocked), "D-239"));
    EXPECT_NE(edited("tremor_quake", P("/effects/0/decision"), "optional"), "accepted");
    EXPECT_NE(edited("tremor_quake", P("/effects/0/who"), "army"), "accepted");
    // F3.
    const P near("/effects/0/do/0/roll/modifiers/0/near_models");
    EXPECT_TRUE(has(edited("vox_caster", near, Json{{"within_in", 6}}), "D-239"));
    EXPECT_TRUE(has(edited("vox_caster", near, Json{{"within_in", 6}, {"models", {{"side", "friendly"}, {"keywords", {"OFFICER"}}}}}),
                    "D-"));
    // F4.
    const P range_ptr("/effects/0/do/0/order_range");
    EXPECT_TRUE(has(edited("mobile_command_vehicle", range_ptr, Json{{"embarked", true}, {"one_officer", true}}), "D-239"));
    // F5.
    EXPECT_TRUE(has(edited("death_korps_of_krieg_medi_pack", P("/effects/0/do/0/if/models/count"), 1), "D-239"));
    // F6: the TRANSPORT's own selection names one.
    EXPECT_NE(edited("transport_support", P("/effects/1/do/0/reroll/attacks/target"), Json{{"own", "transport"}}), "accepted");
    // F7.
    Json mount_units = record_json("mount_up").at(units);
    mount_units.erase("wholly_within_in");
    EXPECT_TRUE(has(edited("mount_up", units, mount_units), "D-239"));
}

TEST(D239_Forms, AnOrderIssuedThroughATransportRoundTrips) {
    IssuedOrder x;
    x.round = 1;
    x.unit = UnitId{3};
    x.command_phase = true;
    EXPECT_FALSE(Json(x).contains("through"));
    EXPECT_EQ(Json(x).get<IssuedOrder>(), x);
    x.through = UnitId{7};
    EXPECT_EQ(Json(x).at("through"), Json(UnitId{7}));
    EXPECT_EQ(Json(x).get<IssuedOrder>(), x);
}

// ==== D239_Replay: tests/replays/m209_tremor_quake.json (army rules on: units test as the tremor cannon targets one) ====

namespace {

std::filesystem::path m209_path() { return repo_root() / "tests/replays/m209_tremor_quake.json"; }

GameState m209_initial() {
    Quake q = quake();
    q.gs.first_turn = Side::A;
    q.gs.dice.seed = 209;
    return q.gs;
}

// In side A's first Shooting phase the Banehammer's tremor cannon targets the nearer Termagants; every other answer
// neutral. It stops at the first decision once its attacks are resolved, no roll waiting (D095_Closure plays it inline too).
Match m209_match(GameState initial) {
    const UnitId tank = initial.units.front().id;
    std::optional<UnitId> target;
    for (const Unit& u : initial.units) {
        if (!target && u.side == Side::B && u.models.front().type_name == "Termagants") target = u.id;
    }
    Match match(std::move(initial), RollMode::Paced);
    bool shot = false;
    for (int guard = 0; guard < 400 && match.state().pending; ++guard) {
        const GameState& gs = match.state();
        if (shot && !gs.flow.attack && !gs.flow.deferred_shooting && !roll_pending(gs) && !window_pending(gs)) break;
        GameAction a = neutral(gs);
        if (!shot && deciding<decision::Shoot>(gs, Side::A)) {
            const Model& m = unit_at(gs, tank).models.front();
            a = action::Shoot{tank, ShootingType::Normal,
                              {ShotDeclaration{m.id, weapon_index(m, "Tremor cannon"), 0, target.value()}}};
            shot = true;
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(shot);
    return match;
}

}  // namespace

TEST(D239_Replay, TheM209ReplayTestsTheUnitsNearTheTremorCannonsTarget) {
    const Replay saved = load_replay(m209_path());
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    const auto tests = std::count_if(saved.steps.begin(), saved.steps.end(), [](const auto& step) {
        const auto* d = std::get_if<action::RollDice>(&step.action);
        return d != nullptr && d->roll == RollKind::RuleTest;
    });
    EXPECT_EQ(tests, 2);
    EXPECT_FALSE(roll_pending(r.final_state));
    const Match match = m209_match(m209_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m209_tremor_quake.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D239_Replay.DISABLED_RegenerateM209Replay
TEST(D239_Replay, DISABLED_RegenerateM209Replay) {
    const Match match = m209_match(m209_initial());
    Replay replay = match.to_replay(
        "M209 (D-239): a battle with army rules on: a Banehammer against three units of ten Termagants and a Carnifex, side A "
        "first, seed 209. In side A's first Shooting phase its tremor cannon targets one of the Termagants units: it and "
        "the other unit within 3\" of it take their battle-shock tests (Tremor Quake) before the attacks; every other answer "
        "neutral; it stops once the Banehammer's attacks are resolved.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    std::printf("steps %zu\n", replay.steps.size());
    save_replay(replay, m209_path());
}
