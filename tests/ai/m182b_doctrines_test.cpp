// M182b (D-202): the bot's answers to Combat Doctrines (D-180, D-195; normal/doctrines.hpp), with the rule_answers key on.
// The chooser's playouts make no move or charge, so a doctrine shows them nothing: the bot values each doctrine by what
// its blocks give the units it would be active for this turn (an Advance's shooting, a charge after an Advance, shooting
// and charging after Falling Back), uses one only where it is worth keeping no longer (each is once per battle), and
// chooses the doctrine worth the most.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "bot.hpp"
#include "bot_configs.hpp"
#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/record_effects.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "normal/doctrines.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "support/long_tail_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

// ---- the Space Marines' units (M182b's chooser fixtures) ----

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) out.all.push_back(catalogue_faction(root, e));
        return out;
    }();
    return f;
}

const Catalogue& catalogue(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f->loaded.data;
}

const std::string kSM = "imperium_space_marines";
const std::string kBA = "imperium_blood_angels";

std::string path_of(const std::string& name, const std::string& faction = kSM) {
    for (const CatalogueDatasheet& d : catalogue(faction).datasheets) {
        if (d.name == name && d.path) return *d.path;
    }
    throw DataError("no datasheet " + name);
}

// `sheet_defaults`: each model type's minimum with its datasheet's default weapons, not the list's default unit (the
// Captain since M181d, D-203: his list's default adds a power fist).
Json sm_unit(const std::string& name, const std::string& faction = kSM, bool sheet_defaults = false) {
    const std::string path = path_of(name, faction);
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(path), path);
    Json models = Json::array();
    if (!sheet_defaults && u && !u->models.empty() &&
        std::all_of(u->models.begin(), u->models.end(), [](const ArmyModelGroup& g) { return g.count > 0; })) {
        for (const ArmyModelGroup& g : u->models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    } else {  // no list building, or sheet_defaults: each model type's minimum with its default weapons
        const Json sheet = read_json_file(repo_root() / path);  // kept: the loop reads into it
        for (const Json& t : sheet.at("model_types")) {
            models.push_back({{"type", t.at("name")}, {"count", std::max(t.at("min").get<int>(), 1)}, {"weapons", t.at("default_weapons")}});
        }
    }
    return {{"unit_file", path},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", 20.0f}, {"anchor", "zone_front"}}}};
}

ArmyUnit army_unit(const Json& u) {
    ArmyUnit au;
    au.unit_file = u.at("unit_file").get<std::string>();
    for (const Json& m : u.at("models")) {
        au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                           m.at("weapons").get<std::vector<std::string>>()});
    }
    return au;
}

ArmyList sm_list(const std::vector<Json>& units, const std::string& faction = kSM) {
    const Catalogue& c = catalogue(faction);
    const std::string chaplain_path = path_of("Chaplain", faction);
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(chaplain_path), chaplain_path);
    if (!chaplain) throw DataError("no default Chaplain");
    ArmyList l{"M182b", faction, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{"Gladius Task Force"};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A's Space Marines unit `name` and ten Termagants, at side A's first window offering `rule` (in its Command phase,
// battle round 1; every earlier window declined) with the unit's row at the battlefield's west edge and the Termagants'
// first model's edge `gap` inches beyond its last model's, on one line across the battlefield; `engaged`: the Termagants
// in base contact instead.
struct DoctrineStart {
    GameState gs;
    UnitId unit;
    UnitId enemy;
    std::uint32_t record = 0;
};
DoctrineStart doctrine_start(const std::string& name, float gap, bool engaged = false,
                             const std::string& rule = "Combat Doctrines", const std::string& faction = kSM,
                             bool sheet_defaults = false) {
    const Json own = sm_unit(name, faction, sheet_defaults);
    Json scenario = small_battle({own}, {long_tail::termagants()});
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    add_army_rules(scenario, sm_list({own}, faction), tyranids_strike_force(), factions().all, factions().resolve);
    DoctrineStart out{build(scenario), {}, {}, 0};
    GameState& gs = out.gs;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.name == name) out.unit = u.id;
        if (u.side == Side::B) out.enemy = u.id;
    }
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == rule) out.record = i;
    }
    // The Chaplain far back, out of the way (its own doctrines are not what the tests read).
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.id != out.unit) row_at(u, 2.0f, 2.0f, +1);
    }
    Unit& mine = *gs.find_unit(out.unit);
    row_at(mine, 2.0f, 22.0f, +1);
    float right = 0.0f;
    for (const Model& m : mine.models) right = std::max(right, m.position.x + m.base.diameter_mm / 2.0f);
    Unit& them = *gs.find_unit(out.enemy);
    row_at(them, mm_to_inches(right) + (engaged ? 0.0f : gap), 22.0f, +1);
    gs.first_turn = Side::A;
    start_game_paced(gs);
    const std::uint32_t record = out.record;
    long_tail::drive(gs, [record](const GameState& g) {
        if (!g.pending || g.pending->side != Side::A || !std::holds_alternative<decision::UseStratagems>(g.pending->kind)) {
            return false;
        }
        for (const GameAction& a : legal_actions(g, Side::A)) {
            const auto* u = std::get_if<action::UseRule>(&a);
            if (u != nullptr && u->record == record) return true;
        }
        return false;
    });
    gs.command_points = {3, 3};
    return out;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    const ValidationResult v = validate_action(gs, gs.pending->side, a);
    EXPECT_TRUE(v.ok()) << v.reasons.front();
    return apply_action_paced(gs, gs.pending->side, a);
}

