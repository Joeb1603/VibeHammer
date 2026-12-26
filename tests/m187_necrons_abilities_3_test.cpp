// M187 (D-213): Necrons datasheet abilities, part 3: Guardian Protocols (Lychguard), Hyperspace Hunters (Deathmarks),
// Flesh Hunger (Flayed Ones), Systematic Vigour (Cryptothralls), Whirling Onslaught (Skorpekh Destroyers), Grand
// Illusion (C'tan Shard of the Deceiver), Drain Life (C'tan Shard of the Nightbringer), Canoptek Swarm (Canoptek
// Spyders), Evasion Engrams (Tomb Blades) and Relentless Combatants (Triarch Praetorians).

#include "support/m187_fixtures.hpp"

#include "core/rules/attacks.hpp"
#include "core/rules/charge.hpp"
#include "core/state/reserves.hpp"

namespace {

using namespace m187;
using wh40k::test::attack_profile;
using wh40k::test::row_at;
using wh40k::test::row_below;

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// The rules a trigger makes for `record` now, by effect.
std::set<std::uint32_t> triggered_effects(const GameState& gs, const detail::Trigger& t, std::uint32_t record) {
    std::set<std::uint32_t> out;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) {
        if (r.record == record) out.insert(r.effect);
    }
    return out;
}
detail::Trigger trigger_of(RecordTrigger kind, std::optional<UnitId> unit = std::nullopt) {
    detail::Trigger t;
    t.kind = kind;
    t.unit = unit;
    return t;
}

bool rolling(const GameState& gs, RollKind kind, Side side) {
    if (!gs.pending || gs.pending->side != side) return false;
    const auto* r = std::get_if<decision::RollDice>(&gs.pending->kind);
    return r != nullptr && r->roll == kind;
}

// Every model of `unit` alive (on the battlefield).
std::size_t models_of(const GameState& gs, UnitId unit) {
    const Unit* u = gs.find_unit(unit);
    return u == nullptr ? 0 : u->models.size();
}

// The re-roll blocks (of record `record`) an attack's profile carries, with whether each is the attacker's decision.
std::vector<std::pair<RecordDice, bool>> rerolls_of(const GameState& gs, const AttackProfile& p, std::uint32_t record) {
    std::vector<std::pair<RecordDice, bool>> out;
    for (const RuleBlockRef& ref : p.roll_rules) {
        if (ref.record != record) continue;
        const auto& x = std::get<RecordReroll>(record_block(gs, ref));
        out.emplace_back(x.dice, roll_rule_optional(gs, ref));
    }
    return out;
}

// One shot from each model of `shooter` with its weapon `weapon` at `target`.
action::Shoot shots(const GameState& gs, UnitId shooter, const std::string& weapon, UnitId target) {
    action::Shoot s{shooter, ShootingType::Normal, {}};
    for (const Model& m : gs.find_unit(shooter)->models) {
        s.shots.push_back(ShotDeclaration{m.id, wh40k::test::weapon_index(m, weapon), 0, target});
    }
    return s;
}

}  // namespace

// ==== Guardian Protocols (Lychguard) ====

TEST(AR_GuardianProtocols, MinusOneToWoundAStrongerAttackWhileANobleLeadsTheUnit) {
    const auto wound = [](bool led, const std::string& weapon) {
        std::vector<Json> units{necron("Lychguard", 20)};
        if (led) units.push_back(leading("Overlord", 0));
        GameState gs = battle(units, {termagants(), carnifex()});
        const Unit& guard = unit_with(gs, Side::A, "Lychguard");
        const Model& attacker = weapon == "Fleshborer" ? unit_with(gs, Side::B, "Termagants").models.front()
                                                       : unit_with(gs, Side::B, "Carnifex").models.front();
        return attack_profile(gs, attacker, weapon, guard, weapon == "Fleshborer" ? kShooting : kFighting).wound_modifier;
    };
    // Led by an Overlord (NOBLE): the Carnifex's S9 talons against the Lychguard's T5.
    EXPECT_EQ(wound(true, "Carnifex scything talons"), -1);
    // A Fleshborer's S5 is not greater than T5.
    EXPECT_EQ(wound(true, "Fleshborer"), 0);
    // Not led: no modifier.
    EXPECT_EQ(wound(false, "Carnifex scything talons"), 0);
}

