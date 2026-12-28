// M214 (D-245): the bot's waiting time, in core. Each shortcut gives exactly the answer it stands for: the records' index
// is a plain reading of the records and no query misses an effect through it; the memos of lines of sight and contact
// spots give what the geometry gives; "within X\"" by the bounding circles first is the distance's; and none of it is
// part of a game's state.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/geometry/visibility.hpp"
#include "core/geometry/within_range.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/terrain.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/json.hpp"
#include "core/state/record_index.hpp"
#include "core/state/state_memos.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/oval_brute_force.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::in;
using wh40k::test::repo_root;
using wh40k::test::oval::Rng;

namespace {

// `look(state)` at the start and after every step of a saved replay.
template <typename Look>
void each_state(const std::string& file, Look look) {
    const Replay replay = with_roll_steps(load_replay(repo_root() / "tests" / "replays" / file), repo_root());
    GameState gs = replay_initial_state(replay, repo_root());
    if (gs.flow.stage == Stage::NotStarted) start_game_paced(gs);
    look(gs);
    for (const ReplayStep& s : replay.steps) {
        ASSERT_TRUE(validate_action(gs, s.side, s.action).ok()) << file;
        apply_action_paced(gs, s.side, s.action);
        look(gs);
    }
}

// Small games with army rules on, of different factions, phases and records.
const std::vector<std::string>& army_rules_replays() {
    static const std::vector<std::string> files{
        "m151_army_rules.json",        "m162_marks_of_chaos.json",   "m163_chaos_cult.json",
        "m164_unholy_bloodshed.json",  "m165_swarming_masses.json",  "m166_harpooned.json",
        "m167_searing_flames.json",    "m168_malign_sacrifice.json", "m168b_seed_spore_mines.json",
        "m181_devout_push.json",       "m181b_primarch.json",        "m207_orders.json",
        "m208_hasty_extraction.json",  "m209_tremor_quake.json",     "m210_long_tail.json"};
    return files;
}

// The state with an index that claims every kind of block of every effect: a query then reads all of them, as before
// M214. (The index is private to the Shared value, so the copy just made is changed in place.)
GameState reading_everything(const GameState& gs) {
    GameState out = gs;
    out.army_rules = ArmyRulesState(*gs.army_rules);
    auto& index = const_cast<RecordIndex&>(out.army_rules->index);
    BlockKinds all;
    all.set();
    for (PassiveEffect& p : index.passive) p.kinds = all;
    for (std::vector<BlockKinds>& effects : index.kinds) std::fill(effects.begin(), effects.end(), all);
    index.passive_kinds = all;
    return out;
}

GameState remembering(const GameState& gs, const std::shared_ptr<SightMemo>& memo) {
    GameState out = gs;
    out.memos.sight = memo;
    return out;
}

struct Scene {
    PosedModel from;
    PosedModel to;
    std::vector<PosedModel> blockers;
};

PosedModel random_model(Rng& r, std::uint32_t id, double oval_share) {
    static const Base kBases[] = {Base{BaseShape::Round, 28.5f, 0.0f}, Base{BaseShape::Round, 32.0f, 0.0f},
                                  Base{BaseShape::Round, 60.0f, 0.0f}, Base{BaseShape::Oval, 92.0f, 120.0f},
                                  Base{BaseShape::Oval, 25.0f, 75.0f}};
    const Base& b = r.chance(oval_share) ? kBases[3 + r.next() % 2] : kBases[r.next() % 3];
    return PosedModel{ModelId{id}, Position{r.uniform_f(0, in(24)), r.uniform_f(0, in(24))}, b, r.uniform_f(-180, 180)};
}

Scene random_scene(Rng& r, double oval_share) {
    Scene s{random_model(r, 1, oval_share), random_model(r, 2, oval_share), {}};
    const std::size_t n = r.next() % 14;
    for (std::size_t i = 0; i < n; ++i) s.blockers.push_back(random_model(r, static_cast<std::uint32_t>(10 + i), oval_share));
    return s;
}

}  // namespace

// ---- the records' index ----

