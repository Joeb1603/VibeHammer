// M188 (D-214): batch 4.4's Reanimation Protocols and heals (D-210's cases RP1-RP3, HL1 and SM1, the survey's rows
// "M188"): 11 records in data/rules/necrons/, each tested as AR_<Rule> through play, and the forms they needed, each
// tested as D214_<Form>: an activation (RP1: a triggered rule other rules activate and change), its changes (RP2:
// "on_activation": dice added, a number added, a re-roll, an optional use), an activation in Strategic Reserves (RP3),
// a heal of the mortal wounds inflicted (HL1) and a model selected (SM1).

#include "core/model/keywords.hpp"
#include "core/state/reserves.hpp"
#include "support/m187_fixtures.hpp"

namespace {

using namespace m187;
using wh40k::test::events_of;
using wh40k::test::in;
using wh40k::test::row_at;

// ---- battles ----

// Side A the Necrons units `a` (a roster of `detachment` holding them, army rules on), with `enhancement` on the first
// model of unit `bearer` when given; side B the Tyranids' units `b`. `heard`: the test-only `record` (by default
// d214_heard, a rule_used rule of Reanimation Protocols: 1CP) on the datasheets named.
GameState army(std::vector<Json> a, const std::string& detachment = "Awakened Dynasty", const std::string& enhancement = {},
               std::size_t bearer = 0, const std::vector<Json>& b = {termagants()}, const std::vector<std::string>& heard = {},
               const std::string& record = "d214_heard") {
    Json scenario = small_battle(a, b);
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;
    ArmyList list = necrons_list(a, detachment);
    if (!enhancement.empty()) {
        const std::string type = list.units.at(bearer + 1).models.front().type;
        list.units[bearer + 1].enhancement = ArmyEnhancement{enhancement, detachment, type};
        scenario["sides"]["A"]["units"][bearer]["enhancement"] = Json{{"name", enhancement}, {"model", type}};
    }
    add_army_rules(scenario, list, tyranids_strike_force(), factions().all, factions().resolve);
    if (!heard.empty()) wh40k::test::add_test_record(scenario, Side::A, record, heard);
    return build(scenario);
}

Json nec(const std::string& file, const std::vector<wh40k::test::ModelsJson>& models, float x) {
    return unit_json("necrons/" + file + ".json", models, x);
}
Json warriors(float x = 10.0f, int count = 10) {
    return nec("necron_warriors", {{"Warrior w/ gauss flayer", count, {"Gauss flayer", "Close combat weapon"}}}, x);
}
Json immortals(float x = 30.0f, int count = 10) {
    return nec("immortals", {{"Immortal", count, {"Close combat weapon", "Gauss blaster"}}}, x);
}
Json skorpekhs(float x = 30.0f, int count = 3) {
    return nec("skorpekh_destroyers", {{"Skorpekh Destroyer", count, {"Skorpekh hyperphase weapons"}}}, x);
}
Json tomb_blades(float x = 40.0f, int count = 3) {
    return nec("tomb_blades", {{"Tomb Blade", count, {"Close combat weapon", "Twin gauss blaster"}}}, x);
}
Json reanimator(float x = 50.0f) {
    return nec("canoptek_reanimator", {{"Canoptek Reanimator", 1, {"Atomiser beam", "Reanimator's claws"}}}, x);
}
Json macrocytes(float x = 50.0f) {
    return nec("canoptek_macrocytes", {{"Canoptek Macrocyte w/ atomiser beam", 1, {"Atomiser beam", "Claws"}},
                                       {"Canoptek Macrocyte w/ tesla caster", 4, {"Tesla caster", "Claws"}}},
               x);
}
Json technomancer(float x = 50.0f) { return nec("technomancer", {{"Technomancer", 1, {"Staff of light"}}}, x); }
Json void_dragon(float x = 50.0f) {
    return nec("ctan_shard_of_the_void_dragon",
               {{"C'tan Shard of the Void Dragon", 1, {"Spear of the Void Dragon", "Voltaic storm", "Canoptek tail blades"}}},
               x);
}
Json overlord(float x = 45.0f) { return nec("overlord", {{"Overlord", 1, {"Overlord's blade", "Tachyon arrow"}}}, x); }
Json doomsday_ark(float x = 40.0f) {
    return nec("doomsday_ark", {{"Doomsday Ark", 1, {"Doomsday cannon", "Gauss flayer array", "Armoured bulk"}}}, x);
}
Json in_reserves(Json unit) {
    unit["reserves"] = true;
    unit["points"] = 100;  // 20.01 (D-112): the 50% limit counts it
    unit.erase("formation");
    return unit;
}
Json aboard(Json unit, std::size_t transport) {  // 18.01: it starts embarked within the side's unit `transport`
    unit["embarked_in"] = transport;
    unit["points"] = 100;
    unit.erase("formation");
    return unit;
}
Json as_warlord(Json unit, const std::string& model) {
    unit["warlord"] = model;
    return unit;
}

// `n` of the unit's models destroyed (its last ones), kept for the heals (D-151).
void destroy(Unit& u, int n) {
    for (int i = 0; i < n; ++i) {
        u.destroyed_models.push_back(u.models.back());
        u.models.pop_back();
    }
}

// ---- paced play ----

// Plays neutral answers until `stop` holds, returning the events.
template <typename Stop>
std::vector<GameEvent> play_until(GameState& gs, Stop stop, int guard = 800) {
    std::vector<GameEvent> out;
    for (int i = 0; i < guard && gs.pending && !stop(gs); ++i) {
        auto e = apply_action_paced(gs, decider(gs), neutral(gs));
        out.insert(out.end(), e.begin(), e.end());
    }
    EXPECT_TRUE(stop(gs)) << (gs.pending ? describe(gs, *gs.pending) : std::string("no decision"));
    return out;
}

bool rule_roll(const GameState& gs) { return roll_pending(gs) && roll_dice_info(gs)->roll == RollKind::RuleRoll; }
bool in_phase(const GameState& gs, Phase p, Side turn, int round = 1) {
    return gs.flow.battle_round == round && phase_of(gs.flow.stage) == p && turn_side(gs) == turn;
}

// Side A's first Command phase played until a rule's roll (or its Movement phase).
std::vector<GameEvent> to_command_roll(GameState& gs) {
    auto events = start_game_paced(gs);
    auto more = play_until(gs, [](const GameState& g) { return rule_roll(g) || in_phase(g, Phase::Movement, Side::A); });
    events.insert(events.end(), more.begin(), more.end());
    return events;
}

// The ChooseRuleOption pending for side A.
const decision::ChooseRuleOption& choice(const GameState& gs) {
    EXPECT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << (gs.pending ? describe(gs, *gs.pending) : "none");
    return std::get<decision::ChooseRuleOption>(gs.pending->kind);
}
std::string option_label(const GameState& gs, std::uint32_t option) {
    const decision::ChooseRuleOption& c = choice(gs);
    return rule_option_label(gs, c.record, c.effect, option);
}

// Answers each pending ReturnModel of side A with its first legal set-up (revived models, app 02.02.04).
int return_all(GameState& gs, std::vector<GameEvent>* events = nullptr) {
    int n = 0;
    while (deciding<decision::ReturnModel>(gs, Side::A)) {
        EXPECT_TRUE(std::get<decision::ReturnModel>(gs.pending->kind).revive);
        auto e = paced(gs, legal_actions(gs, Side::A).front());
        if (events != nullptr) events->insert(events->end(), e.begin(), e.end());
        ++n;
    }
    return n;
}

// ---- stratagems ----

bool window_at(const GameState& g, WindowTiming t, Side side) {
    if (!window_pending(g)) return false;
    const std::optional<WindowInfo> w = window_info(g);
    return w && w->timing == t && w->side == side;
}

Stratagem stratagem_named(const GameState& gs, const std::string& name) {
    for (const Stratagem s : faction_stratagems(gs, Side::A)) {
        if (stratagem_label(gs, s) == name) return s;
    }
    throw std::logic_error("no stratagem " + name);
}
// The UseStratagem of `name` on `unit` that side A's pending decision offers, if any.
std::optional<action::UseStratagem> offer(const GameState& gs, const std::string& name, UnitId unit) {
    if (!gs.pending || gs.pending->side != Side::A) return std::nullopt;
    const Stratagem s = stratagem_named(gs, name);
    for (const GameAction& a : legal_actions(gs, Side::A)) {
        const auto* u = std::get_if<action::UseStratagem>(&a);
        if (u != nullptr && u->stratagem == s && u->unit == unit) return *u;
    }
    return std::nullopt;
}

}  // namespace

