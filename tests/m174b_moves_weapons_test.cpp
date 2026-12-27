// M174b (D-189): moves, transports, actions and weapons (D-178's MV1-MV5, TP1-TP2, AC1, AT1, WA1-WA5, RR1, ST1-ST2): a surge
// move toward the closest objective instead of a surge target, a rule's move that must end within range of an objective,
// MOBILE granted when a unit is selected to move or declares a charge, the objective consolidation mode regardless of its
// Before Moving restrictions, no Fall Back move; a TRANSPORT's assault and shock disembarks, a disembark set up within the
// set-up distance, a rule's embark and disembark, transport spaces of 0 or 2, a leader embarking where its bodyguard can,
// no embarking within a TRANSPORT, a rule measured from the TRANSPORT and a TARGET carrying a unit; action eligibility
// (16.01); a bodyguard list widened by the bodyguard's rule (19.01); weapon abilities removed and granted ([HEAVY],
// [BLAST], [CLOSE-QUARTERS], [CLEAVE X], [RAPID FIRE] at full range), effects on weapons by name, "other" weapons and by
// abilities, a Range modifier, a weapon added to the bearer, a successful wound roll scoring a Critical Wound; re-rolls of
// a random A, hazard rolls and wound rolls of 1 and 2, a hazard roll modifier; units some stratagems can't target, an
// Explosives range and a rule's snap or normal shooting. No shipped record has these forms until M175, so the tests use
// test-only records (tests/data/rules/d189_*.json).

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/dice/dice.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/engine/movement.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/surging.hpp"
#include "core/rules/terrain.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/serialization/engine_json.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/triggered_rules.hpp"
#include "core/state/queries.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/state/transports.hpp"
#include "support/army_fixtures.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

const std::vector<std::string> kRecords{
    "d189_purge",        "d189_purgation", "d189_unstoppable", "d189_riders",    "d189_supremacy",   "d189_rage",
    "d189_ramp",         "d189_rapid",     "d189_aggressive",  "d189_duty",      "d189_vengeance",   "d189_drop_pod",
    "d189_spaces",       "d189_authority", "d189_complete",    "d189_uplink",    "d189_storm",       "d189_mainstay",
    "d189_flexible",     "d189_attached",  "d189_walking",     "d189_fray",      "d189_patterns",    "d189_forged",
    "d189_throttle",     "d189_forgefather", "d189_kraken",    "d189_sword",     "d189_shieldbreaker", "d189_battery",
    "d189_eye",          "d189_rites",     "d189_inner_circle", "d189_susurrant", "d189_gheistskull", "d189_snap",
    "d189_patterns_strong", "d189_patterns_weak", "d189_ordnance"};

Json legionaries(float x = 30.0f) {
    return unit_json("chaos_chaos_space_marines/legionaries.json",
                     {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                      {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                     x);
}
Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}
Json rhino(float x = 10.0f) {
    return unit_json("chaos_chaos_space_marines/chaos_rhino.json", {{"Chaos Rhino", 1, {"Armoured tracks", "Combi-bolter"}}},
                     x);
}
Json helbrute(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/helbrute.json",
                     {{"Helbrute", 1, {"Helbrute fist", "Twin heavy bolter"}}}, x);
}
Json havocs(float x = 45.0f) {
    return unit_json("chaos_chaos_space_marines/havocs.json",
                     {{"Havoc Champion", 1, {"Astartes chainsword", "Flamer"}},
                      {"Havoc w/ lascannon", 4, {"Havoc lascannon", "Close combat weapon"}}},
                     x);
}
Json embarked_in(Json unit, std::size_t transport) {
    unit.erase("formation");
    unit["embarked_in"] = transport;
    return unit;
}

struct Rec {
    Side side;
    std::string name;
    std::vector<std::string> units;
};
Rec A(const std::string& name, std::vector<std::string> units = {"Legionaries"}) { return Rec{Side::A, name, std::move(units)}; }
Rec B(const std::string& name, std::vector<std::string> units = {"Termagants"}) { return Rec{Side::B, name, std::move(units)}; }

// Side A's and side B's units with army rules on, none of the stock lists' records and the test records named.
Json scenario_with(const std::vector<Json>& a, const std::vector<Json>& b, const std::vector<Rec>& records) {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["first_turn"] = "A";
    add_army_rules(scenario, csm_strike_force(), tyranids_strike_force(), stock_factions(), stock_resolver());
    ArmyRulesState rules = scenario.at("army_rules").get<ArmyRulesState>();
    for (SideInventory& side : rules.sides) {
        for (InventoryRule& r : side.rules) {
            if (r.status != RuleStatus::Record && r.status != RuleStatus::HandWritten) continue;
            r.status = RuleStatus::NotApplied;
            r.reason = "D-147: no record yet";
        }
    }
    rules.records.clear();
    scenario["army_rules"] = rules;
    for (const Rec& r : records) add_test_record(scenario, r.side, r.name, r.units);
    return scenario;
}

struct Battle {
    GameState gs;
    UnitId legion;
    UnitId gants;
};
// Legionaries 12" south of ten Termagants (or `gap_in`), with `more_a` beside them.
Battle battle(const std::vector<Rec>& records, float gap_in = 12.0f, std::vector<Json> more_a = {}) {
    std::vector<Json> a{legionaries()};
    a.insert(a.end(), more_a.begin(), more_a.end());
    Battle out{build(scenario_with(a, {termagants()}, records)), {}, {}};
    Unit& t = unit_with(out.gs, Side::B, "Termagants");
    Unit& l = unit_with(out.gs, Side::A, "Aspiring Champion");
    row_at(t, 20, 30, +1);
    row_below(l, t.models.front(), gap_in);
    out.legion = l.id;
    out.gants = t.id;
    return out;
}

// Legionaries embarked within a Chaos Rhino (side A), ten Termagants (side B).
struct Ride {
    GameState gs;
    UnitId legion;
    UnitId rhino;
    UnitId gants;
};
Ride ride(const std::vector<Rec>& records, std::vector<Json> more_a = {}) {
    std::vector<Json> a{embarked_in(legionaries(), 1), rhino(30.0f)};
    a.insert(a.end(), more_a.begin(), more_a.end());
    Ride out{build(scenario_with(a, {termagants()}, records)), {}, {}, {}};
    out.legion = out.gs.embarked.at(0).unit.id;
    out.rhino = unit_with(out.gs, Side::A, "Chaos Rhino").id;
    out.gants = unit_with(out.gs, Side::B, "Termagants").id;
    return out;
}

std::uint32_t record_index(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == name) return i;
    }
    throw std::logic_error("no record " + name);
}

GameAction neutral(const GameState& gs) {
    const DecisionKind& k = gs.pending->kind;
    if (const auto* r = std::get_if<decision::RollDice>(&k)) return action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<decision::UseStratagems>(k)) return action::DeclineStratagems{};
    if (std::holds_alternative<decision::MoveUnits>(k)) {
        for (const GameAction& a : legal_actions(gs, decider(gs))) {
            const auto* m = std::get_if<action::StartMove>(&a);
            if (m != nullptr && m->move_type == MoveType::RemainStationary) return a;
        }
    }
    return neutral_action(gs);
}

using Faces = std::function<std::optional<int>(RollKind, Side)>;

class Always final : public DiceSource {
public:
    explicit Always(int face) : face_(face) {}
    [[nodiscard]] int roll_d6() override { return face_; }

private:
    int face_;
};

std::vector<GameEvent> step(GameState& gs, const GameAction& a, const Faces& faces = {}) {
    const auto* r = std::get_if<decision::RollDice>(&gs.pending->kind);
    const std::optional<int> face = r != nullptr && faces ? faces(r->roll, gs.pending->side) : std::nullopt;
    if (face) {
        Always dice{*face};
        return apply_action_paced(gs, decider(gs), a, dice);
    }
    return apply_action_paced(gs, decider(gs), a);
}

template <typename Stop>
std::vector<GameEvent> drive(GameState& gs, Stop stop, const Faces& faces = {}, int guard = 1500) {
    if (gs.flow.stage == Stage::NotStarted) start_game_paced(gs);
    std::vector<GameEvent> events;
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        std::vector<GameEvent> e = step(gs, neutral(gs), faces);
        events.insert(events.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    return events;
}

template <typename D>
bool deciding(const GameState& gs, Side side) {
    return gs.pending && std::holds_alternative<D>(gs.pending->kind) && gs.pending->side == side;
}

bool move_units_of(const GameState& gs, int round, Side side) {
    return gs.flow.battle_round == round && deciding<decision::MoveUnits>(gs, side);
}

bool window_at(const GameState& gs, WindowTiming timing, Side side) {
    return window_pending(gs) && window_info(gs)->timing == timing && gs.pending->side == side;
}

std::vector<GameEvent> paced(GameState& gs, const GameAction& a) {
    ScriptedDice none{std::vector<int>{}};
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
    while (window_pending(gs) && window_info(gs)->timing == WindowTiming::AfterRoll) {
        auto more = paced(gs, action::DeclineStratagems{});
        events.insert(events.end(), more.begin(), more.end());
    }
    return events;
}

std::string refusal(const GameState& gs, Side side, const GameAction& a) {
    const ValidationResult v = validate_action(gs, side, a);
    return v.ok() ? std::string() : v.reasons.front();
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

bool legal(const GameState& gs, Side side, const GameAction& a) {
    const std::vector<GameAction> all = legal_actions(gs, side);
    return std::find(all.begin(), all.end(), a) != all.end();
}

std::optional<action::UseStratagem> stratagem_offered(const GameState& gs, Side side, const std::string& record,
                                                      std::optional<UnitId> unit = std::nullopt) {
    for (const GameAction& a : legal_actions(gs, side)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && stratagem_label(gs, u->stratagem) == record && (!unit || u->unit == *unit)) return *u;
    }
    return std::nullopt;
}

std::string record_refusal(const Json& record) {
    try {
        (void)parse_rule_record(record, "test");
    } catch (const DataError& e) {
        return e.what();
    }
    return "accepted";
}

Json ability_json(Json effects) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source",
                 {{"kind", "datasheet_ability"}, {"datasheet", "d189-test-0099"}, {"name", "Bad"},
                  {"hash", "fnv1a64:d189000000000099"}}},
                {"effects", std::move(effects)}};
}
Json stratagem(Json when, Json target, Json effects) {
    return Json{{"kind", "vibehammer-army-rule"},
                {"source", {{"kind", "stratagem"}, {"wahapedia", "d189-test-0098"}, {"hash", "fnv1a64:d189000000000098"}}},
                {"cp", 1},
                {"when", std::move(when)},
                {"target", std::move(target)},
                {"effects", std::move(effects)}};
}
Json passive(Json block) { return ability_json(Json::array({{{"who", "unit"}, {"do", Json::array({std::move(block)})}}})); }

