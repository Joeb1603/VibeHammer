// Look A (D-190): the client's head-to-head forecaster, head_to_head: what one unit does to another shooting from where
// they stand and in a charge either way, from the bot's exact odds, read-only.

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <vector>

#include "analysis/odds.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/queries.hpp"
#include "attack_forecast_ai.hpp"
#include "head_to_head_ai.hpp"
#include "core/engine/replay.hpp"
#include "reaction_forecast_ai.hpp"
#include "test_helpers.hpp"
#include "timeline.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "support/long_tail_fixtures.hpp"

using namespace wh40k::core;
using namespace wh40k;
namespace analysis = wh40k::ai::analysis;

namespace {

// V1's units with the Termagants moved so the gap between the units is `gap_in` inches.
GameState v1_with_gap(float gap_in) {
    GameState gs = test::shoot_step_state(Side::A, 3);
    Unit& a = gs.units[0];
    Unit& b = gs.units[1];
    const float shift = unit_distance(a, b).value() - gap_in * MM_PER_INCH;
    const bool b_north = b.models.front().position.y < a.models.front().position.y;
    for (Model& m : b.models) m.position.y += b_north ? shift : -shift;
    return gs;
}

}  // namespace

TEST(D190_HeadToHead, ShootingInRangeMatchesTheBotsOddsBothWays) {
    const GameState gs = v1_with_gap(8.0f);
    const std::optional<client::HeadToHead> h = ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    ASSERT_TRUE(h.has_value());
    EXPECT_NEAR(h->distance_mm / MM_PER_INCH, 8.0f, 0.01f);
    // The bot's own estimate of the same volley.
    analysis::OddsCache cache;
    analysis::ShotContext shot;
    shot.heavy = true;
    shot.gap_mm = h->distance_mm;
    const analysis::Volley v = analysis::unit_ranged_volley(cache, gs.units[0], gs.units[1], shot);
    const analysis::AttackOutcome o = analysis::expected_outcome(cache, v, analysis::snapshot_of(gs.units[1]));
    ASSERT_TRUE(h->you_shoot.possible);
    EXPECT_DOUBLE_EQ(h->you_shoot.models_destroyed, o.models_destroyed);
    EXPECT_DOUBLE_EQ(h->you_shoot.damage, o.damage);
    EXPECT_EQ(h->you_shoot.target_models, static_cast<int>(gs.units[1].models.size()));
    EXPECT_TRUE(h->they_shoot.possible);  // fleshborers reach 8"
    EXPECT_GT(h->you_shoot.value, 0.0);
}

TEST(D190_HeadToHead, OutOfRangeIsNotPossible) {
    const GameState gs = v1_with_gap(20.0f);  // past the Termagants' fleshborers, within the bolt rifles
    const std::optional<client::HeadToHead> h = ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    ASSERT_TRUE(h.has_value());
    EXPECT_TRUE(h->you_shoot.possible);
    EXPECT_FALSE(h->they_shoot.possible);
    EXPECT_EQ(h->they_shoot.models_destroyed, 0.0);
}

TEST(D190_HeadToHead, AChargesSurvivorsFightBackWithLess) {
    const GameState gs = v1_with_gap(8.0f);
    const std::optional<client::HeadToHead> h = ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    ASSERT_TRUE(h.has_value());
    ASSERT_TRUE(h->you_charge.possible);
    ASSERT_TRUE(h->they_charge.possible);
    // Hitting back after the charge's losses does less than striking first.
    EXPECT_LE(h->they_hit_back.models_destroyed, h->they_charge.models_destroyed);
    EXPECT_LE(h->you_hit_back.models_destroyed, h->you_charge.models_destroyed);
    EXPECT_GT(h->they_hit_back.models_destroyed, 0.0);
}

TEST(D190_HeadToHead, NoneForOneSideOrAMissingUnitAndTheStateUnchanged) {
    const GameState gs = v1_with_gap(8.0f);
    const GameState before = gs;
    EXPECT_FALSE(ai::head_to_head(gs, gs.units[0].id, gs.units[0].id).has_value());
    EXPECT_FALSE(ai::head_to_head(gs, gs.units[0].id, UnitId{999}).has_value());
    (void)ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    EXPECT_EQ(gs, before);
}