// ==== Reanimation Protocols (RP1) ====

TEST(AR_ReanimationProtocols, AtTheEndOfYourCommandPhaseADamagedUnitHealsD3Wounds) {
    GameState gs = army({immortals()});
    Unit& im = unit_with(gs, Side::A, "Immortal");
    const UnitId iid = im.id;
    destroy(im, 3);
    to_command_roll(gs);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(gs.pending->side, Side::A);
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
    EXPECT_EQ(roll_dice_info(gs)->unit, iid);
    EXPECT_EQ(phase_of(gs.flow.stage), Phase::Command);
    roll(gs, {4});  // D3: 2
    std::vector<GameEvent> events;
    EXPECT_EQ(return_all(gs, &events), 2);  // app 02.02.04: each destroyed model revived with one wound
    for (const event::ModelReturned& r : events_of<event::ModelReturned>(events)) {
        EXPECT_TRUE(r.revived);
        EXPECT_EQ(r.wounds_remaining, 1);
        EXPECT_EQ(r.rule, "Reanimation Protocols");
    }
    EXPECT_EQ(gs.find_unit(iid)->models.size(), 9u);
    EXPECT_EQ(gs.find_unit(iid)->destroyed_models.size(), 1u);
    EXPECT_FALSE(rule_roll(gs));
}

TEST(AR_ReanimationProtocols, AModelThatHasLostWoundsRegainsThemFirst) {
    GameState gs = army({skorpekhs()});
    Unit& sk = unit_with(gs, Side::A, "Skorpekh Destroyer");
    const UnitId sid = sk.id;
    sk.models.front().wounds_remaining = 2;
    destroy(sk, 1);
    to_command_roll(gs);
    ASSERT_TRUE(rule_roll(gs));
    roll(gs, {6});  // D3: 3
    // App 02.02.04: the damaged model regains its lost wound, then the destroyed model is revived with one wound; the
    // third wound heals it.
    std::vector<GameEvent> back;
    EXPECT_EQ(return_all(gs, &back), 1);
    play_until(gs, [](const GameState& g) { return in_phase(g, Phase::Movement, Side::A); });
    const Unit& after = *gs.find_unit(sid);
    ASSERT_EQ(after.models.size(), 3u);
    EXPECT_EQ(after.models[0].wounds_remaining, 3);
    int total = 0;
    for (const Model& m : after.models) total += m.wounds_remaining;
    EXPECT_EQ(total, 3 + 3 + 2);
}

TEST(AR_ReanimationProtocols, AUnitThatHasLostNoWoundsMakesNoRoll) {
    GameState gs = army({warriors(), immortals()});
    destroy(unit_with(gs, Side::A, "Immortal"), 1);
    to_command_roll(gs);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->unit, unit_with(gs, Side::A, "Immortal").id);  // the Warriors' activation heals nothing
    roll(gs, {6});
    EXPECT_EQ(return_all(gs), 1);  // the excess is lost (app 02.02.04)
    const auto events = play_until(gs, [](const GameState& g) { return in_phase(g, Phase::Movement, Side::A); });
    EXPECT_TRUE(events_of<event::ModelReturned>(events).empty());
}

TEST(AR_ReanimationProtocols, NotAtTheEndOfTheOpponentsCommandPhase) {
    GameState gs = army({warriors()});
    gs.first_turn = Side::B;
    destroy(unit_with(gs, Side::A, "Warrior w/ gauss flayer"), 3);
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return rule_roll(g) || in_phase(g, Phase::Movement, Side::B); });
    EXPECT_FALSE(rule_roll(gs));
    EXPECT_EQ(unit_with(gs, Side::A, "Warrior w/ gauss flayer").models.size(), 7u);
}

TEST(AR_ReanimationProtocols, AUnitInStrategicReservesDoesNotActivateAtTheEndOfYourCommandPhase) {
    GameState gs = army({warriors(), in_reserves(immortals())});
    ASSERT_EQ(gs.reserves.size(), 1u);
    destroy(gs.reserves.front(), 3);
    to_command_roll(gs);
    EXPECT_FALSE(rule_roll(gs));  // 20.01: not on the battlefield
    EXPECT_EQ(gs.reserves.front().models.size(), 7u);
}

// ==== Their Number is Legion (RP2: a re-roll) ====

TEST(AR_TheirNumberIsLegion, TheDiceToSeeHowManyWoundsAreRegeneratedCanBeReRolled) {
    GameState gs = army({warriors()});
    Unit& w = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    const UnitId wid = w.id;
    destroy(w, 4);
    to_command_roll(gs);
    roll(gs, {1});  // D3: 1
    ASSERT_EQ(choice(gs).options, 2u);
    EXPECT_EQ(legal_actions(gs, Side::A).front(), GameAction{action::ChooseRuleOption{0}});  // keeping them listed first
    EXPECT_EQ(option_label(gs, 0), "Keep the dice (the 1)");
    EXPECT_EQ(option_label(gs, 1), "Re-roll the dice");
    paced(gs, action::ChooseRuleOption{1});
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
    roll(gs, {6});  // D3: 3
    EXPECT_FALSE(deciding<decision::ChooseRuleOption>(gs, Side::A));  // once (app 01.05.02)
    EXPECT_EQ(return_all(gs), 3);
    EXPECT_EQ(gs.find_unit(wid)->models.size(), 9u);
}

TEST(AR_TheirNumberIsLegion, KeptDiceHealThatMany) {
    GameState gs = army({warriors()});
    destroy(unit_with(gs, Side::A, "Warrior w/ gauss flayer"), 4);
    to_command_roll(gs);
    roll(gs, {3});  // D3: 2
    paced(gs, action::ChooseRuleOption{0});
    EXPECT_EQ(return_all(gs), 2);
}

TEST(AR_TheirNumberIsLegion, NoReRollOnceAModelIsRevived) {
    // An Overlord leads Necron Warriors who are all destroyed: his own Reanimation Protocols activate, and Their Number is
    // Legion doesn't hold as the dice are rolled (none of its models left). A Warrior revived doesn't offer it then.
    GameState gs = army({warriors(), leading("Overlord", 0)});
    Unit& led = unit_with(gs, Side::A, "Overlord");
    const UnitId wid = led.id;
    const auto lord = std::find_if(led.models.begin(), led.models.end(),
                                   [](const Model& m) { return m.type_name == "Overlord"; });
    std::rotate(led.models.begin(), lord, lord + 1);  // the Overlord first: destroy() takes the last models
    destroy(led, static_cast<int>(led.models.size()) - 1);
    ASSERT_EQ(led.models.size(), 1u);
    ASSERT_EQ(led.models.front().type_name, "Overlord");
    to_command_roll(gs);
    ASSERT_TRUE(rule_roll(gs));
    roll(gs, {5});  // D3: 3
    EXPECT_FALSE(deciding<decision::ChooseRuleOption>(gs, Side::A));
    EXPECT_EQ(return_all(gs), 3);  // it stops at any other decision
    EXPECT_FALSE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_EQ(gs.find_unit(wid)->models.size(), 4u);
}

