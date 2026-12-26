// M186 (D-212): batch 4.4's Necrons detachments, group b: Obeisance Phalanx (Worthy Foes; NANOASSEMBLY PROTOCOLS,
// SUFFER NO RIVAL, ENSLAVED ARTIFICE, SENTINELS OF ETERNITY, TERRITORIAL OBSESSION; Eternal Conqueror, Unflinching Will,
// Warrior Noble) and Starshatter Arsenal (Relentless Onslaught; UNYIELDING FORMS, MERCILESS RECLAMATION, DIMENSIONAL
// TUNNEL, CHRONOSHIFT, REACTIVE REPOSITION; Chrono-impedance Fields, Dread Majesty, Miniaturised Nebuloscope): 18
// records in data/rules/necrons/, each tested as AR_<Rule> in a battle of its detachment against the stock Tyranids.
// The detachments' other rows are later milestones' (D-210): YOUR TIME IS NIGH and Demanding Leader (M191), ENDLESS
// SERVITUDE (M188) and Honourable Combatant (M189).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/engine/internal.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/move_types.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/state/army_rules.hpp"
#include "core/state/decision.hpp"
#include "core/state/game_state.hpp"
#include "core/state/mission.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/necrons_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using namespace wh40k::test::necrons;
using Json = nlohmann::json;

namespace {

const std::string kPhalanx = "Obeisance Phalanx";
const std::string kArsenal = "Starshatter Arsenal";

// The refusals' parts (D-151's wording in core/rules/record_stratagems.cpp).
const std::string kWhenNotNow = "WHEN is not now";
const std::string kItsKeywords = "(its keywords)";
const std::string kNotTargeted = "(a target of the attacking unit's attacks)";
const std::string kNotTheWhensUnit = "(the unit its WHEN is about)";

bool mentions(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

AttackContext context_of(AttackType type) {
    AttackContext c;
    c.type = type;
    return c;
}
const AttackContext kShooting = context_of(AttackType::Shooting);
const AttackContext kFighting = context_of(AttackType::Fighting);

// ---- the units the helpers don't have ----

Json overlord(float x = 34.0f) { return nec("overlord", {{"Overlord", 1, {"Overlord's blade", "Tachyon arrow"}}}, x); }
Json monolith(float x = 42.0f) {
    return nec("monolith", {{"Monolith", 1, {"Particle whip", "Portal of exile", "Gauss flux arc"}}}, x);
}
Json silent_king(float x = 46.0f) {
    return nec("the_silent_king",
               {{"Szarekh", 1, {"Sceptre of Eternal Glory", "Staff of Stars", "Weapons of the Final Triarch"}},
                {"Triarchal Menhir", 2, {"Annihilator beam", "Armoured bulk"}}},
               x);
}
// `unit` set up with its bodyguard, the scenario's side A unit `bodyguard` (19.01: no formation of its own).
Json leading(Json unit, int bodyguard) {
    unit["attached_to"] = bodyguard;
    unit.erase("formation");
    return unit;
}

// ---- the moments ----

// `attacker`'s first models each select one of `targets` with `weapon` (04.03), the attacks not yet made: what
// FlowState::deferred_shooting holds while a targets_selected window is open.
void targets_selected(GameState& gs, UnitId attacker, const std::string& weapon, const std::vector<UnitId>& targets,
                      AttackType type) {
    const Unit& u = *gs.find_unit(attacker);
    DeferredShooting d{attacker, context_of(type), {}, ShootingType::Normal};
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const Model& m = u.models.at(i);
        d.selections.push_back(select_weapon_target(gs, m.id, weapon_index(m, weapon), 0, targets[i]));
    }
    gs.flow.deferred_shooting = d;
}

// The mission's only objective (14.01): a circle 3" across centred on `centre`.
void objective_at(GameState& gs, Position centre) {
    ObjectiveArea area;
    area.name = "Held";
    area.centre = centre;
    area.diameter_mm = in(3.0f);
    Mission mission;
    mission.objectives.push_back(area);
    gs.mission = mission;
}
// The Termagants' first model on the objective (so the unit is within its range, 14.02).
void objective_on_gants(GameState& gs) { objective_at(gs, unit_with(gs, Side::B, "Termagants").models.front().position); }
// The Termagants at the back of the battlefield, far from the objective.
void gants_away(GameState& gs) { row_at(unit_with(gs, Side::B, "Termagants"), 5.0f, 40.0f, +1); }

// How many of `name`'s rules side A's Command phase triggers (08.04, the trigger alone).
int command_phase_rules(const GameState& gs, const std::string& name) {
    detail::Trigger t;
    t.kind = RecordTrigger::CommandPhase;
    const std::uint32_t rec = record_index(gs, name);
    int n = 0;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) n += r.record == rec ? 1 : 0;
    return n;
}

// The Command phase's selection of `name` (its select step's decision), once the trigger is fired and its rule started.
std::optional<decision::SelectRuleTargets> command_phase_selection(GameState gs, const std::string& name) {
    const std::uint32_t rec = record_index(gs, name);
    detail::Trigger t;
    t.kind = RecordTrigger::CommandPhase;
    detail::Events events;
    if (!detail::fire_trigger(gs, t, events)) return std::nullopt;
    for (int guard = 0; guard < 20 && detail::triggered_rules_pending(gs); ++guard) {
        if (const std::optional<PendingDecision> d = detail::triggered_rule_decision(gs)) {
            const auto* s = std::get_if<decision::SelectRuleTargets>(&d->kind);
            if (s != nullptr && s->record == rec) return *s;
            return std::nullopt;
        }
        detail::triggered_rule_progress(gs, events);
    }
    return std::nullopt;
}

// `name`'s effect 0 with `selected` selected (named `as`), as its select step leaves it: until the start of side A's
// next Command phase.
void selection_in_force(GameState& gs, const std::string& name, std::optional<UnitId> unit, const std::string& as,
                        std::vector<UnitId> selected) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = 0;
    x.side = Side::A;
    x.unit = unit;
    x.name = as;
    x.selected = std::move(selected);
    x.until = RuleLifetime::UntilYourNextCommandPhase;
    gs.rule_effects.push_back(x);
}

bool listed(const std::vector<UnitId>& units, UnitId u) { return std::find(units.begin(), units.end(), u) != units.end(); }

// ---- the attacks ----

