// M181b (D-199): batch 4.3's long tail, part 2 (the coordinator's ruling of 2026-12-25 splits D-178's "M181" into M181,
// M181b and M181c). The heavy texts, each tested as AR_<Rule>: Combat Embarkation (both Repulsors), Miraculous Savior,
// Primarch of the First Legion, Acrobatic Escape, Old Greymanes, Let Loose the Wolves, Captain of the Honour Guard and
// Assigned Agents' DEDICATED TRANSPORT clause, with D-192's known limits (W1-W3, Death Begets Vengeance's enemy TARGET)
// and four keys M178 left without their record. The forms they needed (D-199): a charge target embarking and the charge's
// targets selected again (F1), a repositioned unit's arrival in its next Movement phase, forced or not (F2), a Fall Back
// move of up to D6" (F3), a unit from Reserves set up engaged with the selected unit (F4), a choice of up to N options
// (F5), an enemy unit as a stratagem's TARGET (F6), a unit split in two when mustering (LS1) and a Leader the army makes
// Support (LS2).

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/attachment.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/engine/movement.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/oval.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/transports.hpp"
#include "core/state/triggered_rules.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::build;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::repo_root;
using wh40k::test::row_at;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
using Json = nlohmann::json;

namespace {

// ---- the factions: every catalogue's ----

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

const Faction& faction(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f;
}
const Catalogue& catalogue(const std::string& id) { return *faction(id).loaded.data; }

const std::string kSM = "imperium_space_marines";
const std::string kBT = "imperium_black_templars";
const std::string kBA = "imperium_blood_angels";
const std::string kDA = "imperium_dark_angels";
const std::string kSW = "imperium_space_wolves";
const std::string kUM = "imperium_ultramarines";

// The catalogue's default unit of the datasheet at `path`, as a scenario unit (a row at `x`).
Json default_json(const std::string& path, float x) {
    const std::optional<ArmyUnit> u = default_unit(factions().resolve(path), path);
    Json models = Json::array();
    if (u && !u->models.empty()) {
        for (const ArmyModelGroup& g : u->models) models.push_back({{"type", g.type}, {"count", g.count}, {"weapons", g.weapons}});
    } else {
        const Json sheet = read_json_file(repo_root() / path);
        for (const Json& t : sheet.at("model_types")) {
            const int count = std::max(t.at("min").get<int>(), 1);
            models.push_back({{"type", t.at("name")}, {"count", count}, {"weapons", t.at("default_weapons")}});
        }
    }
    return {{"unit_file", path},
            {"models", models},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", x}, {"anchor", "zone_front"}}}};
}

// The chapter catalogue's default unit of the datasheet named `name` (an allied one too).
// (A hidden entry of the same name comes first in some catalogues: Marneus Calgar's in the Ultramarines'.)
std::string path_of(const std::string& name, const std::string& chapter) {
    for (const CatalogueDatasheet& d : catalogue(chapter).datasheets) {
        if (d.name == name && d.path) return *d.path;
    }
    throw DataError("no datasheet " + name + " in " + chapter);
}
Json unit_of(const std::string& name, const std::string& chapter, float x = 20.0f) {
    return default_json(path_of(name, chapter), x);
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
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

// A Strike Force roster of `detachment` in the chapter's catalogue: a Chaplain (the Warlord) and the scenario's own
// units, so the inventory lists the detachment's rules and the units' datasheets' rules (D-147).
ArmyList list_for(const std::string& chapter, const std::string& detachment, const std::vector<Json>& units) {
    const Catalogue& c = catalogue(chapter);
    const std::string chaplain_path = path_of("Chaplain", chapter);
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(chaplain_path), chaplain_path);
    if (!chaplain) throw DataError("no default Chaplain (" + chaplain_path + ")");
    ArmyList l{"M181b", chapter, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) l.units.push_back(army_unit(u));
    return l;
}

// Side A the chapter's units (army rules on), side B the stock Tyranids' units `b`.
Json battle_json(const std::string& chapter, const std::string& detachment, const std::vector<Json>& a,
                 const std::vector<Json>& b = {termagants()}) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    wh40k::core::add_army_rules(scenario, list_for(chapter, detachment, a), tyranids_strike_force(), factions().all,
                                factions().resolve);
    return scenario;
}
GameState battle(const std::string& chapter, const std::string& detachment, const std::vector<Json>& a,
                 const std::vector<Json>& b = {termagants()}) {
    return build(battle_json(chapter, detachment, a, b));
}

// ---- the records ----

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name || record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

// A record of the milestone, by "<catalogue>/<file>" under data/rules/imperium_<catalogue>/.
Json record_json(const std::string& path) {
    return read_json_file(repo_root() / "data/rules" / ("imperium_" + path + ".json"));
}
RuleRecord parsed(const std::string& path) { return parse_rule_record(record_json(path), path); }

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

GameState at(GameState gs, Stage stage, Side turn, int round = 1) {
    gs.flow.stage = stage;
    gs.flow.battle_round = round;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

std::string weapon_named(const Model& m, WeaponKind kind) {
    for (const Weapon& w : m.weapons) {
        if (w.kind == kind) return w.name;
    }
    throw std::logic_error("no weapon of that kind");
}

// ---- paced play ----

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
    return wh40k::test::neutral_action(gs);
}

template <typename Stop>
void drive(GameState& gs, Stop stop, int guard = 800) {
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) apply_action_paced(gs, decider(gs), neutral(gs));
    ASSERT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
    const ValidationResult v = validate_action(gs, gs.pending->side, a);
    EXPECT_TRUE(v.ok()) << (v.ok() ? std::string() : v.reasons.front());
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

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

// The UseRule that uses effect `effect` of record `record` now (a triggered rule's window), if offered.
std::optional<action::UseRule> rule_offer(const GameState& gs, Side side, std::uint32_t record, std::uint32_t effect) {
    if (!gs.pending || gs.pending->side != side) return std::nullopt;
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseRule>(&a);
        if (u != nullptr && u->record == record && u->effect == effect) return *u;
    }
    return std::nullopt;
}

// The side's unit `id` wherever it is (on the battlefield, in reserves, embarked).
const Unit& anywhere(const GameState& gs, UnitId id) {
    const Unit* u = find_unit_anywhere(gs, id);
    if (u == nullptr) throw std::logic_error("no unit " + std::to_string(id.v));
    return *u;
}

bool in_reserves(const GameState& gs, UnitId id) {
    return std::any_of(gs.reserves.begin(), gs.reserves.end(), [id](const Unit& u) { return u.id == id; });
}

float gap_in(const GameState& gs, UnitId a, UnitId b) {
    float best = 1e9f;
    for (const Model& x : gs.find_unit(a)->models) {
        for (const Model& y : gs.find_unit(b)->models) best = std::min(best, base_distance(pose_of(x), pose_of(y)));
    }
    return best / MM_PER_INCH;
}

// The 14 records of M181b and the rewritten Death Begets Vengeance.
const std::vector<std::string>& m181b_files() {
    static const std::vector<std::string> files{
        "agents_of_the_imperium/acrobatic_escape",   "black_templars/combat_embarkation",
        "blood_angels/death_begets_vengeance",       "blood_angels/miraculous_savior",
        "dark_angels/primarch_of_the_first_legion",  "dark_angels/the_emperors_shield",
        "iron_hands/iron_father",                    "space_marines/assigned_agents",
        "space_marines/combat_embarkation",          "space_wolves/healing_balms",
        "space_wolves/legendary_tenacity",           "space_wolves/let_loose_the_wolves",
        "space_wolves/old_greymanes",                "ultramarines/captain_of_the_honour_guard"};
    return files;
}

// A survey row's name as the report's key spells it: one space where BSData has two, and the typographic apostrophe
// (U+2019) as the survey's ASCII one.
std::string spaced(const std::string& name) {
    std::string out;
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (name.compare(i, 3, "\xE2\x80\x99") == 0) {
            out += '\'';
            i += 2;
            continue;
        }
        const char c = name[i];
        if (c != ' ' || out.empty() || out.back() != ' ') out += c;
    }
    return out;
}

// The report's statuses of the Space Marines catalogues' rules named `name`, each "hash|status".
std::set<std::string> report_statuses(const std::string& name) {
    static const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::set<std::string> out;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue").get<std::string>().find("/imperium_") == std::string::npos) continue;
        for (const Json& r : entry.at("rules")) {
            if (spaced(r.at("key").value("name", std::string())) == name) out.insert(r.at("status").get<std::string>());
        }
    }
    return out;
}

}  // namespace

// ==== The survey ====