TEST(AR_GuardianProtocols, EveryNobleLeaderOfLychguardIsListedAndNoOther) {
    // The record names the NOBLE leaders that list Lychguard as their bodyguard (19.01); each is a NOBLE CHARACTER.
    const Json r = record_json("guardian_protocols");
    std::set<std::string> listed;
    for (const Json& b : r.at("effects")[0].at("while").at("any_of")) {
        for (const Json& t : b.at("models").at("contains")) listed.insert(t.get<std::string>());
    }
    std::set<std::string> leaders;
    for (const CatalogueDatasheet& d : necrons().datasheets) {
        if (!d.path) continue;
        const Json sheet = read_json_file(repo_root() / *d.path);
        if (!sheet.contains("bodyguards")) continue;
        const auto guards = sheet.at("bodyguards").get<std::vector<std::string>>();
        if (std::find(guards.begin(), guards.end(), "Lychguard") == guards.end()) continue;
        const auto kws = sheet.at("keywords").get<std::vector<std::string>>();
        EXPECT_NE(std::find(kws.begin(), kws.end(), "Noble"), kws.end()) << d.name;
        for (const Json& t : sheet.at("model_types")) leaders.insert(t.at("name").get<std::string>());
    }
    EXPECT_EQ(listed, leaders);
    // The Overlord leaving (destroyed): no longer led by a NOBLE model.
    GameState gs = battle({necron("Lychguard", 20), leading("Overlord", 0)}, {termagants(), carnifex()});
    Unit& guard = unit_with(gs, Side::A, "Lychguard");
    std::erase_if(guard.models, [](const Model& m) { return m.type_name == "Overlord"; });
    const Model& fex = unit_with(gs, Side::B, "Carnifex").models.front();
    EXPECT_EQ(attack_profile(gs, fex, "Carnifex scything talons", guard, kFighting).wound_modifier, 0);
}

// ==== Hyperspace Hunters (Deathmarks) ====

TEST(AR_HyperspaceHunters, AnEnemyUnitSetUpFromReservesWithin18InchesInTheOpponentsMovementPhase) {
    GameState gs = battle({necron("Deathmarks", 20)});
    const std::uint32_t rec = record_index(gs, "Hyperspace Hunters");
    Unit& marks = unit_with(gs, Side::A, "Deathmark");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(marks, 20, 10);
    row_at(gants, 20, 26, +1);  // about 15" away
    detail::Trigger t = trigger_of(RecordTrigger::SetUp, gants.id);
    t.how = RecordSetUp::Reserves;
    EXPECT_EQ(triggered_effects(at(gs, Stage::MoveUnits, Side::B, 2), t, rec), std::set<std::uint32_t>{0});
    // Deep Strike is a set-up from Reserves (24.09).
    detail::Trigger deep = t;
    deep.how = RecordSetUp::DeepStrike;
    EXPECT_EQ(triggered_effects(at(gs, Stage::MoveUnits, Side::B, 2), deep, rec), std::set<std::uint32_t>{0});
    // Not a disembark, not in the Necrons' own Movement phase, not in another phase.
    detail::Trigger out = t;
    out.how = RecordSetUp::Disembark;
    EXPECT_TRUE(triggered_effects(at(gs, Stage::MoveUnits, Side::B, 2), out, rec).empty());
    EXPECT_TRUE(triggered_effects(at(gs, Stage::MoveUnits, Side::A, 2), t, rec).empty());
    EXPECT_TRUE(triggered_effects(at(gs, Stage::Shoot, Side::B, 2), t, rec).empty());
    // More than 18" away: no.
    row_at(gants, 20, 30, +1);
    EXPECT_TRUE(triggered_effects(at(gs, Stage::MoveUnits, Side::B, 2), t, rec).empty());
    // Once per turn.
    row_at(gants, 20, 26, +1);
    GameState used = at(gs, Stage::MoveUnits, Side::B, 2);
    used.rule_uses.push_back(RuleUse{rec, 0, Side::A, marks.id, RuleLimit::OncePerTurn});
    EXPECT_TRUE(triggered_effects(used, t, rec).empty());
}