const WeaponProfile& profile_of(const Model& m, const std::string& weapon, WeaponKind kind) {
    for (const WeaponProfile& p : m.weapons.at(weapon_index(m, weapon)).profiles) {
        if (p.kind == kind) return p;
    }
    throw std::logic_error("no such profile of " + weapon);
}

// How many of the roll rules on one model's attacks with `weapon` at `target` are `name`'s.
int roll_rules_of(const GameState& gs, const Model& m, const std::string& weapon, const Unit& target,
                  const AttackContext& context, const std::string& name) {
    const std::uint32_t rec = record_index(gs, name);
    const std::vector<RuleBlockRef> refs = attack_profile(gs, m, weapon, target, context).roll_rules;
    return static_cast<int>(std::count_if(refs.begin(), refs.end(), [rec](const RuleBlockRef& r) { return r.record == rec; }));
}

int carnifex_damage(GameState& gs, const Unit& target) {
    const Model& c = unit_with(gs, Side::B, "Carnifex").models.front();
    return attack_profile(gs, c, "Carnifex scything talons", target, kFighting).damage.fixed_value();
}

int oc_of(const GameState& gs, const Unit& u, const Model& m) { return objective_control_characteristic(gs, u, m).value(); }

void expect_records(const GameState& gs, const std::vector<std::string>& names) {
    for (const std::string& n : names) {
        const std::vector<RuleStatus> s = statuses(gs, n);
        EXPECT_FALSE(s.empty()) << n << " is not in the inventory";
        for (const RuleStatus x : s) EXPECT_EQ(x, RuleStatus::Record) << n;
    }
}

}  // namespace

// ==== The detachments: every row of this milestone is applied ====

TEST(D212_ObeisancePhalanx, ItsRuleStratagemsAndEnhancementsAreRecords) {
    const GameState gs = necrons_battle(kPhalanx, {warriors(6.0f)});
    ASSERT_TRUE(records_in_play(gs));
    expect_records(gs, {"Worthy Foes", "NANOASSEMBLY PROTOCOLS", "SUFFER NO RIVAL", "ENSLAVED ARTIFICE",
                        "SENTINELS OF ETERNITY", "TERRITORIAL OBSESSION"});
    const std::vector<std::string> enhancements{"Eternal Conqueror", "Unflinching Will", "Warrior Noble"};
    for (const std::string& e : enhancements) {
        SCOPED_TRACE(e);
        const GameState with = necrons_battle(kPhalanx, {warriors(6.0f), bearing(overlord(), e, "Overlord")}, {termagants()}, e);
        expect_records(with, {e});
    }
}

TEST(D212_StarshatterArsenal, ItsRuleStratagemsAndEnhancementsAreRecords) {
    const GameState gs = necrons_battle(kArsenal, {warriors(6.0f)});
    ASSERT_TRUE(records_in_play(gs));
    expect_records(gs, {"Relentless Onslaught", "UNYIELDING FORMS", "MERCILESS RECLAMATION", "DIMENSIONAL TUNNEL",
                        "CHRONOSHIFT", "REACTIVE REPOSITION"});
    const std::vector<std::string> enhancements{"Chrono-impedance Fields", "Dread Majesty", "Miniaturised Nebuloscope"};
    for (const std::string& e : enhancements) {
        SCOPED_TRACE(e);
        const GameState with = necrons_battle(kArsenal, {warriors(6.0f), bearing(overlord(), e, "Overlord")}, {termagants()}, e);
        expect_records(with, {e});
    }
}

TEST(D212_GroupB, EachFileReadsBackAsWrittenWithItsSourcesKind) {
    const std::vector<std::pair<std::string, std::string>> files{
        {"worthy_foes", "detachment_rule"},      {"relentless_onslaught", "detachment_rule"},
        {"nanoassembly_protocols", "stratagem"}, {"suffer_no_rival", "stratagem"},
        {"enslaved_artifice", "stratagem"},      {"sentinels_of_eternity", "stratagem"},
        {"territorial_obsession", "stratagem"},  {"unyielding_forms", "stratagem"},
        {"merciless_reclamation", "stratagem"},  {"dimensional_tunnel", "stratagem"},
        {"chronoshift", "stratagem"},            {"reactive_reposition", "stratagem"},
        {"eternal_conqueror", "enhancement"},    {"unflinching_will", "enhancement"},
        {"warrior_noble", "enhancement"},        {"chrono_impedance_fields", "enhancement"},
        {"dread_majesty", "enhancement"},        {"miniaturised_nebuloscope", "enhancement"}};
    for (const auto& [file, kind] : files) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parsed(file)), j);
        EXPECT_EQ(j.at("source").at("kind").get<std::string>(), kind);
        EXPECT_EQ(parsed(file).stratagem.has_value(), kind == "stratagem");
    }
}

// ==== Obeisance Phalanx ====