// The survey's nine M181b rows (Combat Embarkation's two keys are one name) and the four keys M178 left: each applied.
TEST(D199_Survey, TheSurveysM181bRowsAndTheKeysM178LeftAreApplied) {
    const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch43_survey.json");
    std::set<std::string> names;
    for (const Json& row : survey.at("rows")) {
        if (row.at("record") != "M181") continue;
        const std::string name = row.at("name").get<std::string>();
        if (name == "Death Vision of Sanguinius" || name == "Master of Wolves" || name == "Dead-shot" ||
            name == "Spy Network" || name == "Selfless Protector") {
            continue;  // M181's (D-198)
        }
        names.insert(spaced(name));
    }
    EXPECT_EQ(names, (std::set<std::string>{"Acrobatic Escape", "Assigned Agents", "Captain of the Honour Guard",
                                            "Combat Embarkation", "Let Loose the Wolves", "Miraculous Savior",
                                            "Old Greymanes", "Primarch of the First Legion"}));
    for (const std::string& n : names) {
        SCOPED_TRACE(n);
        // D-153: a record with a hand-written block is "hand_written" (Assigned Agents' "muster_listed").
        EXPECT_EQ(report_statuses(n), std::set<std::string>{n == "Assigned Agents" ? "hand_written" : "record"});
    }
    for (const char* n : {"The Emperor's Shield", "Legendary Tenacity", "Iron Father", "Healing Balms"}) {
        SCOPED_TRACE(n);
        EXPECT_EQ(report_statuses(n), std::set<std::string>{"record"});
    }
}

TEST(D199_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    for (const std::string& file : m181b_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const RuleRecord r = parse_rule_record(j, file);
        EXPECT_EQ(Json(r), j);
    }
}

// The four keys M178 left: the same text as a shared ability already written (the same hash), so the same effects.
TEST(D199_Survey, TheKeysM178LeftCopyTheSharedRecordsOfTheirText) {
    const std::vector<std::pair<std::string, std::string>> copies{
        {"dark_angels/the_emperors_shield", "space_marines/duty_eternal"},
        {"space_wolves/legendary_tenacity", "space_marines/duty_eternal"},
        {"iron_hands/iron_father", "space_marines/techmarine"},
        {"space_wolves/healing_balms", "space_marines/narthecium"}};
    for (const auto& [mine, theirs] : copies) {
        SCOPED_TRACE(mine);
        const Json a = record_json(mine);
        const Json b = record_json(theirs);
        EXPECT_EQ(a.at("source").at("hash"), b.at("source").at("hash"));
        EXPECT_EQ(a.at("effects"), b.at("effects"));
    }
}

// ==== F1: Combat Embarkation ====

namespace {

// Side A: a Repulsor at (30", 24") with an Intercessor Squad in a row 1" south of it (every model within 3"), side B's
// Termagants about 5" south of the squad; side B's Charge phase of battle round 2, its Charge decision.
struct Embarkation {
    GameState gs;
    UnitId repulsor;
    UnitId squad;
    UnitId gants;
    std::uint32_t record = 0;
};
Embarkation embarkation(const std::string& chapter, const std::string& detachment) {
    Embarkation e;
    e.gs = battle(chapter, detachment, {unit_of("Repulsor", chapter, 30), unit_of("Intercessor Squad", chapter, 10)});
    e.repulsor = unit_with(e.gs, Side::A, "Repulsor").id;
    e.squad = unit_with(e.gs, Side::A, "Intercessor Sergeant").id;
    e.gants = unit_with(e.gs, Side::B, "Termagants").id;
    e.record = record_index(e.gs, "Combat Embarkation");
    Model& rep = e.gs.find_unit(e.repulsor)->models.front();
    rep.position = Position{in(30.0f), in(24.0f), 0.0f};
    const float squad_y = 24.0f - rep.base.diameter_mm / 2.0f / MM_PER_INCH - 1.0f - 16.0f / MM_PER_INCH;
    row_at(*e.gs.find_unit(e.squad), 25.85f, squad_y, -1);
    row_at(*e.gs.find_unit(e.gants), 25.0f, squad_y - 5.5f, -1);
    e.gs = at(e.gs, Stage::Charge, Side::B, 2);
    e.gs.pending = compute_decision(e.gs);
    return e;
}

// Side B declares the Termagants' charge, rolls 12 (every other window declined) and selects `targets`.
void charge_at(Embarkation& e, const std::vector<UnitId>& targets) {
    paced(e.gs, action::DeclareCharge{e.gants});
    for (int i = 0; i < 20 && !deciding<decision::SelectChargeTargets>(e.gs, Side::B); ++i) {
        if (roll_pending(e.gs)) {
            roll(e.gs, {6, 6});
        } else {
            paced(e.gs, neutral(e.gs));
        }
    }
    ASSERT_TRUE(deciding<decision::SelectChargeTargets>(e.gs, Side::B)) << describe(e.gs, *e.gs.pending);
    paced(e.gs, action::StartChargeMove{e.gants, targets});
}

}  // namespace

TEST(AR_CombatEmbarkation, TheBothRepulsorsRecordsSelectAChargeTargetThatEmbarks) {
    const RuleRecord r = parsed("space_marines/combat_embarkation");
    EXPECT_EQ(record_json("black_templars/combat_embarkation").at("effects"), record_json("space_marines/combat_embarkation").at("effects"));
    const RecordEffect& e = r.effects.front();
    ASSERT_TRUE(e.trigger.has_value());
    EXPECT_EQ(e.trigger->on.front(), RecordTrigger::SelectsChargeTargets);
    const auto& sel = std::get<RecordSelect>(e.steps.at(0));
    EXPECT_TRUE(sel.charge_targets);
    EXPECT_TRUE(sel.embark);
    const auto& em = std::get<RecordEmbarkStep>(e.steps.at(1));
    EXPECT_TRUE(em.selected);
    EXPECT_TRUE(em.new_charge_targets);
    // The forms' bounds.
    Json bad = record_json("space_marines/combat_embarkation");
    bad["effects"][0]["do"][1]["embark"]["wholly_within_in"] = 3;
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    bad = record_json("space_marines/combat_embarkation");
    bad["effects"][0]["do"][0]["select"]["units"]["side"] = "enemy";
    bad["effects"][0]["do"][0]["select"]["units"].erase("near");  // (D-164 refuses its engagement first)
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    bad = record_json("space_marines/combat_embarkation");
    bad["effects"][0]["do"][1]["embark"].erase("selected");
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
}

TEST(AR_CombatEmbarkation, AChargeTargetEmbarksAndTheChargerSelectsNewTargets) {
    Embarkation e = embarkation(kSM, "Gladius Task Force");
    ASSERT_FALSE(rule_embark_problem(e.gs, e.squad, e.repulsor, 0)) << *rule_embark_problem(e.gs, e.squad, e.repulsor, 0);
    charge_at(e, {e.squad});
    ASSERT_TRUE(deciding<decision::UseStratagems>(e.gs, Side::A)) << describe(e.gs, *e.gs.pending);
    const std::optional<action::UseRule> use = rule_offer(e.gs, Side::A, e.record, 0);
    ASSERT_TRUE(use.has_value());
    EXPECT_EQ(use->unit, std::optional<UnitId>(e.repulsor));
    EXPECT_EQ(Json(e.gs).get<GameState>(), e.gs);
    paced(e.gs, *use);
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(e.gs, Side::A)) << describe(e.gs, *e.gs.pending);
    const std::vector<GameEvent> events = paced(e.gs, action::SelectRuleTargets{{e.squad}});
    const auto embarked = events_of<event::UnitEmbarked>(events);
    ASSERT_EQ(embarked.size(), 1u);
    EXPECT_EQ(embarked.front().unit, e.squad);
    EXPECT_EQ(embarked.front().transport, e.repulsor);
    ASSERT_TRUE(find_embarked(e.gs, e.squad) != nullptr);
    const auto cleared = events_of<event::ChargeTargetsCleared>(events);
    ASSERT_EQ(cleared.size(), 1u);
    EXPECT_EQ(cleared.front().unit, e.gants);
    EXPECT_EQ(cleared.front().rule, "Combat Embarkation");
    // 11.04 Before Moving again, with the same charge roll: the Repulsor is a new target, the embarked squad is none.
    ASSERT_TRUE(deciding<decision::SelectChargeTargets>(e.gs, Side::B)) << describe(e.gs, *e.gs.pending);
    EXPECT_FALSE(e.gs.flow.move.has_value());
    EXPECT_NE(refusal(e.gs, Side::B, action::StartChargeMove{e.gants, {e.squad}}), "");
    EXPECT_EQ(refusal(e.gs, Side::B, action::StartChargeMove{e.gants, {e.repulsor}}), "");
    EXPECT_EQ(Json(e.gs).get<GameState>(), e.gs);
}