TEST(AR_TheirNumberIsLegion, NotForAnotherUnitsActivation) {
    GameState gs = army({warriors(), immortals()});
    destroy(unit_with(gs, Side::A, "Immortal"), 4);
    to_command_roll(gs);
    roll(gs, {1});
    EXPECT_FALSE(deciding<decision::ChooseRuleOption>(gs, Side::A));
    EXPECT_EQ(return_all(gs), 1);
}

// ==== Nanoscarab Reanimation Beam (RP2: dice added, in an aura) ====

namespace {

// Immortals (10, 6 destroyed) beside a Canoptek Reanimator `gap` inches from the Immortals' row.
GameState beside_reanimator(float reanimator_x) {
    GameState gs = army({immortals(), reanimator()});
    Unit& im = unit_with(gs, Side::A, "Immortal");
    row_at(im, 10, 10);
    destroy(im, 6);
    row_at(unit_with(gs, Side::A, "Canoptek Reanimator"), reanimator_x, 10);
    return gs;
}

}  // namespace

TEST(AR_NanoscarabReanimationBeam, AUnitWithin3InchesHealsAnAdditionalD3Wounds) {
    GameState gs = beside_reanimator(18.0f);  // 1.5" from the nearest Immortal left
    const UnitId iid = unit_with(gs, Side::A, "Immortal").id;
    to_command_roll(gs);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->unit, iid);
    EXPECT_EQ(roll_dice_info(gs)->expression, "2D3");  // its D3 and the beam's, rolled together
    roll(gs, {2, 6});  // 1 + 3
    EXPECT_EQ(return_all(gs), 4);
    EXPECT_EQ(gs.find_unit(iid)->models.size(), 8u);
}

TEST(AR_NanoscarabReanimationBeam, NotForAUnitMoreThan3InchesAway) {
    GameState gs = beside_reanimator(30.0f);
    to_command_roll(gs);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
}

// ==== Recursive Reanimation (RP2: a number added) ====

TEST(AR_RecursiveReanimation, PlusOneToTheBearersUnitsRoll) {
    GameState gs = army({tomb_blades()}, "Skyshroud Spearhead", "Recursive Reanimation");
    Unit& tb = unit_with(gs, Side::A, "Tomb Blade");
    const UnitId tid = tb.id;
    ASSERT_EQ(tb.models.front().enhancement, std::optional<std::string>("Recursive Reanimation"));
    destroy(tb, 1);
    to_command_roll(gs);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3+1");
    roll(gs, {1});  // D3: 1, +1
    EXPECT_EQ(return_all(gs), 1);
    play_until(gs, [](const GameState& g) { return in_phase(g, Phase::Movement, Side::A); });
    EXPECT_EQ(gs.find_unit(tid)->models.back().wounds_remaining, 2);  // revived with one wound, then healed one
}

TEST(AR_RecursiveReanimation, NotWithoutTheEnhancement) {
    GameState gs = army({tomb_blades()}, "Skyshroud Spearhead");
    destroy(unit_with(gs, Side::A, "Tomb Blade"), 1);
    to_command_roll(gs);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
}

// ==== Nanoscarab Projector (RP2: an optional use, once per battle round) ====

namespace {

// Immortals and Necron Warriors (each with models destroyed) within 3" of Canoptek Macrocytes' atomiser beam model.
GameState beside_projector() {
    GameState gs = army({immortals(), warriors(), macrocytes()});
    Unit& im = unit_with(gs, Side::A, "Immortal");
    row_at(im, 10, 10);
    destroy(im, 4);
    Unit& w = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    row_at(w, 10, 12.5f, +1);
    destroy(w, 4);
    row_at(unit_with(gs, Side::A, "Canoptek Macrocyte w/ atomiser beam"), 20, 10);
    return gs;
}

}  // namespace

TEST(AR_NanoscarabProjector, TheBearerCanMakeAUnitWithin3InchesReanimateOneAdditionalWound) {
    GameState gs = beside_projector();
    const Unit& macro = unit_with(gs, Side::A, "Canoptek Macrocyte w/ atomiser beam");
    const std::uint32_t projector = record_index(gs, "Nanoscarab Projector");
    ASSERT_TRUE(attached_to(gs, projector, macro.id));
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A) || rule_roll(g); });
    // Its use is asked before the roll (declining listed first, as D-096's windows).
    ASSERT_EQ(choice(gs).options, 2u);
    const UnitId first = choice(gs).unit.value();
    EXPECT_EQ(first, unit_with(gs, Side::A, "Immortal").id);
    EXPECT_EQ(option_label(gs, 0), "Don't use Nanoscarab Projector");
    EXPECT_EQ(option_label(gs, 1), "Use Nanoscarab Projector (1 additional wound)");
    EXPECT_EQ(legal_actions(gs, Side::A).front(), GameAction{action::ChooseRuleOption{0}});
    const auto events = paced(gs, action::ChooseRuleOption{1});
    const auto used = events_of<event::RuleUsed>(events);
    ASSERT_EQ(used.size(), 1u);
    EXPECT_EQ(used[0].rule, "Nanoscarab Projector");
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3+1");
    roll(gs, {1});  // D3: 1, +1
    EXPECT_EQ(return_all(gs), 2);
    // Once per battle round: the Warriors' activation (in range too) is not asked about.
    ASSERT_TRUE(rule_roll(gs)) << describe(gs, *gs.pending);
    EXPECT_EQ(roll_dice_info(gs)->unit, unit_with(gs, Side::A, "Warrior w/ gauss flayer").id);
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
}

TEST(AR_NanoscarabProjector, DecliningLeavesItForTheNextActivation) {
    GameState gs = beside_projector();
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A); });
    paced(gs, action::ChooseRuleOption{0});
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
    roll(gs, {1});
    EXPECT_EQ(return_all(gs), 1);
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << describe(gs, *gs.pending);  // the Warriors'
    EXPECT_EQ(choice(gs).unit, std::optional<UnitId>(unit_with(gs, Side::A, "Warrior w/ gauss flayer").id));
    paced(gs, action::ChooseRuleOption{1});
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3+1");
}

TEST(AR_NanoscarabProjector, EachBearerHasItsOwnUse) {
    // Two Canoptek Macrocytes units, both within 3" of the Immortals and the first alone within 3" of the Warriors: "Once
    // per battle round ... the bearer can use this ability" is each bearer's own (no aura ability: 22.01).
    GameState gs = army({immortals(), warriors(), macrocytes(), macrocytes(40.0f)});
    Unit& im = unit_with(gs, Side::A, "Immortal");
    row_at(im, 10, 10);
    destroy(im, 4);
    Unit& w = unit_with(gs, Side::A, "Warrior w/ gauss flayer");
    row_at(w, 10, 12.5f, +1);
    destroy(w, 4);
    std::vector<Unit*> bearers;
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Canoptek Macrocytes") bearers.push_back(&u);
    }
    ASSERT_EQ(bearers.size(), 2u);
    row_at(*bearers[0], 20, 10);
    row_at(*bearers[1], 20, 7.5f);
    const std::uint32_t first = bearers[0]->id.v;
    const std::uint32_t second = bearers[1]->id.v;
    const std::uint32_t projector = record_index(gs, "Nanoscarab Projector");
    const auto uses = [&](const GameState& g) {
        std::vector<std::uint32_t> units;
        for (const RuleUse& u : g.rule_uses) {
            if (u.record == projector) units.push_back(u.unit.value().v);
        }
        return units;
    };
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A) || rule_roll(g); });
    // The Immortals' activation: each bearer is asked, named by its unit.
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A));
    EXPECT_EQ(option_label(gs, 1),
              "Use Nanoscarab Projector of Canoptek Macrocytes (unit " + std::to_string(first) + ") (1 additional wound)");
    paced(gs, action::ChooseRuleOption{0});
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A));
    EXPECT_EQ(option_label(gs, 1),
              "Use Nanoscarab Projector of Canoptek Macrocytes (unit " + std::to_string(second) + ") (1 additional wound)");
    paced(gs, action::ChooseRuleOption{1});
    EXPECT_EQ(uses(gs), std::vector<std::uint32_t>{second});
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3+1");
    const Json saved = gs;  // both answers kept until the roll
    EXPECT_EQ(saved.get<GameState>(), gs);
    roll(gs, {1});
    EXPECT_EQ(return_all(gs), 2);
    // The Warriors' activation: the first bearer's use is unspent by the second's.
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << describe(gs, *gs.pending);
    EXPECT_EQ(choice(gs).unit, std::optional<UnitId>(unit_with(gs, Side::A, "Warrior w/ gauss flayer").id));
    paced(gs, action::ChooseRuleOption{1});
    EXPECT_EQ(uses(gs), (std::vector<std::uint32_t>{second, first}));
    ASSERT_TRUE(rule_roll(gs));  // the second is spent, and out of range
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3+1");
}