TEST(AR_HyperspaceHunters, TheDeathmarksShootTheArrivingUnitAndOnlyIt) {
    Json gants = termagants(10.0f);
    gants.erase("formation");
    gants["reserves"] = true;
    gants["points"] = 100;  // 20.01 (D-112): the 50% limit counts it
    GameState gs = battle({necron("Deathmarks", 20)}, {gants, carnifex(50)});
    ASSERT_EQ(gs.reserves.size(), 1u);
    const UnitId arriving = gs.reserves.front().id;
    const UnitId marks = unit_with(gs, Side::A, "Deathmark").id;
    const UnitId fex = unit_with(gs, Side::B, "Carnifex").id;
    const std::uint32_t rec = record_index(gs, "Hyperspace Hunters");
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return g.flow.battle_round == 2 && deciding<decision::MoveUnits>(g, Side::B); },
          4000);
    // The Deathmarks 10" from the west edge, the Termagants set up within 6" of it, about 12" away.
    row_at(*gs.find_unit(marks), 18, 18);
    const std::optional<action::DeployUnit> d = propose_set_up_near(gs, arriving, wh40k::test::at(2.0f, 24.0f));
    ASSERT_TRUE(d.has_value());
    paced(gs, *d);
    drive(gs, [&](const GameState& g) { return rule_offer(g, Side::A, rec, 0).has_value(); });
    // The rule's "can": declining is listed first.
    EXPECT_TRUE(std::holds_alternative<action::DeclineStratagems>(legal_actions(gs, Side::A).front()));
    paced(gs, *rule_offer(gs, Side::A, rec, 0));
    drive(gs, [](const GameState& g) { return deciding<decision::RuleShoot>(g, Side::A); });
    const auto& rs = std::get<decision::RuleShoot>(gs.pending->kind);
    EXPECT_EQ(rs.unit, marks);
    EXPECT_EQ(rs.target, arriving);
    // Only that enemy unit: the Carnifex is refused.
    EXPECT_FALSE(refusal(gs, Side::A, shots(gs, marks, "Synaptic disintegrator", fex)).empty());
    const std::size_t before = models_of(gs, arriving);
    paced(gs, shots(gs, marks, "Synaptic disintegrator", arriving));
    drive(gs, [](const GameState& g) { return !g.flow.rule_shooter && deciding<decision::MoveUnits>(g, Side::B); });
    EXPECT_LE(models_of(gs, arriving), before);
    // Once per turn: used.
    EXPECT_TRUE(std::any_of(gs.rule_uses.begin(), gs.rule_uses.end(), [rec](const RuleUse& u) { return u.record == rec; }));
}

// ==== Flesh Hunger (Flayed Ones) ====

TEST(AR_FleshHunger, EverySuccessfulMeleeHitAgainstABelowHalfStrengthTargetIsCritical) {
    GameState gs = battle({necron("Flayed Ones", 20)});
    const Model flayed = unit_with(gs, Side::A, "Flayed One").models.front();
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    EXPECT_EQ(attack_profile(gs, flayed, "Flayer claws", gants, kFighting).critical_hit_on_success, 6);
    gants.models.resize(4);  // Below Half-strength (Rules Appendix)
    const AttackProfile p = attack_profile(gs, flayed, "Flayer claws", gants, kFighting);
    EXPECT_EQ(p.critical_hit_on_success, 2);  // an unmodified 1 always fails (05.01)
    EXPECT_EQ(p.critical_hit_on, 6);          // a successful hit only
}