TEST(AR_CombatEmbarkation, OnlyAnUnengagedChargeTargetWithinThreeInchesOfTheTransport) {
    // The squad 4" from the Repulsor: no unit can be selected, so the rule is not offered.
    Embarkation far = embarkation(kBT, "Vow-Sworn Crusaders");
    for (Model& m : far.gs.find_unit(far.squad)->models) m.position.y -= in(3.0f);
    for (Model& m : far.gs.find_unit(far.gants)->models) m.position.y -= in(3.0f);
    charge_at(far, {far.squad});
    EXPECT_FALSE(rule_offer(far.gs, Side::A, far.record, 0).has_value());
    // A target that isn't the selected unit's: the Repulsor itself charged, no squad among the targets.
    Embarkation other = embarkation(kSM, "Gladius Task Force");
    charge_at(other, {other.repulsor});
    EXPECT_FALSE(rule_offer(other.gs, Side::A, other.record, 0).has_value());
}

// ==== F4: Miraculous Savior ====

namespace {

// Side A: the Sanguinor in Strategic Reserves and an Intercessor Squad at (20", 20"); side B's Termagants 1" north of the
// squad, having made a charge move; side B's Charge phase of battle round `round`, its Charge decision.
struct Savior {
    GameState gs;
    UnitId sanguinor;
    UnitId squad;
    UnitId gants;
    std::uint32_t record = 0;
};
Savior savior(int round) {
    Json sanguinor = unit_of("The Sanguinor", kBA, 40);
    sanguinor["reserves"] = true;
    sanguinor["points"] = 260;  // 20.01 (D-112): the 50% limit counts it
    sanguinor.erase("formation");
    Savior s;
    s.gs = battle(kBA, "Angelic Inheritors", {sanguinor, unit_of("Intercessor Squad", kBA, 20)});
    s.sanguinor = s.gs.reserves.at(0).id;
    s.squad = unit_with(s.gs, Side::A, "Intercessor Sergeant").id;
    s.gants = unit_with(s.gs, Side::B, "Termagants").id;
    s.record = record_index(s.gs, "Miraculous Savior");
    row_at(*s.gs.find_unit(s.squad), 20.0f, 20.0f, -1);
    row_at(*s.gs.find_unit(s.gants), 20.0f, 21.75f, +1);
    s.gs.find_unit(s.gants)->turn_flags.made_charge_move = true;
    s.gs = at(s.gs, Stage::Charge, Side::B, round);
    s.gs.pending = compute_decision(s.gs);
    return s;
}

}  // namespace

TEST(AR_MiraculousSavior, AtTheEndOfTheOpponentsChargePhaseItIsSetUpEngagedWithAChargingUnit) {
    Savior s = savior(2);
    paced(s.gs, action::EndChargeStep{});
    drive(s.gs, [&s](const GameState& g) { return rule_offer(g, Side::A, s.record, 0).has_value(); });
    paced(s.gs, *rule_offer(s.gs, Side::A, s.record, 0));
    if (deciding<decision::SelectRuleTargets>(s.gs, Side::A)) {
        for (const GameAction& a : legal_actions(s.gs, Side::A)) {
            const auto* t = std::get_if<action::SelectRuleTargets>(&a);
            ASSERT_NE(t, nullptr);
            EXPECT_EQ(t->units, std::vector<UnitId>{s.gants});  // only the unit that made a charge move
        }
        paced(s.gs, action::SelectRuleTargets{{s.gants}});
    }
    ASSERT_TRUE(deciding<decision::SetUpByRule>(s.gs, Side::A)) << describe(s.gs, *s.gs.pending);
    EXPECT_EQ(Json(s.gs).get<GameState>(), s.gs);
    // A set-up not engaged with the Termagants is refused.
    const Unit* waiting = find_unit_anywhere(s.gs, s.sanguinor);
    ASSERT_NE(waiting, nullptr);
    action::DeployUnit away{s.sanguinor, {ModelPlacement{waiting->models.front().id, Position{in(50.0f), in(30.0f), 0.0f}, 0.0f}}};
    EXPECT_TRUE(has(refusal(s.gs, Side::A, away), "must be set up engaged")) << refusal(s.gs, Side::A, away);
    // The engine's proposal: engaged with them.
    const std::vector<GameAction> legal = legal_actions(s.gs, Side::A);
    const auto proposal = std::find_if(legal.begin(), legal.end(), [](const GameAction& a) {
        return std::holds_alternative<action::DeployUnit>(a);
    });
    ASSERT_NE(proposal, legal.end());
    paced(s.gs, *proposal);
    EXPECT_FALSE(in_reserves(s.gs, s.sanguinor));
    ASSERT_NE(s.gs.find_unit(s.sanguinor), nullptr);
    EXPECT_LE(gap_in(s.gs, s.sanguinor, s.gants), 2.0f + 0.01f);
    // Once per battle.
    EXPECT_FALSE(s.gs.rule_uses.empty());
}

TEST(AR_MiraculousSavior, NotInTheFirstBattleRoundNorWithoutAUnitThatCharged) {
    Savior first = savior(1);
    paced(first.gs, action::EndChargeStep{});
    for (int i = 0; i < 40 && first.gs.pending && first.gs.flow.stage != Stage::Fight; ++i) {
        EXPECT_FALSE(rule_offer(first.gs, Side::A, first.record, 0).has_value());
        apply_action_paced(first.gs, decider(first.gs), neutral(first.gs));
    }
    Savior none = savior(2);
    none.gs.find_unit(none.gants)->turn_flags.made_charge_move = false;
    paced(none.gs, action::EndChargeStep{});
    for (int i = 0; i < 40 && none.gs.pending && none.gs.flow.stage != Stage::Fight; ++i) {
        EXPECT_FALSE(rule_offer(none.gs, Side::A, none.record, 0).has_value());
        apply_action_paced(none.gs, decider(none.gs), neutral(none.gs));
    }
}

TEST(AR_MiraculousSavior, TheEngagedSetUpIsReadStrictly) {
    Json bad = record_json("blood_angels/miraculous_savior");
    bad["effects"][0]["do"][1]["place_unit"]["within_in"] = 6;
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    bad = record_json("blood_angels/miraculous_savior");
    bad["effects"][0]["do"][1]["place_unit"]["engage"] = "everyone";
    EXPECT_TRUE(has(record_refusal(bad), "D-175")) << record_refusal(bad);
}

// ==== F5, F2: Primarch of the First Legion ====

namespace {

// Side A: Lion El'Jonson and an Intercessor Squad 2" from him; the game started, played to the Lion's choice (side A's
// first Command phase).
struct Primarch {
    GameState gs;
    UnitId lion;
    UnitId squad;
    UnitId companions;
    std::uint32_t record = 0;
};
Primarch primarch() {
    Primarch p;
    p.gs = battle(kDA, "Inner Circle Task Force",
                  {unit_of("Lion El'Jonson", kDA, 30), unit_of("Intercessor Squad", kDA, 36),
                   unit_of("Inner Circle Companions", kDA, 12)});
    p.lion = unit_with(p.gs, Side::A, "Lion El'Jonson").id;
    p.squad = unit_with(p.gs, Side::A, "Intercessor Sergeant").id;
    p.companions = unit_with(p.gs, Side::A, "Inner Circle Companion").id;
    p.record = record_index(p.gs, "Primarch of the First Legion");
    start_game_paced(p.gs);
    const std::uint32_t record = p.record;
    drive(p.gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 0).has_value(); }, 2000);
    return p;
}

}  // namespace