TEST(AR_NanoscarabProjector, BothBearersCanAddToOneActivation) {
    GameState gs = army({immortals(), macrocytes(), macrocytes(40.0f)});
    Unit& im = unit_with(gs, Side::A, "Immortal");
    row_at(im, 10, 10);
    destroy(im, 4);
    float y = 12.5f;
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.name == "Canoptek Macrocytes") row_at(u, 20, y), y -= 5.0f;
    }
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A) || rule_roll(g); });
    paced(gs, action::ChooseRuleOption{1});
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << describe(gs, *gs.pending);
    paced(gs, action::ChooseRuleOption{1});
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3+2");
}

TEST(AR_NanoscarabProjector, NotForAUnitMoreThan3InchesFromTheBearer) {
    GameState gs = beside_projector();
    row_at(unit_with(gs, Side::A, "Canoptek Macrocyte w/ atomiser beam"), 40, 10);
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A) || rule_roll(g); });
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
}

// ==== Technomancer (SM1: a model selected) ====

namespace {

// Skorpekh Destroyers (W3; the second and third within 6" of the Technomancer, the first not) and `n` Technomancers,
// played to side A's first Movement phase, where the Destroyers' models are then wounded (so Reanimation Protocols
// healed nothing at the end of the Command phase).
GameState with_technomancers(int n, const std::vector<int>& wounds) {
    std::vector<Json> units{skorpekhs()};
    for (int i = 0; i < n; ++i) units.push_back(technomancer(50.0f + 5.0f * static_cast<float>(i)));
    GameState gs = army(units);
    row_at(unit_with(gs, Side::A, "Skorpekh Destroyer"), 10, 10);
    int k = 0;
    for (Unit& u : gs.units) {
        if (u.side == Side::A && u.models.front().type_name == "Technomancer") row_at(u, 20, 10 + 2.5f * static_cast<float>(k++));
    }
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return in_phase(g, Phase::Movement, Side::A); });
    Unit& sk = unit_with(gs, Side::A, "Skorpekh Destroyer");
    for (std::size_t i = 0; i < wounds.size(); ++i) sk.models[i].wounds_remaining = wounds[i];
    return gs;
}

}  // namespace

TEST(AR_Technomancer, AtTheEndOfYourMovementPhaseAModelWithin6InchesRegainsUpToD3LostWounds) {
    GameState gs = with_technomancers(1, {1, 1, 1});
    const Unit& sk = unit_with(gs, Side::A, "Skorpekh Destroyer");
    const UnitId sid = sk.id;
    play_until(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A) || rule_roll(g); });
    EXPECT_EQ(phase_of(gs.flow.stage), Phase::Movement);
    ASSERT_EQ(choice(gs).options, 2u);  // the two within 6" (the first is 8" away)
    EXPECT_TRUE(has(option_label(gs, 0), "Skorpekh Destroyer"));
    EXPECT_TRUE(has(option_label(gs, 1), "model " + std::to_string(sk.models[2].id.v)));
    const auto events = paced(gs, action::ChooseRuleOption{1});
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
    roll(gs, {6});  // D3: 3, of which the model can regain 2
    const Unit& after = *gs.find_unit(sid);
    EXPECT_EQ(after.models[2].wounds_remaining, 3);
    EXPECT_EQ(after.models[1].wounds_remaining, 1);
    EXPECT_EQ(after.models[0].wounds_remaining, 1);
    play_until(gs, [](const GameState& g) { return rule_roll(g) || in_phase(g, Phase::Shooting, Side::A); });
    EXPECT_FALSE(rule_roll(gs));
}

TEST(AR_Technomancer, OnlyAModelThatHasLostWounds) {
    GameState gs = with_technomancers(1, {3, 3, 2});  // own decision (D-214): "regains up to D3 lost wounds"
    play_until(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A) || rule_roll(g); });
    ASSERT_TRUE(rule_roll(gs));  // the one model that can is selected without a decision
    roll(gs, {6});
    EXPECT_EQ(unit_with(gs, Side::A, "Skorpekh Destroyer").models[2].wounds_remaining, 3);
}

TEST(AR_Technomancer, NoModelToSelectNoRoll) {
    GameState gs = with_technomancers(1, {1, 3, 3});  // only the one 8" away has lost wounds
    play_until(gs, [](const GameState& g) { return rule_roll(g) || in_phase(g, Phase::Shooting, Side::A); });
    EXPECT_FALSE(rule_roll(gs));
    EXPECT_EQ(unit_with(gs, Side::A, "Skorpekh Destroyer").models[0].wounds_remaining, 1);
}

TEST(AR_Technomancer, EachModelCanOnlyBeSelectedOncePerTurn) {
    GameState gs = with_technomancers(2, {3, 3, 1});
    play_until(gs, [](const GameState& g) { return rule_roll(g) || in_phase(g, Phase::Shooting, Side::A); });
    ASSERT_TRUE(rule_roll(gs));
    roll(gs, {1});  // D3: 1
    EXPECT_EQ(unit_with(gs, Side::A, "Skorpekh Destroyer").models[2].wounds_remaining, 2);
    // The second Technomancer can't select it again this turn, and no other model has lost wounds.
    play_until(gs, [](const GameState& g) { return rule_roll(g) || in_phase(g, Phase::Shooting, Side::A); });
    EXPECT_FALSE(rule_roll(gs));
    EXPECT_EQ(unit_with(gs, Side::A, "Skorpekh Destroyer").models[2].wounds_remaining, 2);
}

// ==== Matter Absorption (HL1: the mortal wounds inflicted) ====

namespace {

// The C'tan Shard of the Void Dragon (`wounds` remaining) 5" from a Doomsday Ark of side B, played to side A's first
// Movement phase and then wounded; then to the start of its Shooting phase's first roll.
GameState absorbing(int wounds) {
    GameState gs = army({void_dragon()}, "Awakened Dynasty", {}, 0, {termagants(), doomsday_ark()});
    row_at(unit_with(gs, Side::A, "C'tan Shard of the Void Dragon"), 20, 18);
    row_at(unit_with(gs, Side::B, "Doomsday Ark"), 20, 26);
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return in_phase(g, Phase::Movement, Side::A); });
    unit_with(gs, Side::A, "C'tan Shard of the Void Dragon").models.front().wounds_remaining = wounds;
    play_until(gs, [](const GameState& g) { return rule_roll(g) || deciding<decision::SelectRuleTargets>(g, Side::A); });
    if (deciding<decision::SelectRuleTargets>(gs, Side::A)) {
        paced(gs, action::SelectRuleTargets{{unit_with(gs, Side::B, "Doomsday Ark").id}});
    }
    return gs;
}

}  // namespace