TEST(AR_FleshHunger, InTheFightTwoHitsOfThreeAndFourScoreSustainedHits) {
    GameState gs = battle({necron("Flayed Ones", 20)});
    const UnitId flayed = unit_with(gs, Side::A, "Flayed One").id;
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    gants.models.resize(4);
    const UnitId g = gants.id;
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return deciding<decision::Charge>(s, Side::A); });
    // The Flayed Ones engaged with the Termagants, then fighting them.
    row_below(*gs.find_unit(flayed), gs.find_unit(g)->models.front(), 0.5f);
    drive(gs, [](const GameState& s) { return rolling(s, RollKind::Hit, Side::A); });
    // 4 attacks a model, five models; [TWIN-LINKED] aside, the hits: a 1 fails, a 2 fails (WS 3+), a 3 and a 4 hit.
    const auto& info = *roll_dice_info(gs);
    std::vector<int> faces(static_cast<std::size_t>(info.dice), 1);
    faces[0] = 3;
    faces[1] = 4;
    faces[2] = 2;
    const auto events = roll(gs, faces);
    bool seen = false;
    for (const GameEvent& e : events) {
        if (const auto* h = std::get_if<event::HitRollsMade>(&e)) {
            seen = true;
            EXPECT_EQ(h->rolls.hits(), 4);  // two hits, each critical: [SUSTAINED HITS 1] adds one each
        }
    }
    EXPECT_TRUE(seen);
}

// ==== Systematic Vigour (Cryptothralls) ====

TEST(AR_SystematicVigour, ACryptothrallDestroyedByAMeleeAttackFightsOnDeathOnA2) {
    GameState gs = battle({necron("Cryptothralls", 20)});
    const Unit& thralls = unit_with(gs, Side::A, "Cryptothrall");
    const std::uint32_t rec = record_index(gs, "Systematic Vigour");
    const auto fod = record_fight_on_death(gs, thralls, true, &thralls.models.front());
    ASSERT_TRUE(fod.has_value());
    EXPECT_EQ(fod->on, 2);
    EXPECT_EQ(fod->record, rec);
    EXPECT_FALSE(fod->with_unit);  // it fights after the attacking unit, then is removed (app 05.04.05)
    // A ranged attack: no.
    EXPECT_FALSE(record_fight_on_death(gs, thralls, false, &thralls.models.front()).has_value());
    // The rule is its CRYPTOTHRALL models' own ("this_model"): attached to them.
    EXPECT_TRUE(attached_to(gs, rec, thralls.id));
}

// ==== Whirling Onslaught (Skorpekh Destroyers) ====

TEST(AR_WhirlingOnslaught, HitRollsOfOneReRolledOrAnyHitRollAfterACharge) {
    GameState gs = battle({necron("Skorpekh Destroyers", 20)});
    const std::uint32_t rec = record_index(gs, "Whirling Onslaught");
    Unit& sk = unit_with(gs, Side::A, "Skorpekh Destroyer");
    const Unit& gants = unit_with(gs, Side::B, "Termagants");
    const auto rerolls = [&](const GameState& g) {
        const Unit& u = *g.find_unit(sk.id);
        return rerolls_of(g, attack_profile(g, u.models.front(), "Skorpekh hyperphase weapons", gants, kFighting), rec);
    };
    // Without a charge: a hit roll of 1 is re-rolled (mandatory).
    EXPECT_EQ(rerolls(gs), (std::vector<std::pair<RecordDice, bool>>{{RecordDice::Ones, false}}));
    // After a Charge move this turn: the player can re-roll the hit roll instead.
    sk.turn_flags.made_charge_move = true;
    EXPECT_EQ(rerolls(gs), (std::vector<std::pair<RecordDice, bool>>{{RecordDice::Any, true}}));
}