TEST(AR_PrimarchOfTheFirstLegion, AtTheStartOfTheCommandPhaseUpToTwoOfItsAbilities) {
    Primarch p = primarch();
    paced(p.gs, *rule_offer(p.gs, Side::A, p.record, 0));
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(p.gs, Side::A)) << describe(p.gs, *p.gs.pending);
    // Each pair first, then each one alone (own decision, as SelectRuleTargets' up to N).
    std::vector<std::uint32_t> offered;
    for (const GameAction& a : legal_actions(p.gs, Side::A)) offered.push_back(std::get<action::ChooseRuleOption>(a).option);
    EXPECT_EQ(offered, (std::vector<std::uint32_t>{kOptionSet | 3u, kOptionSet | 5u, kOptionSet | 6u, kOptionSet | 1u,
                                                    kOptionSet | 2u, kOptionSet | 4u}));
    EXPECT_TRUE(has(refusal(p.gs, Side::A, action::ChooseRuleOption{kOptionSet | 7u}), "D-199"));
    EXPECT_TRUE(has(refusal(p.gs, Side::A, action::ChooseRuleOption{0}), "D-199"));
    EXPECT_TRUE(has(refusal(p.gs, Side::A, action::ChooseRuleOption{kEveryOption}), "D-199"));
    // Martial Exemplar and No Hiding from the Watchers: a friendly DARK ANGELS unit within 6" has Feel No Pain 5+
    // against psychic attacks and mortal wounds, and not against other attacks.
    const Model lion = p.gs.find_unit(p.lion)->models.front();
    row_at(*p.gs.find_unit(p.squad), lion.position.x / MM_PER_INCH + 2.0f, lion.position.y / MM_PER_INCH, -1);
    EXPECT_FALSE(unit_feel_no_pain(p.gs, *p.gs.find_unit(p.squad), WoundOrigin{true, false}).has_value());
    paced(p.gs, action::ChooseRuleOption{kOptionSet | 6u});
    EXPECT_EQ(Json(p.gs).get<GameState>(), p.gs);
    // A generic datasheet has no chapter keyword (D-192 section 3): the Intercessors are no DARK ANGELS unit.
    EXPECT_FALSE(unit_feel_no_pain(p.gs, *p.gs.find_unit(p.squad), WoundOrigin{true, false}).has_value());
    row_at(*p.gs.find_unit(p.companions), lion.position.x / MM_PER_INCH - 2.0f, lion.position.y / MM_PER_INCH, -1);
    EXPECT_EQ(unit_feel_no_pain(p.gs, *p.gs.find_unit(p.companions), WoundOrigin{true, false}), std::optional<int>(5));
    EXPECT_EQ(unit_feel_no_pain(p.gs, *p.gs.find_unit(p.companions), WoundOrigin{false, true}), std::optional<int>(5));
    EXPECT_FALSE(unit_feel_no_pain(p.gs, *p.gs.find_unit(p.companions)).has_value());
    // Beyond 6": none.
    row_at(*p.gs.find_unit(p.companions), lion.position.x / MM_PER_INCH - 2.0f, lion.position.y / MM_PER_INCH - 10.0f, -1);
    EXPECT_FALSE(unit_feel_no_pain(p.gs, *p.gs.find_unit(p.companions), WoundOrigin{true, false}).has_value());
    // Mist-wreathed Shadow Realms is not chosen: its Command phase use is not offered.
    for (int i = 0; i < 40 && p.gs.pending && phase_of(p.gs.flow.stage) == Phase::Command; ++i) {
        EXPECT_FALSE(rule_offer(p.gs, Side::A, p.record, 1).has_value());
        apply_action_paced(p.gs, decider(p.gs), neutral(p.gs));
    }
}

TEST(AR_PrimarchOfTheFirstLegion, MistWreathedShadowRealmsArrivesInThatMovementPhaseEvenInTheFirstTurn) {
    Primarch p = primarch();
    paced(p.gs, *rule_offer(p.gs, Side::A, p.record, 0));
    paced(p.gs, action::ChooseRuleOption{kOptionSet | 1u});
    const std::uint32_t record = p.record;
    drive(p.gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 1).has_value(); });
    EXPECT_EQ(p.gs.flow.battle_round, 1);
    paced(p.gs, *rule_offer(p.gs, Side::A, p.record, 1));
    drive(p.gs, [](const GameState& g) { return phase_of(g.flow.stage) != Phase::Command; });
    ASSERT_TRUE(in_reserves(p.gs, p.lion));
    EXPECT_TRUE(anywhere(p.gs, p.lion).repositioned);
    EXPECT_EQ(Json(p.gs).get<GameState>(), p.gs);
    // Side A's Move Units step of battle round 1: the Lion can make an ingress move (20.04: not before battle round 2
    // without the rule), and it may stay (not forced).
    drive(p.gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    bool deploys = false;
    bool stays = false;
    for (const GameAction& a : legal_actions(p.gs, Side::A)) {
        if (const auto* d = std::get_if<action::DeployUnit>(&a); d != nullptr && d->unit == p.lion) deploys = true;
        if (const auto* m = std::get_if<action::StartMove>(&a);
            m != nullptr && m->unit == p.lion && m->move_type == MoveType::RemainStationary) {
            stays = true;
        }
    }
    EXPECT_TRUE(deploys);
    EXPECT_TRUE(stays);
}

TEST(AR_PrimarchOfTheFirstLegion, TheChoiceOfUpToNOptionsIsReadStrictly) {
    const RuleRecord r = parsed("dark_angels/primarch_of_the_first_legion");
    EXPECT_EQ(std::get<RecordChoose>(r.effects.at(0).steps.at(0)).up_to, 2);
    Json bad = record_json("dark_angels/primarch_of_the_first_legion");
    bad["effects"][0]["do"][0]["choose"]["up_to"] = 3;  // as many as its options
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    bad = record_json("dark_angels/primarch_of_the_first_legion");
    bad["effects"][0]["do"][0]["choose"].erase("names");
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    bad = record_json("dark_angels/primarch_of_the_first_legion");
    bad["effects"][0]["do"][0]["choose"]["up_to"] = 1;
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    // A triggered rule's own permission after its "to_reserves" step is a repositioned unit's (and only it is).
    bad = record_json("dark_angels/primarch_of_the_first_legion");
    bad["effects"][1]["do"][1]["set_up"].erase("repositioned");
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
}

// ==== F3, F2: Acrobatic Escape ====

namespace {

std::uint32_t escape_record(const GameState& gs) { return record_index(gs, "Acrobatic Escape"); }

}  // namespace

TEST(AR_AcrobaticEscape, AtTheEndOfTheFightPhaseAnEngagedCallidusFallsBackUpToD6) {
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Callidus Assassin", kSM, 20)});
    const UnitId callidus = unit_with(gs, Side::A, "Callidus Assassin").id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const std::uint32_t record = escape_record(gs);
    row_at(*gs.find_unit(callidus), 20.0f, 20.0f, -1);
    row_at(*gs.find_unit(gants), 19.0f, 21.5f, +1);
    gs.first_turn = Side::A;
    start_game_paced(gs);
    drive(gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 0).has_value(); }, 2000);
    EXPECT_EQ(phase_of(gs.flow.stage), Phase::Fight);
    paced(gs, *rule_offer(gs, Side::A, record, 0));
    roll(gs, {4});
    ASSERT_TRUE(gs.flow.move.has_value());
    EXPECT_EQ(gs.flow.move->type, MoveType::FallBack);
    EXPECT_EQ(gs.flow.move->unit, callidus);
    EXPECT_NEAR(max_move_distance_mm(gs, gs.find_unit(callidus)->models.front().id).value(), in(4.0f), 0.01f);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

TEST(AR_AcrobaticEscape, AtTheEndOfTheOpponentsTurnIntoReservesAndItMustArriveInItsFirstTurn) {
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Callidus Assassin", kSM, 20)});
    const UnitId callidus = unit_with(gs, Side::A, "Callidus Assassin").id;
    const std::uint32_t record = escape_record(gs);
    gs.first_turn = Side::B;
    start_game_paced(gs);
    drive(gs, [record](const GameState& g) { return rule_offer(g, Side::A, record, 1).has_value(); }, 2000);
    EXPECT_EQ(gs.flow.battle_round, 1);
    paced(gs, *rule_offer(gs, Side::A, record, 1));
    ASSERT_TRUE(in_reserves(gs, callidus));
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    drive(gs, [](const GameState& g) { return deciding<decision::MoveUnits>(g, Side::A); });
    EXPECT_EQ(gs.flow.battle_round, 1);
    bool deploys = false;
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        if (const auto* d = std::get_if<action::DeployUnit>(&a); d != nullptr && d->unit == callidus) deploys = true;
        if (const auto* m = std::get_if<action::StartMove>(&a); m != nullptr && m->unit == callidus) {
            ADD_FAILURE() << "the Callidus may not stay in reserves";
        }
    }
    EXPECT_TRUE(deploys);
    const std::string stays = refusal(gs, Side::A, action::StartMove{callidus, MoveType::RemainStationary, std::nullopt, {}});
    EXPECT_TRUE(has(stays, "must make an ingress move")) << stays;
}

TEST(AR_AcrobaticEscape, NotWithinThreeInchesOfAnEnemyUnit) {
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Callidus Assassin", kSM, 20)});
    const UnitId callidus = unit_with(gs, Side::A, "Callidus Assassin").id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    const std::uint32_t record = escape_record(gs);
    row_at(*gs.find_unit(callidus), 20.0f, 20.0f, -1);
    row_at(*gs.find_unit(gants), 19.0f, 23.0f, +1);  // about 2" away, unengaged
    detail::Trigger t;
    t.kind = RecordTrigger::EndOfTurn;
    gs = at(gs, Stage::EndOfTurn, Side::B, 1);
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) EXPECT_FALSE(r.record == record && r.effect == 1);
    for (Model& m : gs.find_unit(gants)->models) m.position.y += in(3.0f);
    bool heard = false;
    for (const TriggeredRule& r : detail::triggered_rules(gs, t)) heard = heard || (r.record == record && r.effect == 1);
    EXPECT_TRUE(heard);
}