TEST(AR_WorthyFoes, ItsCommandPhaseSelectsAnEnemyUnitThatNobleLychguardAndTriarchUnitsWoundMoreEasily) {
    GameState gs = necrons_battle(kPhalanx, {warriors(6.0f), lychguard(16.0f), praetorians(24.0f), overlord(34.0f)},
                                  {termagants(), carnifex()});
    const UnitId gants = id_of(gs, Side::B, "Termagants");
    const UnitId fex = id_of(gs, Side::B, "Carnifex");
    // In your Command phase (08.04), once for the army; not in the opponent's.
    EXPECT_EQ(command_phase_rules(at(gs, Stage::CommandAbilities, Side::A), "Worthy Foes"), 1);
    EXPECT_EQ(command_phase_rules(at(gs, Stage::CommandAbilities, Side::B), "Worthy Foes"), 0);
    const std::optional<decision::SelectRuleTargets> sel =
        command_phase_selection(at(gs, Stage::CommandAbilities, Side::A), "Worthy Foes");
    ASSERT_TRUE(sel.has_value());
    EXPECT_EQ(sel->count, 1);
    EXPECT_TRUE(listed(sel->candidates, gants));
    EXPECT_TRUE(listed(sel->candidates, fex));
    EXPECT_FALSE(listed(sel->candidates, id_of(gs, Side::A, "Lychguard")));
    const RuleRecord& r = gs.army_rules->records[record_index(gs, "Worthy Foes")];
    EXPECT_EQ(r.effects.at(0).lifetime, RuleLifetime::UntilYourNextCommandPhase);
    EXPECT_EQ(r.effects.at(0).who, RecordWho::Army);

    // The selection made: +1 to wound for NOBLE (the Overlord), LYCHGUARD and TRIARCH (the Praetorians, by their
    // datasheet's name, app 02.01.01, beside the keyword BSData leaves out: D-212) units' attacks at it; not the
    // Warriors', not at another unit.
    const auto wound = [&gs](const std::string& type, const std::string& weapon, UnitId target, const AttackContext& ctx) {
        const Model& m = unit_with(gs, Side::A, type).models.front();
        return attack_profile(gs, m, weapon, *gs.find_unit(target), ctx).wound_modifier;
    };
    const int lych_gants = wound("Lychguard", "Warscythe", gants, kFighting);
    const int lych_fex = wound("Lychguard", "Warscythe", fex, kFighting);
    const int praetorian = wound("Triarch Praetorian", "Rod of covenant", gants, kFighting);
    const int lord = wound("Overlord", "Overlord's blade", gants, kFighting);
    const int warrior = wound("Warrior w/ gauss flayer", "Gauss flayer", gants, kShooting);
    selection_in_force(gs, "Worthy Foes", std::nullopt, "worthy_foe", {gants});
    EXPECT_EQ(wound("Lychguard", "Warscythe", gants, kFighting), lych_gants + 1);
    EXPECT_EQ(wound("Lychguard", "Warscythe", fex, kFighting), lych_fex);
    EXPECT_EQ(wound("Triarch Praetorian", "Rod of covenant", gants, kFighting), praetorian + 1);
    EXPECT_EQ(wound("Overlord", "Overlord's blade", gants, kFighting), lord + 1);
    EXPECT_EQ(wound("Warrior w/ gauss flayer", "Gauss flayer", gants, kShooting), warrior);
}

TEST(AR_WorthyFoes, WarriorsLedByANobleAreANobleUnit) {
    // "each time an NOBLE ... unit from your army makes an attack": 19.03, an Attached unit has its leader's keywords.
    GameState gs = necrons_battle(kPhalanx, {warriors(6.0f), leading(overlord(), 0)});
    const UnitId gants = id_of(gs, Side::B, "Termagants");
    Unit& unit = unit_with(gs, Side::A, "Overlord");
    Model& w = model_of(unit, "Warrior w/ gauss flayer");
    const int before = attack_profile(gs, w, "Gauss flayer", *gs.find_unit(gants), kShooting).wound_modifier;
    selection_in_force(gs, "Worthy Foes", std::nullopt, "worthy_foe", {gants});
    Model& again = model_of(unit_with(gs, Side::A, "Overlord"), "Warrior w/ gauss flayer");
    EXPECT_EQ(attack_profile(gs, again, "Gauss flayer", *gs.find_unit(gants), kShooting).wound_modifier, before + 1);
}

TEST(AR_NanoassemblyProtocols, AVehicleTargetedInTheOpponentsShootingPhaseOrTheFightPhaseTakesOneLessDamage) {
    GameState base = necrons_battle(kPhalanx, {warriors(6.0f), annihilation_barge(30.0f), doomsday_ark(40.0f)},
                                    {termagants(), carnifex()});
    const UnitId gants = id_of(base, Side::B, "Termagants");
    const UnitId ark = id_of(base, Side::A, "Doomsday Ark");
    const UnitId barge = id_of(base, Side::A, "Annihilation Barge");
    const UnitId warriors_id = id_of(base, Side::A, "Warrior w/ gauss flayer");
    targets_selected(base, gants, "Fleshborer", {ark, warriors_id}, AttackType::Shooting);
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, gants);
    const GameState theirs = at(base, Stage::Shoot, Side::B);
    EXPECT_EQ(use_problem(theirs, Side::A, "NANOASSEMBLY PROTOCOLS", m, ark), "");
    EXPECT_TRUE(mentions(use_problem(theirs, Side::A, "NANOASSEMBLY PROTOCOLS", m, warriors_id), kItsKeywords));
    EXPECT_TRUE(mentions(use_problem(theirs, Side::A, "NANOASSEMBLY PROTOCOLS", m, barge), kNotTargeted));
    // Your opponent's Shooting phase or the Fight phase (either player's).
    EXPECT_TRUE(mentions(use_problem(at(base, Stage::Shoot, Side::A), Side::A, "NANOASSEMBLY PROTOCOLS", m, ark), kWhenNotNow));
    EXPECT_EQ(use_problem(at(base, Stage::Fight, Side::A), Side::A, "NANOASSEMBLY PROTOCOLS", m, ark), "");
    EXPECT_EQ(use_problem(at(base, Stage::Fight, Side::B), Side::A, "NANOASSEMBLY PROTOCOLS", m, ark), "");

    // Until the end of the phase, each attack allocated to its models has D - 1 (3 to 2 for the Carnifex's talons).
    GameState gs = at(base, Stage::Fight, Side::B);
    ASSERT_EQ(carnifex_damage(gs, *gs.find_unit(ark)), 3);
    in_force(gs, "NANOASSEMBLY PROTOCOLS", ark);
    EXPECT_EQ(carnifex_damage(gs, *gs.find_unit(ark)), 2);
    EXPECT_EQ(carnifex_damage(gs, *gs.find_unit(barge)), 3);
    EXPECT_EQ(parsed("nanoassembly_protocols").effects.at(0).lifetime, RuleLifetime::Phase);
}