TEST(AR_MatterAbsorption, OnA2PlusTheVehicleSuffersD3MortalWoundsAndThisModelRegainsThatMany) {
    GameState gs = absorbing(10);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(phase_of(gs.flow.stage), Phase::Shooting);
    roll(gs, {2});  // 2+
    ASSERT_TRUE(roll_pending(gs)) << describe(gs, *gs.pending);
    roll(gs, {5});  // D3: 3 mortal wounds
    play_until(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A) || !g.flow.rule_running; });
    EXPECT_EQ(unit_with(gs, Side::B, "Doomsday Ark").models.front().wounds_remaining, 11);
    EXPECT_EQ(unit_with(gs, Side::A, "C'tan Shard of the Void Dragon").models.front().wounds_remaining, 13);
}

TEST(AR_MatterAbsorption, UpToThatManyLostWounds) {
    GameState gs = absorbing(15);
    roll(gs, {6});
    roll(gs, {6});  // D3: 3, of which it can regain 1
    play_until(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A) || !g.flow.rule_running; });
    EXPECT_EQ(unit_with(gs, Side::B, "Doomsday Ark").models.front().wounds_remaining, 11);
    EXPECT_EQ(unit_with(gs, Side::A, "C'tan Shard of the Void Dragon").models.front().wounds_remaining, 16);
}

TEST(AR_MatterAbsorption, OnA1NothingIsInflictedOrRegained) {
    GameState gs = absorbing(10);
    roll(gs, {1});
    play_until(gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A) || !g.flow.rule_running; });
    EXPECT_EQ(unit_with(gs, Side::B, "Doomsday Ark").models.front().wounds_remaining, 14);
    EXPECT_EQ(unit_with(gs, Side::A, "C'tan Shard of the Void Dragon").models.front().wounds_remaining, 10);
}

// ==== REANIMATION CRYPTS (RP1, RP3: activations of units in Strategic Reserves) ====

TEST(AR_ReanimationCrypts, EachNecronsUnitInReservesActivatesItsReanimationProtocols) {
    GameState gs = army({as_warlord(overlord(), "Overlord"), warriors(), in_reserves(immortals()), in_reserves(skorpekhs())},
                        "Hypercrypt Legion");
    ASSERT_EQ(gs.reserves.size(), 2u);
    destroy(gs.reserves[0], 4);  // the Immortals
    gs.reserves[1].models.front().wounds_remaining = 1;  // a Skorpekh Destroyer
    destroy(unit_with(gs, Side::A, "Warrior w/ gauss flayer"), 2);
    const UnitId lord = unit_with(gs, Side::A, "Overlord").id;
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::A); });
    EXPECT_FALSE(offer(gs, "REANIMATION CRYPTS", unit_with(gs, Side::A, "Warrior w/ gauss flayer").id));  // the Warlord
    const std::optional<action::UseStratagem> use_it = offer(gs, "REANIMATION CRYPTS", lord);
    ASSERT_TRUE(use_it);
    paced(gs, *use_it);
    // Each unit in Reserves in turn (unit order): its own roll; its models healed and revived with no set-up.
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->unit, gs.reserves[0].id);
    roll(gs, {6});  // D3: 3
    EXPECT_FALSE(deciding<decision::ReturnModel>(gs, Side::A));
    EXPECT_EQ(gs.reserves[0].models.size(), 9u);
    EXPECT_EQ(gs.reserves[0].destroyed_models.size(), 1u);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->unit, gs.reserves[1].id);
    roll(gs, {3});  // D3: 2
    EXPECT_EQ(gs.reserves[1].models.front().wounds_remaining, 3);
    // Not the units on the battlefield (until the end of the phase, by the army rule).
    EXPECT_FALSE(rule_roll(gs) && roll_dice_info(gs)->unit == unit_with(gs, Side::A, "Overlord").id);
    EXPECT_EQ(unit_with(gs, Side::A, "Warrior w/ gauss flayer").models.size(), 8u);
}

TEST(AR_ReanimationCrypts, ARevivedModelIsSetUpWithItsUnit) {
    GameState gs = army({as_warlord(overlord(), "Overlord"), in_reserves(immortals())}, "Hypercrypt Legion");
    destroy(gs.reserves[0], 2);
    const UnitId iid = gs.reserves[0].id;
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::A); });
    paced(gs, *offer(gs, "REANIMATION CRYPTS", unit_with(gs, Side::A, "Overlord").id));
    roll(gs, {6});
    ASSERT_EQ(find_in_reserves(gs, iid)->models.size(), 10u);
    EXPECT_TRUE(find_in_reserves(gs, iid)->destroyed_models.empty());
    // 20.01: the whole unit is set up as it arrives (D-112's ingress set-up), the revived models with it.
    for (const Model& m : find_in_reserves(gs, iid)->models) EXPECT_EQ(m.wounds_remaining, 1);
}

namespace {

// A Ghost Ark in Strategic Reserves with Necron Warriors embarked, four of them destroyed, to REANIMATION CRYPTS' use.
GameState crypts_with_a_ghost_ark(int capacity) {
    GameState gs = army({as_warlord(overlord(), "Overlord"), in_reserves(necron("Ghost Ark")), aboard(warriors(), 1)},
                        "Hypercrypt Legion");
    gs.reserves.at(0).transport->capacity = capacity;
    destroy(gs.embarked.at(0).unit, 4);
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::A); });
    paced(gs, *offer(gs, "REANIMATION CRYPTS", unit_with(gs, Side::A, "Overlord").id));
    return gs;
}

}  // namespace

TEST(AR_ReanimationCrypts, AUnitAboardATransportInStrategicReservesActivatesToo) {
    // 20.01: "your strategic reserves units (including those embarked within TRANSPORTS that are themselves placed in
    // strategic reserves)".
    GameState gs = crypts_with_a_ghost_ark(10);
    ASSERT_TRUE(rule_roll(gs)) << (gs.pending ? describe(gs, *gs.pending) : "none");
    EXPECT_EQ(roll_dice_info(gs)->unit, gs.embarked[0].unit.id);
    EXPECT_FALSE(describe(gs, *gs.pending).empty());
    const Json saved = gs;
    EXPECT_EQ(saved.get<GameState>(), gs);
    roll(gs, {1});  // D3: 1
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A));  // Their Number is Legion: its re-roll
    paced(gs, action::ChooseRuleOption{1});
    roll(gs, {6});  // D3: 3
    EXPECT_FALSE(deciding<decision::ReturnModel>(gs, Side::A));  // with no set-up
    ASSERT_EQ(gs.embarked.size(), 1u);
    EXPECT_EQ(gs.embarked[0].unit.models.size(), 9u);
    EXPECT_EQ(gs.embarked[0].unit.destroyed_models.size(), 1u);
}

TEST(AR_ReanimationCrypts, AboardOnlyTheModelsTheTransportHasRoomForAreRevived) {
    // App 01.02.03: "if that TRANSPORT has sufficient remaining transport capacity for that model, that model is returned
    // to that unit and is embarked. Otherwise, that model is destroyed".
    GameState gs = crypts_with_a_ghost_ark(8);
    ASSERT_TRUE(rule_roll(gs));
    roll(gs, {6});  // D3: 3, with room for two
    ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A));
    paced(gs, action::ChooseRuleOption{0});
    EXPECT_EQ(gs.embarked[0].unit.models.size(), 8u);
    EXPECT_EQ(gs.embarked[0].unit.destroyed_models.size(), 2u);
    GameState full = crypts_with_a_ghost_ark(6);  // no room: nothing to heal, so no dice
    EXPECT_FALSE(rule_roll(full));
    EXPECT_EQ(full.embarked[0].unit.models.size(), 6u);
}

// ==== ENDLESS SERVITUDE (RP1) ====