TEST(AR_AcrobaticEscape, TheFallBackStepAndTheForcedArrivalAreReadStrictly) {
    Json bad = record_json("agents_of_the_imperium/acrobatic_escape");
    bad["effects"][0]["do"][0]["move"]["engaged"] = "fall_back";
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    bad = record_json("agents_of_the_imperium/acrobatic_escape");
    bad["effects"][1]["do"][1]["set_up"].erase("repositioned");
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    bad = record_json("agents_of_the_imperium/acrobatic_escape");
    bad["effects"][1]["do"][1]["set_up"]["must"] = false;
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
}

// ==== LS1: Old Greymanes and Let Loose the Wolves ====

TEST(AR_OldGreymanes, TheGreyHuntersSplitIntoTwoUnitsOfFiveWithNewStartingStrengths) {
    Json hunters = unit_of("Grey Hunters", kSW, 20);
    hunters["split"] = {{"equal", true}};
    const GameState gs = battle(kSW, "Saga of the Great Wolf", {hunters});
    std::vector<const Unit*> units;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A) units.push_back(&u);
    }
    ASSERT_EQ(units.size(), 2u);
    EXPECT_EQ(units[0]->models.size(), 5u);
    EXPECT_EQ(units[1]->models.size(), 5u);
    EXPECT_EQ(units[0]->starting_strength, 5);
    EXPECT_EQ(units[1]->starting_strength, 5);
    EXPECT_EQ(units[0]->models.front().type_name, "Grey Hunter Pack Leader");  // the first keeps the models' order
    EXPECT_NE(units[0]->id, units[1]->id);
    // Every model a number of its own, and the points shared by models (D-076).
    std::set<std::uint32_t> ids;
    for (const Unit* u : units) {
        for (const Model& m : u->models) ids.insert(m.id.v);
    }
    EXPECT_EQ(ids.size(), 10u);
    EXPECT_EQ(units[0]->points, units[1]->points);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

TEST(AR_OldGreymanes, ASplitUnitsLeaderIsSetUpBesideTheFirstUnitInItsFormation) {
    // Review of M181b: one formation for both units, the first unit's models (its leader's too) before the second's, so
    // each unit is set up in coherency (03.03) in a single rank too.
    Json hunters = unit_of("Grey Hunters", kSW, 20);
    hunters["split"] = {{"equal", true}};
    hunters["formation"]["ranks"] = 1;
    Json leader = unit_of("Wolf Guard Battle Leader", kSW, 20);
    leader.erase("formation");
    leader["attached_to"] = 0;
    const GameState gs = battle(kSW, "Saga of the Great Wolf", {hunters, leader});
    std::vector<const Unit*> units;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A) units.push_back(&u);
    }
    ASSERT_EQ(units.size(), 2u);
    EXPECT_EQ(units[0]->models.size(), 6u);  // five Grey Hunters and the leader
    EXPECT_EQ(units[1]->models.size(), 5u);
    EXPECT_EQ(units[0]->attached.size(), 1u);
    EXPECT_TRUE(units[1]->attached.empty());
}

TEST(AR_OldGreymanes, ARosterSplitsItAndArmyProblemsChecksIt) {
    const Json hunters = unit_of("Grey Hunters", kSW, 20);
    ArmyList l = list_for(kSW, "Saga of the Great Wolf", {hunters});
    l.units[1].split = true;
    EXPECT_EQ(army_problems(l, faction(kSW), factions().resolve), std::vector<ArmyProblem>{});
    // Written into the scenario by its rule's form, and read back as a list.
    const ArmyList back = Json::parse(army_file_text(l)).get<ArmyList>();
    EXPECT_TRUE(back.units[1].split);
    // A unit without a rule that splits it.
    ArmyList bad = list_for(kSW, "Saga of the Great Wolf", {unit_of("Intercessor Squad", kSW, 20)});
    bad.units[1].split = true;
    const std::vector<ArmyProblem> problems = army_problems(bad, faction(kSW), factions().resolve);
    ASSERT_FALSE(problems.empty());
    EXPECT_TRUE(has(problems.front().reason, "25.04 (D-199)")) << problems.front().reason;
    // A format-1 list can't say it.
    Json f1 = Json::parse(army_file_text(l));
    f1.erase("format");
    f1.erase("roster");
    EXPECT_THROW((void)f1.get<ArmyList>(), DataError);
}

TEST(AR_LetLooseTheWolves, TheHeadtakersAndTheHuntingWolvesSplitIntoTwoUnits) {
    Json headtakers = unit_of("Wolf Guard Headtakers", kSW, 20);
    headtakers["models"] = Json::array();
    const Json sheet = read_json_file(repo_root() / headtakers.at("unit_file").get<std::string>());
    for (const Json& t : sheet.at("model_types")) {
        headtakers["models"].push_back({{"type", t.at("name")}, {"count", 2}, {"weapons", t.at("default_weapons")}});
    }
    headtakers["split"] = {{"types", {"Hunting Wolves"}}};
    const GameState gs = battle(kSW, "Saga of the Great Wolf", {headtakers});
    std::vector<const Unit*> units;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A) units.push_back(&u);
    }
    ASSERT_EQ(units.size(), 2u);
    EXPECT_EQ(units[0]->models.size(), 4u);
    EXPECT_EQ(units[1]->models.size(), 2u);
    for (const Model& m : units[1]->models) EXPECT_EQ(m.type_name, "Hunting Wolves");
    for (const Model& m : units[0]->models) EXPECT_NE(m.type_name, "Hunting Wolves");
    EXPECT_EQ(units[1]->starting_strength, 2);
    // A split with no Hunting Wolves: refused (each unit one or more models).
    Json none = headtakers;
    none["models"].erase(2);
    EXPECT_THROW((void)battle(kSW, "Saga of the Great Wolf", {none}), DataError);
}

TEST(AR_LetLooseTheWolves, TheSplitIsReadStrictly) {
    Json bad = record_json("space_wolves/let_loose_the_wolves");
    bad["muster"]["split"]["equal"] = true;  // both forms
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    bad = record_json("space_wolves/old_greymanes");
    bad["muster"]["split"] = Json::object();
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
}

// ==== LS2: Captain of the Honour Guard ====

TEST(AR_CaptainOfTheHonourGuard, CatoIsALeaderAndSupportWhenTheArmyIncludesMarneusCalgar) {
    const Datasheet cato = factions().resolve(path_of("Cato Sicarius", kUM));
    EXPECT_EQ(leader_role(cato), std::optional<AttachedRole>(AttachedRole::Leader));  // BSData's corrected (D-199)
    EXPECT_EQ(leader_role(as_support(cato)), std::optional<AttachedRole>(AttachedRole::Support));
    const Json cato_json = unit_of("Cato Sicarius", kUM, 20);
    const Json calgar_json = unit_of("Marneus Calgar", kUM, 30);
    const Catalogue& c = catalogue(kUM);
    const RuleRecords* records = faction(kUM).loaded.records.get();
    const Datasheet calgar = factions().resolve(path_of("Marneus Calgar", kUM));
    {
        const ArmyList alone = list_for(kUM, "Gladius Task Force", {cato_json});
        const std::vector<const Datasheet*> sheets{nullptr, &cato};
        EXPECT_FALSE(roster_support(c, records, alone, 1, cato, sheets));
    }
    const ArmyList with = list_for(kUM, "Gladius Task Force", {cato_json, calgar_json});
    const std::vector<const Datasheet*> sheets{nullptr, &cato, &calgar};
    EXPECT_TRUE(roster_support(c, records, with, 1, cato, sheets));
    EXPECT_FALSE(roster_support(c, records, with, 2, calgar, sheets));
    const std::vector<Datasheet> roles = roster_role_sheets(c, records, with, sheets);
    EXPECT_EQ(leader_role(roles[1]), std::optional<AttachedRole>(AttachedRole::Support));
    EXPECT_EQ(leader_role(roles[2]), std::optional<AttachedRole>(AttachedRole::Leader));
    // 25.04: a support unit is attached: Cato unattached is a problem with Marneus Calgar, none without him.
    const auto support_problem = [](const std::vector<ArmyProblem>& ps) {
        return std::any_of(ps.begin(), ps.end(), [](const ArmyProblem& p) { return p.unit == 1 && has(p.reason, "24.34"); });
    };
    EXPECT_TRUE(support_problem(army_problems(with, faction(kUM), factions().resolve)));
    EXPECT_FALSE(support_problem(army_problems(list_for(kUM, "Gladius Task Force", {cato_json}), faction(kUM),
                                               factions().resolve)));
}