// Codex's review of PR 143: engaged with each other, each side's shooting is Close-quarters Shooting only (10.06), as
// the bot's own reading; a unit with no such weapon has none.
TEST(D190_HeadToHead, EngagedUnitsShootOnlyAtCloseQuarters_1006) {
    const GameState gs = v1_with_gap(1.0f);
    ASSERT_FALSE(engaged_enemy_units(gs, gs.units[0]).empty());
    const std::optional<client::HeadToHead> h = ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    ASSERT_TRUE(h.has_value());
    analysis::OddsCache cache;
    analysis::ShotContext cq;
    cq.type = ShootingType::CloseQuarters;
    const analysis::Volley mine = analysis::unit_ranged_volley(cache, gs.units[0], gs.units[1], cq);
    const analysis::Volley theirs = analysis::unit_ranged_volley(cache, gs.units[1], gs.units[0], cq);
    EXPECT_EQ(h->you_shoot.possible, !mine.empty());
    EXPECT_EQ(h->they_shoot.possible, !theirs.empty());
    if (theirs.empty()) EXPECT_EQ(h->they_shoot.models_destroyed, 0.0);
}

// Look A (D-190, part 5): the rough scores. The V1 units: Intercessors (bolt rifles, T4 Sv3+ W2) score above
// Termagants (fleshborers, T3 Sv5+ W1) for shooting and toughness; each is out of 10; a unit with no ranged weapon has
// no Shooting score; the scores don't depend on where the unit stands.
TEST(D190_UnitScores, IntercessorsOutscoreTermagantsAndEachIsOutOfTen) {
    const GameState gs = v1_with_gap(8.0f);
    const std::optional<client::UnitScores> a = ai::unit_scores(gs.units[0]);
    const std::optional<client::UnitScores> b = ai::unit_scores(gs.units[1]);
    ASSERT_TRUE(a && b);
    ASSERT_TRUE(a->shooting && b->shooting && a->melee && b->melee);
    for (const int s : {*a->shooting, *a->melee, a->toughness, *b->shooting, *b->melee, b->toughness}) {
        EXPECT_GE(s, 0);
        EXPECT_LE(s, 10);
    }
    EXPECT_GT(*a->shooting, *b->shooting);
    EXPECT_GT(a->toughness, b->toughness);
    EXPECT_GT(*a->shooting, 0);
    EXPECT_EQ(ai::unit_scores(v1_with_gap(20.0f).units[0]), a);

    Unit melee_only = gs.units[0];
    for (Model& m : melee_only.models) {
        std::erase_if(m.weapons, [](const Weapon& w) { return w.kind == WeaponKind::Ranged; });
    }
    const std::optional<client::UnitScores> c = ai::unit_scores(melee_only);
    ASSERT_TRUE(c.has_value());
    EXPECT_FALSE(c->shooting.has_value());
    EXPECT_EQ(c->melee, a->melee);
    // A ranged weapon out of the 12" still counts as a ranged weapon: 0, not "-".
    Unit short_range = gs.units[0];
    for (Model& m : short_range.models) {
        for (Weapon& w : m.weapons) {
            for (WeaponProfile& p : w.profiles) {
                if (p.kind == WeaponKind::Ranged) p.range_mm = 6.0f * MM_PER_INCH;
            }
        }
    }
    const std::optional<client::UnitScores> d = ai::unit_scores(short_range);
    ASSERT_TRUE(d.has_value());
    EXPECT_EQ(d->shooting, std::optional<int>(0));
    Unit empty = gs.units[0];
    empty.models.clear();
    EXPECT_FALSE(ai::unit_scores(empty).has_value());
}

// 23.04: an AIRCRAFT unit can't charge, and only a FLYING unit can select one as its charge target: neither charge is a
// trade then (the verdict never says to charge an aircraft).
TEST(D190_HeadToHead, NoChargeTo_OrBy_Aircraft_2304) {
    GameState gs = v1_with_gap(8.0f);
    gs.units[1].keywords.push_back("AIRCRAFT");
    const std::optional<client::HeadToHead> h = ai::head_to_head(gs, gs.units[0].id, gs.units[1].id);
    ASSERT_TRUE(h.has_value());
    EXPECT_FALSE(h->you_charge.possible);     // the Intercessors can't FLY
    EXPECT_FALSE(h->they_hit_back.possible);
    EXPECT_FALSE(h->they_charge.possible);    // an AIRCRAFT unit never charges
    EXPECT_FALSE(h->you_hit_back.possible);
    EXPECT_NE(client::head_to_head_verdict(*h).rfind("Charge them", 0), 0u);
}