// The doctrine the bot chooses: its answers at the window and the doctrine step, as decide_doctrines gives them.
std::optional<std::string> doctrine_chosen(GameState gs, std::uint32_t record) {
    const wh40k::ai::normal::MoveWeights w;
    const std::optional<wh40k::ai::PolicyResult> use = wh40k::ai::normal::decide_doctrines(gs, Side::A, legal_actions(gs, Side::A), w);
    if (!use) return std::nullopt;
    const auto* u = std::get_if<action::UseRule>(&use->action);
    if (u == nullptr || u->record != record) return std::nullopt;
    paced(gs, use->action);
    if (!gs.pending || !std::holds_alternative<decision::ChooseRuleOption>(gs.pending->kind)) return std::nullopt;
    const std::optional<wh40k::ai::PolicyResult> pick = wh40k::ai::normal::decide_doctrines(gs, Side::A, legal_actions(gs, Side::A), w);
    if (!pick) return std::nullopt;
    const std::uint32_t option = std::get<action::ChooseRuleOption>(pick->action).option;
    const std::vector<DoctrineRef> doctrines = side_doctrines(*gs.army_rules, Side::A);
    return option < doctrines.size() ? std::optional<std::string>(doctrines[option].name) : std::nullopt;
}

}  // namespace

TEST(M182b_Doctrines, HeavyIntercessorsOutOfRangeTakeTheDevastatorDoctrineToAdvanceAndShoot) {
    // Heavy Bolt Rifles (30", [HEAVY], no [ASSAULT]), M5": 37" away, a Normal move leaves them out of range; an Advance
    // with the devastator doctrine's [ASSAULT] brings them in.
    DoctrineStart s = doctrine_start("Heavy Intercessor Squad", 37.0f);
    EXPECT_EQ(doctrine_chosen(s.gs, s.record), std::optional<std::string>("devastator"));
}

TEST(M182b_Doctrines, AssaultIntercessorsTakeTheAssaultDoctrineToChargeAfterAdvancing) {
    // 15" away: a charge after a Normal move needs a 9; after an Advance (allowed by the assault doctrine) far less.
    DoctrineStart s = doctrine_start("Assault Intercessor Squad", 15.0f);
    EXPECT_EQ(doctrine_chosen(s.gs, s.record), std::optional<std::string>("assault"));
}

TEST(M182b_Doctrines, EngagedIntercessorsTakeTheTacticalDoctrineToFallBackShootAndCharge) {
    DoctrineStart s = doctrine_start("Intercessor Squad", 0.0f, true);
    ASSERT_FALSE(engaged_enemy_units(s.gs, *s.gs.find_unit(s.unit)).empty());
    EXPECT_EQ(doctrine_chosen(s.gs, s.record), std::optional<std::string>("tactical"));
}