TEST(AR_CaptainOfTheHonourGuard, TheScenariosRoleMakesItsLeaderAbilityTheSupportAbility) {
    Json cato = unit_of("Cato Sicarius", kUM, 20);
    cato["role"] = "support";
    GameState gs = battle(kUM, "Gladius Task Force", {cato});
    const UnitId id = unit_with(gs, Side::A, "Cato Sicarius").id;
    const Unit& u = *gs.find_unit(id);
    EXPECT_TRUE(std::any_of(u.abilities.begin(), u.abilities.end(), [](const AbilityText& a) { return a.name == "Support"; }));
    EXPECT_FALSE(std::any_of(u.abilities.begin(), u.abilities.end(), [](const AbilityText& a) { return a.name == "Leader"; }));
    // A unit without the Leader ability takes no role.
    Json hunters = unit_of("Intercessor Squad", kUM, 20);
    hunters["role"] = "support";
    EXPECT_THROW((void)battle(kUM, "Gladius Task Force", {hunters}), DataError);
    Json other = unit_of("Cato Sicarius", kUM, 20);
    other["role"] = "leader";
    EXPECT_THROW((void)battle(kUM, "Gladius Task Force", {other}), DataError);
}

TEST(AR_CaptainOfTheHonourGuard, TheSupportFilterIsReadStrictly) {
    Json bad = record_json("ultramarines/captain_of_the_honour_guard");
    bad["muster"]["support_with"] = Json::object();
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
}

// ==== Assigned Agents ====

TEST(AR_AssignedAgents, ItsDedicatedTransportClauseIsTheMusterChecksOwn) {
    const RuleRecord r = parsed("space_marines/assigned_agents");
    EXPECT_EQ(std::get<RecordHandWritten>(r.effects.front().blocks.front()).name, kMusterListed);
    EXPECT_EQ(report_statuses("Assigned Agents"), std::set<std::string>{"hand_written"});
    // App 18.01: a DEDICATED TRANSPORT starts the battle with a unit embarked within it, in every army (D-113): an Agents
    // of the Imperium one too, so it is never left undeployed.
    ArmyList l = list_for(kSM, "Gladius Task Force", {unit_of("Imperial Rhino", kSM, 20)});
    const std::vector<ArmyProblem> problems = army_problems(l, faction(kSM), factions().resolve);
    EXPECT_TRUE(std::any_of(problems.begin(), problems.end(), [](const ArmyProblem& p) { return has(p.reason, "18.01"); }));
}

// ==== F6: Death Begets Vengeance's enemy TARGET ====

TEST(AR_DeathBegetsVengeance, ItsTargetIsTheEnemyUnitThatDestroyedTheDeathCompanyUnit) {
    const RuleRecord r = parsed("blood_angels/death_begets_vengeance");
    EXPECT_TRUE(r.stratagem->target.destroyer);
    EXPECT_EQ(r.stratagem->target.units.friendly, std::optional<bool>(false));
    Json bad = record_json("blood_angels/death_begets_vengeance");
    bad["target"]["units"]["side"] = "friendly";
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
    bad = record_json("blood_angels/death_begets_vengeance");
    bad["target"]["the_trigger_unit"] = true;
    EXPECT_TRUE(has(record_refusal(bad), "D-199")) << record_refusal(bad);
}

TEST(AR_DeathBegetsVengeance, TheHatedEnemyUnitIsWoundedMoreEasilyByDeathCompanyAttacksForTheBattle) {
    GameState gs = battle(kBA, "Wrath of the Doomed",
                          {unit_of("Death Company Marines", kBA, 10), unit_of("Death Company Marines", kBA, 25),
                           unit_of("Intercessor Squad", kBA, 40)});
    std::vector<UnitId> dc;
    for (const Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Death Company Marines") dc.push_back(u.id);
    }
    ASSERT_EQ(dc.size(), 2u);
    const UnitId d = dc[0];
    const UnitId other = dc[1];
    const UnitId squad = unit_with(gs, Side::A, "Intercessor Sergeant").id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    gs = at(gs, Stage::Shoot, Side::B, 2);
    // The Termagants destroy the first Death Company unit: its window names them as the destroyer.
    const Model last = gs.find_unit(d)->models.front();
    gs.find_unit(d)->models.clear();
    detail::Events events;
    detail::unit_destroyed(gs, d, gants, true, events, &last);
    const std::optional<StratagemWindow> w = [&gs]() -> std::optional<StratagemWindow> {
        for (const QueuedRule& q : gs.flow.rule_queue) {
            if (q.offer && q.offer->sides.front() == Side::A) return q.offer;
        }
        return gs.flow.window;
    }();
    ASSERT_TRUE(w.has_value());
    EXPECT_EQ(w->hit, std::vector<UnitId>{gants});
    const Stratagem s = stratagem_named(gs, Side::A, "DEATH BEGETS VENGEANCE");
    StratagemMoment m{WindowTiming::AfterDestroyed, d, false, std::nullopt, false};
    m.hit = {gants};
    EXPECT_EQ(faction_stratagem_problem(gs, Side::A, s, m, {gants}, std::nullopt), std::nullopt);
    EXPECT_EQ(faction_target_sets(gs, Side::A, s, m), (std::vector<std::vector<UnitId>>{{gants}}));
    // Not the destroyed unit, nor another enemy unit.
    EXPECT_TRUE(has(faction_stratagem_problem(gs, Side::A, s, m, {d}, std::nullopt).value_or(""), "D-199"));
    m.hit.clear();
    EXPECT_NE(faction_stratagem_problem(gs, Side::A, s, m, {gants}, std::nullopt), std::nullopt);
    // Used in that window: for the battle, the other Death Company unit's attacks at the Termagants have +1 to wound,
    // the Intercessors' have not.
    const Model dc_model = gs.find_unit(other)->models.front();
    const Model squad_model = gs.find_unit(squad)->models.front();
    const auto wound_mod = [&](const GameState& g, const Model& from) {
        return wh40k::test::attack_profile(g, from, weapon_named(from, WeaponKind::Melee), *g.find_unit(gants),
                              AttackContext{AttackType::Fighting}).wound_modifier;
    };
    const int dc_before = wound_mod(gs, dc_model);
    const int squad_before = wound_mod(gs, squad_model);
    gs.flow.rule_queue.clear();
    gs.flow.window = *w;
    gs.pending = compute_decision(gs);
    ASSERT_TRUE(deciding<decision::UseStratagems>(gs, Side::A)) << describe(gs, *gs.pending);
    paced(gs, action::UseStratagem{s, gants, std::nullopt});
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    EXPECT_EQ(wound_mod(gs, dc_model), dc_before + 1);
    EXPECT_EQ(wound_mod(gs, squad_model), squad_before);
    // Still so in a later battle round.
    gs.flow.battle_round = 4;
    EXPECT_EQ(wound_mod(gs, dc_model), dc_before + 1);
}

// ==== W1: a window closed by a core stratagem's effect opens again ====

TEST(D199_Windows, FireOverwatchsWindowOpensAgainForItsSidesOnceTheSnapShootingIsDone) {
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Intercessor Squad", kSM, 20)});
    gs = at(gs, Stage::EndOfMovementPhase, Side::B, 2);
    gs.flow.window = StratagemWindow{WindowTiming::EndOfPhase, std::nullopt, std::nullopt, 0, {Side::A}, {}, {}};
    const UnitId squad = unit_with(gs, Side::A, "Intercessor Sergeant").id;
    detail::Events events;
    detail::close_window_for_effect(gs, events);
    EXPECT_FALSE(gs.flow.window.has_value());
    ASSERT_TRUE(gs.flow.reopen_window.has_value());
    EXPECT_EQ(gs.flow.reopen_window->timing, WindowTiming::EndOfPhase);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);  // FlowState::reopen_window round-trips
    // A second close while one waits keeps the first.
    gs.flow.window = StratagemWindow{WindowTiming::AfterChargeMove, std::nullopt, squad, 0, {Side::A}, {}, {}};
    detail::close_window_for_effect(gs, events);
    EXPECT_EQ(gs.flow.reopen_window->timing, WindowTiming::EndOfPhase);
}