// D-190 part 25: a reaction's forecast, tried on a scratch copy: the attacks waiting at the unit, before and after the
// answer; the game's state (its dice included) is never changed.
TEST(D190_ReactionForecast, TheAnswerIsTriedOnACopy) {
    const client::Timeline t = client::Timeline::from_replay(
        load_replay(test::repo_root() / "tests/replays/m151_army_rules.json"), test::repo_root(), "m151");
    ASSERT_TRUE(t.error().empty()) << t.error();
    int forecasts = 0;
    for (std::size_t i = 0; i < t.size(); ++i) {
        const GameState& gs = t.frame(i).state;
        if (!window_pending(gs)) continue;
        const GameState before = gs;
        for (const GameAction& a : legal_actions(gs, gs.pending->side)) {
            const std::optional<client::ReactionForecast> f = ai::forecast_reaction(gs, a);
            EXPECT_EQ(gs, before);
            if (!f) continue;
            ++forecasts;
            // Only while none of the attacks is resolved yet: the losses are those still to come.
            if (gs.flow.attack) {
                EXPECT_FALSE(gs.flow.attack->current.has_value());
                for (const bool done : gs.flow.attack->batch_done) EXPECT_FALSE(done);
            }
            const Unit* target = gs.find_unit(f->target);
            ASSERT_NE(target, nullptr);
            for (const client::ReactionSide& side : {f->before, f->after}) {
                EXPECT_GE(side.models_lost, 0.0);
                EXPECT_LE(side.models_lost, static_cast<double>(target->models.size()) + 1e-9);
            }
        }
    }
    EXPECT_GT(forecasts, 0);
}

// Attacks split between targets: the ones at one target are no whole declaration (12.05), and are still counted.
TEST(D190_ReactionForecast, APartOfASplitFightCounts) {
    const GameState gs = v1_with_gap(1.0f);
    const Unit& gants = gs.units[1];
    std::vector<MeleeDeclaration> all;
    for (const MeleeDeclaration& d : melee_options(gs, gants)) {
        const auto same = [&](const MeleeDeclaration& x) { return x.model == d.model; };
        if (std::none_of(all.begin(), all.end(), same)) all.push_back(d);
    }
    ASSERT_GT(all.size(), 1u);
    const std::vector<MeleeDeclaration> part(all.begin(), all.begin() + 1);
    analysis::OddsCache cache;
    ASSERT_TRUE(analysis::evaluate_melee(cache, gs, gants.id, part).empty());  // not a legal Fight on its own
    const std::vector<analysis::TargetOutcome> out =
        analysis::evaluate_selections(cache, gs, make_melee_selections(gs, part), fighting_context(gants));
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out.front().target, gs.units[0].id);
    EXPECT_GT(out.front().outcome.model_equivalents, 0.0);
}