TEST(AR_SufferNoRival, ALychguardOrTriarchUnitSelectedToFightHasPrecisionOnItsMeleeWeapons) {
    GameState gs = necrons_battle(kPhalanx, {warriors(6.0f), lychguard(16.0f), praetorians(24.0f)});
    const UnitId lych = id_of(gs, Side::A, "Lychguard");
    const UnitId praet = id_of(gs, Side::A, "Triarch Praetorian");
    const UnitId war = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    for (const Side turn : {Side::A, Side::B}) {  // the Fight phase: either player's
        const GameState f = at(gs, Stage::Fight, turn);
        EXPECT_EQ(use_problem(f, Side::A, "SUFFER NO RIVAL", moment(WindowTiming::AfterSelectedToFight, lych), lych), "");
        EXPECT_EQ(use_problem(f, Side::A, "SUFFER NO RIVAL", moment(WindowTiming::AfterSelectedToFight, praet), praet), "");
        EXPECT_TRUE(mentions(use_problem(f, Side::A, "SUFFER NO RIVAL", moment(WindowTiming::AfterSelectedToFight, war), war),
                             kWhenNotNow));
        EXPECT_TRUE(mentions(use_problem(f, Side::A, "SUFFER NO RIVAL", moment(WindowTiming::AfterSelectedToFight, praet), lych),
                             kNotTheWhensUnit));
    }
    EXPECT_TRUE(mentions(use_problem(at(gs, Stage::Shoot, Side::A), Side::A, "SUFFER NO RIVAL",
                                     moment(WindowTiming::AfterSelectedToShoot, lych), lych),
                         kWhenNotNow));

    const auto precision = [&gs](UnitId id, const std::string& weapon, WeaponKind kind) {
        const Unit& u = *gs.find_unit(id);
        const Model& m = u.models.front();
        return weapon_abilities(gs, u, m, profile_of(m, weapon, kind)).has<ability::Precision>();
    };
    EXPECT_FALSE(precision(lych, "Warscythe", WeaponKind::Melee));
    in_force(gs, "SUFFER NO RIVAL", lych);
    EXPECT_TRUE(precision(lych, "Warscythe", WeaponKind::Melee));
    EXPECT_FALSE(precision(praet, "Rod of covenant", WeaponKind::Melee));
    in_force(gs, "SUFFER NO RIVAL", praet);
    EXPECT_TRUE(precision(praet, "Rod of covenant", WeaponKind::Melee));
    EXPECT_FALSE(precision(praet, "Rod of covenant", WeaponKind::Ranged));  // melee weapons only
}

TEST(AR_EnslavedArtifice, ANonTitanicUnitSelectedToShootOrFightScoresCriticalHitsOnFives) {
    GameState gs = necrons_battle(kPhalanx, {warriors(6.0f), monolith(44.0f)});
    const UnitId war = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId mono = id_of(gs, Side::A, "Monolith");
    const StratagemMoment shoot = moment(WindowTiming::AfterSelectedToShoot, war);
    EXPECT_EQ(use_problem(at(gs, Stage::Shoot, Side::A), Side::A, "ENSLAVED ARTIFICE", shoot, war), "");
    EXPECT_TRUE(mentions(use_problem(at(gs, Stage::Shoot, Side::A), Side::A, "ENSLAVED ARTIFICE",
                                     moment(WindowTiming::AfterSelectedToShoot, mono), mono),
                         kWhenNotNow));  // TITANIC
    // Your Shooting phase or the Fight phase.
    EXPECT_TRUE(mentions(use_problem(at(gs, Stage::Shoot, Side::B), Side::A, "ENSLAVED ARTIFICE", shoot, war), kWhenNotNow));
    EXPECT_EQ(use_problem(at(gs, Stage::Fight, Side::B), Side::A, "ENSLAVED ARTIFICE",
                          moment(WindowTiming::AfterSelectedToFight, war), war),
              "");

    Unit& gants = unit_with(gs, Side::B, "Termagants");
    const auto critical_on = [&gs, &gants, war]() {
        return attack_profile(gs, gs.find_unit(war)->models.front(), "Gauss flayer", gants, kShooting).critical_hit_on;
    };
    EXPECT_EQ(critical_on(), 6);
    in_force(gs, "ENSLAVED ARTIFICE", war);
    EXPECT_EQ(critical_on(), 5);  // an unmodified Hit roll of 5+ scores a Critical Hit
}

TEST(AR_SentinelsOfEternity, ALychguardOrPraetorianUnitTargetedInTheFightPhaseFightsOnDeathOnAFourPlus) {
    GameState base = necrons_battle(kPhalanx, {warriors(6.0f), lychguard(16.0f), praetorians(24.0f)});
    const UnitId gants = id_of(base, Side::B, "Termagants");
    const UnitId lych = id_of(base, Side::A, "Lychguard");
    const UnitId praet = id_of(base, Side::A, "Triarch Praetorian");
    const UnitId war = id_of(base, Side::A, "Warrior w/ gauss flayer");
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, gants);
    GameState gs = at(base, Stage::Fight, Side::B);
    targets_selected(gs, gants, "Chitinous claws and teeth", {lych, praet, war}, AttackType::Fighting);
    EXPECT_EQ(use_problem(gs, Side::A, "SENTINELS OF ETERNITY", m, lych), "");
    EXPECT_EQ(use_problem(gs, Side::A, "SENTINELS OF ETERNITY", m, praet), "");
    EXPECT_TRUE(mentions(use_problem(gs, Side::A, "SENTINELS OF ETERNITY", m, war), kItsKeywords));
    GameState only_warriors = at(base, Stage::Fight, Side::B);
    targets_selected(only_warriors, gants, "Chitinous claws and teeth", {war}, AttackType::Fighting);
    EXPECT_TRUE(mentions(use_problem(only_warriors, Side::A, "SENTINELS OF ETERNITY", m, lych), kNotTargeted));
    GameState shooting = at(base, Stage::Shoot, Side::B);
    targets_selected(shooting, gants, "Fleshborer", {lych}, AttackType::Shooting);
    EXPECT_TRUE(mentions(use_problem(shooting, Side::A, "SENTINELS OF ETERNITY", m, lych), kWhenNotNow));

    EXPECT_FALSE(record_fight_on_death(gs, *gs.find_unit(lych)).has_value());
    in_force(gs, "SENTINELS OF ETERNITY", lych);
    const std::optional<RecordFightOnDeathInForce> f = record_fight_on_death(gs, *gs.find_unit(lych));
    ASSERT_TRUE(f.has_value());
    EXPECT_EQ(f->on, 4);
    EXPECT_FALSE(record_fight_on_death(gs, *gs.find_unit(praet)).has_value());
}