namespace {

// Skorpekh Destroyers on an objective (Starshatter Arsenal), a Void Dragon on another, played to side A's first
// Movement phase and then wounded; then to the end of its Fight phase's window.
GameState servitude(bool on_objective) {
    GameState gs = army({skorpekhs(), void_dragon()}, "Starshatter Arsenal");
    row_at(unit_with(gs, Side::A, "Skorpekh Destroyer"), 10, 10);
    row_at(unit_with(gs, Side::A, "C'tan Shard of the Void Dragon"), 40, 10);
    Mission mission;
    for (const char* name : {"Skorpekh Destroyer", "C'tan Shard of the Void Dragon"}) {
        ObjectiveArea area;
        area.name = name;
        area.centre = unit_with(gs, Side::A, name).models.front().position;
        if (!on_objective) area.centre.x += in(20.0f);
        area.diameter_mm = in(1.5f);
        mission.objectives.push_back(area);
    }
    gs.mission = mission;
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return in_phase(g, Phase::Movement, Side::A); });
    unit_with(gs, Side::A, "Skorpekh Destroyer").models.front().wounds_remaining = 1;
    unit_with(gs, Side::A, "C'tan Shard of the Void Dragon").models.front().wounds_remaining = 10;
    play_until(gs, [](const GameState& g) {
        return (window_at(g, WindowTiming::EndOfPhase, Side::A) && phase_of(g.flow.stage) == Phase::Fight) ||
               in_phase(g, Phase::Command, Side::B);
    });
    return gs;
}

}  // namespace

TEST(AR_EndlessServitude, AtTheEndOfYourFightPhaseAUnitOnAnObjectiveYouControlActivatesItsReanimationProtocols) {
    GameState gs = servitude(true);
    ASSERT_TRUE(window_at(gs, WindowTiming::EndOfPhase, Side::A));
    EXPECT_EQ(gs.mission->objectives.at(0).controller, std::optional<Side>(Side::A));
    const UnitId sid = unit_with(gs, Side::A, "Skorpekh Destroyer").id;
    EXPECT_FALSE(offer(gs, "ENDLESS SERVITUDE", unit_with(gs, Side::A, "C'tan Shard of the Void Dragon").id));  // MONSTER
    const std::optional<action::UseStratagem> use_it = offer(gs, "ENDLESS SERVITUDE", sid);
    ASSERT_TRUE(use_it);
    paced(gs, *use_it);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->unit, sid);
    roll(gs, {6});  // D3: 3, of which it can regain 2
    EXPECT_EQ(gs.find_unit(sid)->models.front().wounds_remaining, 3);
}

TEST(AR_EndlessServitude, NotOffTheObjectives) {
    GameState gs = servitude(false);
    EXPECT_FALSE(window_at(gs, WindowTiming::EndOfPhase, Side::A));  // nothing to use it on: no window
    EXPECT_FALSE(offer(gs, "ENDLESS SERVITUDE", unit_with(gs, Side::A, "Skorpekh Destroyer").id));
}

// ==== POTENTIALITY SYPHON (RP1, RP2: the activation's addition for a CRYPTEK unit) ====

namespace {

// A Technomancer and Skorpekh Destroyers (Cryptek Conclave), each on an objective, wounded after side A's Command phase,
// played to side A's window in its opponent's Command phase.
GameState syphoning() {
    GameState gs = army({skorpekhs(), technomancer()}, "Cryptek Conclave");
    row_at(unit_with(gs, Side::A, "Skorpekh Destroyer"), 10, 10);
    row_at(unit_with(gs, Side::A, "Technomancer"), 40, 10);
    Mission mission;
    for (const char* name : {"Skorpekh Destroyer", "Technomancer"}) {
        ObjectiveArea area;
        area.name = name;
        area.centre = unit_with(gs, Side::A, name).models.front().position;
        area.diameter_mm = in(1.5f);
        mission.objectives.push_back(area);
    }
    gs.mission = mission;
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return in_phase(g, Phase::Shooting, Side::A); });  // after the Technomancer's
    unit_with(gs, Side::A, "Skorpekh Destroyer").models.front().wounds_remaining = 1;
    unit_with(gs, Side::A, "Technomancer").models.front().wounds_remaining = 1;
    play_until(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::A); });
    EXPECT_EQ(turn_side(gs), Side::B);
    return gs;
}

}  // namespace

TEST(AR_PotentialitySyphon, InYourOpponentsCommandPhaseAUnitOnAnObjectiveActivatesItsReanimationProtocols) {
    GameState gs = syphoning();
    const UnitId sid = unit_with(gs, Side::A, "Skorpekh Destroyer").id;
    const std::optional<action::UseStratagem> use_it = offer(gs, "POTENTIALITY SYPHON", sid);
    ASSERT_TRUE(use_it);
    paced(gs, *use_it);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3");
    roll(gs, {1});
    EXPECT_EQ(gs.find_unit(sid)->models.front().wounds_remaining, 2);
}

TEST(AR_PotentialitySyphon, ACryptekUnitReanimatesAnAdditional1Wound) {
    GameState gs = syphoning();
    const UnitId tid = unit_with(gs, Side::A, "Technomancer").id;
    paced(gs, *offer(gs, "POTENTIALITY SYPHON", tid));
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->expression, "D3+1");
    roll(gs, {1});
    EXPECT_EQ(gs.find_unit(tid)->models.front().wounds_remaining, 3);
}

// ==== SYNERGISTIC EMPOWERMENT (SM1: a model selected, a keyword granted to it) ====

namespace {

GameState empowering(float immortals_x) {
    GameState gs = army({immortals(), technomancer(), void_dragon(38.0f)}, "Cryptek Conclave");
    row_at(unit_with(gs, Side::A, "Immortal"), immortals_x, 10);
    row_at(unit_with(gs, Side::A, "Technomancer"), 30, 10);
    row_at(unit_with(gs, Side::A, "C'tan Shard of the Void Dragon"), 30, 16);
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return window_at(g, WindowTiming::StartOfPhase, Side::A); });
    EXPECT_EQ(phase_of(gs.flow.stage), Phase::Shooting);
    return gs;
}

}  // namespace

TEST(AR_SynergisticEmpowerment, AFriendlyModelWithin12InchesOfTheCryptekHasTheCryptekKeywordUntilTheEndOfThePhase) {
    GameState gs = empowering(20.0f);
    const UnitId tid = unit_with(gs, Side::A, "Technomancer").id;
    const UnitId iid = unit_with(gs, Side::A, "Immortal").id;
    paced(gs, *offer(gs, "SYNERGISTIC EMPOWERMENT", tid));
    // The Immortals' ten models and the Technomancer's own (the C'tan, a MONSTER, excluded).
    ASSERT_EQ(choice(gs).options, 11u);
    EXPECT_TRUE(has(option_label(gs, 0), "Immortal"));
    const ModelId picked = gs.find_unit(iid)->models[3].id;
    paced(gs, action::ChooseRuleOption{3});
    const Unit& im = *gs.find_unit(iid);
    for (const Model& m : im.models) EXPECT_EQ(model_has_keyword(im, m, "CRYPTEK"), m.id == picked) << m.id.v;
    play_until(gs, [](const GameState& g) { return in_phase(g, Phase::Charge, Side::A); });
    for (const Model& m : gs.find_unit(iid)->models) EXPECT_FALSE(model_has_keyword(*gs.find_unit(iid), m, "CRYPTEK"));
}

TEST(AR_SynergisticEmpowerment, NotAModelMoreThan12InchesAway) {
    GameState gs = empowering(2.0f);  // the Immortals' nearest model 15" away
    paced(gs, *offer(gs, "SYNERGISTIC EMPOWERMENT", unit_with(gs, Side::A, "Technomancer").id));
    // Only the Technomancer's own model: selected without a decision.
    EXPECT_FALSE(deciding<decision::ChooseRuleOption>(gs, Side::A));
    const Unit& t = unit_with(gs, Side::A, "Technomancer");
    EXPECT_TRUE(model_has_keyword(t, t.models.front(), "CRYPTEK"));
}

// ==== D-214's forms: what the reader takes and refuses ====

namespace {

// `file`'s record with `edit` made to its JSON, as the reader takes or refuses it.
template <typename Edit>
std::string refused_edit(const std::string& file, Edit edit) {
    Json j = record_json(file);
    edit(j);
    return record_refusal(j);
}

}  // namespace