TEST(AR_WhirlingOnslaught, InTheFightAHitRollOfOneIsReRolled) {
    GameState gs = battle({necron("Skorpekh Destroyers", 20)});
    const UnitId sk = unit_with(gs, Side::A, "Skorpekh Destroyer").id;
    const UnitId g = unit_with(gs, Side::B, "Termagants").id;
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return deciding<decision::Charge>(s, Side::A); });
    row_below(*gs.find_unit(sk), gs.find_unit(g)->models.front(), 0.5f);
    drive(gs, [](const GameState& s) { return rolling(s, RollKind::Hit, Side::A); });
    const auto& info = *roll_dice_info(gs);
    std::vector<int> faces(static_cast<std::size_t>(info.dice), 4);
    faces[0] = 1;
    roll(gs, faces);
    // The mandatory re-roll of the 1: its roller's RollDice{Reroll} (D-149).
    ASSERT_TRUE(rolling(gs, RollKind::Reroll, Side::A)) << describe(gs, *gs.pending);
    EXPECT_EQ(roll_dice_info(gs)->dice, 1);
}

// ==== Grand Illusion (C'tan Shard of the Deceiver) ====

TEST(AR_GrandIllusion, AfterDeploymentUpToThreeNecronsUnitsAreRedeployedIntoReservesRegardless) {
    GameState gs = battle({necron("C'tan Shard of the Deceiver", 20), necron("Deathmarks", 35), necron("Flayed Ones", 50)});
    const std::uint32_t rec = record_index(gs, "Grand Illusion");
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return deciding<decision::Redeploy>(g, Side::A); });
    const auto& d = std::get<decision::Redeploy>(gs.pending->kind);
    EXPECT_EQ(d.record, rec);
    EXPECT_EQ(d.left, 3);
    EXPECT_TRUE(d.reserves);
    EXPECT_EQ(d.candidates.size(), 3u);  // every NECRONS unit of the army on the battlefield, the C'tan's own too
    // "up to": stopping is listed first.
    EXPECT_EQ(legal_actions(gs, Side::A).front(), GameAction(action::Redeploy{std::nullopt, false}));
    // An enemy unit can't be.
    EXPECT_FALSE(refusal(gs, Side::A, action::Redeploy{unit_with(gs, Side::B, "Termagants").id, false}).empty());
    const UnitId marks = unit_with(gs, Side::A, "Deathmark").id;
    const UnitId flayed = unit_with(gs, Side::A, "Flayed One").id;
    paced(gs, action::Redeploy{marks, true});
    EXPECT_NE(find_in_reserves(gs, marks), nullptr);
    ASSERT_TRUE(deciding<decision::Redeploy>(gs, Side::A));
    paced(gs, action::Redeploy{flayed, true});
    EXPECT_NE(find_in_reserves(gs, flayed), nullptr);
    ASSERT_TRUE(deciding<decision::Redeploy>(gs, Side::A));
    EXPECT_EQ(std::get<decision::Redeploy>(gs.pending->kind).left, 1);
    paced(gs, action::Redeploy{std::nullopt, false});
    drive(gs, [](const GameState& g) { return g.flow.battle_round >= 1 && g.flow.stage != Stage::Redeploy; });
}

TEST(AR_GrandIllusion, WithoutTheDeceiverThereIsNoRedeployStep) {
    GameState gs = battle({necron("Deathmarks", 35)});
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return g.flow.battle_round >= 1 && g.flow.stage != Stage::Redeploy; });
    EXPECT_FALSE(deciding<decision::Redeploy>(gs, Side::A));
}

// ==== Drain Life (C'tan Shard of the Nightbringer) ====