// A stratagem's (or a triggered rule's) effect `effect` in force for `unit`, as its use leaves it.
void in_force(GameState& gs, const std::string& name, UnitId unit, std::uint32_t effect = 0, Side side = Side::A) {
    ActiveRuleEffect x;
    x.record = record_index(gs, name);
    x.effect = effect;
    x.side = side;
    x.unit = unit;
    gs.rule_effects.push_back(x);
}

GameState at(GameState gs, Stage stage, Side turn) {
    gs.flow.stage = stage;
    gs.flow.battle_round = 1;
    gs.flow.turn_in_round = turn == gs.first_turn ? 0 : 1;
    gs.command_points = {3, 3};
    return gs;
}

StratagemMoment moment(WindowTiming timing, std::optional<UnitId> unit = std::nullopt) {
    StratagemMoment m;
    m.timing = timing;
    m.unit = unit;
    return m;
}

Stratagem stratagem_named(const GameState& gs, Side side, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, side)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}

std::string use_problem(const GameState& gs, Side side, const std::string& name, const StratagemMoment& m, UnitId target) {
    return faction_stratagem_problem(gs, side, stratagem_named(gs, side, name), m, std::vector<UnitId>{target}, std::nullopt)
        .value_or("");
}

const AttackContext kShooting{AttackType::Shooting};
const AttackContext kFighting{AttackType::Fighting};

// The dice of one model's attacks with `weapon` at `target`, as its batch is gathered (04.03).
int attack_dice(const GameState& gs, const Model& m, const std::string& weapon, const Unit& target) {
    const WeaponSelection sel = select_weapon_target(gs, m.id, weapon_index(m, weapon), 0, target.id);
    const std::vector<WeaponSelection> sels{sel};
    return gather_attack_batches(gs, sels, kShooting).at(0).attack_dice;
}

// An objective marker (40 mm, its 3" range) centred at `centre`.
ObjectiveArea marker_at(Position centre, const std::string& name = "marker") {
    ObjectiveArea o;
    o.name = name;
    o.marker = true;
    o.centre = centre;
    o.diameter_mm = kObjectiveMarkerDiameterMm + 2.0f * kObjectiveMarkerRangeMm;
    return o;
}

void with_objective(GameState& gs, Position centre) {
    if (!gs.mission) gs.mission.emplace();
    gs.mission->objectives.push_back(marker_at(centre));
    gs.result_rule = ResultRule::Mission;  // D-084: a mission and its result go together
}

}  // namespace

// ==== The records ====

TEST(D189_Records, EveryTestRecordReadsAndRoundTrips) {
    for (const std::string& name : kRecords) {
        SCOPED_TRACE(name);
        const RuleRecord r = test_record(name);
        EXPECT_EQ(Json(r), r.json);
    }
    EXPECT_TRUE(std::get<RecordSurgeOptions>(test_record("d189_purge").effects[0].blocks.at(0)).objective_instead);
    EXPECT_TRUE(std::get<RecordMoveStep>(test_record("d189_purgation").effects[0].steps.at(0)).end_in_objective_range);
    EXPECT_TRUE(std::get<RecordIneligible>(test_record("d189_purgation").effects[1].blocks.at(0)).embark);
    EXPECT_EQ(test_record("d189_unstoppable").stratagem->when.on.size(), 2u);
    EXPECT_TRUE(std::get<RecordConsolidation>(test_record("d189_supremacy").effects[0].blocks.at(0)).objective_mode);
    EXPECT_TRUE(std::get<RecordIneligible>(test_record("d189_rage").effects[0].blocks.at(0)).fall_back);
    const RecordDisembark ramp = std::get<RecordDisembark>(test_record("d189_ramp").effects[0].blocks.at(0));
    EXPECT_EQ(ramp.mode, std::optional<DisembarkMode>(DisembarkMode::Assault));
    EXPECT_EQ(ramp.after, MoveType::Normal);
    EXPECT_TRUE(std::get<RecordDisembark>(test_record("d189_aggressive").effects[0].blocks.at(0)).within);
    EXPECT_TRUE(test_record("d189_aggressive").stratagem->target.embarked);
    EXPECT_TRUE(test_record("d189_vengeance").stratagem->target.embarked_in_targeted);
    EXPECT_EQ(std::get<RecordEmbarkStep>(test_record("d189_duty").effects[0].steps.at(0)).wholly_within_in, 6);
    EXPECT_TRUE(std::get<RecordArrivalDisembark>(test_record("d189_drop_pod").effects[0].blocks.at(0)).assault);
    EXPECT_EQ(std::get<RecordTransportSpaces>(test_record("d189_spaces").effects[1].blocks.at(0)).spaces, 2);
    EXPECT_TRUE(test_record("d189_uplink").effects[0].trigger->embarked);
    EXPECT_EQ(std::get<RecordSelect>(test_record("d189_uplink").effects[0].steps.at(0)).from, RecordFrom::Transport);
    EXPECT_EQ(test_record("d189_attached").muster->bodyguards.size(), 1u);
    EXPECT_EQ(std::get<RecordShootStep>(test_record("d189_snap").effects[0].steps.at(0)).as, RecordShootAs::Snap);
    EXPECT_EQ(std::get<RecordExplosives>(test_record("d189_gheistskull").effects[0].blocks.at(0)).range_in, 18);
    EXPECT_EQ(std::get<RecordReroll>(test_record("d189_eye").effects[0].blocks.at(0)).dice, RecordDice::OnesAndTwos);
}

TEST(D189_Records, MalformedFormsAreRefusedWithTheirReason) {
    const Json has_shot = {{"on", "has_shot"}, {"phase", "shooting"}, {"player", "self"}, {"units", {{"side", "friendly"}}}};
    const Json self = {{"units", {{"side", "friendly"}}}, {"the_trigger_unit", true}};
    const std::vector<std::pair<Json, std::string>> cases{
        // MV1, MV2, MV4, MV5.
        {passive({{"surge_options", {{"objective", "always"}}}}), "\"instead\""},
        {stratagem(has_shot, self,
                   {{{"do", {{{"move", {{"type", "normal"}, {"up_to", 5}, {"end", "anywhere"}}}}}}}}),
         "\"end\" is \"objective_range\""},
        {passive({{"consolidation", {{"objective_mode", true}, {"add", 3}}}}), "in a consolidation block of its own"},
        {passive({{"ineligible", {{"fall_back", false}}}}), "is true or omitted"},
        // TP1, TP2.
        {passive({{"disembark_mode", {{"mode", "rapid"}, {"after", "normal"}}}}), "\"assault\" or \"shock\""},
        {passive({{"disembark_mode", {{"mode", "assault"}, {"after", "fall_back"}}}}), "\"normal\" or \"advance\""},
        {passive({{"disembark_within", true}}), "is a stratagem's"},
        {passive({{"transport_spaces", {{"models", {{"keywords", {"INFANTRY"}}}}, {"spaces", 13}}}}), "0-12 models"},
        {stratagem(has_shot, self, {{{"do", {{{"no_embark", true}}}}}}), "passive blocks with no condition"},
        {stratagem(has_shot, {{"units", {{"side", "friendly"}}}, {"embarked", true}}, {{{"do", {{{"disembark_within", true}}}}}}),
         "the trigger's unit"},
        {ability_json({{{"when", {{"on", "command_phase"}, {"player", "self"}}},
                   {"who", "unit"},
                   {"do", {{{"select", {{"units", {{"side", "friendly"}, {"within_in", 6}}}, {"as", "X"}, {"from", "transport"}}}}}}}}),
         "\"from\": \"transport\" goes with"},
        // AC1.
        {passive({{"eligible", {{"action", {"moved"}}}}}), "an action's condition"},
        // WA1-WA4.
        {passive({{"remove", {{"weapon_ability", "Shiny"}}}}), "is not a weapon ability"},
        {passive({{"remove", {{"weapon_ability", "Melta 2"}}}}), "removing [Melta 2] waits"},
        {passive({{"remove", {{"weapon_ability", "Heavy"}, {"attacks", {{"target", {{"keywords", {"MONSTER"}}}}}}}}}), "no target"},
        {passive({{"rapid_fire", {{"full_range", true}, {"attacks", {{"type", "melee"}}}}}}), "a ranged weapon's"},
        {passive({{"modify", {{"value", "S"}, {"add", 1}, {"attacks", {{"weapons", {"Boltgun"}}, {"not_weapons", {"Bolt pistol"}}}}}}}),
         "or the others"},
        {passive({{"modify", {{"value", "S"}, {"add", 1}, {"attacks", {{"ability", {"Melta 2"}}}}}}}), "names two or more"},
        {passive({{"modify", {{"value", "OC"}, {"add", 1}, {"attacks", {{"ability", {"Melta 2", "Torrent"}}}}}}}),
         "has no \"attacks\""},
        {passive({{"modify", {{"value", "R"}, {"multiply", 2}}}}), "adds or subtracts a number"},
        {passive({{"modify", {{"value", "hazard"}, {"add", 1}}}}), "hazard rolls made for the weapons of a filter"},
        {ability_json({{{"who", "unit"},
                        {"do",
                         {{{"weapon",
                            {{"type", "melee"},
                             {"name", "X"},
                             {"profiles",
                              {{{"name", "X"}, {"range_in", nullptr}, {"A", 1}, {"skill", 3}, {"S", 4}, {"AP", 0}, {"D", 1},
                                {"abilities", Json::array()}}}}}}}}}}}),
         "added to the rule's own models"},
        // RR1.
        {ability_json({{{"who", "unit"}, {"decision", "optional"}, {"do", {{{"reroll", {{"roll", "damage"}, {"dice", "ones_and_twos"}}}}}}}}),
         "a hit, wound or save roll"},
        // ST1, ST2.
        {passive({{"no_stratagems", {{"core", {"Smite"}}}}}), "is not a core stratagem's name"},
        {passive({{"no_stratagems", Json::object()}}), "names \"all\", \"core\" or \"wahapedia\""},
        {passive({{"explosives", {{"range_in", 8}}}}), "more than 15.05's 8\""},
        {stratagem(has_shot, {{"units", {{"side", "friendly"}}}, {"hit", true}},
                   {{{"do", {{{"shoot", {{"at", "trigger"}, {"as", "normal"}, {"normal_if", {{"strength", "below_half"}}}}}}}}}}),
         "widens a Snap shooting"},
        {stratagem(has_shot, {{"units", {{"side", "friendly"}}}, {"hit", true}},
                   {{{"do", {{{"shoot", {{"at", "trigger"}, {"as", "overwatch"}}}}}}}}),
         "\"snap\" or \"normal\""},
    };
    for (const auto& [record, part] : cases) {
        SCOPED_TRACE(record.dump());
        const std::string why = record_refusal(record);
        EXPECT_TRUE(has(why, part)) << why;
    }
    // AT1: a bodyguard part names its leaders.
    Json attached = test_record("d189_attached").json;
    attached["muster"]["bodyguard"][0].erase("leaders");
    EXPECT_TRUE(has(record_refusal(attached), "names its \"leaders\"")) << record_refusal(attached);
}