// Through play: Fire Overwatch at the end of the opponent's Movement phase, then the same window again once the snap
// shooting is done, where Rapid Ingress (15.07, the same moment) is offered for the unit in Strategic Reserves (before
// M181b the window closed with Fire Overwatch, so no second stratagem was ever offered there).
TEST(D199_Windows, AfterFireOverwatchTheEndOfMovementWindowOffersRapidIngress) {
    Json waiting = unit_of("Intercessor Squad", kSM, 30);
    waiting["reserves"] = true;
    waiting["points"] = 80;  // 20.01 (D-112): the 50% limit counts it
    waiting.erase("formation");
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Intercessor Squad", kSM, 20), waiting});
    const UnitId reserve = gs.reserves.at(0).id;
    const UnitId squad = unit_with(gs, Side::A, "Intercessor Sergeant").id;
    row_at(*gs.find_unit(squad), 20.0f, 14.0f, -1);
    row_at(*gs.find_unit(unit_with(gs, Side::B, "Termagants").id), 20.0f, 30.0f, +1);
    gs.first_turn = Side::A;
    start_game_paced(gs);
    const auto offers = [](const GameState& g, Stratagem st) {
        if (!deciding<decision::UseStratagems>(g, Side::A)) return false;
        const std::vector<GameAction> legal = legal_actions(g, Side::A);
        return std::any_of(legal.begin(), legal.end(), [st](const GameAction& a) {
            const auto* u = std::get_if<action::UseStratagem>(&a);
            return u != nullptr && u->stratagem == st;
        });
    };
    drive(gs, [&offers](const GameState& g) {
        return g.flow.battle_round == 2 && g.flow.stage == Stage::EndOfMovementPhase && offers(g, Stratagem::FireOverwatch);
    }, 4000);
    gs.command_points[side_index(Side::A)] = 5;
    ASSERT_TRUE(offers(gs, Stratagem::RapidIngress));  // the same window offers both
    paced(gs, action::UseStratagem{Stratagem::FireOverwatch, squad, std::nullopt});
    ASSERT_TRUE(gs.flow.reopen_window.has_value());
    EXPECT_EQ(gs.flow.reopen_window->timing, WindowTiming::EndOfPhase);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
    // The snap shooting at the Termagants (each model's first ranged weapon that is no pistol), every other answer
    // neutral, then the window again: Rapid Ingress, not Fire Overwatch (15.01: once per phase).
    drive(gs, [](const GameState& g) { return deciding<decision::SnapShoot>(g, Side::A); }, 40);
    action::Shoot snap{squad, ShootingType::Snap, {}};
    for (const Model& m : gs.find_unit(squad)->models) {
        for (std::size_t w = 0; w < m.weapons.size(); ++w) {
            if (m.weapons[w].kind == WeaponKind::Ranged && m.weapons[w].name.find("istol") == std::string::npos) {
                snap.shots.push_back(ShotDeclaration{m.id, w, 0, unit_with(gs, Side::B, "Termagants").id});
                break;
            }
        }
    }
    paced(gs, snap);
    drive(gs, [](const GameState& g) {
        return !g.flow.reopen_window && deciding<decision::UseStratagems>(g, Side::A) &&
               g.flow.window && g.flow.window->timing == WindowTiming::EndOfPhase;
    }, 400);
    EXPECT_TRUE(offers(gs, Stratagem::RapidIngress));
    EXPECT_FALSE(offers(gs, Stratagem::FireOverwatch));
    EXPECT_EQ(gs.flow.stage, Stage::EndOfMovementPhase);
    paced(gs, action::UseStratagem{Stratagem::RapidIngress, reserve, std::nullopt});
    EXPECT_TRUE(deciding<decision::IngressMove>(gs, Side::A)) << describe(gs, *gs.pending);
}

// Through play: Fire Overwatch's snap shooting destroys the last enemy model, so the game ends (D-007) there; the window
// its effect closed opens no more, and none waits in the state (the game over state as before M181b).
TEST(D199_Windows, AGameEndedByTheSnapShootingKeepsNoWindowToReopen) {
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Intercessor Squad", kSM, 20)});
    const UnitId squad = unit_with(gs, Side::A, "Intercessor Sergeant").id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    row_at(*gs.find_unit(squad), 20.0f, 14.0f, -1);
    Unit& g = *gs.find_unit(gants);
    g.models.resize(1);  // one Termagant left
    row_at(g, 20.0f, 30.0f, +1);
    gs.first_turn = Side::A;
    start_game_paced(gs);
    const auto offers_overwatch = [](const GameState& x) {
        if (!deciding<decision::UseStratagems>(x, Side::A) || x.flow.stage != Stage::EndOfMovementPhase) return false;
        const std::vector<GameAction> legal = legal_actions(x, Side::A);
        return std::any_of(legal.begin(), legal.end(), [](const GameAction& a) {
            const auto* u = std::get_if<action::UseStratagem>(&a);
            return u != nullptr && u->stratagem == Stratagem::FireOverwatch;
        });
    };
    drive(gs, offers_overwatch, 4000);
    paced(gs, action::UseStratagem{Stratagem::FireOverwatch, squad, std::nullopt});
    ASSERT_TRUE(gs.flow.reopen_window.has_value());
    drive(gs, [](const GameState& x) { return deciding<decision::SnapShoot>(x, Side::A); }, 40);
    action::Shoot snap{squad, ShootingType::Snap, {}};
    for (const Model& m : gs.find_unit(squad)->models) {
        for (std::size_t w = 0; w < m.weapons.size(); ++w) {
            if (m.weapons[w].kind == WeaponKind::Ranged && m.weapons[w].name.find("istol") == std::string::npos) {
                snap.shots.push_back(ShotDeclaration{m.id, w, 0, gants});
                break;
            }
        }
    }
    paced(gs, snap);
    // Every hit and wound roll a 6, the Termagant's save a 1; any other decision neutral.
    for (int i = 0; i < 200 && gs.pending && !gs.result; ++i) {
        if (roll_pending(gs)) {
            const RollDiceInfo info = *roll_dice_info(gs);
            roll(gs, std::vector<int>(static_cast<std::size_t>(info.dice), info.roll == RollKind::Save ? 1 : 6));
        } else {
            apply_action_paced(gs, decider(gs), neutral(gs));
        }
    }
    ASSERT_TRUE(gs.result.has_value());
    EXPECT_EQ(gs.result->winner, std::optional<Side>(Side::A));
    EXPECT_FALSE(gs.flow.reopen_window.has_value());
    EXPECT_FALSE(gs.flow.window.has_value());
}

// ==== W1's saves and replays: format 9 ====

namespace {

// tests/replays/m110_reserves.json (format 6): at the end of Side A's Movement phase Side B uses Rapid Ingress; the
// window opens again once its Termagants are set up (Side B can still use Fire Overwatch there), and the file stops
// at Side A's Shoot step.
Replay m110_saved() { return load_replay(repo_root() / "tests/replays/m110_reserves.json"); }

bool reopened_window_pending(const GameState& gs) {
    return window_pending(gs) && gs.flow.window && gs.flow.window->reopened;
}

}  // namespace

TEST(D199_Format, FormatNineRecordsTheReopenedWindowAndOlderFormatsDeclineIt) {
    EXPECT_EQ(kReplayFormatCurrent, kReplayFormatReopenedWindows);
    EXPECT_EQ(kReplayFormatReopenedWindows, 9);
    EXPECT_TRUE(replay_format_paced(kReplayFormatReopenedWindows));
    const Replay six = m110_saved();
    ASSERT_EQ(six.format, kReplayFormatPreBattle);
    // An older file never met the window: it is declined, so the file plays the game it recorded.
    const ReplayResult old_run = run_replay(six, repo_root());
    ASSERT_TRUE(old_run.ok()) << *old_run.failed_step << ": " << old_run.reasons.front();
    EXPECT_EQ(replay_expectation(old_run.final_state), six.expect);
    // Converted to format 9, the decline is a step of its own: Side B's, the last.
    const Replay nine = with_roll_steps(six, repo_root());
    EXPECT_EQ(nine.format, kReplayFormatReopenedWindows);
    ASSERT_FALSE(nine.steps.empty());
    EXPECT_EQ(nine.steps.back(), (ReplayStep{Side::B, action::DeclineStratagems{}}));
    const ReplayResult new_run = run_replay(nine, repo_root());
    ASSERT_TRUE(new_run.ok()) << *new_run.failed_step << ": " << new_run.reasons.front();
    EXPECT_EQ(new_run.final_state, old_run.final_state);
    EXPECT_EQ(Json(nine).get<Replay>(), nine);
    // Format 9 without that step stops at the window (it is recorded, never declined for it).
    Replay unanswered = nine;
    unanswered.steps.pop_back();
    const ReplayResult stopped = run_replay(unanswered, repo_root());
    ASSERT_TRUE(stopped.ok());
    EXPECT_TRUE(reopened_window_pending(stopped.final_state));
    EXPECT_EQ(stopped.final_state.pending->side, Side::B);
    // A format-8 file (written before M181b, as a paced Match then wrote it) has no step for the window, before a
    // recorded step or at the end: each is declined, the same game as format 9.
    for (const bool more : {false, true}) {
        SCOPED_TRACE(more ? "before a recorded step" : "at the end");
        Replay eight = unanswered;
        eight.format = kReplayFormatMissionSequence;
        Replay with_decline = nine;
        if (more) {
            eight.steps.push_back(ReplayStep{Side::A, action::EndShootStep{}});
            with_decline.steps.push_back(ReplayStep{Side::A, action::EndShootStep{}});
        }
        const ReplayResult r8 = run_replay(eight, repo_root());
        ASSERT_TRUE(r8.ok()) << *r8.failed_step << ": " << r8.reasons.front();
        const ReplayResult r9 = run_replay(with_decline, repo_root());
        ASSERT_TRUE(r9.ok()) << *r9.failed_step << ": " << r9.reasons.front();
        EXPECT_EQ(r8.final_state, r9.final_state);
        EXPECT_FALSE(reopened_window_pending(r8.final_state));
        EXPECT_EQ(with_roll_steps(eight, repo_root()).steps, with_decline.steps);
        EXPECT_EQ(with_roll_steps_from_format8(replay_initial_state(eight, repo_root()), eight.steps), with_decline.steps);
        // Format 7 is format 8 with the same steps (D-128).
        Replay seven = eight;
        seven.format = kReplayFormatLastCoreStratagems;
        EXPECT_EQ(with_roll_steps(seven, repo_root()).steps, with_decline.steps);
    }
    // StratagemWindow::reopened round-trips, omitted when false.
    StratagemWindow w{WindowTiming::EndOfPhase, std::nullopt, std::nullopt, 0, {Side::B}, {}, {}};
    EXPECT_FALSE(Json(w).contains("reopened"));
    w.reopened = true;
    EXPECT_EQ(Json(w).get<StratagemWindow>(), w);
    EXPECT_TRUE(Json(w).at("reopened").get<bool>());
}