// 05.03 (D-167, D-187): a save that holds against some attacks only counts in the losses, as the engine reads it: a
// Judiciar's 4+ invulnerable save against melee attacks, at an AP his armour can't answer.
TEST(D190_ReactionForecast, ASaveAgainstMeleeAttacksCounts) {
    using namespace wh40k::test;
    nlohmann::json scenario = small_battle(
        {unit_json("imperium_space_marines/judiciar.json", {{"Judiciar", 1, {"Absolvor bolt pistol", "Executioner Relic Blade"}}}, 30)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 30)});
    scenario = with_stock_rules(scenario);
    const std::string file = "data/rules/imperium_space_marines/invulnerable_save_judiciar.json";
    const RuleRecord r = parse_rule_record(read_json_file(repo_root() / file), file);
    const InventoryRule rule{r.key, "Invulnerable Save", r.hash, {"Judiciar"}, RuleStatus::Record, "D-148: by its record"};
    scenario["army_rules"]["A"]["rules"].push_back(nlohmann::json(rule));
    if (!scenario["army_rules"].contains("records")) scenario["army_rules"]["records"] = nlohmann::json::array();
    scenario["army_rules"]["records"].push_back(r.json);
    GameState gs = build(scenario);
    Unit& judiciar = unit_with(gs, Side::A, "Judiciar");
    Unit& gants = unit_with(gs, Side::B, "Termagants");
    row_at(judiciar, 30.0f, 20.0f);
    row_at(gants, 28.0f, 22.0f, 1);
    for (Model& m : gants.models) {
        for (Weapon& w : m.weapons) {
            for (WeaponProfile& p : w.profiles) p.armour_penetration = -6;
        }
    }
    std::vector<MeleeDeclaration> all;
    for (const MeleeDeclaration& d : melee_options(gs, gants)) {
        const auto same = [&](const MeleeDeclaration& x) { return x.model == d.model; };
        if (std::none_of(all.begin(), all.end(), same)) all.push_back(d);
    }
    ASSERT_FALSE(all.empty());
    analysis::OddsCache cache;
    cache.set_records(analysis::records_view(gs, 1.0));
    ASSERT_NE(cache.records(), nullptr);
    const std::vector<WeaponSelection> selections = make_melee_selections(gs, all);
    const auto batches = gather_attack_batches(gs, selections, fighting_context(gants));
    const std::vector<analysis::TargetOutcome> with = analysis::evaluate_selections(cache, gs, selections, fighting_context(gants));
    const std::vector<analysis::TargetOutcome> armour = analysis::evaluate_batches(cache, gs, batches);
    ASSERT_EQ(with.size(), 1u);
    ASSERT_EQ(armour.size(), 1u);
    EXPECT_GT(with.front().outcome.models_destroyed, 0.0);
    EXPECT_LT(with.front().outcome.models_destroyed, armour.front().outcome.models_destroyed);
}

// D-190 part 28: the stratagem drawer's gain: an attack's forecast once a stratagem at the same decision is used. Let
// the Galaxy Burn makes a Flamer's D6 attacks 6.
TEST(D190_AttackForecastWith, TheUseIsTriedOnACopyAndARefusedOneHasNone) {
    namespace lt = test::long_tail;
    const nlohmann::json legion =
        test::unit_json("chaos_chaos_space_marines/legionaries.json",
                        {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                         {"Legionary w/ boltgun", 3, {"Boltgun", "Bolt pistol", "Close combat weapon"}},
                         {"Legionary w/ other weapon", 1, {"Flamer", "Bolt pistol", "Close combat weapon"}}},
                        30.0f);
    nlohmann::json scenario = test::small_battle({legion}, {lt::termagants()});
    scenario["first_turn"] = "A";
    GameState gs = test::build(test::with_stock_rules(std::move(scenario)));
    Unit& gants = test::unit_with(gs, Side::B, "Termagants");
    Unit& legionaries = test::unit_with(gs, Side::A, "Aspiring Champion");
    test::row_at(gants, 20, 30, +1);
    test::row_below(legionaries, gants.models.front(), 4.0f);
    const UnitId shooter = legionaries.id;
    const UnitId target = gants.id;
    start_game_paced(gs);
    lt::drive(gs, [](const GameState& g) { return lt::deciding<decision::Shoot>(g, Side::A); });
    ASSERT_TRUE(lt::deciding<decision::Shoot>(gs, Side::A));
    gs.command_points = {1, 1};

    std::optional<GameAction> use;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->unit == shooter && stratagem_label(gs, u->stratagem) == "LET THE GALAXY BURN") use = a;
    }
    ASSERT_TRUE(use.has_value());
    const Model& flamer = test::model_of(*gs.find_unit(shooter), "Legionary w/ other weapon");
    const auto weapon = static_cast<std::uint32_t>(test::weapon_index(flamer, "Flamer"));
    const GameAction shoot =
        action::Shoot{shooter, ShootingType::Normal, {ShotDeclaration{flamer.id, weapon, 0, target}}};
    const GameState before = gs;
    const std::vector<client::AttackForecast> plain = ai::forecast_attack(gs, shoot);
    const std::vector<client::AttackForecast> gained = ai::forecast_attack_with(gs, *use, shoot);
    EXPECT_EQ(gs, before);
    ASSERT_EQ(plain.size(), 1u);
    ASSERT_EQ(gained.size(), 1u);
    EXPECT_EQ(gained.front().target, target);
    EXPECT_NEAR(gained.front().damage / plain.front().damage, 6.0 / 3.5, 0.01);

    gs.command_points = {0, 0};
    EXPECT_TRUE(ai::forecast_attack_with(gs, *use, shoot).empty());
}
