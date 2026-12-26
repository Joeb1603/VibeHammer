// M187 (D-213): Necrons datasheet abilities, part 5: Triarchal Menhirs (the Silent King's wargear), Translocation
// Shroud (Overlord with Translocation Shroud), Harassment Swarm (Canoptek Macrocytes), Tectonic Reverberations, Obelisk
// Node Control and Vanguard Protocols (Geomancer), Protective Disciples, Infectious Murder-madness and Prophet of
// Destruction (Nekrosor Ammentar). Weapon Sentinels (Canoptek Tomb Crawlers) waits: BSData lists the Tomb Crawler's model
// type twice, each 1-1, so no unit of the datasheet loads (02.06) until the data is fixed.

#include "support/m187_fixtures.hpp"

#include "core/engine/movement.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/mission.hpp"
#include "core/state/reserves.hpp"

namespace {

using namespace m187;
using wh40k::test::attack_profile;
using wh40k::test::in;
using wh40k::test::model_of;
using wh40k::test::row_at;
using wh40k::test::row_below;

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

Position pos(float x_in, float y_in) { return Position{in(x_in), in(y_in), 0.0f}; }

// Every model of `u` at (x, y), each 2.5" along x from the one before (coherency is not the point here).
void line_at(Unit& u, float x_in, float y_in) {
    for (std::size_t i = 0; i < u.models.size(); ++i) u.models[i].position = pos(x_in + 2.5f * static_cast<float>(i), y_in);
}

Unit& named(GameState& gs, Side side, const std::string& name) {
    for (Unit& u : gs.units) {
        if (u.side == side && u.name == name) return u;
    }
    throw std::logic_error("no unit " + name);
}

// A Shoot of `shooter` with each model's weapons that can target `target` (10.02).
action::Shoot volley_at(const GameState& gs, UnitId shooter, UnitId target) {
    action::Shoot s{shooter, ShootingType::Normal, {}};
    const Unit& u = *gs.find_unit(shooter);
    const std::vector<ShotDeclaration> options = shot_options(gs, u, ShootingType::Normal);
    for (const Model& m : u.models) {
        const auto o = std::find_if(options.begin(), options.end(),
                                    [&](const ShotDeclaration& x) { return x.model == m.id && x.target == target; });
        if (o != options.end()) s.shots.push_back(*o);
    }
    return s;
}

// Answers the decisions until `stop` holds: an attack's first hit die shows `hit` and the others 1, every wound roll
// `wound`, every other roll (saves, a deadly demise's D6, ...) 1s; every other decision its neutral answer.
template <typename Stop>
void resolve(GameState& gs, int hit, int wound, Stop stop, int guard = 300) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        if (roll_pending(gs)) {
            const RollDiceInfo info = *roll_dice_info(gs);
            std::vector<int> faces(static_cast<std::size_t>(info.dice), 1);
            if (info.roll == RollKind::Hit && !faces.empty()) faces.front() = hit;
            if (info.roll == RollKind::Wound) std::fill(faces.begin(), faces.end(), wound);
            roll(gs, faces);
            continue;
        }
        apply_action_paced(gs, gs.pending->side, neutral(gs));
    }
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

std::size_t models_of_type(const Unit& u, const std::string& type) {
    return static_cast<std::size_t>(
        std::count_if(u.models.begin(), u.models.end(), [&type](const Model& m) { return m.type_name == type; }));
}

bool gone(const GameState& gs, UnitId id) {
    const Unit* u = gs.find_unit(id);
    return u == nullptr || is_destroyed(*u);
}

// ==== Triarchal Menhirs (the Silent King's wargear ability) ====

// The Termagants shoot the Silent King at the start of their Shoot step (side B), `wounded` down to 1 wound so that its
// allocation group comes first (05.03); one attack hits, wounds and is not saved.
GameState king_shot(const std::string& wounded) {
    GameState gs = battle({necron("The Silent King", 20)}, {termagants()});
    Unit& king = unit_with(gs, Side::A, "Szarekh");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(king, 20, 20);
    row_at(gants, 20, 32, +1);
    model_of(king, wounded).wounds_remaining = 1;
    gs = m187::at(gs, Stage::Shoot, Side::B);
    gs.pending = compute_decision(gs);
    EXPECT_TRUE(deciding<decision::Shoot>(gs, Side::B)) << describe(gs, *gs.pending);
    const action::Shoot volley = volley_at(gs, unit_with(gs, Side::B, "Termagants").id, unit_with(gs, Side::A, "Szarekh").id);
    EXPECT_FALSE(volley.shots.empty());
    paced(gs, volley);
    return gs;
}