TEST(AR_TerritorialObsession, ALychguardOrTriarchUnitHasPlusOneOcOrPlusThreeForAVehicleUntilYourNextCommandPhase) {
    GameState base = at(necrons_battle(kPhalanx, {warriors(6.0f), lychguard(16.0f), praetorians(24.0f), silent_king(46.0f)}),
                        Stage::CommandAbilities, Side::A);
    const UnitId lych = id_of(base, Side::A, "Lychguard");
    const UnitId praet = id_of(base, Side::A, "Triarch Praetorian");
    const UnitId king = id_of(base, Side::A, "Szarekh");
    const UnitId war = id_of(base, Side::A, "Warrior w/ gauss flayer");
    const StratagemMoment m = moment(WindowTiming::CommandAbilities);
    EXPECT_EQ(use_problem(base, Side::A, "TERRITORIAL OBSESSION", m, lych), "");
    EXPECT_EQ(use_problem(base, Side::A, "TERRITORIAL OBSESSION", m, praet), "");
    EXPECT_EQ(use_problem(base, Side::A, "TERRITORIAL OBSESSION", m, king), "");
    EXPECT_TRUE(mentions(use_problem(base, Side::A, "TERRITORIAL OBSESSION", m, war), kItsKeywords));
    EXPECT_TRUE(mentions(use_problem(at(base, Stage::CommandAbilities, Side::B), Side::A, "TERRITORIAL OBSESSION", m, lych),
                         kWhenNotNow));

    GameState gs = base;
    const int lych_oc = oc_of(gs, *gs.find_unit(lych), gs.find_unit(lych)->models.front());
    use(gs, "TERRITORIAL OBSESSION", {lych});
    EXPECT_EQ(oc_of(gs, *gs.find_unit(lych), gs.find_unit(lych)->models.front()), lych_oc + 1);
    detail::end_rule_effects(gs, RuleLifetime::UntilYourNextCommandPhase, Side::A);
    EXPECT_EQ(oc_of(gs, *gs.find_unit(lych), gs.find_unit(lych)->models.front()), lych_oc);

    GameState vehicle = base;
    const Unit& k = *vehicle.find_unit(king);
    const int king_oc = oc_of(vehicle, k, model_of(*vehicle.find_unit(king), "Szarekh"));
    use(vehicle, "TERRITORIAL OBSESSION", {king});
    EXPECT_EQ(oc_of(vehicle, *vehicle.find_unit(king), model_of(*vehicle.find_unit(king), "Szarekh")), king_oc + 3);
}

TEST(AR_EternalConqueror, TheBearersUnitCanReRollTheHitRollAtATargetWithinRangeOfAnObjective) {
    GameState gs = necrons_battle(kPhalanx, {warriors(6.0f), bearing(overlord(), "Eternal Conqueror", "Overlord")},
                                  {termagants(), carnifex()}, "Eternal Conqueror");
    objective_on_gants(gs);
    const Model& lord = unit_with(gs, Side::A, "Overlord").models.front();
    const Model& war = unit_with(gs, Side::A, "Warrior w/ gauss flayer").models.front();
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    Unit& fex = unit_with(gs, Side::B, "Carnifex");
    EXPECT_EQ(roll_rules_of(gs, lord, "Overlord's blade", gants, kFighting, "Eternal Conqueror"), 1);
    EXPECT_EQ(roll_rules_of(gs, lord, "Overlord's blade", fex, kFighting, "Eternal Conqueror"), 0);  // not on it
    EXPECT_EQ(roll_rules_of(gs, war, "Gauss flayer", gants, kShooting, "Eternal Conqueror"), 0);  // not the bearer's unit
    gants_away(gs);
    EXPECT_EQ(roll_rules_of(gs, unit_with(gs, Side::A, "Overlord").models.front(), "Overlord's blade",
                            unit_with(gs, Side::B, "Termagants"), kFighting, "Eternal Conqueror"),
              0);
    // "you can re-roll the Hit roll": its player's choice (D-149), any die.
    const RuleRecord r = parsed("eternal_conqueror");
    EXPECT_TRUE(r.effects.at(0).optional);
    EXPECT_EQ(first_block(record_json("eternal_conqueror")).at("reroll").at("dice").get<std::string>(), "any");
}

TEST(AR_UnflinchingWill, TheBearersMeleeWeaponsHavePrecisionAndAntiInfantryFivePlus) {
    GameState gs = necrons_battle(kPhalanx, {lychguard(16.0f), leading(bearing(overlord(), "Unflinching Will", "Overlord"), 0)},
                                  {termagants()}, "Unflinching Will");
    Unit& unit = unit_with(gs, Side::A, "Overlord");
    Model& lord = model_of(unit, "Overlord");
    const WeaponAbilities blade = weapon_abilities(gs, unit, lord, weapon_of(lord, "Overlord's blade"));
    EXPECT_TRUE(blade.has<ability::Precision>());
    ASSERT_NE(blade.get<ability::Anti>(), nullptr);
    EXPECT_EQ(*blade.get<ability::Anti>(), (ability::Anti{{"infantry"}, 5, false}));
    const WeaponAbilities arrow = weapon_abilities(gs, unit, lord, weapon_of(lord, "Tachyon arrow"));
    EXPECT_FALSE(arrow.has<ability::Precision>());  // a ranged weapon
    EXPECT_FALSE(arrow.has<ability::Anti>());
    // The bearer's weapons only, not its bodyguard's.
    Model& guard = model_of(unit, "Lychguard");
    EXPECT_FALSE(weapon_abilities(gs, unit, guard, weapon_of(guard, "Warscythe")).has<ability::Precision>());
}

TEST(AR_WarriorNoble, MeleeAttacksAtTheBearersUnitHaveMinusOneToHit) {
    GameState gs = necrons_battle(kPhalanx, {lychguard(16.0f), bearing(overlord(), "Warrior Noble", "Overlord")},
                                  {termagants(), carnifex()}, "Warrior Noble");
    Unit& lord = unit_with(gs, Side::A, "Overlord");
    Unit& lych = unit_with(gs, Side::A, "Lychguard");
    const Model& fex = unit_with(gs, Side::B, "Carnifex").models.front();
    const Model& gant = unit_with(gs, Side::B, "Termagants").models.front();
    EXPECT_EQ(attack_profile(gs, fex, "Carnifex scything talons", lord, kFighting).hit_modifier,
              attack_profile(gs, fex, "Carnifex scything talons", lych, kFighting).hit_modifier - 1);
    // Ranged attacks are not melee attacks.
    EXPECT_EQ(attack_profile(gs, gant, "Fleshborer", lord, kShooting).hit_modifier,
              attack_profile(gs, gant, "Fleshborer", lych, kShooting).hit_modifier);
}

// ==== Starshatter Arsenal ====