TEST(D214_Activation, ADefinitionIsAMandatoryTriggeredEffectOfItsUnitMadeOfSteps) {  // RP1
    EXPECT_EQ(refused_edit("reanimation_protocols", [](Json&) {}), "accepted");
    EXPECT_PRED2(has, refused_edit("reanimation_protocols", [](Json& j) { j["effects"][0]["who"] = "this_model"; }),
                    "D-214: an activation's definition is a mandatory triggered effect of its unit");
    EXPECT_PRED2(has, refused_edit("reanimation_protocols", [](Json& j) { j["effects"][0]["decision"] = "optional"; }),
                    "'decision'");
    EXPECT_PRED2(has, refused_edit("reanimation_protocols",
                                 [](Json& j) { j["effects"][0]["do"].push_back({{"activate", "Reanimation Protocols"}}); }),
                    "an activation's definition activates nothing");
    EXPECT_PRED2(has, refused_edit("reanimation_protocols", [](Json& j) { j["effects"][0]["activation"] = ""; }),
                    "'activation' must be a non-empty string");
}

TEST(D214_Activation, AnActivateStepNamesItsActivationAndAddsOnlyWithAnAdd) {  // RP1, RP3
    const RuleRecord crypts = parsed("reanimation_crypts");
    const auto& act = std::get<RecordActivate>(crypts.effects[0].steps.at(1));
    EXPECT_EQ(act.name, "Reanimation Protocols");
    EXPECT_EQ(act.units, RecordUnits::Selected);
    const RuleRecord syphon = parsed("potentiality_syphon");
    const auto& add = std::get<RecordActivate>(syphon.effects[0].steps.at(0));
    EXPECT_EQ(add.add, 1);
    ASSERT_TRUE(add.add_if.has_value());
    EXPECT_PRED2(has, refused_edit("potentiality_syphon", [](Json& j) { j["effects"][0]["do"][0]["activate"].erase("add"); }),
                    "D-214: \"add_if\" goes with \"add\"");
    EXPECT_PRED2(has, refused_edit("potentiality_syphon",
                                 [](Json& j) { j["effects"][0]["do"][0]["activate"]["add_if"]["side"] = "friendly"; }),
                    "D-214: \"add_if\" is the activating unit's own");
    EXPECT_PRED2(has, refused_edit("endless_servitude", [](Json& j) { j["effects"][0]["do"][0]["activate"] = ""; }),
                    "D-214: an activation is named");
}

TEST(D214_Activation, AnActivationIsARuleUseOtherRulesHear) {  // RP1: "each time this unit's Reanimation Protocols activate"
    GameState gs = army({immortals(), as_warlord(overlord(), "Overlord"), in_reserves(skorpekhs())}, "Hypercrypt Legion", {}, 0,
                        {termagants()}, {"Immortals", "Skorpekh Destroyers"});
    destroy(unit_with(gs, Side::A, "Immortal"), 2);
    const UnitId iid = unit_with(gs, Side::A, "Immortal").id;
    const UnitId sid = gs.reserves.front().id;
    start_game_paced(gs);
    play_until(gs, [](const GameState& g) { return window_at(g, WindowTiming::CommandAbilities, Side::A); });
    // By a stratagem, the unit in Reserves activates (nothing to heal: no roll); its own rule doesn't hear it there (own
    // decision, D-214: a unit off the battlefield hears no trigger, D-150). Then the army rule's activations at the end of
    // the phase start: the Immortals' (to heal) waits for its roll.
    const int cp = gs.command_points[0];
    auto events = paced(gs, *offer(gs, "REANIMATION CRYPTS", unit_with(gs, Side::A, "Overlord").id));
    std::vector<event::RuleUsed> used = events_of<event::RuleUsed>(events);
    ASSERT_GE(used.size(), 1u);
    EXPECT_EQ(used[0].rule, "Reanimation Protocols");
    EXPECT_EQ(used[0].unit, std::optional<UnitId>(sid));
    for (const event::RuleUsed& u : used) EXPECT_NE(u.rule, "d214_heard");
    EXPECT_EQ(gs.command_points[0], cp - 1);
    ASSERT_TRUE(rule_roll(gs));
    EXPECT_EQ(roll_dice_info(gs)->unit, iid);
    roll(gs, {6});
    events.clear();
    return_all(gs, &events);
    auto more = play_until(gs, [](const GameState& g) { return in_phase(g, Phase::Movement, Side::A); });
    events.insert(events.end(), more.begin(), more.end());
    // Heard just after the Immortals' activation is resolved (its rule's 1CP); the Overlord's, then, by no rule.
    used = events_of<event::RuleUsed>(events);
    std::erase_if(used, [](const event::RuleUsed& u) { return u.rule != "d214_heard"; });
    ASSERT_EQ(used.size(), 1u);
    EXPECT_EQ(used[0].unit, std::optional<UnitId>(iid));
    EXPECT_EQ(gs.command_points[0], cp);
}

TEST(D214_OnActivation, AnOptionalChangeWithoutALimitIsAskedAtEveryActivation) {  // RP2, 01.03.01
    // The test-only d214_unlimited (an optional +1 with no once-per limit) on two Immortals units: using it at the first
    // activation leaves it for the second (a use counts only against a limit).
    GameState gs = army({immortals(30.0f), immortals(10.0f)}, "Awakened Dynasty", {}, 0, {termagants()}, {"Immortals"},
                        "d214_unlimited");
    std::vector<UnitId> ids;
    for (Unit& u : gs.units) {
        if (u.side == Side::A) {
            destroy(u, 3);
            ids.push_back(u.id);
        }
    }
    ASSERT_EQ(ids.size(), 2u);
    start_game_paced(gs);
    for (const UnitId id : ids) {
        SCOPED_TRACE(id.v);
        play_until(gs, [](const GameState& g) { return deciding<decision::ChooseRuleOption>(g, Side::A) || rule_roll(g); });
        ASSERT_TRUE(deciding<decision::ChooseRuleOption>(gs, Side::A)) << describe(gs, *gs.pending);
        EXPECT_EQ(choice(gs).unit, std::optional<UnitId>(id));
        paced(gs, action::ChooseRuleOption{1});
        ASSERT_TRUE(rule_roll(gs));
        EXPECT_EQ(roll_dice_info(gs)->expression, "D3+1");
        roll(gs, {1});
        EXPECT_EQ(return_all(gs), 2);
    }
    EXPECT_TRUE(gs.rule_uses.empty());
}

TEST(D214_OnActivation, ChangesAnActivationsHealByDiceANumberOrAReRoll) {  // RP2
    EXPECT_EQ(to_string(std::get<RecordOnActivation>(parsed("nanoscarab_reanimation_beam").effects[0].blocks[0]).heal), "D3");
    EXPECT_EQ(std::get<RecordOnActivation>(parsed("recursive_reanimation").effects[0].blocks[0]).add, 1);
    EXPECT_TRUE(std::get<RecordOnActivation>(parsed("their_number_is_legion").effects[0].blocks[0]).reroll);
    EXPECT_PRED2(has, refused_edit("recursive_reanimation", [](Json& j) { j["effects"][0]["do"][0]["on_activation"]["reroll"] = true; }),
                    "D-214: \"on_activation\" changes its heal by one of");
    EXPECT_PRED2(has, refused_edit("recursive_reanimation", [](Json& j) { j["effects"][0]["do"][0]["on_activation"]["add"] = 0; }),
                    "D-214: \"on_activation\" changes its heal by one of");
    EXPECT_PRED2(has, refused_edit("recursive_reanimation",
                                 [](Json& j) { j["effects"][0]["do"].push_back(j["effects"][0]["do"][0]); }),
                    "\"on_activation\" is a passive effect's one block");
    // An optional change adds wounds (Nanoscarab Projector's); its once-per limit is counted for each bearer.
    EXPECT_PRED2(has, refused_edit("nanoscarab_projector",
                                 [](Json& j) { j["effects"][0]["do"][0]["on_activation"] = {{"name", "Reanimation Protocols"}, {"heal", "D3"}}; }),
                    "an optional change to an activation adds wounds");
    const RuleRecord projector_record = parsed("nanoscarab_projector");
    const RecordEffect& projector = projector_record.effects[0];
    EXPECT_TRUE(projector.optional);
    EXPECT_EQ(projector.limit, RuleLimit::OncePerBattleRound);
}