TEST(AR_TriarchalMenhirs, TheRemainingMenhirsAreDestroyedWithSzarekh) {
    const RuleRecord r = parsed("triarchal_menhirs");
    ASSERT_EQ(r.effects.size(), 1u);
    ASSERT_TRUE(r.effects.front().trigger.has_value());
    EXPECT_EQ(r.effects.front().trigger->on, std::vector<RecordTrigger>{RecordTrigger::ModelDestroyed});
    GameState gs = king_shot("Szarekh");
    const UnitId king = unit_with(gs, Side::A, "Szarekh").id;
    ASSERT_EQ(models_of_type(*gs.find_unit(king), "Triarchal Menhir"), 2u);
    // The Silent King is the side's only unit: the battle ends with it (no decision follows).
    resolve(gs, 6, 6, [](const GameState& g) { return !g.pending || deciding<decision::Shoot>(g, Side::B); });
    // Szarekh fell to the one attack; both Menhirs, unhurt, were destroyed with it: no model of the unit is left.
    EXPECT_TRUE(gone(gs, king));
}

TEST(AR_TriarchalMenhirs, AMenhirDestroyedLeavesSzarekhAndTheOtherMenhir) {
    GameState gs = king_shot("Triarchal Menhir");
    const UnitId king = unit_with(gs, Side::A, "Szarekh").id;
    resolve(gs, 6, 6, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::B); });
    ASSERT_FALSE(gone(gs, king));
    EXPECT_EQ(models_of_type(*gs.find_unit(king), "Szarekh"), 1u);
    EXPECT_EQ(models_of_type(*gs.find_unit(king), "Triarchal Menhir"), 1u);
}

// ==== Translocation Shroud ====

// The Overlord leading Immortals (or the Immortals alone) 3" south of a rank of five Termagants, in side A's Move Units
// step.
struct ShroudBattle {
    GameState gs;
    UnitId unit;
    UnitId gants;
};