TEST(AR_DrainLife, AtTheEndOfTheFightPhaseEachEnemyUnitWithin6RollsForD3MortalWounds) {
    GameState gs = battle({necron("C'tan Shard of the Nightbringer", 20)}, {termagants(), carnifex()});
    const std::uint32_t rec = record_index(gs, "Drain Life");
    const UnitId ctan = unit_with(gs, Side::A, "C'tan Shard of the Nightbringer").id;
    const UnitId g = unit_with(gs, Side::B, "Termagants").id;
    const UnitId fex = unit_with(gs, Side::B, "Carnifex").id;
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return deciding<decision::Charge>(s, Side::A); });
    // The Termagants 4" from the C'tan (not engaged), the Carnifex 10" away.
    row_at(*gs.find_unit(ctan), 28, 20);
    {
        Unit& gants = *gs.find_unit(g);
        const Model& c = gs.find_unit(ctan)->models.front();
        row_at(gants, mm_to_inches(c.position.x) - 4.0f, mm_to_inches(c.position.y + c.base.diameter_mm / 2.0f) + 4.0f, +1);
        Unit& f = *gs.find_unit(fex);
        row_at(f, mm_to_inches(c.position.x) + 8.0f, mm_to_inches(c.position.y - c.base.diameter_mm / 2.0f) - 14.0f, -1);
    }
    ASSERT_LE(gap_in(gs, ctan, g), 6.0f);
    ASSERT_GT(gap_in(gs, ctan, fex), 6.0f);
    ASSERT_GT(gap_in(gs, ctan, g), 2.0f);
    drive(gs, [](const GameState& s) { return rolling(s, RollKind::RuleRoll, Side::A); });
    EXPECT_EQ(phase_of(gs.flow.stage), Phase::Fight);
    EXPECT_EQ(roll_dice_info(gs)->unit, g);
    roll(gs, {4});
    ASSERT_TRUE(rolling(gs, RollKind::RuleMortalWounds, Side::A)) << describe(gs, *gs.pending);
    roll(gs, {6});  // D3: 3 mortal wounds
    drive(gs, [](const GameState& s) { return phase_of(s.flow.stage) != Phase::Fight; });
    EXPECT_EQ(models_of(gs, g), 7u);
    EXPECT_EQ(gs.find_unit(fex)->models.front().wounds_remaining, gs.find_unit(fex)->models.front().characteristics.wounds);
    (void)rec;
}

TEST(AR_DrainLife, AFailedRollInflictsNoMortalWounds) {
    GameState gs = battle({necron("C'tan Shard of the Nightbringer", 20)});
    const UnitId ctan = unit_with(gs, Side::A, "C'tan Shard of the Nightbringer").id;
    const UnitId g = unit_with(gs, Side::B, "Termagants").id;
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return deciding<decision::Charge>(s, Side::A); });
    {
        Unit& gants = *gs.find_unit(g);
        const Model& c = gs.find_unit(ctan)->models.front();
        row_at(gants, mm_to_inches(c.position.x) - 4.0f, mm_to_inches(c.position.y + c.base.diameter_mm / 2.0f) + 4.0f, +1);
    }
    drive(gs, [](const GameState& s) { return rolling(s, RollKind::RuleRoll, Side::A); });
    roll(gs, {3});
    EXPECT_FALSE(rolling(gs, RollKind::RuleMortalWounds, Side::A));
    drive(gs, [](const GameState& s) { return phase_of(s.flow.stage) != Phase::Fight; });
    EXPECT_EQ(models_of(gs, g), 10u);
}

// ==== Canoptek Swarm (Canoptek Spyders) ====

namespace {

// Canoptek Spyders (`spyders` models) 2" from a Canoptek Scarab Swarms unit that lost one model; the game started and
// paced to Side A's first Command phase rule.
struct SwarmGame {
    GameState gs;
    UnitId spyders;
    UnitId scarabs;
};
SwarmGame swarm_game(int spyders, float gap) {
    Json s = necron("Canoptek Spyders", 20);
    s["models"][0]["count"] = spyders;
    SwarmGame out{battle({s, necron("Canoptek Scarab Swarms", 40)}), {}, {}};
    Unit& sp = unit_with(out.gs, Side::A, "Canoptek Spyder");
    Unit& sc = unit_with(out.gs, Side::A, "Canoptek Scarab Swarm");
    out.spyders = sp.id;
    out.scarabs = sc.id;
    row_at(sp, 20, 18);
    row_below(sc, sp.models.front(), gap);
    sc.destroyed_models.push_back(sc.models.back());
    sc.models.pop_back();
    if (sc.models.size() > 1) {
        sc.destroyed_models.push_back(sc.models.back());
        sc.models.pop_back();
    }
    return out;
}

}  // namespace