TEST(D245_RecordIndex, IsAPlainReadingOfTheRecordsAndAttachments) {
    std::size_t effects = 0;
    for (const std::string& file : army_rules_replays()) {
        const Replay replay = load_replay(repo_root() / "tests" / "replays" / file);
        const GameState gs = replay_initial_state(replay, repo_root());
        ASSERT_TRUE(gs.army_rules) << file;
        const ArmyRulesState& ar = *gs.army_rules;
        const RecordIndex& index = ar.index;
        ASSERT_TRUE(index.built) << file;
        std::size_t next = 0;
        for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
            const RuleRecord& r = ar.records[ri];
            ASSERT_EQ(index.kinds[ri].size(), r.effects.size());
            for (std::uint32_t ei = 0; ei < r.effects.size(); ++ei) {
                for (std::size_t k = 0; k < index.kinds[ri][ei].size(); ++k) {
                    const auto& blocks = r.effects[ei].blocks;
                    EXPECT_EQ(index.kinds[ri][ei].test(k),
                              std::any_of(blocks.begin(), blocks.end(), [k](const RecordBlock& b) { return b.index() == k; }));
                }
            }
            for (const Side side : {Side::A, Side::B}) {
                std::vector<std::uint32_t> attached;
                for (std::uint32_t ai = 0; ai < ar.attachments.size(); ++ai) {
                    if (ar.attachments[ai].record == ri && ar.attachments[ai].side == side) attached.push_back(ai);
                }
                const auto got = index.attached_to(ri, side);
                EXPECT_EQ(std::vector<std::uint32_t>(got.begin(), got.end()), attached) << file << " record " << ri;
                if (attached.empty() || r.stratagem) continue;
                for (std::uint32_t ei = 0; ei < r.effects.size(); ++ei) {
                    if (r.effects[ei].trigger) continue;
                    ASSERT_LT(next, index.passive.size());
                    const PassiveEffect& p = index.passive[next++];
                    EXPECT_EQ(p.record, ri);
                    EXPECT_EQ(p.effect, ei);
                    EXPECT_EQ(p.side, side);
                    EXPECT_EQ(p.kinds, index.kinds[ri][ei]);
                }
            }
        }
        EXPECT_EQ(next, index.passive.size()) << file;
        effects += next;
    }
    EXPECT_GT(effects, 100u);
}

TEST(D245_RecordIndex, NoQueryMissesAnEffectThroughIt) {
    std::size_t asked = 0;
    std::size_t granted = 0;
    for (const std::string& file : army_rules_replays()) {
        each_state(file, [&](const GameState& gs) {
            const GameState plain = reading_everything(gs);
            if (gs.pending) {
                ASSERT_EQ(legal_actions(gs, gs.pending->side), legal_actions(plain, plain.pending->side)) << file;
            }
            for (std::size_t ui = 0; ui < gs.units.size(); ++ui) {
                const Unit& u = gs.units[ui];
                const Unit& v = plain.units[ui];
                if (u.models.empty()) continue;
                // One model of each kind is enough: the queries read the unit, the kind and the weapon.
                for (std::size_t mi = 0; mi < u.models.size(); ++mi) {
                    const Model& m = u.models[mi];
                    if (mi > 0 && m.type_name == u.models[mi - 1].type_name) continue;
                    const Model& n = v.models[mi];
                    ASSERT_EQ(move_mm(gs, u, m), move_mm(plain, v, n));
                    ASSERT_EQ(toughness(gs, u, m), toughness(plain, v, n));
                    ASSERT_EQ(save_characteristic(gs, u, m), save_characteristic(plain, v, n));
                    ASSERT_EQ(invuln_save_characteristic(gs, u, m), invuln_save_characteristic(plain, v, n));
                    ASSERT_EQ(leadership_characteristic(gs, u, m), leadership_characteristic(plain, v, n));
                    ASSERT_EQ(objective_control_characteristic(gs, u, m), objective_control_characteristic(plain, v, n));
                    for (const Weapon& w : m.weapons) {
                        for (const WeaponProfile& p : w.profiles) {
                            const WeaponAbilities held = weapon_abilities(gs, u, m, p);
                            const WeaponAbilities read = weapon_abilities(plain, v, n, p);
                            const auto a = held.granted();
                            const auto b = read.granted();
                            ASSERT_EQ(a.size(), b.size());
                            for (std::size_t i = 0; i < a.size(); ++i) ASSERT_EQ(a[i].ability, b[i].ability);
                            granted += a.size();
                            for (std::size_t ti = 0; ti < gs.units.size(); ++ti) {
                                if (gs.units[ti].side == u.side || gs.units[ti].models.empty()) continue;
                                const RecordAttackEffects x = record_attack_effects(gs, u, m, p, gs.units[ti]);
                                const RecordAttackEffects y = record_attack_effects(plain, v, n, p, plain.units[ti]);
                                ASSERT_EQ(x.granted, y.granted) << file;
                                ASSERT_EQ(x.modifiers, y.modifiers) << file;
                                ASSERT_EQ(x.ignore, y.ignore) << file;
                                ASSERT_EQ(x.critical_hit_on, y.critical_hit_on) << file;
                                ASSERT_EQ(x.critical_wound_on, y.critical_wound_on) << file;
                                ASSERT_EQ(x.roll_rules, y.roll_rules) << file;
                                ASSERT_EQ(x.removed, y.removed) << file;
                                ASSERT_EQ(x.critical_wound_ap, y.critical_wound_ap) << file;
                                ++asked;
                            }
                        }
                    }
                }
            }
        });
    }
    EXPECT_GT(asked, 1000u);
    EXPECT_GT(granted, 0u);
}