// ==== MV1: a surge move toward the closest objective instead of a surge target ====

TEST(D189_Surge, TheClosestObjectiveIsSelectedInsteadOfASurgeTarget) {
    Battle b = battle({B("d166_blood_surge"), B("d189_purge")}, 14.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    action::Shoot fire{b.legion, ShootingType::Normal, {}};
    const Model& shooter = b.gs.find_unit(b.legion)->models.front();
    for (std::size_t i = 0; i < shooter.weapons.size(); ++i) {
        if (shooter.weapons[i].name == "Boltgun") fire.shots.push_back(ShotDeclaration{shooter.id, i, 0, b.gants});
    }
    (void)step(b.gs, fire);
    const Faces lethal = [](RollKind k, Side) -> std::optional<int> {
        if (k == RollKind::Hit || k == RollKind::Wound) return 6;
        if (k == RollKind::Save) return 1;
        return std::nullopt;
    };
    drive(b.gs, [](const GameState& g) { return deciding<decision::SurgeMove>(g, Side::B) || !g.pending; }, lethal, 200);
    ASSERT_TRUE(deciding<decision::SurgeMove>(b.gs, Side::B));
    // No objective: no answer instead.
    for (const GameAction& a : legal_actions(b.gs, Side::B)) {
        const auto* s = std::get_if<action::StartSurgeMove>(&a);
        EXPECT_TRUE(s == nullptr || !s->instead);
    }
    // An objective marker 6" north of the Termagants: offered instead, and not with another objective's index.
    const Position north{b.gs.find_unit(b.gants)->models.back().position.x,
                         b.gs.find_unit(b.gants)->models.back().position.y + in(6.0f), 0.0f};
    with_objective(b.gs, north);
    const action::StartSurgeMove instead{b.gants, b.legion, std::size_t{0}, true};
    EXPECT_TRUE(legal(b.gs, Side::B, instead));
    EXPECT_FALSE(legal(b.gs, Side::B, action::StartSurgeMove{b.gants, b.legion, std::size_t{0}}));  // not "objective": true
    EXPECT_TRUE(has(refusal(b.gs, Side::B, action::StartSurgeMove{b.gants, b.legion, std::nullopt, true}), "D-189"));
    EXPECT_TRUE(has(refusal(b.gs, Side::B, action::StartSurgeMove{b.gants, b.legion, std::size_t{1}, true}), "D-189"));
    const std::vector<GameEvent> started = paced(b.gs, instead);
    ASSERT_EQ(events_of<event::SurgeMoveStarted>(started).size(), 1u);
    EXPECT_TRUE(events_of<event::SurgeMoveStarted>(started).front().instead);
    roll(b.gs, {4});
    ASSERT_TRUE(b.gs.flow.move.has_value());
    EXPECT_TRUE(b.gs.flow.move->targets.empty());  // no surge target
    EXPECT_EQ(b.gs.flow.move->toward_objective, std::optional<std::size_t>(0));
    EXPECT_TRUE(b.gs.flow.surges.front().instead);
    // 21.02 After Moving: engaged with no enemy unit at all.
    const Unit& gants = *b.gs.find_unit(b.gants);
    EXPECT_TRUE(surge_after_moving_problems(b.gs, gants, std::nullopt).empty());
    EXPECT_EQ(Json(b.gs.flow).get<FlowState>(), b.gs.flow);  // the units have no points: the flow alone
}

TEST(D189_Surge, TheOfferTheActionAndTheEventKeepInsteadThroughJson) {
    SurgeOffer offer{};
    EXPECT_FALSE(Json(offer).contains("instead"));
    offer.instead = true;
    EXPECT_TRUE(Json(offer).at("instead").get<bool>());
    EXPECT_EQ(Json(offer).get<SurgeOffer>(), offer);
    const GameAction a = action::StartSurgeMove{UnitId{3}, UnitId{2}, std::size_t{1}, true};
    Json j;
    action::to_json(j, a);
    EXPECT_TRUE(j.dump().find("instead") != std::string::npos) << j.dump();
    GameAction back;
    action::from_json(j, back);
    EXPECT_EQ(back, a);
    Json plain;
    action::to_json(plain, GameAction{action::StartSurgeMove{UnitId{3}, UnitId{2}}});
    EXPECT_EQ(plain.dump().find("instead"), std::string::npos);
    const GameEvent e = event::SurgeMoveStarted{UnitId{3}, UnitId{2}, true};
    EXPECT_EQ(Json(e).get<GameEvent>(), e);
}

// ==== MV2: a rule's Normal move that must end within range of an objective ====

TEST(D189_Moves, ARulesMoveMustEndWithinRangeOfAnObjectiveAndBarsEmbarking) {
    Battle b = battle({A("d189_purgation", {})});
    b.gs = at(std::move(b.gs), Stage::Shoot, Side::A);
    // The move in progress as the step starts it (a Normal move of up to 5").
    MoveInProgress mv;
    mv.unit = b.legion;
    mv.type = MoveType::Normal;
    mv.end_in_objective_range = true;
    for (const Model& m : b.gs.find_unit(b.legion)->models) mv.starts.push_back(ModelStart{m.id, m.position, m.facing_deg});
    b.gs.flow.move = mv;
    const auto ends_far = [&b] {
        const std::vector<std::string> p = move_end_problems(b.gs);
        return std::any_of(p.begin(), p.end(), [](const std::string& x) { return has(x, "within range of an objective"); });
    };
    EXPECT_TRUE(ends_far());  // no objective at all
    with_objective(b.gs, Position{in(60), in(44)});
    EXPECT_TRUE(ends_far());  // an objective out of range
    b.gs.mission->objectives.push_back(marker_at(b.gs.find_unit(b.legion)->models.front().position));
    EXPECT_FALSE(ends_far());
    // Without the flag no such problem.
    b.gs.mission->objectives.pop_back();
    b.gs.flow.move->end_in_objective_range = false;
    EXPECT_FALSE(ends_far());
    // JSON: omitted when unset.
    EXPECT_FALSE(Json(*b.gs.flow.move).contains("end_in_objective_range"));
    b.gs.flow.move->end_in_objective_range = true;
    EXPECT_EQ(Json(*b.gs.flow.move).get<MoveInProgress>(), *b.gs.flow.move);
    // Its second effect: not eligible to embark (or charge) until the end of the turn.
    EXPECT_FALSE(record_cannot_embark(b.gs, *b.gs.find_unit(b.legion)));
    in_force(b.gs, "d189_purgation", b.legion, 1);
    EXPECT_TRUE(record_cannot_embark(b.gs, *b.gs.find_unit(b.legion)));
}

// ==== MV3: MOBILE granted ====

TEST(D189_Mobile, AGrantedMobileMovesThroughDenseFeatures) {
    Battle b = battle({A("d189_riders", {"Helbrute"})}, 12.0f, {helbrute()});
    Unit& h = unit_with(b.gs, Side::A, "Helbrute");
    EXPECT_TRUE(has_keyword(h, "MOBILE"));
    EXPECT_TRUE(moves_through_dense(h, h.models.front()));  // 13.06
    Battle plain = battle({}, 12.0f, {helbrute()});
    Unit& p = unit_with(plain.gs, Side::A, "Helbrute");
    EXPECT_FALSE(has_keyword(p, "MOBILE"));
    EXPECT_FALSE(moves_through_dense(p, p.models.front()));
}

TEST(D189_Mobile, AStratagemWhenAUnitIsSelectedToMoveOrDeclaresAChargeGrantsMobileForThePhase) {
    Battle b = battle({A("d189_unstoppable", {})}, 12.0f, {helbrute()});
    const UnitId brute = unit_with(b.gs, Side::A, "Helbrute").id;
    drive(b.gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
    (void)paced(b.gs, action::StartMove{brute, MoveType::Normal, std::nullopt});
    ASSERT_TRUE(window_at(b.gs, WindowTiming::AfterSelectedToMove, Side::A)) << describe(b.gs, *b.gs.pending);
    const std::optional<action::UseStratagem> use = stratagem_offered(b.gs, Side::A, "d189_unstoppable", brute);
    ASSERT_TRUE(use.has_value());
    EXPECT_FALSE(stratagem_offered(b.gs, Side::A, "d189_unstoppable", b.legion).has_value());  // not the unit moving
    (void)paced(b.gs, *use);
    const Unit& h = *b.gs.find_unit(brute);
    EXPECT_TRUE(has_keyword(h, "MOBILE"));
    EXPECT_TRUE(moves_through_dense(h, h.models.front()));
    // The declares_charge moment's window is the same stratagem's.
    const StratagemMoment charge = moment(WindowTiming::AfterChargeDeclared, brute);
    GameState charging = at(b.gs, Stage::Charge, Side::A);
    charging.stratagems = {};
    EXPECT_EQ(use_problem(charging, Side::A, "d189_unstoppable", charge, brute), "");
}

// ==== MV4: the objective consolidation mode regardless of its Before Moving restrictions ====

TEST(D189_Consolidation, TheObjectiveModeIsSelectedRegardlessOfTheModesRestrictions) {
    Battle b = battle({A("d189_supremacy", {})}, 0.6f);  // engaged with the Termagants
    b.gs = at(std::move(b.gs), Stage::Fight, Side::A);
    Unit& l = *b.gs.find_unit(b.legion);
    ASSERT_TRUE(is_engaged(b.gs, l));
    const std::optional<ConsolidationMode> mode = consolidation_mode(b.gs, l);
    ASSERT_TRUE(mode.has_value());
    EXPECT_NE(*mode, ConsolidationMode::Objective);
    with_objective(b.gs, Position{l.models.front().position.x, l.models.front().position.y - in(4.0f), 0.0f});
    EXPECT_FALSE(objective_mode_regardless(b.gs, l));
    EXPECT_TRUE(consolidation_objective_options(b.gs, l).empty());
    in_force(b.gs, "d189_supremacy", b.legion);
    EXPECT_TRUE(objective_mode_regardless(b.gs, l));
    EXPECT_EQ(consolidation_objective_options(b.gs, l), std::vector<std::size_t>{0});
    EXPECT_FALSE(consolidation_choice_problem(b.gs, l, {}, std::size_t{0}).has_value());
    // App 12.08's After Moving holds: it must end unengaged.
    MoveInProgress mv;
    mv.unit = b.legion;
    mv.type = MoveType::Consolidation;
    mv.consolidation_mode = ConsolidationMode::Objective;
    mv.objective = 0;
    mv.objective_regardless = true;
    for (const Model& m : l.models) mv.starts.push_back(ModelStart{m.id, m.position, m.facing_deg});
    b.gs.flow.move = mv;
    const std::vector<std::string> p = move_end_problems(b.gs);
    EXPECT_TRUE(std::any_of(p.begin(), p.end(), [](const std::string& x) { return has(x, "unengaged"); }));
    EXPECT_EQ(Json(mv).get<MoveInProgress>(), mv);
    EXPECT_TRUE(Json(mv).at("objective_regardless").get<bool>());
}

// ==== MV5: no Fall Back move ====

TEST(D189_FallBack, AUnitWhoseRuleSaysSoCannotFallBack) {
    for (const bool rage : {false, true}) {
        SCOPED_TRACE(rage);
        Battle b = rage ? battle({A("d189_rage")}, 0.6f) : battle({}, 0.6f);
        drive(b.gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
        const action::StartMove fall_back{b.legion, MoveType::FallBack, FallBackMode::OrderedRetreat};
        EXPECT_EQ(legal(b.gs, Side::A, fall_back), !rage);
        EXPECT_EQ(has(refusal(b.gs, Side::A, fall_back), "D-189"), rage);
        EXPECT_TRUE(legal(b.gs, Side::A, action::StartMove{b.legion, MoveType::RemainStationary, std::nullopt}));
    }
}

// ==== TP1: a TRANSPORT's assault and shock disembarks; within the set-up distance; a rule's embark and disembark ====

TEST(D189_Disembark, AnAssaultDisembarkAfterTheTransportsNormalMoveAndAShockOneAfterItsAdvance) {
    Ride r = ride({A("d189_ramp", {"Chaos Rhino"}), A("d189_rapid", {"Chaos Rhino"})});
    drive(r.gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
    const action::StartDisembark assault{r.legion, DisembarkMode::Assault};
    const action::StartDisembark shock{r.legion, DisembarkMode::Shock};
    EXPECT_FALSE(legal(r.gs, Side::A, assault));  // the Rhino hasn't moved
    EXPECT_TRUE(has(refusal(r.gs, Side::A, assault), "18.06 (D-189)"));
    GameState normal = r.gs;
    normal.find_unit(r.rhino)->phase_flags.made_normal_move = true;
    normal.pending = compute_decision(normal);
    EXPECT_TRUE(legal(normal, Side::A, assault));
    EXPECT_FALSE(legal(normal, Side::A, shock));
    GameState advanced = r.gs;
    advanced.find_unit(r.rhino)->turn_flags.advanced = true;
    advanced.pending = compute_decision(advanced);
    EXPECT_TRUE(legal(advanced, Side::A, shock));
    EXPECT_FALSE(legal(advanced, Side::A, assault));  // app 18.06: not after an advance move
    // The assault disembark: set up wholly within 3", still eligible to declare a charge.
    (void)paced(normal, assault);
    const std::optional<action::DeployUnit> spot = propose_disembark(normal, r.legion, DisembarkMode::Assault);
    ASSERT_TRUE(spot.has_value());
    (void)paced(normal, *spot);
    const Unit* l = normal.find_unit(r.legion);
    ASSERT_NE(l, nullptr);
    EXPECT_FALSE(l->turn_flags.cannot_charge);
    EXPECT_FALSE(l->battle_shocked);
    // The shock disembark: not eligible to declare a charge (app 18.07).
    (void)paced(advanced, shock);
    const std::optional<action::DeployUnit> shocked = propose_disembark(advanced, r.legion, DisembarkMode::Shock);
    ASSERT_TRUE(shocked.has_value());
    (void)paced(advanced, *shocked);
    EXPECT_TRUE(advanced.find_unit(r.legion)->turn_flags.cannot_charge);
    // Without the records: neither mode.
    Ride plain = ride({});
    drive(plain.gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
    plain.gs.find_unit(plain.rhino)->phase_flags.made_normal_move = true;
    plain.gs.pending = compute_decision(plain.gs);
    EXPECT_FALSE(legal(plain.gs, Side::A, action::StartDisembark{plain.legion, DisembarkMode::Assault}));
}

TEST(D189_Disembark, AggressiveDisembarkationSetsUpWithinTheSetUpDistance) {
    Ride r = ride({A("d189_aggressive", {})});
    drive(r.gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
    (void)paced(r.gs, action::StartDisembark{r.legion, DisembarkMode::Tactical});
    ASSERT_TRUE(window_at(r.gs, WindowTiming::AfterSelectedToMove, Side::A)) << describe(r.gs, *r.gs.pending);
    const std::optional<action::UseStratagem> use = stratagem_offered(r.gs, Side::A, "d189_aggressive", r.legion);
    ASSERT_TRUE(use.has_value());
    EXPECT_FALSE(record_disembark_within(r.gs, *find_unit_anywhere(r.gs, r.legion)));
    (void)paced(r.gs, *use);
    EXPECT_TRUE(record_disembark_within(r.gs, *find_unit_anywhere(r.gs, r.legion)));
    ASSERT_TRUE(deciding<decision::DisembarkSetUp>(r.gs, Side::A)) << describe(r.gs, *r.gs.pending);
    // A set-up with a model 3" away edge to edge but not wholly within 3" of the Rhino.
    std::optional<action::DeployUnit> spot = propose_disembark(r.gs, r.legion, DisembarkMode::Tactical);
    ASSERT_TRUE(spot.has_value());
    const Model& hull = r.gs.find_unit(r.rhino)->models.front();
    ModelPlacement& last = spot->models.back();
    const float dx = last.position.x - hull.position.x;
    const float dy = last.position.y - hull.position.y;
    const float d = std::hypot(dx, dy);
    const float reach = d - (d - hull.base.diameter_mm / 2.0f) + in(2.9f);  // the hull's edge plus 2.9"
    last.position = Position{hull.position.x + dx / d * reach, hull.position.y + dy / d * reach, 0.0f};
    EXPECT_TRUE(refusal(r.gs, Side::A, *spot).empty()) << refusal(r.gs, Side::A, *spot);
}

TEST(D189_Disembark, ARetriedCombatDisembarkResolvesItsSelectionsRulesBeforeItsSetUp) {
    // Codex on PR 150: a Combat Disembark tried again in the phase (its hazard rolls stand, D-005) still resolves the
    // rules its selection triggered (Aggressive Disembarkation's window) before its set-up.
    GameState gs = build(scenario_with({embarked_in(legionaries(), 1), rhino(30.0f)}, {termagants(), termagants(40.0f)},
                                       {A("d189_aggressive", {})}));
    const UnitId legion = gs.embarked.at(0).unit.id;
    drive(gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
    // The Rhino in the open, ringed by twenty Termagants 1" from its hull: no Tactical set-up (18.04: Combat).
    Model& hull = unit_with(gs, Side::A, "Chaos Rhino").models.front();
    hull.position = Position{in(30.0f), in(22.0f), 0.0f};
    std::vector<Model*> ring;
    for (Unit& u : gs.units) {
        if (u.side != Side::B) continue;
        for (Model& m : u.models) ring.push_back(&m);
    }
    ASSERT_EQ(ring.size(), 20u);
    const float radius = std::max(hull.base.diameter_mm, hull.base.length_mm) / 2.0f + in(1.0f) + 14.25f;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        ring[i]->position = point_around(hull.position, radius, 360.0 * static_cast<double>(i) / static_cast<double>(ring.size()));
    }
    ASSERT_FALSE(propose_disembark(gs, legion, DisembarkMode::Tactical).has_value());
    ASSERT_TRUE(legal(gs, Side::A, action::StartDisembark{legion, DisembarkMode::Combat}));
    (void)paced(gs, action::StartDisembark{legion, DisembarkMode::Combat});
    ASSERT_TRUE(window_at(gs, WindowTiming::AfterSelectedToMove, Side::A)) << describe(gs, *gs.pending);
    EXPECT_TRUE(gs.flow.disembark->selection_rules);
    (void)paced(gs, action::DeclineStratagems{});
    (void)roll(gs, {6, 6, 6, 6, 6});  // no hazard roll fails
    ASSERT_TRUE(deciding<decision::DisembarkSetUp>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_FALSE(gs.flow.disembark->selection_rules);  // cleared by the hazard rolls
    (void)paced(gs, action::CancelDisembark{legion});
    ASSERT_TRUE(move_units_of(gs, 1, Side::A)) << describe(gs, *gs.pending);
    // Again: its hazard rolls stand, and its selection's window still comes first.
    (void)paced(gs, action::StartDisembark{legion, DisembarkMode::Combat});
    ASSERT_TRUE(gs.flow.disembark.has_value());
    EXPECT_TRUE(gs.flow.disembark->hazards_made);
    EXPECT_TRUE(gs.flow.disembark->selection_rules);
    const Json j = Json(*gs.flow.disembark);
    EXPECT_TRUE(j.at("selection_rules").get<bool>());
    EXPECT_EQ(j.get<DisembarkInProgress>(), *gs.flow.disembark);
    ASSERT_TRUE(window_at(gs, WindowTiming::AfterSelectedToMove, Side::A)) << describe(gs, *gs.pending);
    ASSERT_TRUE(stratagem_offered(gs, Side::A, "d189_aggressive", legion).has_value());
    (void)paced(gs, action::DeclineStratagems{});
    EXPECT_TRUE(deciding<decision::DisembarkSetUp>(gs, Side::A)) << describe(gs, *gs.pending);  // no hazard roll again
}

TEST(D189_Embark, ARulesEmbarkIsNoChoiceAndWhollyWithinItsRange) {
    Ride r = ride({});
    drive(r.gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
    // Disembark first (Tactical), then embark by the rule.
    (void)paced(r.gs, action::StartDisembark{r.legion, DisembarkMode::Tactical});
    const std::optional<action::DeployUnit> spot = propose_disembark(r.gs, r.legion, DisembarkMode::Tactical);
    ASSERT_TRUE(spot.has_value());
    (void)paced(r.gs, *spot);
    GameState gs = r.gs;
    gs.find_unit(r.legion)->turn_flags.disembarked = false;
    gs.find_unit(r.legion)->turn_flags.set_up_this_turn = false;
    gs.flow.move.reset();
    gs.flow.embark = r.legion;
    gs.flow.embark_rule_in = 6;
    gs.pending = compute_decision(gs);
    ASSERT_TRUE(deciding<decision::Embark>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_FALSE(legal(gs, Side::A, action::DeclineEmbark{r.legion}));
    EXPECT_TRUE(has(refusal(gs, Side::A, action::DeclineEmbark{r.legion}), "D-189"));
    EXPECT_TRUE(legal(gs, Side::A, action::Embark{r.legion, r.rhino}));
    EXPECT_FALSE(rule_embark_problem(gs, r.legion, r.rhino, 6).has_value());
    // Beyond 6" (wholly within): refused. Every model 8" further from the hull, along the first model's direction.
    {
        const Position hull = gs.find_unit(r.rhino)->models.front().position;
        const Position first = gs.find_unit(r.legion)->models.front().position;
        const float d = std::hypot(first.x - hull.x, first.y - hull.y);
        ASSERT_GT(d, 0.0f);
        for (Model& m : gs.find_unit(r.legion)->models) {
            m.position.x += (first.x - hull.x) / d * in(8.0f);
            m.position.y += (first.y - hull.y) / d * in(8.0f);
        }
    }
    EXPECT_TRUE(has(rule_embark_problem(gs, r.legion, r.rhino, 6).value_or(""), "wholly within 6\""));
    EXPECT_EQ(Json(gs.flow).at("embark_rule_in").get<int>(), 6);
    EXPECT_EQ(Json(gs).get<GameState>(), gs);
}

TEST(D189_Embark, TheTargetFilterReadsATransportItCanEmbarkWithin) {
    Ride r = ride({A("d189_duty", {})});
    drive(r.gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
    (void)paced(r.gs, action::StartDisembark{r.legion, DisembarkMode::Tactical});
    const std::optional<action::DeployUnit> spot = propose_disembark(r.gs, r.legion, DisembarkMode::Tactical);
    ASSERT_TRUE(spot.has_value());
    (void)paced(r.gs, *spot);
    GameState gs = at(r.gs, Stage::Fight, Side::A);
    gs.flow.battle_round = 2;  // not set up this turn
    Unit& l = *gs.find_unit(r.legion);
    l.turn_flags = {};
    l.phase_flags.eligible_to_fight_this_phase = true;
    RecordUnitFilter f;
    f.embark_within_in = 6;
    EXPECT_TRUE(record_unit_matches(gs, f, Side::A, l));
    for (Model& m : l.models) m.position.y -= in(10.0f);
    EXPECT_FALSE(record_unit_matches(gs, f, Side::A, l));
}

TEST(D189_Disembark, ARulesDisembarkTargetsAUnitEmbarkedWithinTheTargetedTransport) {
    Ride r = ride({A("d189_vengeance", {})});
    GameState gs = at(r.gs, Stage::Shoot, Side::B);
    const Stratagem s = stratagem_named(gs, Side::A, "d189_vengeance");
    StratagemMoment m = moment(WindowTiming::AfterShooting, r.gants);
    // The Termagants did not target the Rhino.
    EXPECT_TRUE(has(faction_stratagem_problem(gs, Side::A, s, m, {r.legion}, std::nullopt).value_or(""),
                    "embarked within a TRANSPORT the attacking unit targeted"));
    // A unit on the battlefield is no target.
    EXPECT_TRUE(has(faction_stratagem_problem(gs, Side::A, s, m, {r.rhino}, std::nullopt).value_or(""),
                    "embarked within a TRANSPORT"));
}

TEST(D189_Disembark, ARulesDisembarkTargetsAUnitWhoseTransportTheAttacksTargeted) {
    // M177 (D-193, the review): a has_shot WHEN's targets are the window's (the attacks are resolved, so the deferred
    // shooting's selections are gone), as D-192's F1.
    Ride r = ride({A("d189_vengeance", {})});
    GameState gs = at(r.gs, Stage::Shoot, Side::B);
    ASSERT_FALSE(gs.flow.deferred_shooting.has_value());
    const Stratagem s = stratagem_named(gs, Side::A, "d189_vengeance");
    StratagemMoment m = moment(WindowTiming::AfterShooting, r.gants);
    m.targets = {r.rhino};
    EXPECT_FALSE(has(faction_stratagem_problem(gs, Side::A, s, m, {r.legion}, std::nullopt).value_or(""),
                     "TARGET")) << faction_stratagem_problem(gs, Side::A, s, m, {r.legion}, std::nullopt).value_or("");
    m.targets = {r.gants};
    EXPECT_TRUE(has(faction_stratagem_problem(gs, Side::A, s, m, {r.legion}, std::nullopt).value_or(""),
                    "embarked within a TRANSPORT the attacking unit targeted"));
    // The trigger's targets reach the window for a stratagem whose TARGET is embarked within a targeted TRANSPORT, so
    // it is offered as the attacks are resolved.
    detail::Trigger t;
    t.kind = RecordTrigger::HasShot;
    t.unit = r.gants;
    t.targets = {r.rhino};
    detail::Events events;
    ASSERT_TRUE(detail::fire_trigger(gs, t, events));
    const auto w = std::find_if(gs.flow.rule_queue.begin(), gs.flow.rule_queue.end(),
                                [](const QueuedRule& q) { return q.offer && q.offer->sides == std::vector<Side>{Side::A}; });
    ASSERT_NE(w, gs.flow.rule_queue.end());
    EXPECT_EQ(w->offer->targets, std::vector<UnitId>{r.rhino});
}

TEST(D189_Disembark, DropPodAssaultsEmbarkedUnitsMakeAnAssaultDisembark) {
    const RecordArrivalDisembark a = std::get<RecordArrivalDisembark>(test_record("d189_drop_pod").effects[0].blocks.at(0));
    EXPECT_TRUE(a.assault);
    EXPECT_EQ(a.more_than_in, 8);
    EXPECT_EQ(disembark_mode_name(DisembarkMode::Assault), "Assault");
    EXPECT_EQ(disembark_mode_rule(DisembarkMode::Shock), "18.07");
    EXPECT_EQ(disembark_mode_from_name("Shock"), std::optional<DisembarkMode>(DisembarkMode::Shock));
    DisembarkInProgress d;
    d.unit = UnitId{2};
    d.transport = UnitId{1};
    d.mode = DisembarkMode::Assault;
    EXPECT_FALSE(Json(d).contains("by_rule"));
    d.by_rule = true;
    EXPECT_EQ(Json(d).get<DisembarkInProgress>(), d);
}

// ==== TP2: transport data ====

TEST(D189_Transport, ModelsTakeTheSpacesTheRuleSays) {
    Ride r = ride({A("d189_spaces")});
    const Unit& rhino = *r.gs.find_unit(r.rhino);
    const Unit& l = *find_unit_anywhere(r.gs, r.legion);
    // The Aspiring Champion 0, the four Legionaries 2 each.
    EXPECT_EQ(unit_spaces(*rhino.transport, l, &r.gs), 8);
    EXPECT_EQ(unit_spaces(*rhino.transport, l), 5);
    EXPECT_EQ(spaces_used(r.gs, r.rhino), 8);
}

TEST(D189_Transport, NoUnitEmbarksWithinATransportWithTheRule) {
    Ride r = ride({A("d189_complete", {"Chaos Rhino"})});
    EXPECT_TRUE(record_no_embark(r.gs, *r.gs.find_unit(r.rhino)));
    drive(r.gs, [](const GameState& g) { return move_units_of(g, 1, Side::A); });
    (void)paced(r.gs, action::StartDisembark{r.legion, DisembarkMode::Tactical});
    const std::optional<action::DeployUnit> spot = propose_disembark(r.gs, r.legion, DisembarkMode::Tactical);
    ASSERT_TRUE(spot.has_value());
    (void)paced(r.gs, *spot);
    GameState gs = r.gs;
    gs.flow.battle_round = 2;
    gs.find_unit(r.legion)->turn_flags = {};
    EXPECT_TRUE(has(embark_problem(gs, r.legion, r.rhino).value_or(""), "D-189: no unit can embark"));
}

TEST(D189_Transport, ALeaderEmbarksWhereItsBodyguardCan) {
    const RecordEmbarkAsBodyguard x = std::get<RecordEmbarkAsBodyguard>(test_record("d189_authority").effects[0].blocks.at(0));
    (void)x;
    Ride r = ride({A("d189_authority", {"Legionaries"})});
    const Unit& l = *find_unit_anywhere(r.gs, r.legion);
    EXPECT_TRUE(record_embarks_as_bodyguard(r.gs, l, l.models.front()));
}

TEST(D189_Transport, AnEmbarkedUnitsRuleIsHeardAndMeasuredFromItsTransport) {
    // The rule on both units of Legionaries: only the embarked one's is heard (its "if": {"embarked": true}).
    Ride r = ride({A("d189_uplink")}, {legionaries(50.0f)});
    UnitId other{};
    for (const Unit& u : r.gs.units) {
        if (u.side == Side::A && u.id != r.rhino) other = u.id;
    }
    // The other unit 4" east of the Rhino's hull, the first model; the rest in a row behind it.
    const Model& hull = r.gs.find_unit(r.rhino)->models.front();
    Unit& o = *r.gs.find_unit(other);
    row_at(o, mm_to_inches(hull.position.x + hull.base.diameter_mm / 2.0f) + 4.5f, mm_to_inches(hull.position.y));
    drive(r.gs, [](const GameState& g) {
        return g.flow.battle_round == 1 && g.flow.stage == Stage::StartOfMovementPhase &&
               window_at(g, WindowTiming::StartOfPhase, Side::A);
    });
    std::vector<action::UseRule> uses;
    for (const GameAction& a : legal_actions(r.gs, Side::A)) {
        if (const auto* u = std::get_if<action::UseRule>(&a)) uses.push_back(*u);
    }
    ASSERT_EQ(uses.size(), 1u);
    EXPECT_EQ(uses.front().unit, std::optional<UnitId>(r.legion));
    (void)paced(r.gs, uses.front());
    ASSERT_TRUE(deciding<decision::SelectRuleTargets>(r.gs, Side::A)) << describe(r.gs, *r.gs.pending);
    bool offers_other = false;
    for (const GameAction& a : legal_actions(r.gs, Side::A)) {
        const auto* s = std::get_if<action::SelectRuleTargets>(&a);
        if (s != nullptr && std::find(s->units.begin(), s->units.end(), other) != s->units.end()) offers_other = true;
    }
    EXPECT_TRUE(offers_other);  // within 6" of the TRANSPORT
}

TEST(D189_Transport, ATargetCarryingAUnitOfSomeKeywords) {
    Ride r = ride({A("d189_storm", {})});
    RecordUnitFilter f;
    RecordUnitFilter carried;
    carried.keywords = {"INFANTRY"};
    f.carrying = {carried};
    EXPECT_TRUE(record_unit_matches(r.gs, f, Side::A, *r.gs.find_unit(r.rhino)));
    f.carrying.front().keywords = {"VEHICLE"};
    EXPECT_FALSE(record_unit_matches(r.gs, f, Side::A, *r.gs.find_unit(r.rhino)));
}

// ==== AC1: action eligibility (16.01) ====

TEST(D189_Actions, EngagedBattleShockedAdvancedOrFallenBackUnitsStartActionsByTheirRules) {
    for (const std::string& rule : {std::string(), std::string("d189_mainstay"), std::string("d189_flexible")}) {
        SCOPED_TRACE(rule);
        Battle b = rule.empty() ? battle({}) : battle({A(rule)});
        b.gs = at(std::move(b.gs), Stage::Shoot, Side::A);
        Unit& l = *b.gs.find_unit(b.legion);
        l.battle_shocked = true;
        EXPECT_EQ(start_action_eligibility_problem(b.gs, l).has_value(), rule != "d189_mainstay");
        l.battle_shocked = false;
        l.turn_flags.advanced = true;
        EXPECT_EQ(start_action_eligibility_problem(b.gs, l).has_value(), rule != "d189_flexible");
        l.turn_flags.advanced = false;
        l.turn_flags.fell_back = true;
        EXPECT_EQ(start_action_eligibility_problem(b.gs, l).has_value(), rule != "d189_flexible");
        l.turn_flags.fell_back = false;
        // 01.07 ends a battle-shocked unit's action, except where it can start one so (FAQ Q17).
        l.battle_shocked = true;
        EXPECT_EQ(battle_shock_ends_action(b.gs, l), rule != "d189_mainstay");
        l.battle_shocked = false;
        EXPECT_FALSE(battle_shock_ends_action(b.gs, l));
        // Having started an action this turn bars shooting (16.01), except by Tactical Mainstay.
        l.turn_flags.started_action = true;
        EXPECT_EQ(action_bars_shooting(b.gs, l), rule != "d189_mainstay");
    }
}

// ==== AT1: a bodyguard list widened by the bodyguard's rule ====

TEST(D189_Attach, ALeaderThatCanLeadLegionariesCanLeadTheRulesDatasheet) {
    const Faction& f = csm();
    // The rule on Havocs, whom a Chaos Lord can't lead (its bodyguards: Chosen, Legionaries, Nemesis Claw, Red Corsairs
    // Raiders).
    std::string havocs_id;
    for (const CatalogueDatasheet& d : f.loaded.data->datasheets) {
        if (d.path && *d.path == "data/units/chaos_chaos_space_marines/havocs.json") havocs_id = d.id;
    }
    ASSERT_FALSE(havocs_id.empty());
    Json attached = test_record("d189_attached").json;
    attached["source"]["datasheet"] = havocs_id;
    auto records = std::make_shared<RuleRecords>(*f.loaded.records);
    records->records.push_back(parse_rule_record(attached, "test"));
    records->files.push_back("test");
    const ArmyList list = csm_strike_force();  // a Chaos Lord at 1
    const Datasheet lord = stock_resolver()(list.units.at(1).unit_file);
    const std::vector<std::string> before = roster_bodyguards(*f.loaded.data, list, 1, lord, nullptr, f.loaded.records.get());
    const std::vector<std::string> after = roster_bodyguards(*f.loaded.data, list, 1, lord, nullptr, records.get());
    ASSERT_NE(std::find(before.begin(), before.end(), "Legionaries"), before.end());
    EXPECT_EQ(std::find(before.begin(), before.end(), "Havocs"), before.end());
    EXPECT_NE(std::find(after.begin(), after.end(), "Havocs"), after.end());
}

// ==== WA1: weapon abilities removed and granted, [RAPID FIRE] at full range ====

TEST(D189_Weapons, HeavyIsRemovedFromTheUnitsRangedWeapons) {
    // No CSM weapon of ours has [HEAVY]: a heavy bolter profile read for the unit's model.
    WeaponProfile heavy;
    heavy.name = "Heavy bolter";
    heavy.range_mm = in(36.0f);
    heavy.abilities = {parse_weapon_ability("Heavy"), parse_weapon_ability("Sustained Hits 1")};
    Battle b = battle({A("d189_walking")});
    const Unit& l = *b.gs.find_unit(b.legion);
    const Model& m = l.models.front();
    ASSERT_TRUE(heavy.has<ability::Heavy>());
    EXPECT_FALSE(weapon_abilities(b.gs, l, m, heavy).has<ability::Heavy>());
    EXPECT_TRUE(weapon_abilities(b.gs, l, m, heavy).removed<ability::Heavy>());
    EXPECT_TRUE(weapon_abilities(b.gs, l, m, heavy).has<ability::SustainedHits>());  // only [HEAVY]
    Battle plain = battle({});
    const Unit& pl = *plain.gs.find_unit(plain.legion);
    EXPECT_TRUE(weapon_abilities(plain.gs, pl, pl.models.front(), heavy).has<ability::Heavy>());
}

TEST(D189_Weapons, ABlastGrantedAgainstSomeTargetsIsCheckedWhenTheyAreSelected) {
    // Codex on PR 150: a [BLAST] a record grants only for attacks at MONSTER units makes the weapon a [BLAST] weapon when
    // that target is selected: the Legionaries' boltguns cannot target a Norn Assimilator engaged with their Helbrute
    // (17.03's Rules Appendix FAQ), as boltguns without the grant can; at the unengaged Norn Assimilator they can.
    const Json assimilator = unit_json("tyranids/norn_assimilator.json",
                                       {{"Norn Assimilator", 1, {"Monstrous scything talons", "Toxinjecter harpoon"}}},
                                       30.0f);
    const auto game = [&](bool record, bool engaged) {
        std::vector<Rec> records;
        if (record) records.push_back(A("d189_ordnance"));
        GameState gs = build(scenario_with({legionaries(), helbrute()}, {assimilator}, records));
        Model& n = unit_with(gs, Side::B, "Norn Assimilator").models.front();
        Model& h = unit_with(gs, Side::A, "Helbrute").models.front();
        n.position = Position{in(30.0f), in(30.0f), 0.0f};
        h.position = Position{in(5.0f), in(5.0f), 0.0f};
        for (float y = 30.0f; engaged && y > 10.0f; y -= 0.1f) {
            h.position = Position{in(30.0f), in(y), 0.0f};
            if (base_distance(pose_of(h), pose_of(n)) <= in(1.0f)) break;
        }
        row_at(unit_with(gs, Side::A, "Aspiring Champion"), 10.0f, 30.0f);
        return gs;
    };
    const auto boltgun_at_norn = [](GameState& gs) {
        const Unit& l = unit_with(gs, Side::A, "Aspiring Champion");
        const UnitId norn = unit_with(gs, Side::B, "Norn Assimilator").id;
        int n = 0;
        for (const ShotDeclaration& d : shot_options(gs, l, ShootingType::Normal)) {
            const Model& m = *std::find_if(l.models.begin(), l.models.end(), [&d](const Model& x) { return x.id == d.model; });
            if (d.target == norn && m.weapons.at(d.weapon_index).name == "Boltgun") ++n;
        }
        return n;
    };
    GameState with = game(true, true);
    const Unit& norn = unit_with(with, Side::B, "Norn Assimilator");
    ASSERT_TRUE(is_engaged(with, norn));
    EXPECT_EQ(boltgun_at_norn(with), 0);
    const Unit& l = unit_with(with, Side::A, "Aspiring Champion");
    const Model& champion = l.models.front();
    const ShotDeclaration shot{champion.id, weapon_index(champion, "Boltgun"), 0, norn.id};
    const std::vector<std::string> problems = shot_problems(with, l, ShootingType::Normal, std::span(&shot, 1));
    EXPECT_TRUE(std::any_of(problems.begin(), problems.end(), [](const std::string& p) {
        return has(p, "17.03") && has(p, "[BLAST]");
    }));
    GameState without = game(false, true);
    EXPECT_EQ(boltgun_at_norn(without), 5);
    GameState apart = game(true, false);
    ASSERT_FALSE(is_engaged(apart, unit_with(apart, Side::B, "Norn Assimilator")));
    EXPECT_EQ(boltgun_at_norn(apart), 5);
}

TEST(D189_Weapons, CleaveIsGrantedToMeleeAttacks) {
    Battle b = battle({A("d189_fray")}, 0.6f);
    const Unit& l = *b.gs.find_unit(b.legion);
    const Unit& t = *b.gs.find_unit(b.gants);
    const RecordAttackEffects fx =
        record_attack_effects(b.gs, l, l.models.front(), weapon_of(l.models.front(), "Close combat weapon"), t);
    const bool cleave = std::any_of(fx.granted.begin(), fx.granted.end(),
                                    [](const WeaponAbility& a) { return std::holds_alternative<ability::Cleave>(a); });
    EXPECT_TRUE(cleave);
}

TEST(D189_Weapons, RapidFireBenefitsAtTheWeaponsFullRange) {
    // The Rhino's combi-bolter [RAPID FIRE 2], about 18" from the Termagants: beyond its half range (12").
    const auto rhino_dice = [](const std::vector<Rec>& records) {
        Ride r = ride(records);  // the Legionaries embarked within it (18.01: a DEDICATED TRANSPORT carries a unit)
        Model& hull = r.gs.find_unit(r.rhino)->models.front();
        const Model& g = r.gs.find_unit(r.gants)->models.front();
        const float half = std::max(hull.base.diameter_mm, hull.base.length_mm) / 2.0f;
        hull.position = Position{g.position.x, g.position.y - g.base.diameter_mm / 2.0f - in(18.0f) - half, 0.0f};
        return attack_dice(r.gs, hull, "Combi-bolter", *r.gs.find_unit(r.gants));
    };
    EXPECT_EQ(rhino_dice({}), 2);
    EXPECT_EQ(rhino_dice({A("d189_patterns", {"Chaos Rhino"})}), 4);  // 24.30 [RAPID FIRE 2] at the weapon's full range
    // Codex on PR 150: a filter on the attack's S against the target's T is read once the S is known (the second pass):
    // the combi-bolter's S5 beats the Termagants' T3.
    EXPECT_EQ(rhino_dice({A("d189_patterns_strong", {"Chaos Rhino"})}), 4);
    EXPECT_EQ(rhino_dice({A("d189_patterns_weak", {"Chaos Rhino"})}), 2);
}

TEST(D189_Weapons, AStratagemRemovesBlastAndGrantsCloseQuartersToTorrentWeapons) {
    const RuleRecord r = test_record("d189_forged");
    EXPECT_TRUE(std::holds_alternative<RecordRemoveAbility>(r.effects[0].blocks.at(0)));
    EXPECT_TRUE(std::holds_alternative<RecordGrant>(r.effects[0].blocks.at(1)));
    WeaponProfile flamer;
    flamer.name = "Flamer";
    flamer.abilities = {parse_weapon_ability("Torrent"), parse_weapon_ability("Blast")};
    WeaponAbilities w(flamer);
    EXPECT_TRUE(w.has<ability::Blast>());
    w.remove(SourcedAbility{ability::Blast{}, ModifierSource{std::nullopt, 0}});
    EXPECT_TRUE(w.removed<ability::Blast>());
    EXPECT_FALSE(w.has<ability::Blast>());
}

TEST(D189_Weapons, DuplicatedDiceAbilitiesTakeTheBestInstance) {
    // 24.02 (D-071, D-104; Codex on PR 150): a granted [BLAST 2] beside the weapon's own [BLAST 1] is the instance
    // selected, whichever comes first (more attack dice are never worse for the attacker), and so for [CLEAVE] and
    // [RAPID FIRE] (a random X by its mean).
    WeaponProfile w;
    w.name = "Launcher";
    w.kind = WeaponKind::Ranged;
    w.range_mm = in(24.0f);
    w.attacks = DiceExpr::fixed(1);
    WeaponSelection sel;
    sel.target_models_at_selection = 10;
    sel.target_within_half_range = true;
    const auto dice = [&](std::vector<WeaponAbility> abilities) {
        w.abilities = std::move(abilities);
        return selection_dice(w, sel, AttackContext{});
    };
    EXPECT_EQ(dice({ability::Blast{1}, ability::Blast{2}}).dice, 5);   // 1 + 2 x (10 / 5)
    EXPECT_EQ(dice({ability::Blast{2}, ability::Blast{1}}).dice, 5);
    EXPECT_EQ(dice({ability::Cleave{1}, ability::Cleave{3}}).dice, 7);  // 1 + 3 x 2
    EXPECT_EQ(dice({ability::RapidFire{1}, ability::RapidFire{2}}).dice, 3);
    const SelectionDice random = dice({ability::RapidFire{1}, ability::RapidFire{0, DiceExpr{1, 3, 0}}});
    EXPECT_EQ(random.rapid_fire, (DiceExpr{1, 3, 0}));  // D3's mean of 2 beats 1
    EXPECT_EQ(dice({ability::RapidFire{0, DiceExpr{1, 3, 0}}, ability::RapidFire{2}}).dice, 3);  // a tie: the fixed one
}

// ==== WA2: effects on weapons by name, "other" weapons and by abilities ====

TEST(D189_Weapons, ANamedWeaponAndTheOtherMeleeWeaponsHaveTheirOwnModifiers) {
    Battle b = battle({A("d189_throttle")}, 0.6f);
    const Unit& l = *b.gs.find_unit(b.legion);
    const Unit& t = *b.gs.find_unit(b.gants);
    const Model& champion = l.models.front();
    const AttackProfile ccw = attack_profile(b.gs, champion, "Close combat weapon", t, kFighting);
    EXPECT_EQ(ccw.hit_modifier, 1);
    Battle plain = battle({}, 0.6f);
    const Unit& pl = *plain.gs.find_unit(plain.legion);
    const AttackProfile base = attack_profile(plain.gs, pl.models.front(), "Close combat weapon", *plain.gs.find_unit(plain.gants),
                                              kFighting);
    EXPECT_EQ(ccw.damage, base.damage);  // not an "other" weapon
}

TEST(D189_Weapons, AttacksWithEitherAbilityHavePlus2S) {
    Battle b = battle({A("d189_forgefather", {"Havocs"})}, 12.0f, {havocs()});
    const Unit& h = unit_with(b.gs, Side::A, "Havoc Champion");
    const Unit& t = *b.gs.find_unit(b.gants);
    row_below(unit_with(b.gs, Side::A, "Havoc Champion"), t.models.front(), 6.0f);
    const Model& champion = h.models.front();
    const Model& lascannon = h.models.back();
    EXPECT_EQ(attack_profile(b.gs, champion, "Flamer", t, kShooting).strength, 6);            // [TORRENT]: 4 + 2
    EXPECT_EQ(attack_profile(b.gs, lascannon, "Havoc lascannon", t, kShooting).strength, 12);  // neither
}

// ==== WA3: a Range modifier ====

TEST(D189_Weapons, RangedWeaponsHavePlus6InchesRange) {
    Battle b = battle({A("d189_kraken")}, 26.0f);  // the boltgun's 24" short of the Termagants
    const Unit& l = *b.gs.find_unit(b.legion);
    const Model& m = l.models.back();
    const WeaponProfile& boltgun = weapon_of(m, "Boltgun");
    ASSERT_TRUE(boltgun.range_mm.has_value());
    EXPECT_NEAR(*record_weapon_range_mm(b.gs, l, m, boltgun), *boltgun.range_mm + in(6.0f), 0.5f);
    const WeaponProfile& ccw = weapon_of(m, "Close combat weapon");
    EXPECT_FALSE(record_weapon_range_mm(b.gs, l, m, ccw).has_value());  // no Range
    Battle plain = battle({}, 26.0f);
    const Unit& pl = *plain.gs.find_unit(plain.legion);
    EXPECT_EQ(record_weapon_range_mm(plain.gs, pl, pl.models.back(), weapon_of(pl.models.back(), "Boltgun")), boltgun.range_mm);
}

// ==== WA4: a weapon added to the bearer ====

TEST(D189_Weapons, TheBearerHasTheAddedWeapon) {
    Battle b = battle({A("d189_sword")});
    const Unit& l = *b.gs.find_unit(b.legion);
    for (const Model& m : l.models) {
        EXPECT_TRUE(std::any_of(m.weapons.begin(), m.weapons.end(), [](const Weapon& w) { return w.name == "Imperium's sword"; }))
            << m.type_name;
    }
    Battle plain = battle({});
    const Model& m = plain.gs.find_unit(plain.legion)->models.front();
    EXPECT_FALSE(std::any_of(m.weapons.begin(), m.weapons.end(), [](const Weapon& w) { return w.name == "Imperium's sword"; }));
}

// ==== WA5: a successful wound roll scores a Critical Wound ====

TEST(D189_Weapons, EverySuccessfulWoundRollIsACriticalWound) {
    Battle b = battle({A("d189_shieldbreaker")});
    const Unit& l = *b.gs.find_unit(b.legion);
    const AttackProfile p = attack_profile(b.gs, l.models.back(), "Boltgun", *b.gs.find_unit(b.gants), kShooting);
    EXPECT_EQ(p.critical_wound_on_success, 2);
    const AttackProfile pistol = attack_profile(b.gs, l.models.back(), "Bolt pistol", *b.gs.find_unit(b.gants), kShooting);
    EXPECT_EQ(pistol.critical_wound_on_success, 6);
}

// ==== RR1: re-rolls of a random A and hazard rolls, wound rolls of 1 and 2, a hazard modifier ====

TEST(D189_Rerolls, OnesAndTwosAreTheRerolledFaces) {
    EXPECT_EQ(reroll_face_limit(RecordDice::OnesAndTwos), 2);
    EXPECT_EQ(reroll_face_limit(RecordDice::Ones), 1);
    EXPECT_EQ(reroll_face_limit(RecordDice::Any), 0);
    const RuleRecord battery = test_record("d189_battery");
    EXPECT_EQ(std::get<RecordReroll>(battery.effects[0].blocks.at(0)).roll, RecordRoll::Attacks);
    EXPECT_EQ(std::get<RecordReroll>(battery.effects[0].blocks.at(1)).roll, RecordRoll::Hazard);
}

TEST(D189_Rerolls, AHazardModifierForNamedWeapons) {
    Battle b = battle({A("d189_rites")});
    const Unit& l = *b.gs.find_unit(b.legion);
    const Model& m = l.models.front();
    EXPECT_EQ(record_hazard_modifier(b.gs, l, m, weapon_of(m, "Bolt pistol")), 0);
    WeaponProfile plasma;
    plasma.name = "Plasma pistol";
    plasma.range_mm = in(12.0f);
    EXPECT_EQ(record_hazard_modifier(b.gs, l, m, plasma), 1);
    // 06.03: a hazard roll fails on 1-2 after its modifier.
    const std::vector<int> faces{2, 2};
    const std::vector<int> mods{1, 0};
    const HazardRolls h = judge_hazard_rolls_each(l, faces, mods);
    EXPECT_EQ(h.failures, 1);
    // Saved with the attack before its hazard rolls (Codex on PR 150): mixed and in their order, which decides the
    // rolls that fail; omitted when empty.
    AttackFlow f;
    f.hazard_modifiers = {1, 0, 2, 0};
    const Json j = Json(f);
    EXPECT_EQ(j.at("hazard_modifiers"), Json({1, 0, 2, 0}));
    EXPECT_EQ(j.get<AttackFlow>().hazard_modifiers, f.hazard_modifiers);
    EXPECT_EQ(j.get<AttackFlow>(), f);
    EXPECT_FALSE(Json(AttackFlow{}).contains("hazard_modifiers"));
}

// ==== ST1: units some stratagems can't target ====

TEST(D189_Stratagems, ANamedCoreStratagemCantTargetTheUnit) {
    Battle b = battle({A("d189_inner_circle")});
    const Unit& l = *b.gs.find_unit(b.legion);
    EXPECT_TRUE(record_no_stratagems(b.gs, l, Stratagem::InsaneBravery).has_value());
    EXPECT_FALSE(record_no_stratagems(b.gs, l, Stratagem::CommandReroll).has_value());
}

TEST(D189_Stratagems, EngagedEnemyUnitsCantBeTargetedByTheirPlayersStratagems) {
    Battle b = battle({A("d189_susurrant")}, 0.6f);
    const Unit& t = *b.gs.find_unit(b.gants);
    EXPECT_TRUE(record_no_stratagems(b.gs, t, Stratagem::CommandReroll).has_value());
    Battle far = battle({A("d189_susurrant")}, 6.0f);
    EXPECT_FALSE(record_no_stratagems(far.gs, *far.gs.find_unit(far.gants), Stratagem::CommandReroll).has_value());
}

// ==== ST2: Explosives' range; a rule's snap shooting ====

TEST(D189_Stratagems, ExplosivesReachAnEnemyUnitWithin18InchesOncePerBattle) {
    Battle b = battle({A("d189_gheistskull")});
    const Unit& l = *b.gs.find_unit(b.legion);
    const std::optional<RecordExplosivesRange> x = record_explosives(b.gs, l);
    ASSERT_TRUE(x.has_value());
    EXPECT_EQ(x->range_in, 18);
    b.gs.rule_uses.push_back(x->use);
    EXPECT_FALSE(record_explosives(b.gs, l).has_value());
}

TEST(D189_Stratagems, AStratagemsShootingIsOfferedAtTheEnemyUnitThatShot) {
    // Codex on PR 150: a stratagem's shoot step reads the unit its WHEN names (the enemy unit that has shot), so using it
    // offers its RuleShoot decision: snap shooting only at that unit (15.09; normal shooting at half-strength or below).
    Battle b = battle({B("d189_snap")}, 12.0f);
    start_game_paced(b.gs);
    drive(b.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    action::Shoot fire{b.legion, ShootingType::Normal, {}};
    for (const Model& m : b.gs.find_unit(b.legion)->models) {
        for (std::size_t i = 0; i < m.weapons.size(); ++i) {
            if (m.weapons[i].name == "Boltgun") fire.shots.push_back(ShotDeclaration{m.id, i, 0, b.gants});
        }
    }
    (void)step(b.gs, fire);
    const Faces grazes = [](RollKind k, Side) -> std::optional<int> {  // every attack hits and none wounds
        if (k == RollKind::Hit) return 6;
        if (k == RollKind::Wound) return 1;
        return std::nullopt;
    };
    const UnitId gants = b.gants;
    drive(
        b.gs, [gants](const GameState& g) { return stratagem_offered(g, Side::B, "d189_snap", gants).has_value(); }, grazes,
        200);
    const std::optional<action::UseStratagem> use = stratagem_offered(b.gs, Side::B, "d189_snap", gants);
    ASSERT_TRUE(use.has_value());
    (void)step(b.gs, *use);
    drive(b.gs, [](const GameState& g) { return deciding<decision::RuleShoot>(g, Side::B); }, grazes, 50);
    ASSERT_TRUE(b.gs.flow.rule_shooter.has_value());
    EXPECT_EQ(b.gs.flow.rule_shooter->unit, gants);
    EXPECT_EQ(b.gs.flow.rule_shooter->target, b.legion);
    EXPECT_TRUE(b.gs.flow.rule_shooter->snap);
    EXPECT_FALSE(b.gs.flow.rule_shooter->normal);  // ten Termagants: above half-strength
    EXPECT_TRUE(legal(b.gs, Side::B, action::Shoot{gants, ShootingType::Snap, {}}));
    EXPECT_FALSE(legal(b.gs, Side::B, action::Shoot{gants, ShootingType::Normal, {}}));
}

TEST(D189_Stratagems, ARulesShootingIsSnapOrNormalAtHalfStrength) {
    RuleShooting r;
    r.record = 1;
    r.unit = UnitId{2};
    r.target = UnitId{3};
    EXPECT_FALSE(Json(r).contains("snap"));
    r.snap = true;
    r.normal = true;
    EXPECT_EQ(Json(r).get<RuleShooting>(), r);
    // Codex on PR 150: normal shooting only, saved and restored.
    RuleShooting n;
    n.record = 1;
    n.unit = UnitId{2};
    n.target = UnitId{3};
    n.normal_only = true;
    EXPECT_TRUE(Json(n).at("normal_only").get<bool>());
    EXPECT_FALSE(Json(n).contains("snap"));
    EXPECT_EQ(Json(n).get<RuleShooting>(), n);
    const RecordShootStep s = std::get<RecordShootStep>(test_record("d189_snap").effects[0].steps.at(0));
    ASSERT_TRUE(s.normal_if.has_value());
    EXPECT_EQ(s.as, RecordShootAs::Snap);
    EXPECT_EQ(std::get<RecordShootStep>(test_record("d189_vengeance").effects[0].steps.at(1)).as, RecordShootAs::Normal);
}