TEST(AR_CanoptekSwarm, OneDestroyedScarabReturnedForEachSpyderInYourCommandPhase) {
    for (const int n : {1, 2}) {
        SCOPED_TRACE(n);
        SwarmGame s = swarm_game(n, 2.0f);
        ASSERT_EQ(models_of(s.gs, s.scarabs), 1u);
        start_game_paced(s.gs);
        drive(s.gs, [](const GameState& g) { return deciding<decision::ReturnModel>(g, Side::A); });
        EXPECT_EQ(phase_of(s.gs.flow.stage), Phase::Command);
        EXPECT_EQ(std::get<decision::ReturnModel>(s.gs.pending->kind).unit, s.scarabs);
        // "up to" as the engine returns models (D-151): stopping is listed first, then a set-up.
        for (int i = 0; i < n; ++i) {
            ASSERT_TRUE(deciding<decision::ReturnModel>(s.gs, Side::A)) << describe(s.gs, *s.gs.pending);
            paced(s.gs, legal_actions(s.gs, Side::A)[1]);
        }
        EXPECT_FALSE(deciding<decision::ReturnModel>(s.gs, Side::A));
        EXPECT_EQ(models_of(s.gs, s.scarabs), static_cast<std::size_t>(1 + n));
    }
}

TEST(AR_CanoptekSwarm, NoScarabSwarmWithin6NoReturn) {
    SwarmGame s = swarm_game(1, 8.0f);
    start_game_paced(s.gs);
    drive(s.gs, [](const GameState& g) { return deciding<decision::ReturnModel>(g, Side::A) || phase_of(g.flow.stage) == Phase::Movement; });
    EXPECT_FALSE(deciding<decision::ReturnModel>(s.gs, Side::A));
    EXPECT_EQ(models_of(s.gs, s.scarabs), 1u);
}

// ==== Evasion Engrams (Tomb Blades) ====

TEST(AR_EvasionEngrams, AfterShootingInItsShootingPhaseANormalMoveOfUpTo6) {
    GameState gs = battle({necron("Tomb Blades", 20)});
    const std::uint32_t rec = record_index(gs, "Evasion Engrams");
    Unit& blades = unit_with(gs, Side::A, "Tomb Blade");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(blades, 20, 14);
    row_at(gants, 20, 30, +1);
    const detail::Trigger t = trigger_of(RecordTrigger::HasShot, blades.id);
    EXPECT_EQ(triggered_effects(at(gs, Stage::Shoot, Side::A), t, rec), std::set<std::uint32_t>{0});
    // Not in the opponent's Shooting phase (Fire Overwatch), nor another phase.
    EXPECT_TRUE(triggered_effects(at(gs, Stage::Shoot, Side::B), t, rec).empty());
    EXPECT_TRUE(triggered_effects(at(gs, Stage::Fight, Side::A), t, rec).empty());
    // A Normal move needs the unit unengaged (09.05).
    row_at(gants, mm_to_inches(blades.models.front().position.x), mm_to_inches(blades.models.front().position.y) + 1.6f, +1);
    EXPECT_TRUE(triggered_effects(at(gs, Stage::Shoot, Side::A), t, rec).empty());
}