TEST(D245_RecordIndex, IsNoPartOfTheStateAndIsBuiltOnLoading) {
    const Replay replay = load_replay(repo_root() / "tests" / "replays" / "m207_orders.json");
    const GameState gs = replay_initial_state(replay, repo_root());
    ArmyRulesState bare = *gs.army_rules;
    bare.index = RecordIndex{};
    EXPECT_TRUE(bare == *gs.army_rules);
    const GameState loaded = Json(gs).get<GameState>();
    EXPECT_TRUE(loaded == gs);
    ASSERT_TRUE(loaded.army_rules->index.built);
    EXPECT_EQ(loaded.army_rules->index.passive.size(), gs.army_rules->index.passive.size());
    // Records changed (a rule that adds a unit in play changes its own copy): the index is the new records'.
    ArmyRulesState fewer = *gs.army_rules;
    fewer.attachments.clear();
    GameState changed = gs;
    changed.army_rules = std::move(fewer);
    EXPECT_TRUE(changed.army_rules->index.passive.empty());
    EXPECT_FALSE(gs.army_rules->index.passive.empty());
}

// ---- lines of sight (06.01, 13.08, 13.10) ----

TEST(D245_SightMemo, GivesTheGeometrysAnswersPastModelsAndTerrain) {
    Rng r(24501);
    // Sets of terrain footprints, named by their mask as TerrainView names the areas between two models.
    std::vector<std::vector<TerrainShape>> sets(4);
    for (std::size_t k = 1; k < sets.size(); ++k) {
        for (int i = 0; i < 3; ++i) {
            const float x = r.uniform_f(in(3), in(18));
            const float y = r.uniform_f(in(3), in(18));
            sets[k].push_back(i == 0 ? circle_shape(Position{x, y}, in(2.5f))
                                     : polygon_shape({Position{x, y}, Position{x + in(4), y}, Position{x + in(4), y + in(0.5f)},
                                                      Position{x, y + in(0.5f)}}));
        }
    }
    SightMemo memo({});
    int seen = 0;
    int blocked = 0;
    for (int i = 0; i < 1200; ++i) {
        // A third all round, a third mixed, a third with an oval only among the blockers, near or far.
        Scene s = random_scene(r, i % 3 == 1 ? 0.4 : 0.0);
        if (i % 3 == 2) s.blockers.push_back(random_model(r, 99, 1.0));
        const std::size_t set = r.next() % sets.size();
        std::vector<const TerrainShape*> shapes;
        for (const TerrainShape& t : sets[set]) shapes.push_back(&t);
        const auto mask = static_cast<std::uint32_t>(set);
        const bool expected = has_line_of_sight(s.from, s.to, s.blockers, shapes);
        const bool models_only = has_line_of_sight(s.from, s.to, s.blockers);
        const bool all = fully_visible_past(s.from, s.to, shapes);
        for (int again = 0; again < 2; ++again) {
            ASSERT_EQ(memo.line_of_sight(s.from, s.to, s.blockers, mask, shapes), expected) << i;
            ASSERT_EQ(memo.line_of_sight(s.from, s.to, s.blockers, mask, {}), models_only) << i;
            ASSERT_EQ(memo.fully_visible(s.from, s.to, SightMemo::Past::CoverBlockers, mask, shapes), all) << i;
        }
        (expected ? seen : blocked) += 1;
    }
    EXPECT_GT(seen, 100);
    EXPECT_GT(blocked, 100);
    EXPECT_GT(memo.hits(), 1000u);
}