TEST(D214_HealInflicted, AHealOfTheMortalWoundsInflictedFollowsAStepThatInflictsThem) {  // HL1
    const RuleRecord matter = parsed("matter_absorption");
    EXPECT_TRUE(std::get<RecordHeal>(matter.effects[0].steps.at(2)).from_mortal_wounds);
    EXPECT_PRED2(has, refused_edit("matter_absorption", [](Json& j) { j["effects"][0]["do"].erase(1); }),
                    "D-214: a heal of the mortal wounds inflicted follows a step that inflicts them");
    EXPECT_PRED2(has, refused_edit("matter_absorption", [](Json& j) { j["effects"][0]["do"][2]["heal"]["return_models"] = true; }),
                    "D-214: a heal of the mortal wounds inflicted regains wounds of the rule's own unit or model");
}

TEST(D214_SelectModel, AFriendlyModelOfKeywordsWithinRangeTheEffectsOneSelection) {  // SM1
    const RuleRecord tech = parsed("technomancer");
    const auto& sm = std::get<RecordSelectModel>(tech.effects[0].steps.at(0));
    EXPECT_EQ(sm.within_in, 6);
    EXPECT_TRUE(sm.lost_wounds);
    EXPECT_TRUE(sm.once_each);
    EXPECT_PRED2(has, refused_edit("technomancer",
                                 [](Json& j) { j["effects"][0]["do"][0]["select_model"]["units"]["side"] = "enemy"; }),
                    "D-214: a model selected is a friendly model of keywords");
    EXPECT_PRED2(has, refused_edit("technomancer", [](Json& j) { j["effects"][0]["do"][0]["select_model"].erase("units"); }),
                    "D-214: a model selected is of \"units\"");
    EXPECT_PRED2(has, refused_edit("technomancer",
                                 [](Json& j) { j["effects"][0]["do"][0]["select_model"]["lost_wounds"] = false; }),
                    "D-214: 'lost_wounds' is true or omitted");
    EXPECT_PRED2(has, refused_edit("technomancer",
                                 [](Json& j) {
                                     Json select = Json::object();
                                     select["select"] = {{"units", {{"side", "enemy"}, {"within_in", 6}}}, {"count", 1}};
                                     j["effects"][0]["do"].insert(j["effects"][0]["do"].begin(), select);
                                 }),
                    "D-214");
    // A stratagem's keyword for the one model its one select_model step selects (Synergistic Empowerment), still not
    // for a unit selected.
    EXPECT_EQ(refused_edit("synergistic_empowerment", [](Json&) {}), "accepted");
    EXPECT_PRED2(has, refused_edit("synergistic_empowerment",
                                 [](Json& j) {
                                     j["effects"][0]["do"][0] = {{"select", {{"units", {{"side", "friendly"}, {"within_in", 12}}}, {"count", 1}}}};
                                 }),
                    "a stratagem's keyword is its target unit's");
}

TEST(D214_Activation, AUnitWithoutTheDefinitionDoesNotActivate) {  // RP1 (own decision)
    GameState gs = army({immortals()});
    const Unit& im = unit_with(gs, Side::A, "Immortal");
    const std::optional<ActivationRef> rp = unit_activation(gs, im, "Reanimation Protocols");
    ASSERT_TRUE(rp.has_value());
    EXPECT_EQ(rp->record, record_index(gs, "Reanimation Protocols"));
    EXPECT_FALSE(unit_activation(gs, unit_with(gs, Side::B, "Termagants"), "Reanimation Protocols").has_value());
    EXPECT_FALSE(unit_activation(gs, im, "Some Other Protocols").has_value());
}

TEST(D214_OnActivation, OnlyTheUnitsOwnSidesChangesHold) {  // RP2 (own decision)
    GameState gs = army({immortals(), reanimator()}, "Awakened Dynasty", {}, 0, {termagants(), reanimator(45.0f)});
    row_at(unit_with(gs, Side::A, "Immortal"), 10, 10);
    row_at(unit_with(gs, Side::A, "Canoptek Reanimator"), 18, 10);
    row_at(unit_with(gs, Side::B, "Canoptek Reanimator"), 10, 13, +1);
    const ActivationChanges c = activation_changes(gs, unit_with(gs, Side::A, "Immortal"), "Reanimation Protocols");
    EXPECT_EQ(to_string(c.heal), "D3");  // side A's Reanimator only (side B's is no Necrons army: no record for it either)
    EXPECT_EQ(c.records, std::vector<std::uint32_t>{record_index(gs, "Nanoscarab Reanimation Beam (Aura)")});
}

TEST(D214_State, EveryNewFieldRoundTrips) {
    GameState gs = army({immortals()});
    ActiveRuleEffect entry;
    entry.record = record_index(gs, "Reanimation Protocols");
    entry.selected_models = {ModelId{3}};
    gs.rule_effects.push_back(entry);
    RuleResolution running;
    running.rule.activation_add = 1;
    running.selected_models = {ModelId{4}};
    running.inflicted = 3;
    running.activation_asked = {{2, std::nullopt}, {2, UnitId{7}}};
    running.activation_added = 1;
    gs.flow.rule_running = running;
    const Json j = gs;
    EXPECT_EQ(j.get<GameState>(), gs);
    EXPECT_EQ(j.at("flow").at("rule_running").at("inflicted"), 3);
}

// ==== The survey's rows "M188" (D-210) ====

namespace {

struct Row {
    std::string name;
    std::string hash;
};

const std::vector<Row>& m188_rows() {
    static const std::vector<Row> rows = [] {
        std::vector<Row> out;
        const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch44_survey.json");
        for (const Json& r : survey.at("rows")) {
            if (r.at("record") == "M188") out.push_back({r.at("name").get<std::string>(), r.at("hash").get<std::string>()});
        }
        return out;
    }();
    return rows;
}

const std::vector<std::string> kFiles{"reanimation_protocols",  "reanimation_crypts",  "endless_servitude",
                                      "synergistic_empowerment", "potentiality_syphon", "technomancer",
                                      "their_number_is_legion",  "nanoscarab_reanimation_beam", "matter_absorption",
                                      "recursive_reanimation",   "nanoscarab_projector"};

}  // namespace

TEST(D214_Survey, EveryM188RowIsAppliedByItsRecord) {
    ASSERT_EQ(m188_rows().size(), 11u);  // D-210's ten and M181d's Nanoscarab Projector (D-203)
    static const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    for (const Row& row : m188_rows()) {
        SCOPED_TRACE(row.name);
        std::vector<std::string> statuses;
        for (const Json& entry : report.at("catalogues")) {
            if (entry.at("catalogue").get<std::string>() != "data/catalogues/necrons.json") continue;
            for (const Json& r : entry.at("rules")) {
                if (r.at("hash") == row.hash && spaced(r.at("key").value("name", std::string())) == spaced(row.name)) {
                    statuses.push_back(r.at("status").get<std::string>());
                }
            }
        }
        ASSERT_EQ(statuses.size(), 1u);
        EXPECT_EQ(statuses.front(), "record");
    }
}

TEST(D214_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    std::set<std::string> hashes;
    for (const Row& r : m188_rows()) hashes.insert(r.hash);
    for (const std::string& file : kFiles) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);
        EXPECT_EQ(hashes.count(j.at("source").at("hash").get<std::string>()), 1u);
    }
}