// ==== W3: the client reads the window's whole moment ====

TEST(D199_Windows, TheWindowsMomentIsTheEnginesOwn) {
    GameState gs = battle(kSM, "Gladius Task Force", {unit_of("Intercessor Squad", kSM, 20)});
    EXPECT_FALSE(window_moment(gs).has_value());
    const UnitId squad = unit_with(gs, Side::A, "Intercessor Sergeant").id;
    const UnitId gants = unit_with(gs, Side::B, "Termagants").id;
    StratagemWindow w{WindowTiming::AfterDestroyed, std::nullopt, squad, 0, {Side::A}, {}, {}};
    w.hit = {gants};
    w.last_model = gs.find_unit(squad)->models.front();
    gs.flow.window = w;
    const std::optional<StratagemMoment> m = window_moment(gs);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->timing, WindowTiming::AfterDestroyed);
    EXPECT_EQ(m->unit, std::optional<UnitId>(squad));
    EXPECT_EQ(m->hit, std::vector<UnitId>{gants});
    ASSERT_TRUE(m->last_model.has_value());
    EXPECT_EQ(m->last_model->id, gs.find_unit(squad)->models.front().id);
}

// ==== W2: a destroyed unit's WHEN filter of its models is read with its last model ====

TEST(D199_Windows, ADestroyedUnitsFilterOfItsModelsIsReadWithItsLastModel) {
    RecordUnitFilter f;
    f.has_ability = "Deep Strike";
    EXPECT_TRUE(positional_filter(f));
    RecordUnitFilter t;
    t.embark_within_in = 6;
    EXPECT_TRUE(positional_filter(t));
    RecordUnitFilter led;
    led.led = true;
    EXPECT_TRUE(positional_filter(led));
    RecordUnitFilter keywords;
    keywords.keywords = {"DEATH COMPANY"};
    EXPECT_FALSE(positional_filter(keywords));
}

// ==== D199_Replay: tests/replays/m181b_primarch.json (army rules on, a choice of two options, a first-round arrival) ====

namespace {

std::filesystem::path m181b_path() { return repo_root() / "tests/replays/m181b_primarch.json"; }

// Lion El'Jonson and an Intercessor Squad against ten Termagants (Inner Circle Task Force), side A first, seed 1812.
// The Lion's datasheet as M181b played it: a frozen copy (D-145's mechanism, as D-179's V1 Intercessor Squad), since
// M201 (D-231) reads his Primarch of the First Legion options as abilities of their own (PF1).
GameState m181b_initial() {
    Json lion = unit_of("Lion El'Jonson", kDA, 30);
    lion["unit_file"] = "data/frozen/0f9035541630/units/imperium_dark_angels/lion_eljonson.json";
    GameState gs = battle(kDA, "Inner Circle Task Force", {lion, unit_of("Intercessor Squad", kDA, 36)});
    gs.first_turn = Side::A;
    gs.dice.seed = 1812;
    return gs;
}

// At side A's first Command phase the Lion uses Primarch of the First Legion and selects Mist-wreathed Shadow Realms and
// Martial Exemplar (a set of two of its three options), then uses Mist-wreathed Shadow Realms (into Strategic Reserves);
// in that turn's Move Units step, battle round 1, he makes an ingress move where the engine proposes. Every other
// answer neutral; it stops once he is set up.
Match m181b_match(GameState initial) {
    Match match(std::move(initial), RollMode::Paced);
    GameState copy = match.state();
    const UnitId lion = unit_with(copy, Side::A, "Lion El'Jonson").id;
    const std::uint32_t record = record_index(copy, "Primarch of the First Legion");
    bool chose = false;
    bool used = false;
    bool arrived = false;
    for (int guard = 0; guard < 2000 && match.state().pending && !arrived; ++guard) {
        const GameState& gs = match.state();
        GameAction a = neutral(gs);
        if (!chose && deciding<decision::ChooseRuleOption>(gs, Side::A)) {
            a = action::ChooseRuleOption{kOptionSet | 3u};
            chose = true;
        } else if (!chose) {
            if (const std::optional<action::UseRule> use = rule_offer(gs, Side::A, record, 0)) a = *use;
        } else if (!used) {
            if (const std::optional<action::UseRule> use = rule_offer(gs, Side::A, record, 1)) {
                a = *use;
                used = true;
            }
        } else if (deciding<decision::MoveUnits>(gs, Side::A) && in_reserves(gs, lion)) {
            for (const GameAction& l : legal_actions(gs, Side::A)) {
                const auto* d = std::get_if<action::DeployUnit>(&l);
                if (d != nullptr && d->unit == lion && !d->models.empty()) {
                    a = l;
                    arrived = true;
                    break;
                }
            }
            if (!arrived) {
                ADD_FAILURE() << "no ingress move proposed: " << describe(gs, *gs.pending);
                break;
            }
        }
        const ValidationResult v = match.submit(decider(match.state()), a);
        if (!v.ok()) {
            ADD_FAILURE() << describe(match.state(), *match.state().pending) << ": " << v.reasons.front();
            break;
        }
    }
    EXPECT_TRUE(chose);
    EXPECT_TRUE(used);
    EXPECT_TRUE(arrived);
    return match;
}

}  // namespace

TEST(D199_Replay, TheM181bReplayPlaysPrimarchOfTheFirstLegion) {
    const Replay saved = load_replay(m181b_path());
    EXPECT_EQ(saved.format, kReplayFormatCurrent);
    const ReplayResult r = run_replay(saved, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    EXPECT_EQ(replay_expectation(r.final_state), saved.expect);
    ASSERT_TRUE(r.final_state.army_rules);
    // The choice is a set of two of the options (F5), and the Lion is on the battlefield again in battle round 1 (F2).
    EXPECT_TRUE(std::any_of(saved.steps.begin(), saved.steps.end(), [](const ReplayStep& s) {
        const auto* c = std::get_if<action::ChooseRuleOption>(&s.action);
        return c != nullptr && c->option == (kOptionSet | 3u);
    }));
    EXPECT_EQ(r.final_state.flow.battle_round, 1);
    EXPECT_TRUE(std::any_of(r.final_state.units.begin(), r.final_state.units.end(), [](const Unit& u) {
        return u.side == Side::A && u.name == "Lion El'Jonson";
    }));
    const Match match = m181b_match(m181b_initial());
    EXPECT_EQ(match.steps(), saved.steps);
    EXPECT_EQ(match.state(), r.final_state);
}

// Writes tests/replays/m181b_primarch.json. Run on purpose only:
//   wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D199_Replay.DISABLED_RegenerateM181bReplay
TEST(D199_Replay, DISABLED_RegenerateM181bReplay) {
    const Match match = m181b_match(m181b_initial());
    Replay replay = match.to_replay(
        "M181b (D-199): a battle with army rules on (Inner Circle Task Force): Lion El'Jonson and an Intercessor Squad "
        "against ten Termagants, seed 1812. At side A's first Command phase the Lion uses Primarch of the First Legion "
        "and selects Mist-wreathed Shadow Realms and Martial Exemplar (a set of two options), then uses Mist-wreathed "
        "Shadow Realms (into Strategic Reserves); in that turn's Move Units step, battle round 1, he makes an ingress "
        "move where the engine proposes; every other answer neutral; it stops there.");
    const ReplayResult r = run_replay(replay, repo_root());
    ASSERT_TRUE(r.ok()) << *r.failed_step << ": " << r.reasons.front();
    replay.expect = replay_expectation(r.final_state);
    save_replay(replay, m181b_path());
}