TEST(D245_SightMemo, ABlockerMovedAwayIsAnotherQuestionAndAFarOneIsNot) {
    const Base round{BaseShape::Round, 32.0f, 0.0f};
    const PosedModel from{ModelId{1}, Position{0, 0}, round, 0.0f};
    const PosedModel to{ModelId{2}, Position{0, in(20)}, round, 0.0f};
    std::vector<PosedModel> blockers{{ModelId{3}, Position{0, in(10)}, Base{BaseShape::Oval, 92.0f, 120.0f}, 90.0f}};
    SightMemo memo({});
    EXPECT_FALSE(memo.line_of_sight(from, to, blockers, 0, {}));
    EXPECT_EQ(memo.size(), 1u);
    // Another model far off the line changes nothing: the same question.
    blockers.push_back(PosedModel{ModelId{4}, Position{in(20), in(10)}, round, 0.0f});
    EXPECT_FALSE(memo.line_of_sight(from, to, blockers, 0, {}));
    EXPECT_EQ(memo.size(), 1u);
    EXPECT_EQ(memo.hits(), 1u);
    // The blocker aside, near enough to matter: asked again. Destroyed: nothing in the way.
    blockers[0].position.x = in(3);
    EXPECT_TRUE(memo.line_of_sight(from, to, blockers, 0, {}));
    EXPECT_EQ(memo.hits(), 1u);
    blockers.erase(blockers.begin());
    EXPECT_TRUE(memo.line_of_sight(from, to, blockers, 0, {}));
}

// A bot's game on a terrain battlefield (13): every query that reads the lines of sight gives the same with a memo as
// without, whoever moved or was destroyed since it was filled.
TEST(D245_SightMemo, EveryQueryOfAGameGivesTheSameWithOneAsWithout) {
    std::shared_ptr<SightMemo> memo;
    std::size_t step = 0;
    std::size_t asked = 0;
    each_state("m134_mission_pack_bot_game.json", [&](const GameState& gs) {
        if (++step % 23 != 0 || gs.units.empty()) return;
        if (!memo) memo = std::make_shared<SightMemo>(gs.terrain);
        const GameState with = remembering(gs, memo);
        ASSERT_TRUE(with == gs);
        ASSERT_EQ(Json(with), Json(gs));
        for (const Unit& u : gs.units) {
            if (u.models.empty()) continue;
            const Model& m = u.models.front();
            for (const Unit& t : gs.units) {
                if (t.side == u.side || t.models.empty()) continue;
                ASSERT_EQ(unit_visible_to_model(with, m, t), unit_visible_to_model(gs, m, t)) << step;
                ASSERT_EQ(benefit_of_cover(with, m, t), benefit_of_cover(gs, m, t)) << step;
                ASSERT_EQ(visibility_problem(with, m, t).text, visibility_problem(gs, m, t).text) << step;
                ++asked;
            }
            if (u.id.v % 4 == step % 4) {
                ASSERT_EQ(shot_options(with, u, ShootingType::Normal), shot_options(gs, u, ShootingType::Normal)) << step;
            }
        }
    });
    EXPECT_GT(asked, 1000u);
    ASSERT_TRUE(memo);
    EXPECT_GT(memo->hits(), memo->size());
}

// ---- within a distance (D-009) ----

TEST(D245_Within, TheBoundingCirclesGiveTheDistancesAnswer) {
    Rng r(24502);
    int yes = 0;
    int no = 0;
    for (int i = 0; i < 6000; ++i) {
        const BasePose a = random_model(r, 1, 0.5).pose();
        const BasePose b = random_model(r, 2, 0.5).pose();
        const float gap = base_distance(a, b);
        // Ranges round the distance itself (the edge of D-009's tolerance), and the rules' own.
        const float ranges[] = {gap,           gap - 0.5f * EPS_MM, gap - 2.0f * EPS_MM, gap + EPS_MM,
                                0.0f,          in(1),               in(2),               in(9),
                                in(24),        r.uniform_f(0, in(20))};
        for (const float range : ranges) {
            ASSERT_EQ(bases_within(a, b, range), within(gap, range)) << i << ": " << gap << " against " << range;
            (within(gap, range) ? yes : no) += 1;
        }
        // Surely farther: never of a distance that is as near.
        const float best = r.uniform_f(0, in(12));
        if (surely_farther(a, b, best)) {
            ASSERT_GT(gap, best);
        }
    }
    EXPECT_GT(yes, 1000);
    EXPECT_GT(no, 1000);
}