TEST(AR_RelentlessOnslaught, AttacksAtAUnitOnAnObjectiveHitMoreEasilyAndVehiclesAndMountedHaveAssault) {
    GameState gs = necrons_battle(kArsenal,
                                  {warriors(5.0f), nightbringer(18.0f), tomb_blades(25.0f), annihilation_barge(32.0f),
                                   monolith(42.0f)},
                                  {termagants(), carnifex()});
    const auto hit = [](GameState& g, const std::string& type, const std::string& weapon, const AttackContext& ctx) {
        return attack_profile(g, unit_with(g, Side::A, type).models.front(), weapon, unit_with(g, Side::B, "Termagants"), ctx)
            .hit_modifier;
    };
    GameState on = gs;
    objective_on_gants(on);
    GameState away = on;
    gants_away(away);
    // A NECRONS model's attack (not a MONSTER's) at a unit within range of an objective marker: +1 to the Hit roll.
    EXPECT_EQ(hit(on, "Warrior w/ gauss flayer", "Gauss flayer", kShooting),
              hit(away, "Warrior w/ gauss flayer", "Gauss flayer", kShooting) + 1);
    EXPECT_EQ(hit(on, "C'tan Shard of the Nightbringer", "Gaze of death", kShooting),
              hit(away, "C'tan Shard of the Nightbringer", "Gaze of death", kShooting));

    // [ASSAULT] on the ranged weapons of NECRONS VEHICLE and MOUNTED models, not TITANIC ones.
    const auto assault = [&gs](const std::string& type, const std::string& weapon) {
        Unit& u = unit_with(gs, Side::A, type);
        const Model& m = model_of(u, type);
        return weapon_abilities(gs, u, m, weapon_of(m, weapon)).has<ability::Assault>();
    };
    EXPECT_TRUE(assault("Annihilation Barge", "Gauss cannon"));
    EXPECT_TRUE(assault("Tomb Blade", "Twin gauss blaster"));
    EXPECT_FALSE(assault("Annihilation Barge", "Armoured bulk"));  // a melee weapon
    EXPECT_FALSE(assault("Warrior w/ gauss flayer", "Gauss flayer"));
    EXPECT_FALSE(assault("Monolith", "Gauss flux arc"));
    EXPECT_FALSE(assault("C'tan Shard of the Nightbringer", "Gaze of death"));
}

TEST(AR_UnyieldingForms, AVehicleOrMountedUnitTargetedHasMinusOneToBeWoundedByStrongerAttacks) {
    GameState base = necrons_battle(kArsenal,
                                    {warriors(5.0f), tomb_blades(25.0f), annihilation_barge(32.0f), monolith(42.0f)},
                                    {termagants(), carnifex()});
    const UnitId gants = id_of(base, Side::B, "Termagants");
    const UnitId barge = id_of(base, Side::A, "Annihilation Barge");
    const UnitId blades = id_of(base, Side::A, "Tomb Blade");
    const UnitId war = id_of(base, Side::A, "Warrior w/ gauss flayer");
    const UnitId mono = id_of(base, Side::A, "Monolith");
    targets_selected(base, gants, "Fleshborer", {barge, blades, war, mono}, AttackType::Shooting);
    const StratagemMoment m = moment(WindowTiming::AfterTargetsSelected, gants);
    const GameState theirs = at(base, Stage::Shoot, Side::B);
    EXPECT_EQ(parsed("unyielding_forms").stratagem->cp, 2);
    EXPECT_EQ(use_problem(theirs, Side::A, "UNYIELDING FORMS", m, barge), "");
    EXPECT_EQ(use_problem(theirs, Side::A, "UNYIELDING FORMS", m, blades), "");
    EXPECT_TRUE(mentions(use_problem(theirs, Side::A, "UNYIELDING FORMS", m, war), kItsKeywords));
    EXPECT_TRUE(mentions(use_problem(theirs, Side::A, "UNYIELDING FORMS", m, mono), kItsKeywords));  // TITANIC
    EXPECT_TRUE(mentions(use_problem(at(base, Stage::Shoot, Side::A), Side::A, "UNYIELDING FORMS", m, barge), kWhenNotNow));
    EXPECT_EQ(use_problem(at(base, Stage::Fight, Side::A), Side::A, "UNYIELDING FORMS", m, barge), "");

    // S greater than T: -1 to the Wound roll (the talons' S9 at the Barge's T8; not the claws' S6).
    GameState gs = at(base, Stage::Fight, Side::B);
    const Model& fex = unit_with(gs, Side::B, "Carnifex").models.front();
    const auto wound = [&gs, &fex, barge](const std::string& weapon) {
        return attack_profile(gs, fex, weapon, *gs.find_unit(barge), kFighting).wound_modifier;
    };
    const int talons = wound("Carnifex scything talons");
    const int claws = wound("Chitinous claws and teeth");
    in_force(gs, "UNYIELDING FORMS", barge);
    EXPECT_EQ(wound("Carnifex scything talons"), talons - 1);
    EXPECT_EQ(wound("Chitinous claws and teeth"), claws);
}

TEST(AR_MercilessReclamation, AUnitSelectedToShootOrFightWoundsMoreEasilyAtATargetOnAnObjective) {
    GameState gs = necrons_battle(kArsenal, {warriors(5.0f), nightbringer(18.0f)}, {termagants(), carnifex()});
    const UnitId war = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId shard = id_of(gs, Side::A, "C'tan Shard of the Nightbringer");
    EXPECT_EQ(parsed("merciless_reclamation").stratagem->cp, 2);
    const StratagemMoment shoot = moment(WindowTiming::AfterSelectedToShoot, war);
    EXPECT_EQ(use_problem(at(gs, Stage::Shoot, Side::A), Side::A, "MERCILESS RECLAMATION", shoot, war), "");
    EXPECT_NE(use_problem(at(gs, Stage::Shoot, Side::A), Side::A, "MERCILESS RECLAMATION",
                          moment(WindowTiming::AfterSelectedToShoot, shard), shard),
              "");  // a MONSTER
    EXPECT_TRUE(mentions(use_problem(at(gs, Stage::Shoot, Side::B), Side::A, "MERCILESS RECLAMATION", shoot, war), kWhenNotNow));
    EXPECT_EQ(use_problem(at(gs, Stage::Fight, Side::B), Side::A, "MERCILESS RECLAMATION",
                          moment(WindowTiming::AfterSelectedToFight, war), war),
              "");

    const auto wound = [war](GameState& g) {
        return attack_profile(g, g.find_unit(war)->models.front(), "Gauss flayer", unit_with(g, Side::B, "Termagants"),
                              kShooting)
            .wound_modifier;
    };
    objective_on_gants(gs);
    GameState away = gs;
    gants_away(away);
    EXPECT_EQ(wound(gs), wound(away));  // not used yet
    in_force(gs, "MERCILESS RECLAMATION", war);
    in_force(away, "MERCILESS RECLAMATION", war);
    EXPECT_EQ(wound(gs), wound(away) + 1);
}