TEST(M182b_Doctrines, NoDoctrineIsUsedWhereNoneHelpsThisTurn) {
    // 41" away: neither an Advance's shooting nor a charge reaches; the doctrines are kept for a turn they help.
    DoctrineStart s = doctrine_start("Assault Intercessor Squad", 41.0f);
    EXPECT_FALSE(doctrine_chosen(s.gs, s.record).has_value());
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice c = bot.decide(s.gs, Side::A);
    const auto* u = std::get_if<action::UseRule>(&c.action);
    EXPECT_FALSE(u != nullptr && u->record == s.record) << c.reason;
}

TEST(M182b_Doctrines, TheBotUsesTheDoctrineAndChoosesItWithTheKeyOn) {
    DoctrineStart s = doctrine_start("Heavy Intercessor Squad", 37.0f);
    GameState& gs = s.gs;
    wh40k::ai::Bot bot;
    const wh40k::ai::BotChoice use = bot.decide(gs, Side::A);
    const auto* u = std::get_if<action::UseRule>(&use.action);
    ASSERT_TRUE(u != nullptr && u->record == s.record) << use.reason;
    EXPECT_NE(use.reason.find("D-202"), std::string::npos) << use.reason;
    paced(gs, use.action);
    ASSERT_TRUE(std::holds_alternative<decision::ChooseRuleOption>(gs.pending->kind));
    const wh40k::ai::BotChoice pick = bot.decide(gs, Side::A);
    paced(gs, pick.action);
    EXPECT_TRUE(doctrine_active(gs, *gs.find_unit(s.unit), "devastator")) << pick.reason;
    EXPECT_EQ(doctrine_selections(gs, Side::A, "devastator"), 1);  // CD2: counted for the battle
}

TEST(M182b_Doctrines, WithTheKeyOffTheDoctrinesAreAnsweredAsBefore) {
    DoctrineStart s = doctrine_start("Heavy Intercessor Squad", 37.0f);
    wh40k::ai::Bot bot(without_m182b());
    const wh40k::ai::BotChoice c = bot.decide(s.gs, Side::A);
    EXPECT_EQ(c.reason.find("D-202"), std::string::npos) << c.reason;
}

TEST(M182b_Doctrines, AnEngagedCaptainUsesStrategicAcumenForTheTacticalDoctrine) {
    // Strategic Acumen (a Captain's, D-195): a doctrine for its own unit, not counted against once per battle, so used
    // whenever it gains anything: engaged, the tactical doctrine lets the Captain (with his bolt weapons alone) fall
    // back, shoot and charge.
    DoctrineStart s = doctrine_start("Captain", 0.0f, true, "Strategic Acumen", kSM, true);
    ASSERT_FALSE(engaged_enemy_units(s.gs, *s.gs.find_unit(s.unit)).empty());
    EXPECT_EQ(doctrine_chosen(s.gs, s.record), std::optional<std::string>("tactical"));
}

TEST(M182b_Doctrines, MephistonsPsychicDoctrineIsLeftToTheChooser) {
    // Chief Librarian (Psyker level 3): a psychic ability whose roll battle-shocks Mephiston on a 1 before the assault
    // doctrine. The doctrines' worth doesn't see that cost, so the use stays the chooser's (D-202 section 2b).
    DoctrineStart s = doctrine_start("Chief Librarian Mephiston", 15.0f, false, "Chief Librarian (Psyker level 3)", kBA);
    const std::vector<GameAction> legal = legal_actions(s.gs, Side::A);
    bool offered = false;
    for (const GameAction& a : legal) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u == nullptr || u->record != s.record) continue;
        offered = true;
        EXPECT_FALSE(wh40k::ai::normal::is_doctrine_answer(s.gs, a));
    }
    ASSERT_TRUE(offered);
    const wh40k::ai::normal::MoveWeights w;
    const std::optional<wh40k::ai::PolicyResult> r = wh40k::ai::normal::decide_doctrines(s.gs, Side::A, legal, w);
    const auto* used = r ? std::get_if<action::UseRule>(&r->action) : nullptr;
    EXPECT_FALSE(used != nullptr && used->record == s.record);
}