ShroudBattle shroud_battle(bool overlord) {
    std::vector<Json> a{necron("Immortals", 20)};
    if (overlord) a.push_back(leading("Overlord with Translocation Shroud", 0));
    ShroudBattle b{battle(a, {termagants()}), {}, {}};
    Unit& u = unit_with(b.gs, Side::A, "Immortal");
    Unit& gants = unit_with(b.gs, Side::B, "Termagants");
    row_at(u, 20, 10);
    row_at(gants, 20, 14, +1);
    b.unit = u.id;
    b.gants = gants.id;
    b.gs = m187::at(b.gs, Stage::MoveUnits, Side::A);
    b.gs.pending = compute_decision(b.gs);
    EXPECT_TRUE(deciding<decision::MoveUnits>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    return b;
}

TEST(AR_TranslocationShroud, TheUnitAdvancesSixInchesWithoutAnAdvanceRoll) {
    ShroudBattle b = shroud_battle(true);
    paced(b.gs, action::StartMove{b.unit, MoveType::Advance, std::nullopt});
    EXPECT_FALSE(roll_pending(b.gs));  // "do not make an Advance roll for it"
    ASSERT_TRUE(deciding<decision::MoveModels>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
    // Every model of the attached unit, the Immortals too (19.04): M 5" + 6".
    for (const Model& m : b.gs.find_unit(b.unit)->models) {
        EXPECT_NEAR(max_move_distance_mm(b.gs, m.id).value(), in(5.0f + 6.0f), 0.01f) << m.type_name;
    }
    // Without the Overlord the Immortals roll for their Advance (09.06).
    ShroudBattle plain = shroud_battle(false);
    paced(plain.gs, action::StartMove{plain.unit, MoveType::Advance, std::nullopt});
    EXPECT_TRUE(roll_pending(plain.gs));
}

TEST(AR_TranslocationShroud, ItsModelsMoveThroughEnemyModelsInAnAdvance) {
    for (const bool overlord : {false, true}) {
        SCOPED_TRACE(overlord);
        ShroudBattle b = shroud_battle(overlord);
        paced(b.gs, action::StartMove{b.unit, MoveType::Advance, std::nullopt});
        if (!overlord) {
            roll(b.gs, {6});  // 11", as the Overlord's unit
            while (window_pending(b.gs)) paced(b.gs, action::DeclineStratagems{});
        }
        ASSERT_TRUE(deciding<decision::MoveModels>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
        // Straight north through both ranks of Termagants, ending more than 2" beyond them (03.01, 09.06).
        const Model& m = b.gs.find_unit(b.unit)->models.front();
        const action::ProposeModelMove through{m.id, {Position{m.position.x, in(19.5f), 0.0f}}};
        const std::string why = refusal(b.gs, Side::A, through);
        if (overlord) {
            EXPECT_EQ(why, "");
        } else {
            EXPECT_TRUE(has(why, "03.01")) << why;
        }
        // Never ending on one (03.01).
        const Model& g = b.gs.find_unit(b.gants)->models.front();
        EXPECT_FALSE(validate_action(b.gs, Side::A, action::ProposeModelMove{m.id, {g.position}}).ok());
    }
}

TEST(AR_TranslocationShroud, ItsModelsMoveThroughEnemyModelsInAnOrderedRetreat) {
    // 09.07: an Ordered Retreat moves through no enemy model; the Overlord's unit does (its Desperate Escape would anyway).
    for (const bool overlord : {false, true}) {
        SCOPED_TRACE(overlord);
        ShroudBattle b = shroud_battle(overlord);
        Unit& gants = *b.gs.find_unit(b.gants);
        gants.models.resize(5);
        row_at(gants, 20, 11.6f, +1);  // engaged: 0.4" from the first rank
        b.gs.pending = compute_decision(b.gs);
        paced(b.gs, action::StartMove{b.unit, MoveType::FallBack, FallBackMode::OrderedRetreat});
        ASSERT_TRUE(deciding<decision::MoveModels>(b.gs, Side::A)) << describe(b.gs, *b.gs.pending);
        const Model& m = b.gs.find_unit(b.unit)->models.front();
        const action::ProposeModelMove through{m.id, {Position{m.position.x, in(14.85f), 0.0f}}};
        const std::string why = refusal(b.gs, Side::A, through);
        if (overlord) {
            EXPECT_EQ(why, "");
        } else {
            EXPECT_TRUE(has(why, "03.01")) << why;
        }
    }
    // The block lists the three moves, every enemy model and every terrain feature; no Desperate Escape is passed.
    const RecordMoveThrough x = std::get<RecordMoveThrough>(parsed("translocation_shroud").effects.front().blocks.at(1));
    EXPECT_EQ(x.moves, (std::vector<MoveType>{MoveType::Normal, MoveType::Advance, MoveType::FallBack}));
    ASSERT_TRUE(x.models.has_value());
    EXPECT_EQ(*x.models, RecordUnitFilter{});
    EXPECT_EQ(x.terrain, RecordTerrainPass::All);
    EXPECT_FALSE(x.desperate_escape_passed);
}

// ==== Harassment Swarm (Aura) ====

// The hit roll modifier of the first model of `attacker`'s attack at `target`: its first ranged weapon's, or (with none,
// the Carnifex's loadout) its first melee weapon's.
int hit_modifier_at(const GameState& gs, UnitId attacker, UnitId target) {
    const Unit& a = *gs.find_unit(attacker);
    const Model& m = a.models.front();
    const bool ranged = std::any_of(m.weapons.begin(), m.weapons.end(), [](const Weapon& w) { return w.kind == WeaponKind::Ranged; });
    return attack_profile(gs, m, weapon_named(m, ranged ? WeaponKind::Ranged : WeaponKind::Melee), *gs.find_unit(target),
                          ranged ? kShooting : kFighting)
        .hit_modifier;
}

TEST(AR_HarassmentSwarm, EnemyUnitsWithin3OfTheMacrocytesSubtract1FromTheirHitRolls) {
    GameState gs = battle({necron("Canoptek Macrocytes", 20)}, {termagants(20), carnifex(40)});
    Unit& mac = named(gs, Side::A, "Canoptek Macrocytes");
    const UnitId macrocytes = mac.id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const UnitId fex = unit_with(gs, Side::B, "Carnifex").id;
    line_at(mac, 20, 20);
    line_at(*gs.find_unit(gants), 20, 23.5f);  // 3.5" apart centre to centre: within 3" edge to edge
    line_at(*gs.find_unit(fex), 40, 24);
    EXPECT_EQ(hit_modifier_at(gs, gants, macrocytes), -1);
    // Excluding MONSTERS: the Carnifex within 3" is not affected.
    line_at(*gs.find_unit(fex), 30, 23.5f);
    EXPECT_EQ(hit_modifier_at(gs, fex, macrocytes), 0);
    // More than 3" away: no modifier.
    line_at(*gs.find_unit(gants), 20, 28);
    EXPECT_EQ(hit_modifier_at(gs, gants, macrocytes), 0);
}

TEST(AR_HarassmentSwarm, MeasuredFromTheWholeUnitTheGeomancerLeads) {
    // "Within 3\" of this unit": an attached unit is one unit (19.01), so the Geomancer's model counts too.
    GameState gs = battle({necron("Canoptek Macrocytes", 20), leading("Geomancer", 0)}, {termagants(20)});
    Unit& u = named(gs, Side::A, "Canoptek Macrocytes");
    const UnitId unit = u.id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    line_at(u, 10, 10);
    model_of(*gs.find_unit(unit), "Geomancer").position = pos(30, 20);
    line_at(*gs.find_unit(gants), 30, 23.5f);
    EXPECT_EQ(hit_modifier_at(gs, gants, unit), -1);
    model_of(*gs.find_unit(unit), "Geomancer").position = pos(30, 15);
    EXPECT_EQ(hit_modifier_at(gs, gants, unit), 0);
}

// ==== Tectonic Reverberations ====

TEST(AR_TectonicReverberations, AnEnemyUnitWithin18IsPinnedUntilTheStartOfYourNextMovementPhase) {
    GameState gs = battle({necron("Geomancer", 20)}, {termagants(20)});
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const std::uint32_t rec = record_index(gs, "Tectonic Reverberations");
    const auto move_in = [gants](const GameState& g) {
        const Unit& u = *g.find_unit(gants);
        return mm_to_inches(model_move(g, u, u.models.front()).value_mm);
    };
    start_game_paced(gs);
    drive(gs, [rec](const GameState& g) { return rule_offer(g, Side::A, rec, 0).has_value(); });
    EXPECT_EQ(phase_of(gs.flow.stage), Phase::Movement);
    paced(gs, *rule_offer(gs, Side::A, rec, 0));
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_EQ(std::get<decision::SelectRuleTargets>(gs.pending->kind).candidates, std::vector<UnitId>{gants});
    paced(gs, action::SelectRuleTargets{{gants}});
    EXPECT_NEAR(move_in(gs), 6.0f - 2.0f, 0.01f);
    EXPECT_EQ(record_charge_bonus(gs, *gs.find_unit(gants), {}), -2);
    // Through the Tyranids' turn, until the start of side A's next Movement phase.
    drive(gs, [](const GameState& g) { return g.flow.stage == Stage::MoveUnits && active_side(g) == Side::B; });
    EXPECT_NEAR(move_in(gs), 4.0f, 0.01f);
    drive(gs, [rec](const GameState& g) { return g.flow.battle_round == 2 && rule_offer(g, Side::A, rec, 0).has_value(); });
    EXPECT_NEAR(move_in(gs), 6.0f, 0.01f);
    EXPECT_EQ(record_charge_bonus(gs, *gs.find_unit(gants), {}), 0);
}

TEST(AR_TectonicReverberations, MeasuredFromTheGeomancerNotTheUnitItSupports) {
    GameState gs = battle({necron("Canoptek Macrocytes", 20), leading("Geomancer", 0)}, {termagants(20)});
    Unit& u = named(gs, Side::A, "Canoptek Macrocytes");
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const std::uint32_t rec = record_index(gs, "Tectonic Reverberations");
    // The Termagants 10" from the Macrocytes, 22" from the Geomancer.
    line_at(*gs.find_unit(gants), 20, 34);
    line_at(u, 20, 24);
    model_of(u, "Geomancer").position = pos(20, 12);
    start_game_paced(gs);
    drive(gs, [rec](const GameState& g) {
        return rule_offer(g, Side::A, rec, 0).has_value() ||
               (phase_of(g.flow.stage) == Phase::Movement && deciding<decision::MoveUnits>(g, Side::A));
    });
    // The unit within 18" (the Macrocytes 10" away) is offered the rule, but the Geomancer selects no unit.
    if (const auto use = rule_offer(gs, Side::A, rec, 0)) {
        paced(gs, *use);
        if (deciding<decision::SelectRuleTargets>(gs, Side::A)) {
            const auto& c = std::get<decision::SelectRuleTargets>(gs.pending->kind).candidates;
            EXPECT_TRUE(std::find(c.begin(), c.end(), gants) == c.end());
        }
    }
    const Unit& g = *gs.find_unit(gants);
    EXPECT_NEAR(mm_to_inches(model_move(gs, g, g.models.front()).value_mm), 6.0f, 0.01f);
}

TEST(AR_TectonicReverberations, NotOfferedWithNoEnemyUnitWithin18) {
    GameState gs = battle({necron("Geomancer", 20)}, {termagants(20)});
    line_at(unit_with(gs, Side::A, "Geomancer"), 20, 6);
    line_at(unit_with(gs, Side::B, "Termagants"), 20, 38);
    ASSERT_GT(gap_in(gs, unit_with(gs, Side::A, "Geomancer").id, unit_with(gs, Side::B, "Termagants").id), 18.0f);
    const std::uint32_t rec = record_index(gs, "Tectonic Reverberations");
    start_game_paced(gs);
    bool offered = false;
    drive(gs, [&](const GameState& g) {
        offered = offered || rule_offer(g, Side::A, rec, 0).has_value();
        return offered || (phase_of(g.flow.stage) == Phase::Movement && deciding<decision::MoveUnits>(g, Side::A));
    });
    EXPECT_FALSE(offered);  // no unit to select: not offered (D-213 reading 1)
}

// ==== Obelisk Node Control ====

void with_objective(GameState& gs, Position centre, Side controller) {
    Mission m;
    ObjectiveArea o = wh40k::test::objective_area("Centre", centre, 3.0f);
    o.controller = controller;
    m.objectives.push_back(o);
    gs.mission = m;
}

TEST(AR_ObeliskNodeControl, EnemyUnitsFromReservesNotWithin12WhileTheGeomancerIsOnAnObjectiveItsSideControls) {
    GameState gs = battle({necron("Geomancer", 20)}, {termagants(20)});
    Unit& g = unit_with(gs, Side::A, "Geomancer");
    line_at(g, 30, 20);
    const std::uint32_t rec = record_index(gs, "Obelisk Node Control");
    with_objective(gs, pos(31, 20), Side::A);
    const std::vector<SetUpDenial> d = record_set_up_denials(gs, Side::B);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(d.front().record, rec);
    EXPECT_FLOAT_EQ(d.front().range_mm, in(12.0f));
    with_objective(gs, pos(31, 20), Side::B);  // the enemy's
    EXPECT_TRUE(record_set_up_denials(gs, Side::B).empty());
    with_objective(gs, pos(31, 30), Side::A);  // out of range of it
    EXPECT_TRUE(record_set_up_denials(gs, Side::B).empty());
}

TEST(AR_ObeliskNodeControl, ReadOnTheGeomancersModelInTheUnitItSupports) {
    GameState gs = battle({necron("Canoptek Macrocytes", 20), leading("Geomancer", 0)}, {termagants(20)});
    Unit& u = named(gs, Side::A, "Canoptek Macrocytes");
    line_at(u, 20, 20);
    model_of(u, "Geomancer").position = pos(40, 20);
    with_objective(gs, pos(21, 20), Side::A);  // the Macrocytes on it, the Geomancer not
    EXPECT_TRUE(record_set_up_denials(gs, Side::B).empty());
    with_objective(gs, pos(41, 20), Side::A);  // the Geomancer on it: 12" from its model only
    const std::vector<SetUpDenial> d = record_set_up_denials(gs, Side::B);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(d.front().model, model_of(*gs.find_unit(u.id), "Geomancer").id);
}

TEST(AR_ObeliskNodeControl, AnIngressMoveWithin12IsRefused) {
    Json reserve = termagants(40);
    reserve["reserves"] = true;
    reserve["points"] = 100;  // 20.01 (D-112): the 50% limit counts it
    reserve.erase("formation");
    GameState gs = battle({necron("Geomancer", 20)}, {termagants(20), reserve});
    Unit& g = unit_with(gs, Side::A, "Geomancer");
    line_at(g, 30, 34);
    with_objective(gs, pos(31, 34), Side::A);
    line_at(unit_with(gs, Side::B, "Termagants"), 2, 40);  // the Termagants on the battlefield, out of the way
    UnitId arriving{};
    for (const Unit& r : gs.reserves) {
        if (r.side == Side::B) arriving = r.id;
    }
    ASSERT_NE(find_in_reserves(gs, arriving), nullptr);
    gs = m187::at(gs, Stage::MoveUnits, Side::B, 2);
    gs.pending = compute_decision(gs);
    ASSERT_TRUE(deciding<decision::MoveUnits>(gs, Side::B)) << describe(gs, *gs.pending);
    const auto set_up_row = [&gs, arriving](float x0) {
        const Unit* u = find_in_reserves(gs, arriving);
        action::DeployUnit a{arriving, {}};
        for (std::size_t i = 0; i < u->models.size(); ++i) {
            // Two ranks of five along the north edge, 1.5" apart (03.03 coherency).
            a.models.push_back(ModelPlacement{u->models[i].id,
                                              pos(x0 + 1.5f * static_cast<float>(i % 5), 42.5f - 1.5f * static_cast<float>(i / 5)),
                                              0.0f});
        }
        return a;
    };
    // Along the north edge: from x 40" its nearest model is about 9.6" from the Geomancer (more than 8", within 12").
    const std::string near = refusal(gs, Side::B, set_up_row(40.0f));
    EXPECT_TRUE(has(near, "obelisk_node_control") || has(near, "Obelisk Node Control")) << near;
    EXPECT_EQ(refusal(gs, Side::B, set_up_row(45.0f)), "");
    // Off the objective: no denial.
    with_objective(gs, pos(31, 28), Side::A);
    EXPECT_EQ(refusal(gs, Side::B, set_up_row(40.0f)), "");
}

// ==== Vanguard Protocols ====

bool has_grant(const Model& m, std::uint32_t rec) {
    return std::any_of(m.granted.begin(), m.granted.end(), [rec](const GrantedRule& g) { return g.record == rec; });
}

TEST(AR_VanguardProtocols, TheGeomancerSupportingMacrocytesHasScouts8) {
    GameState gs = battle({necron("Canoptek Macrocytes", 20), leading("Geomancer", 0)});
    const std::uint32_t rec = record_index(gs, "Vanguard Protocols");
    Unit& u = named(gs, Side::A, "Canoptek Macrocytes");
    EXPECT_TRUE(has_grant(model_of(u, "Geomancer"), rec));
    // 24.31: every model of the attached unit has Scouts 8": the unit can make a scout move of up to 8".
    ASSERT_TRUE(scout_move_mm(u).has_value());
    EXPECT_NEAR(*scout_move_mm(u), in(8.0f), 0.01f);
}

TEST(AR_VanguardProtocols, NotWithAnotherBodyguardOrAlone) {
    GameState led = battle({necron("Immortals", 20), leading("Geomancer", 0)});
    const std::uint32_t rec = record_index(led, "Vanguard Protocols");
    EXPECT_FALSE(has_grant(model_of(unit_with(led, Side::A, "Immortal"), "Geomancer"), rec));
    GameState alone = battle({necron("Geomancer", 20)});
    const Unit& g = unit_with(alone, Side::A, "Geomancer");
    EXPECT_FALSE(has_grant(g.models.front(), rec));
    EXPECT_FALSE(scout_move_mm(g).has_value());
}

// ==== Protective Disciples ====

TEST(AR_ProtectiveDisciples, LoneOperativeWhileWithin3OfAnotherFriendlyDestroyerCultUnit) {
    GameState gs = battle({necron("Nekrosor Ammentar", 20), necron("Skorpekh Destroyers", 40), necron("Necron Warriors", 50)});
    Unit& nek = unit_with(gs, Side::A, "Nekrosor Ammentar");
    const UnitId id = nek.id;
    Unit& skorpekh = unit_with(gs, Side::A, "Skorpekh Destroyer");
    Unit& warriors = named(gs, Side::A, "Necron Warriors");
    line_at(nek, 30, 20);
    line_at(warriors, 30, 23.5f);  // within 3", not DESTROYER CULT
    line_at(skorpekh, 10, 10);
    EXPECT_FALSE(lone_operative_mm(gs, *gs.find_unit(id)).has_value());  // not by itself, a DESTROYER CULT unit
    line_at(*gs.find_unit(skorpekh.id), 30, 24.5f);  // about 2.1" edge to edge
    EXPECT_TRUE(lone_operative_mm(gs, *gs.find_unit(id)).has_value());
    line_at(*gs.find_unit(skorpekh.id), 30, 27.0f);  // more than 3"
    EXPECT_FALSE(lone_operative_mm(gs, *gs.find_unit(id)).has_value());
}

// ==== Infectious Murder-madness (Aura) ====

int sustained_at(const GameState& gs, UnitId attacker, WeaponKind kind, UnitId target) {
    const Unit& a = *gs.find_unit(attacker);
    const AttackContext context = kind == WeaponKind::Melee ? kFighting : kShooting;
    return sustained_hits(attack_profile(gs, a.models.front(), weapon_named(a.models.front(), kind), *gs.find_unit(target),
                                         context));
}

TEST(AR_InfectiousMurderMadness, DestroyerCultAttacksOrAttacksAtTheClosestTargetHaveSustainedHits1Within6) {
    GameState gs = battle({necron("Nekrosor Ammentar", 20), necron("Skorpekh Destroyers", 30), necron("Necron Warriors", 40),
                           necron("C'tan Shard of the Nightbringer", 50)},
                          {termagants(20), termagants(45)});
    const UnitId nek = unit_with(gs, Side::A, "Nekrosor Ammentar").id;
    const UnitId skorpekh = unit_with(gs, Side::A, "Skorpekh Destroyer").id;
    const UnitId warriors = named(gs, Side::A, "Necron Warriors").id;
    const UnitId ctan = unit_with(gs, Side::A, "C'tan Shard of the Nightbringer").id;
    std::vector<UnitId> gants;
    for (const Unit& u : gs.units) {
        if (u.side == Side::B) gants.push_back(u.id);
    }
    ASSERT_EQ(gants.size(), 2u);
    line_at(*gs.find_unit(nek), 30, 20);
    line_at(*gs.find_unit(skorpekh), 24, 22);
    line_at(*gs.find_unit(warriors), 30, 24);
    line_at(*gs.find_unit(ctan), 38, 22);
    line_at(*gs.find_unit(gants[0]), 26, 32);  // the closest to the Warriors and the C'tan
    line_at(*gs.find_unit(gants[1]), 26, 42);
    // A DESTROYER CULT model's attack, at any target.
    EXPECT_EQ(sustained_at(gs, skorpekh, WeaponKind::Melee, gants[1]), 1);
    // A Warrior's attack at the closest eligible target, not at another.
    EXPECT_EQ(sustained_at(gs, warriors, WeaponKind::Ranged, gants[0]), 1);
    EXPECT_EQ(sustained_at(gs, warriors, WeaponKind::Ranged, gants[1]), 0);
    // Excluding MONSTERS: the C'tan's attacks as they are 20" away.
    const int ctan_near = sustained_at(gs, ctan, WeaponKind::Ranged, gants[0]);
    GameState far = gs;
    line_at(*far.find_unit(ctan), 50, 4);
    EXPECT_EQ(ctan_near, sustained_at(far, ctan, WeaponKind::Ranged, gants[0]));
    // More than 6" from the Nekrosor: nothing.
    line_at(*gs.find_unit(warriors), 2, 40);
    line_at(*gs.find_unit(skorpekh), 10, 26);
    line_at(*gs.find_unit(gants[0]), 2, 30);
    EXPECT_EQ(sustained_at(gs, warriors, WeaponKind::Ranged, gants[0]), 0);
    EXPECT_EQ(sustained_at(gs, skorpekh, WeaponKind::Melee, gants[1]), 0);
}

// ==== Prophet of Destruction ====

TEST(AR_ProphetOfDestruction, ADestroyerCultUnitWithin9ReRollsWoundRollsOf1ForThePhase) {
    GameState gs = battle({necron("Nekrosor Ammentar", 20), necron("Skorpekh Destroyers", 30), necron("Lokhust Destroyers", 40)},
                          {termagants(20), termagants(45)});
    const UnitId nek = unit_with(gs, Side::A, "Nekrosor Ammentar").id;
    const UnitId skorpekh = unit_with(gs, Side::A, "Skorpekh Destroyer").id;
    const UnitId lokhust = named(gs, Side::A, "Lokhust Destroyers").id;
    std::vector<UnitId> gants;
    for (const Unit& u : gs.units) {
        if (u.side == Side::B) gants.push_back(u.id);
    }
    ASSERT_EQ(gants.size(), 2u);
    line_at(*gs.find_unit(nek), 30, 20);
    line_at(*gs.find_unit(skorpekh), 30, 26);  // within 9" of the Nekrosor
    line_at(*gs.find_unit(lokhust), 2, 4);     // far from it
    Unit& victim = *gs.find_unit(gants[0]);
    victim.models.resize(1);  // one Termagant left
    line_at(victim, 40, 30);
    line_at(*gs.find_unit(gants[1]), 30, 40);
    const std::uint32_t rec = record_index(gs, "Prophet of Destruction");
    const auto rerolls = [&](const GameState& g, UnitId unit) {
        const Unit& u = *g.find_unit(unit);
        const Model& m = u.models.front();
        const AttackProfile p = attack_profile(g, m, weapon_named(m, WeaponKind::Melee), *g.find_unit(gants[1]), kFighting);
        return std::any_of(p.roll_rules.begin(), p.roll_rules.end(), [rec](const RuleBlockRef& r) { return r.record == rec; });
    };
    EXPECT_FALSE(rerolls(gs, skorpekh));
    gs = m187::at(gs, Stage::Shoot, Side::A);
    gs.pending = compute_decision(gs);
    ASSERT_TRUE(deciding<decision::Shoot>(gs, Side::A)) << describe(gs, *gs.pending);
    const action::Shoot volley = volley_at(gs, nek, gants[0]);
    ASSERT_FALSE(volley.shots.empty());
    paced(gs, volley);
    // One attack hits (a 5: not a critical hit), wounds and is not saved: the last Termagant falls.
    resolve(gs, 5, 5, [](const GameState& g) {
        return deciding<decision::SelectRuleTargets>(g, Side::A) || deciding<decision::Shoot>(g, Side::A);
    });
    EXPECT_TRUE(gone(gs, gants[0]));
    if (deciding<decision::SelectRuleTargets>(gs, Side::A)) {
        // "one other friendly DESTROYER CULT unit within 9\"": the Skorpekh Destroyers alone (not the Nekrosor itself,
        // not the Lokhust Destroyers far away).
        EXPECT_EQ(std::get<decision::SelectRuleTargets>(gs.pending->kind).candidates, std::vector<UnitId>{skorpekh});
        paced(gs, action::SelectRuleTargets{{skorpekh}});
    }
    EXPECT_TRUE(rerolls(gs, skorpekh));
    EXPECT_FALSE(rerolls(gs, lokhust));
    EXPECT_FALSE(rerolls(gs, nek));
    const RecordReroll x = std::get<RecordReroll>(parsed("prophet_of_destruction").effects.front().blocks.at(0));
    EXPECT_EQ(x.roll, RecordRoll::Wound);
    EXPECT_EQ(x.dice, RecordDice::Ones);
}

}  // namespace