TEST(AR_DimensionalTunnel, AVehicleOrMountedUnitMovesThroughModelsAndTerrainThisMovementPhase) {
    GameState gs = necrons_battle(kArsenal, {warriors(5.0f), tomb_blades(25.0f), annihilation_barge(32.0f), monolith(42.0f)});
    const UnitId barge = id_of(gs, Side::A, "Annihilation Barge");
    const UnitId blades = id_of(gs, Side::A, "Tomb Blade");
    const StratagemMoment m = moment(WindowTiming::StartOfPhase);
    const GameState mine = at(gs, Stage::StartOfMovementPhase, Side::A);
    EXPECT_EQ(use_problem(mine, Side::A, "DIMENSIONAL TUNNEL", m, barge), "");
    EXPECT_EQ(use_problem(mine, Side::A, "DIMENSIONAL TUNNEL", m, blades), "");
    EXPECT_TRUE(mentions(use_problem(mine, Side::A, "DIMENSIONAL TUNNEL", m, id_of(gs, Side::A, "Warrior w/ gauss flayer")),
                         kItsKeywords));
    EXPECT_TRUE(mentions(use_problem(mine, Side::A, "DIMENSIONAL TUNNEL", m, id_of(gs, Side::A, "Monolith")), kItsKeywords));
    EXPECT_TRUE(mentions(use_problem(at(gs, Stage::StartOfMovementPhase, Side::B), Side::A, "DIMENSIONAL TUNNEL", m, barge),
                         kWhenNotNow));
    EXPECT_TRUE(mentions(use_problem(at(gs, Stage::StartOfShootingPhase, Side::A), Side::A, "DIMENSIONAL TUNNEL", m, barge),
                         kWhenNotNow));

    const Model& gant = unit_with(gs, Side::B, "Termagants").models.front();
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_FALSE(record_move_pass(gs, *gs.find_unit(barge), gs.find_unit(barge)->models.front(), MoveType::Normal).any());
    in_force(gs, "DIMENSIONAL TUNNEL", barge);
    const Model& b = gs.find_unit(barge)->models.front();
    const RecordMovePass normal = record_move_pass(gs, *gs.find_unit(barge), b, MoveType::Normal);
    ASSERT_TRUE(normal.any());
    EXPECT_TRUE(normal.all_terrain);
    EXPECT_TRUE(normal.passes_model(gants, gant));
    EXPECT_TRUE(record_move_pass(gs, *gs.find_unit(barge), b, MoveType::Advance).any());
    EXPECT_TRUE(record_move_pass(gs, *gs.find_unit(barge), b, MoveType::FallBack).any());
    EXPECT_FALSE(record_move_pass(gs, *gs.find_unit(barge), b, MoveType::Charge).any());
    EXPECT_FALSE(record_move_pass(gs, *gs.find_unit(blades), gs.find_unit(blades)->models.front(), MoveType::Normal).any());
}

TEST(AR_Chronoshift, AVehicleOrMountedUnitAdvancesSixInchesWithoutAnAdvanceRoll) {
    GameState gs = necrons_battle(kArsenal, {warriors(5.0f), tomb_blades(25.0f), annihilation_barge(32.0f), monolith(42.0f)});
    const UnitId barge = id_of(gs, Side::A, "Annihilation Barge");
    const UnitId blades = id_of(gs, Side::A, "Tomb Blade");
    const StratagemMoment m = moment(WindowTiming::StartOfPhase);
    const GameState mine = at(gs, Stage::StartOfMovementPhase, Side::A);
    EXPECT_EQ(use_problem(mine, Side::A, "CHRONOSHIFT", m, blades), "");
    EXPECT_TRUE(mentions(use_problem(mine, Side::A, "CHRONOSHIFT", m, id_of(gs, Side::A, "Monolith")), kItsKeywords));
    EXPECT_TRUE(mentions(use_problem(at(gs, Stage::StartOfMovementPhase, Side::B), Side::A, "CHRONOSHIFT", m, blades),
                         kWhenNotNow));

    EXPECT_FALSE(record_advance_instead(gs, *gs.find_unit(blades)).has_value());
    in_force(gs, "CHRONOSHIFT", blades);
    const std::optional<RecordAdvanceInstead> adv = record_advance_instead(gs, *gs.find_unit(blades));
    ASSERT_TRUE(adv.has_value());
    EXPECT_EQ(adv->inches, 6);
    EXPECT_FALSE(record_advance_instead(gs, *gs.find_unit(barge)).has_value());
}

TEST(AR_ReactiveReposition, AUnitTheEnemyShotAtMakesANormalMoveOfUpToD6) {
    GameState gs = at(necrons_battle(kArsenal, {warriors(5.0f), nightbringer(18.0f), tomb_blades(25.0f)}), Stage::Shoot,
                      Side::B);
    const UnitId gants = id_of(gs, Side::B, "Termagants");
    const UnitId war = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId shard = id_of(gs, Side::A, "C'tan Shard of the Nightbringer");
    const UnitId blades = id_of(gs, Side::A, "Tomb Blade");
    StratagemMoment m = moment(WindowTiming::AfterShooting, gants);
    m.targets = {war, shard};
    EXPECT_EQ(use_problem(gs, Side::A, "REACTIVE REPOSITION", m, war), "");
    EXPECT_TRUE(mentions(use_problem(gs, Side::A, "REACTIVE REPOSITION", m, shard), kItsKeywords));  // a MONSTER
    EXPECT_TRUE(mentions(use_problem(gs, Side::A, "REACTIVE REPOSITION", m, blades), kNotTargeted));
    EXPECT_TRUE(mentions(use_problem(at(gs, Stage::Shoot, Side::A), Side::A, "REACTIVE REPOSITION", m, war), kWhenNotNow));

    // Its EFFECT is a rule's Normal move (D-152's move step): queued as it is used.
    const Json move = first_block(record_json("reactive_reposition")).at("move");
    EXPECT_EQ(move.at("type").get<std::string>(), "normal");
    EXPECT_EQ(move.at("up_to").get<std::string>(), "D6");
    ASSERT_EQ(parsed("reactive_reposition").effects.at(0).steps.size(), 1u);
    EXPECT_TRUE(std::holds_alternative<RecordMoveStep>(parsed("reactive_reposition").effects.at(0).steps.at(0)));
    EXPECT_TRUE(use(gs, "REACTIVE REPOSITION", {war}));
}