TEST(AR_EvasionEngrams, IfItMovesItCannotDeclareAChargeThisTurn) {
    GameState gs = battle({necron("Tomb Blades", 20)});
    const std::uint32_t rec = record_index(gs, "Evasion Engrams");
    const UnitId blades = unit_with(gs, Side::A, "Tomb Blade").id;
    const UnitId g = unit_with(gs, Side::B, "Termagants").id;
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return deciding<decision::Shoot>(s, Side::A); });
    row_at(*gs.find_unit(blades), 20, 18);
    row_at(*gs.find_unit(g), 20, 26, +1);
    paced(gs, shots(gs, blades, "Twin gauss blaster", g));
    drive(gs, [&](const GameState& s) { return rule_offer(s, Side::A, rec, 0).has_value() || deciding<decision::Shoot>(s, Side::A); });
    ASSERT_TRUE(rule_offer(gs, Side::A, rec, 0).has_value());
    paced(gs, *rule_offer(gs, Side::A, rec, 0));
    drive(gs, [](const GameState& s) { return deciding<decision::MoveModels>(s, Side::A); });
    ASSERT_TRUE(gs.flow.move.has_value());
    EXPECT_EQ(gs.flow.move->type, MoveType::Normal);
    EXPECT_EQ(gs.flow.move->rule_move_in, std::optional<int>(6));
    paced(gs, action::CommitUnitMove{});
    drive(gs, [](const GameState& s) { return deciding<decision::Charge>(s, Side::A); });
    const auto problem = declare_charge_problem(gs, *gs.find_unit(blades));
    EXPECT_TRUE(problem.has_value());
    // Declined: it can.
    GameState other = battle({necron("Tomb Blades", 20)});
    start_game_paced(other);
    drive(other, [](const GameState& s) { return deciding<decision::Shoot>(s, Side::A); });
    row_at(*other.find_unit(blades), 20, 18);
    row_at(*other.find_unit(g), 20, 26, +1);
    paced(other, shots(other, blades, "Twin gauss blaster", g));
    drive(other, [](const GameState& s) { return deciding<decision::Charge>(s, Side::A); });
    if (other.find_unit(g) != nullptr) EXPECT_FALSE(declare_charge_problem(other, *other.find_unit(blades)).has_value());
}

// ==== Relentless Combatants (Triarch Praetorians) ====

TEST(AR_RelentlessCombatants, EligibleToChargeAfterFallingBack) {
    GameState gs = at(battle({necron("Triarch Praetorians", 20), necron("Deathmarks", 40)}), Stage::Charge, Side::A);
    Unit& praetorians = unit_with(gs, Side::A, "Triarch Praetorian");
    Unit& marks = unit_with(gs, Side::A, "Deathmark");
    praetorians.turn_flags.fell_back = true;
    marks.turn_flags.fell_back = true;
    EXPECT_FALSE(declare_charge_problem(gs, praetorians).has_value());
    EXPECT_TRUE(declare_charge_problem(gs, marks).has_value());  // 11.02: not without the rule
    // An Advance move still bars it.
    praetorians.turn_flags.fell_back = false;
    praetorians.turn_flags.advanced = true;
    EXPECT_TRUE(declare_charge_problem(gs, praetorians).has_value());
}

TEST(AR_RelentlessCombatants, TheChargeRollCanBeReRolled) {
    GameState gs = battle({necron("Triarch Praetorians", 20)});
    const std::uint32_t rec = record_index(gs, "Relentless Combatants");
    const UnitId pr = unit_with(gs, Side::A, "Triarch Praetorian").id;
    const UnitId g = unit_with(gs, Side::B, "Termagants").id;
    start_game_paced(gs);
    drive(gs, [](const GameState& s) { return deciding<decision::Charge>(s, Side::A); });
    row_at(*gs.find_unit(pr), 20, 18);
    row_at(*gs.find_unit(g), 20, 26, +1);
    paced(gs, action::DeclareCharge{pr});
    drive(gs, [](const GameState& s) { return rolling(s, RollKind::Charge, Side::A); });
    roll(gs, {1, 1});
    std::optional<action::UseRule> use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == rec) use = *u;
    }
    ASSERT_TRUE(use.has_value()) << describe(gs, *gs.pending);
    ScriptedDice dice{std::vector<int>{6, 5}};
    apply_action_paced(gs, Side::A, *use, dice);
    drive(gs, [](const GameState& s) { return deciding<decision::SelectChargeTargets>(s, Side::A) || deciding<decision::MoveModels>(s, Side::A); });
    EXPECT_EQ(gs.find_unit(pr)->phase_flags.charge_roll, std::optional<int>(11));
}