TEST(AR_ChronoImpedanceFields, AVehicleOrMountedUnitNearTheBearerSelectedInTheCommandPhaseTakesOneLessDamage) {
    GameState gs = at(necrons_battle(kArsenal,
                                     {warriors(5.0f), tomb_blades(25.0f), annihilation_barge(32.0f),
                                      bearing(overlord(52.0f), "Chrono-impedance Fields", "Overlord")},
                                     {termagants(), carnifex()}, "Chrono-impedance Fields"),
                      Stage::CommandAbilities, Side::A);
    const UnitId lord = id_of(gs, Side::A, "Overlord");
    const UnitId barge = id_of(gs, Side::A, "Annihilation Barge");
    const UnitId blades = id_of(gs, Side::A, "Tomb Blade");
    const UnitId war = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    // The Barge 4" (centre to centre) beside the bearer, the Warriors just behind it, the Tomb Blades far away.
    const Model& bearer = gs.find_unit(lord)->models.front();
    gs.find_unit(barge)->models.front().position = Position{bearer.position.x - in(4.0f), bearer.position.y, 0.0f};
    row_below(*gs.find_unit(war), bearer, 0.5f);
    EXPECT_EQ(command_phase_rules(gs, "Chrono-impedance Fields"), 1);
    const std::optional<decision::SelectRuleTargets> sel = command_phase_selection(gs, "Chrono-impedance Fields");
    ASSERT_TRUE(sel.has_value());
    EXPECT_EQ(sel->count, 1);
    EXPECT_TRUE(listed(sel->candidates, barge));
    EXPECT_FALSE(listed(sel->candidates, blades));  // more than 6" away
    EXPECT_FALSE(listed(sel->candidates, war));     // neither VEHICLE nor MOUNTED
    EXPECT_EQ(gs.army_rules->records[record_index(gs, "Chrono-impedance Fields")].effects.at(0).lifetime,
              RuleLifetime::UntilYourNextCommandPhase);

    // The unit selected: each attack allocated to it has D - 1.
    ASSERT_EQ(carnifex_damage(gs, *gs.find_unit(barge)), 3);
    selection_in_force(gs, "Chrono-impedance Fields", lord, "", {barge});
    EXPECT_EQ(carnifex_damage(gs, *gs.find_unit(barge)), 2);
    EXPECT_EQ(carnifex_damage(gs, *gs.find_unit(blades)), 3);
}

TEST(AR_DreadMajesty, NecronsUnitsWithinSixInchesOfTheBearerReRollHitAndWoundRollsOfOne) {
    GameState gs = necrons_battle(kArsenal,
                                  {warriors(5.0f), nightbringer(18.0f), bearing(overlord(44.0f), "Dread Majesty", "Overlord")},
                                  {termagants()}, "Dread Majesty");
    const UnitId lord = id_of(gs, Side::A, "Overlord");
    const UnitId war = id_of(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId shard = id_of(gs, Side::A, "C'tan Shard of the Nightbringer");
    // The bearer's own unit (22.01), and nothing far away.
    EXPECT_TRUE(rerolls(gs, *gs.find_unit(lord), RecordRoll::Hit));
    EXPECT_TRUE(rerolls(gs, *gs.find_unit(lord), RecordRoll::Wound));
    EXPECT_FALSE(rerolls(gs, *gs.find_unit(war), RecordRoll::Hit));
    // The Warriors 1" behind the bearer, the Shard 4" (centre to centre) beside it: a MONSTER is not.
    const Model& bearer = gs.find_unit(lord)->models.front();
    row_below(*gs.find_unit(war), bearer, 1.0f);
    gs.find_unit(shard)->models.front().position = Position{bearer.position.x - in(4.0f), bearer.position.y, 0.0f};
    EXPECT_TRUE(rerolls(gs, *gs.find_unit(war), RecordRoll::Hit));
    EXPECT_TRUE(rerolls(gs, *gs.find_unit(war), RecordRoll::Wound));
    EXPECT_FALSE(rerolls(gs, *gs.find_unit(shard), RecordRoll::Hit));
    const RuleRecord r = parsed("dread_majesty");
    EXPECT_EQ(r.effects.at(0).when, RecordWhen::Aura);
    EXPECT_EQ(first_block(record_json("dread_majesty")).at("reroll").at("dice").get<std::string>(), "ones");
    EXPECT_EQ(r.effects.at(0).blocks.size(), 2u);  // the Hit roll's and the Wound roll's
}

TEST(AR_MiniaturisedNebuloscope, RangedWeaponsOfTheBearersUnitIgnoreCover) {
    GameState gs = necrons_battle(kArsenal,
                                  {warriors(6.0f), leading(bearing(overlord(), "Miniaturised Nebuloscope", "Overlord"), 0),
                                   immortals(20.0f)},
                                  {termagants()}, "Miniaturised Nebuloscope");
    const auto ignores = [&gs](const std::string& type, const std::string& weapon) {
        Unit& u = unit_with(gs, Side::A, type);
        const Model& m = model_of(u, type);
        return weapon_abilities(gs, u, m, weapon_of(m, weapon)).has<ability::IgnoresCover>();
    };
    EXPECT_TRUE(ignores("Overlord", "Tachyon arrow"));
    EXPECT_FALSE(ignores("Overlord", "Overlord's blade"));  // a melee weapon
    EXPECT_TRUE(ignores("Warrior w/ gauss flayer", "Gauss flayer"));  // a model in the bearer's unit
    EXPECT_FALSE(ignores("Immortal", "Gauss blaster"));               // another unit
}
