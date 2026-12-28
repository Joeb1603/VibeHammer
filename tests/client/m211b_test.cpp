// M211b (D-244): the client for Astra Militarum: the Orders in the unit's lines and tags and the drawer's section, the
// Deathstrike's missile on the board (its marker's 6", the units in it, our own as a warning) and in the forecast, the
// marker's words and button, and a Loyal Protector joined to its COMMAND SQUAD as it is added.

#include "support/m210_fixtures.hpp"
#include "support/record_cards.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "action_text.hpp"
#include "army_builder.hpp"
#include "army_rules_view.hpp"
#include "attack_forecast.hpp"
#include "board_interaction.hpp"
#include "core/rules/orders.hpp"
#include "launch_options.hpp"
#include "order_choice.hpp"
#include "phase_track.hpp"
#include "rules_help.hpp"
#include "saved_game.hpp"
#include "session.hpp"
#include "stratagem_picks.hpp"
#include "unit_status.hpp"
#include "unit_style.hpp"
#include "warhead_view.hpp"

using namespace astra;
using namespace wh40k::client;

namespace {

const std::string kAim = "Take Aim!";
const std::string kMove = "Move! Move! Move!";

// Side A's Cadian Castellan beside its Cadian Shock Troops, Kasrkin far away, side B's Termagants: at side A's first
// issue_order decision (its Voice of Command used).
struct Company {
    GameState gs;
    UnitId officer, troops, kasrkin;
};
Company company() {
    Company c{battle({am("cadian_castellan", 30.0f), am("cadian_shock_troops", 20.0f), am("kasrkin", 40.0f)}), {}, {}, {}};
    c.officer = place(c.gs, "Cadian Castellan", 20, 10);
    c.troops = place(c.gs, "Shock Trooper Sergeant", 14, 13);
    c.kasrkin = place(c.gs, "Kasrkin Sergeant", 40, 6);
    place(c.gs, "Termagants", 14, 30, Side::B);
    start_game_paced(c.gs);
    drive(c.gs, [](const GameState& g) { return command_rules(g); });
    paced(c.gs, offered(c.gs, "Voice Of Command", c.officer).value());
    return c;
}
void issue(GameState& gs, const std::string& order, UnitId unit) {
    const auto* d = std::get_if<decision::ChooseRuleOption>(&gs.pending->kind);
    ASSERT_NE(d, nullptr);
    for (std::uint32_t i = 0; i < d->options; ++i) {
        const std::string label = rule_option_label(gs, d->record, d->effect, i);
        if (label.rfind(order + " to ", 0) != 0 || !has(label, "(unit " + std::to_string(unit.v) + ")")) continue;
        paced(gs, action::ChooseRuleOption{i});
        return;
    }
    FAIL() << order << " not offered to unit " << unit.v;
}

const OrderView& order_of(const OrdersView& v, const std::string& title) {
    for (const OrderView& o : v.orders) {
        if (o.title == title) return o;
    }
    throw std::logic_error("no Order " + title);
}
std::string all(const std::vector<std::string>& lines) {
    std::string s;
    for (const std::string& l : lines) s += l + "\n";
    return s;
}
bool holds(const std::vector<UnitId>& ids, UnitId id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

// A plain forecast at every unit within the missile's reach, or at each declared target.
AttackForecaster stub(std::vector<UnitId> units) {
    return [units = std::move(units)](const GameState&, const GameAction&) {
        std::vector<AttackForecast> out;
        double hits = 10.0;
        for (const UnitId id : units) {
            AttackForecast f;
            f.target = id;
            f.hits = f.unsaved = f.models_destroyed = hits;
            f.target_models = 10;
            f.target_wounds = 10;
            out.push_back(f);
            hits -= 1.0;
        }
        return out;
    };
}

// The Deathstrike's rule used at its selection to shoot: its marker's decision pending.
GameState placing(bool marked) {
    Launch l = launch(marked);
    paced(l.gs, action::Shoot{l.strike, ShootingType::Normal, {}});
    const std::optional<action::UseRule> use = offered(l.gs, "Deathstrike Missile", l.strike);
    EXPECT_TRUE(use.has_value());
    if (use) paced(l.gs, *use);
    EXPECT_TRUE(l.gs.pending && std::holds_alternative<decision::PlaceMarker>(l.gs.pending->kind))
        << describe(l.gs, *l.gs.pending);
    return l.gs;
}

ArmyBuilder guard() {
    ArmyBuilder b(repo_root());
    EXPECT_EQ(b.set_faction(Side::A, kAM), std::nullopt);
    while (!b.list(Side::A).units.empty()) (void)b.remove_unit(Side::A, 0);
    if (!b.has_roster(Side::A)) {
        EXPECT_EQ(b.start_roster(Side::A), std::nullopt);
    }
    EXPECT_EQ(b.set_detachment(Side::A, "Combined Arms", true), std::nullopt);
    return b;
}
void add(ArmyBuilder& b, const std::string& name) {
    const std::vector<AddUnitView> found = b.add_list(Side::A, AddUnitFilter{name, "", false});
    const auto it = std::find_if(found.begin(), found.end(), [&](const AddUnitView& v) { return v.name == name; });
    ASSERT_NE(it, found.end()) << name;
    ASSERT_EQ(b.add_unit(Side::A, it->unit_file), std::nullopt) << name;
}

}  // namespace

// ==== the Orders ====

TEST(M211b_Orders, AUnitListsTheOrderAffectingItAndAnOfficerTheOrdersItHasLeft) {
    Company c = company();
    // Nothing issued: the Castellan's two Orders, no line for the others.
    EXPECT_EQ(unit_order_lines(c.gs, unit_at(c.gs, c.officer)),
              std::vector<std::string>{"Cadian Castellan: 2 Orders left to issue this battle round"});
    EXPECT_TRUE(unit_order_lines(c.gs, unit_at(c.gs, c.troops)).empty());
    EXPECT_EQ(unit_rule_tags(c.gs, unit_at(c.gs, c.officer)), std::vector<std::string>{"2 Orders left"});

    issue(c.gs, kMove, c.troops);
    const std::vector<std::string> lines = unit_order_lines(c.gs, unit_at(c.gs, c.troops));
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines.front().rfind("Move! Move! Move! Order active until ", 0), 0u) << lines.front();
    EXPECT_TRUE(has(lines.front(), "Command phase: ")) << lines.front();
    EXPECT_TRUE(has(lines.front(), "Add 3 to its M")) << lines.front();
    EXPECT_EQ(unit_rule_tags(c.gs, unit_at(c.gs, c.troops)), std::vector<std::string>{"Order: Move! Move! Move!"});
    EXPECT_EQ(unit_rule_tags(c.gs, unit_at(c.gs, c.officer)), std::vector<std::string>{"1 Order left"});
    EXPECT_TRUE(has(all(unit_rule_state_lines(c.gs, unit_at(c.gs, c.officer))), "Cadian Castellan: 1 Order left to issue"));
    // The datasheet's rules in effect don't list the Order again.
    EXPECT_FALSE(has(all(army_rule_lines(c.gs, unit_at(c.gs, c.troops))), "Voice Of Command"))
        << all(army_rule_lines(c.gs, unit_at(c.gs, c.troops)));

    issue(c.gs, kAim, c.troops);  // a later Order replaces it, and it was the last
    EXPECT_EQ(unit_rule_tags(c.gs, unit_at(c.gs, c.troops)), std::vector<std::string>{"Order: Take Aim!"});
    EXPECT_TRUE(unit_rule_tags(c.gs, unit_at(c.gs, c.officer)).empty());
    EXPECT_EQ(unit_order_lines(c.gs, unit_at(c.gs, c.officer)),
              std::vector<std::string>{"Cadian Castellan: no Orders left this battle round"});
}

TEST(M211b_Orders, TheDrawerListsTheOfficersAndEachOrderWithTheUnitsItAffects) {
    Company c = company();
    issue(c.gs, kAim, c.troops);
    const OrdersView v = side_orders_view(c.gs, Side::A);
    ASSERT_EQ(v.officers.size(), 1u);
    EXPECT_EQ(v.officers.front(), (OfficerView{c.officer, "Cadian Castellan", 1, std::nullopt}));
    EXPECT_EQ(orders_left_text(c.gs, v),
              "1 Order left this battle round: " + unit_display_name(c.gs, c.officer));
    EXPECT_EQ(v.orders.size(), side_orders(*c.gs.army_rules, Side::A).size());
    EXPECT_GE(v.orders.size(), 6u);
    const OrderView& aim = order_of(v, kAim);
    EXPECT_EQ(aim.affects, std::vector<UnitId>{c.troops});
    EXPECT_EQ(order_status_text(c.gs, aim), "Affects " + unit_display_name(c.gs, c.troops));
    EXPECT_FALSE(aim.effect.empty());
    EXPECT_TRUE(aim.to.empty());
    EXPECT_EQ(order_status_text(c.gs, order_of(v, kMove)), "Affects no unit now");

    issue(c.gs, kMove, c.troops);
    EXPECT_EQ(orders_left_text(c.gs, side_orders_view(c.gs, Side::A)), "No Orders left this battle round");
    // Side B has no Orders.
    EXPECT_EQ(side_orders_view(c.gs, Side::B), OrdersView{});
}

TEST(M211b_Orders, NothingIsShownWithoutOrdersInPlay) {
    GameState gs = company().gs;
    gs.army_rules.reset();
    gs.rule_effects.clear();
    for (const Unit& u : gs.units) {
        EXPECT_TRUE(unit_order_lines(gs, u).empty());
        EXPECT_TRUE(unit_rule_tags(gs, u).empty());
    }
    EXPECT_EQ(side_orders_view(gs, Side::A), OrdersView{});
}

TEST(M211b_Orders, AnOrderOfOneDetachmentSaysWhichUnitsItIsForAndWhatItDoes) {
    // Squadron Command's On My Signal: only to ARMOURED SKIRMISHER units; its effect is a rule of the units it affects.
    const GameState gs = battle({am("cadian_castellan", 30.0f), am("leman_russ_battle_tank", 20.0f), am("scout_sentinels", 10.0f)},
                                {termagants()}, "Armoured Infantry");
    const OrdersView v = side_orders_view(gs, Side::A);
    EXPECT_EQ(v.orders.size(), 7u);
    const OrderView& signal = order_of(v, "On My Signal");
    EXPECT_EQ(signal.to, "ARMOURED SKIRMISHER units");
    EXPECT_TRUE(has(signal.effect, "Movement phase")) << signal.effect;
    EXPECT_TRUE(has(signal.effect, "Normal move of up to D6\"")) << signal.effect;
}

// ==== the missile ====

TEST(M211b_Missile, TheUnitsWithinSixInchesOfTheMarkerAreListedByWhoseTheyAre) {
    const Launch l = launch(true);
    const std::vector<WarheadView> views = warhead_views(l.gs);
    ASSERT_EQ(views.size(), 1u);
    const WarheadView& v = views.front();
    EXPECT_EQ(v.unit, l.strike);
    EXPECT_FALSE(v.placing);
    EXPECT_FLOAT_EQ(v.radius_mm, in(6));
    EXPECT_EQ(v.own, std::vector<UnitId>{l.troops});
    EXPECT_TRUE(holds(v.enemies, l.near));
    EXPECT_TRUE(holds(v.enemies, l.fex));
    EXPECT_FALSE(holds(v.enemies, l.other));
    // The hover: only inside the circle.
    const std::string tip = all(warhead_tooltip(l.gs, views, at(20, 33)));
    EXPECT_TRUE(has(tip, unit_player_name(l.gs, l.strike))) << tip;
    EXPECT_TRUE(has(tip, unit_player_name(l.gs, l.troops))) << tip;
    EXPECT_TRUE(warhead_tooltip(l.gs, views, at(40, 40)).empty());
}

TEST(M211b_Missile, OnlyAMarkerWhoseMissileCanStillBeFiredIsDrawn) {
    EXPECT_TRUE(warhead_views(launch(false).gs).empty());
    Launch l = launch(true);
    GameState spent = l.gs;
    for (Weapon& w : unit_at(spent, l.strike).models.front().weapons) w.one_shot_spent = w.name == kMissile;
    EXPECT_TRUE(warhead_views(spent).empty());
    GameState dead = l.gs;
    unit_at(dead, l.strike).models.clear();
    EXPECT_TRUE(warhead_views(dead).empty());
    GameState off = l.gs;
    off.army_rules.reset();
    EXPECT_TRUE(warhead_views(off).empty());
}

TEST(M211b_Missile, TheSpotUnderTheMouseIsJudgedWhileTheMarkerIsPlaced) {
    const GameState gs = placing(true);
    const UnitId strike = placing_warhead(gs).value();
    const Launch l = launch(true);
    const std::vector<WarheadView> far = warhead_views(gs, at(40, 40));
    ASSERT_EQ(far.size(), 1u);  // the marker being moved is left out
    EXPECT_TRUE(far.front().placing);
    EXPECT_EQ(far.front().unit, strike);
    EXPECT_EQ(far.front().enemies, std::vector<UnitId>{l.other});
    EXPECT_TRUE(far.front().own.empty());
    EXPECT_EQ(warhead_views(gs, at(20, 33)).front().own, std::vector<UnitId>{l.troops});
    // With no mouse over the board the standing marker's.
    ASSERT_EQ(warhead_views(gs).size(), 1u);
    EXPECT_FALSE(warhead_views(gs).front().placing);
    // At any other decision nothing is being placed.
    EXPECT_FALSE(placing_warhead(l.gs).has_value());
    EXPECT_EQ(placing_step(l.gs), nullptr);
}

TEST(M211b_Missile, TheForecastSplitsWhatTheMissileHitsFromItsOwnSidesLosses) {
    const Launch l = launch(true);
    const action::Shoot missile = fire(l.gs, l.strike, kMissile, l.near);
    const std::vector<AttackForecast> casts = stub({l.troops, l.near, l.fex})(l.gs, missile);
    const MissileHits hits = missile_hits(l.gs, missile, casts);
    ASSERT_EQ(hits.own.size(), 1u);
    EXPECT_EQ(hits.own.front().target, l.troops);
    EXPECT_EQ(hits.enemies.size(), 2u);
    // The line of fire goes to the marker, not at the unit named.
    const std::vector<FireLine> lines = fire_lines(l.gs, missile);
    ASSERT_EQ(lines.size(), 1u);
    ASSERT_TRUE(lines.front().marker.has_value());
    EXPECT_EQ(*lines.front().marker, at(20, 33));
    // Any other weapon hits its target alone.
    const Model& m = unit_at(l.gs, l.strike).models.front();
    for (const Weapon& w : m.weapons) {
        if (w.kind != WeaponKind::Ranged || w.name == kMissile) continue;
        const action::Shoot shot = fire(l.gs, l.strike, w.name, l.near);
        EXPECT_EQ(missile_hits(l.gs, shot, casts), MissileHits{});
        EXPECT_FALSE(fire_lines(l.gs, shot).front().marker.has_value());
    }
}

TEST(M211b_Missile, AMissileThatHitsItsOwnSideIsNeverTheDefaultChoice) {
    const Launch l = launch(true);
    const Model& m = unit_at(l.gs, l.strike).models.front();
    const auto other = std::find_if(m.weapons.begin(), m.weapons.end(),
                                    [](const Weapon& w) { return w.kind == WeaponKind::Ranged && w.name != kMissile; });
    ASSERT_NE(other, m.weapons.end());
    std::vector<MenuEntry> menu(2);
    menu[0].action = fire(l.gs, l.strike, kMissile, l.near);
    menu[0].target = l.near;
    menu[1].action = fire(l.gs, l.strike, other->name, l.near);
    menu[1].target = l.near;
    // The missile destroys more, but our own Shock Troops too.
    const AttackForecaster cast = [&](const GameState& gs, const GameAction& a) {
        return a == menu[0].action ? stub({l.near, l.fex, l.troops})(gs, a)
                                   : std::vector<AttackForecast>{stub({l.fex, l.near})(gs, a).back()};
    };
    std::vector<MenuEntry> annotated = menu;
    annotate_forecasts(annotated, l.gs, cast);
    EXPECT_FALSE(annotated[0].best);
    EXPECT_TRUE(annotated[1].best);
    EXPECT_EQ(annotated[0].missile.own.size(), 1u);
    EXPECT_EQ(default_entry(annotated), std::optional<std::size_t>(1));
    // The only weapon that reaches: still not what Fire (Space) makes.
    std::vector<MenuEntry> alone{menu[0]};
    annotate_forecasts(alone, l.gs, cast);
    ASSERT_TRUE(alone[0].forecast.has_value());
    EXPECT_FALSE(default_entry(alone).has_value());
    // Under the mouse it is only previewed: Fire (Space) makes the entry previewed, but never this one.
    EXPECT_FALSE(fire_entry(alone, 0).has_value());
    EXPECT_FALSE(fire_entry(annotated, 0).has_value());
    EXPECT_EQ(fire_entry(annotated, 1), std::optional<std::size_t>(1));
    EXPECT_FALSE(fire_entry(annotated, std::nullopt).has_value());
    const std::vector<GameAction> choices{menu[0].action, menu[1].action};  // the target's hover: "Best here: ..."
    std::optional<BestChoice> best = best_choice(choices, l.near, l.gs, cast);
    ASSERT_TRUE(best);
    EXPECT_EQ(best->index, 1u);
    // Moved away, the missile is the better choice again.
    Launch clear = launch(true);
    row_at(unit_at(clear.gs, clear.troops), 40, 6);
    annotated = menu;
    annotate_forecasts(annotated, clear.gs, cast);
    EXPECT_TRUE(annotated[0].missile.own.empty());
    EXPECT_TRUE(annotated[0].best);
    EXPECT_EQ(default_entry(annotated), std::optional<std::size_t>(0));
    EXPECT_EQ(fire_entry(annotated, 0), std::optional<std::size_t>(0));
    alone = {menu[0]};
    annotate_forecasts(alone, clear.gs, cast);
    EXPECT_EQ(default_entry(alone), std::optional<std::size_t>(0));
    best = best_choice(choices, clear.near, clear.gs, cast);
    ASSERT_TRUE(best);
    EXPECT_EQ(best->index, 0u);
}

TEST(M211b_Missile, TheHintSaysWhyItCantBeFiredAndNamesTheMarkersButton) {
    const auto hint_of = [](GameState gs, UnitId strike) {
        BoardInteraction board(gs, legal_actions(gs, gs.pending->side));
        (void)board.click(gs, strike);
        EXPECT_TRUE(board.marker_only());
        return board.hint(gs);
    };
    const Launch bare = launch(false);
    EXPECT_EQ(marker_only_label(bare.gs, bare.strike), "Place target marker (no shooting)");
    const std::string none = hint_of(bare.gs, bare.strike);
    EXPECT_TRUE(has(none, "\"Place target marker (no shooting)\"")) << none;
    EXPECT_TRUE(has(none, "Its missile can't be fired now: ")) << none;
    EXPECT_TRUE(has(none, "has no")) << none;
    EXPECT_FALSE(has(none, "D-240")) << none;

    Launch l = launch(true);
    EXPECT_EQ(marker_only_label(l.gs, l.strike), "Move target marker (no shooting)");
    EXPECT_FALSE(warhead_refusal(l.gs, l.strike).has_value());
    EXPECT_FALSE(has(hint_of(l.gs, l.strike), "can't be fired"));
    unit_at(l.gs, l.strike).turn_flags.remained_stationary = false;
    unit_at(l.gs, l.strike).turn_flags.made_normal_move = true;
    const std::optional<std::string> moved = warhead_refusal(l.gs, l.strike);
    ASSERT_TRUE(moved.has_value());
    EXPECT_EQ(*moved, unit_player_name(l.gs, l.strike) + " did not Remain Stationary this turn");
    // No enemy unit near the marker.
    Launch away = launch(true);
    row_at(unit_at(away.gs, away.near), 40, 34);
    row_at(unit_at(away.gs, away.fex), 45, 37);
    EXPECT_EQ(warhead_refusal(away.gs, away.strike).value_or(""), "no enemy unit is within 6\" of its target marker");
    // Engaged, it fires the missile with close-quarters shooting (10.06): the hint doesn't say it can't.
    Launch engaged = launch(true);
    place(engaged.gs, "Carnifex", 20, 10.5f, Side::B);
    ASSERT_TRUE(is_engaged(engaged.gs, unit_at(engaged.gs, engaged.strike)));
    action::Shoot close = fire(engaged.gs, engaged.strike, kMissile, engaged.near);
    close.type = ShootingType::CloseQuarters;
    ASSERT_TRUE(validate_action(engaged.gs, Side::A, close).ok());
    EXPECT_TRUE(warhead_refusal(engaged.gs, engaged.strike, ShootingType::Normal).has_value());  // 10.04: not engaged
    EXPECT_FALSE(warhead_refusal(engaged.gs, engaged.strike, ShootingType::CloseQuarters).has_value());
    EXPECT_FALSE(has(hint_of(engaged.gs, engaged.strike), "can't be fired")) << hint_of(engaged.gs, engaged.strike);
    // Another unit has no missile.
    EXPECT_FALSE(warhead_refusal(l.gs, l.troops).has_value());
}

TEST(M211b_Missile, TheMarkersDecisionSaysWhatItDoes) {
    const GameState first = placing(false);
    const std::string headline = decision_headline(first, *first.pending);
    EXPECT_TRUE(has(headline, "place Deathstrike")) << headline;
    EXPECT_TRUE(has(headline, "target marker")) << headline;
    const std::string hint = decision_hint(first).value_or("");
    EXPECT_TRUE(has(hint, "every unit within 6\" of the marker, your own too")) << hint;
    EXPECT_FALSE(has(hint, "near the unit")) << hint;
    EXPECT_EQ(action_label(first, action::PlaceMarker{{in(20), in(12)}}), "Place the marker at (20.0\", 12.0\")");
    const GameState moved = placing(true);
    EXPECT_TRUE(has(decision_headline(moved, *moved.pending), "move Deathstrike")) << decision_headline(moved, *moved.pending);
}

TEST(M211b_Flags, TheMarkersSpotIsReadInInches) {
    const LaunchOptions o = parse_launch_args({"--marker-at", "20.5,33"});
    ASSERT_TRUE(o.marker_at.has_value());
    EXPECT_FLOAT_EQ(o.marker_at->x, in(20.5f));
    EXPECT_FLOAT_EQ(o.marker_at->y, in(33));
    EXPECT_FALSE(parse_launch_args({}).marker_at.has_value());
    for (const char* bad : {"20", "20,", "x,3", "20,3b"}) {
        EXPECT_THROW((void)parse_launch_args({"--marker-at", bad}), std::invalid_argument) << bad;
    }
}

// ==== the builder ====

TEST(M211b_Builder, ALoyalProtectorJoinsTheOnlyCommandSquadAsItIsAdded) {
    ArmyBuilder b = guard();
    add(b, "Cadian Shock Troops");
    add(b, "Cadian Command Squad");
    add(b, "Ogryn Bodyguard");
    EXPECT_EQ(b.list(Side::A).units[2].attached_to, std::optional<std::size_t>(1));
    EXPECT_FALSE(b.list(Side::A).units[1].attached_to.has_value());  // a Leader's own attachment stays the player's
    // It can be changed, and is not put back.
    EXPECT_EQ(b.set_attachment(Side::A, 2, std::nullopt), std::nullopt);
    EXPECT_FALSE(b.list(Side::A).units[2].attached_to.has_value());
}

TEST(M211b_Builder, TheCommandSquadAddedAfterItIsJoinedToo) {
    ArmyBuilder b = guard();
    add(b, "Ogryn Bodyguard");
    EXPECT_FALSE(b.list(Side::A).units[0].attached_to.has_value());  // none to join yet
    add(b, "Cadian Shock Troops");
    EXPECT_FALSE(b.list(Side::A).units[0].attached_to.has_value());
    add(b, "Cadian Command Squad");
    EXPECT_EQ(b.list(Side::A).units[0].attached_to, std::optional<std::size_t>(2));
}

TEST(M211b_Builder, WithTwoCommandSquadsItIsThePlayersChoice) {
    ArmyBuilder b = guard();
    add(b, "Cadian Command Squad");
    add(b, "Cadian Command Squad");
    add(b, "Ogryn Bodyguard");
    ASSERT_EQ(b.list(Side::A).units.size(), 3u);
    EXPECT_FALSE(b.list(Side::A).units[2].attached_to.has_value());
}

// ==== Issuing an Order ====

TEST(M211b_OrderChoice, EachOrderIsShownOnceWithWhatItDoesAndTheUnitsItCanBeIssuedTo) {
    Company c = company();
    const std::optional<OrderChoice> choice = order_choice(c.gs);
    ASSERT_TRUE(choice.has_value());
    EXPECT_EQ(choice->question, "Issue an Order");
    EXPECT_TRUE(has(choice->help, unit_player_name(c.gs, c.officer) + " can issue 2 more Orders this battle round.")) << choice->help;
    EXPECT_TRUE(has(choice->help, "until the start of your next Command phase, or")) << choice->help;
    ASSERT_EQ(choice->groups.size(), 6u);
    EXPECT_EQ(choice->groups[2].order, kAim);
    EXPECT_EQ(choice->groups[2].effect, "Improve its BS by 1.");
    // Kasrkin are out of the Castellan's 6".
    ASSERT_EQ(choice->groups[2].answers.size(), 1u);
    EXPECT_EQ(choice->groups[2].answers[0].unit, c.troops);
    EXPECT_EQ(choice->groups[2].answers[0].label, unit_player_name(c.gs, c.troops));
    EXPECT_EQ(choice->done, "Issue no more Orders");
    // The words over the board and in the panel, never "choose one of its 7 options".
    EXPECT_TRUE(has(decision_headline(c.gs, *c.gs.pending), "issue an Order")) << decision_headline(c.gs, *c.gs.pending);
    EXPECT_FALSE(has(decision_headline(c.gs, *c.gs.pending), "options"));
    EXPECT_FALSE(has(decision_hint(c.gs).value_or(""), "until the end of the phase"));
    // Every answer is the engine's, each once; the last issues no more.
    std::vector<GameAction> answers;
    for (const OrderChoiceGroup& g : choice->groups) {
        for (const OrderAnswer& a : g.answers) answers.push_back(a.action);
    }
    answers.push_back(choice->done_action);
    const std::vector<GameAction> legal = legal_actions(c.gs, Side::A);
    ASSERT_EQ(answers.size(), legal.size());
    for (const GameAction& a : legal) EXPECT_EQ(std::count(answers.begin(), answers.end(), a), 1);
    paced(c.gs, choice->groups[2].answers[0].action);
    EXPECT_EQ(unit_orders(c.gs, *c.gs.find_unit(c.troops)), std::vector<std::string>{kAim});
}

TEST(M211b_OrderChoice, WhereTwoOfficersOfTheUnitCanIssueItEachButtonNamesOne) {
    // D-240: Cadian Shock Troops led by a Command Squad and a Castellan, two OFFICER models in one unit.
    Json led = am("cadian_shock_troops", 20.0f);
    led["leaders"] = record_json("unit_composition").at("muster").at("leaders");
    GameState gs = battle({led, attached(am("cadian_command_squad", 24.0f), 0),
                           attached(am("cadian_castellan", 28.0f), 0)});
    const UnitId troops = place(gs, "Shock Trooper Sergeant", 14, 13);
    place(gs, "Termagants", 14, 30, Side::B);
    start_game_paced(gs);
    drive(gs, [](const GameState& g) { return command_rules(g); });
    paced(gs, offered(gs, "Voice Of Command", troops).value());
    const std::optional<OrderChoice> choice = order_choice(gs);
    ASSERT_TRUE(choice.has_value());
    EXPECT_TRUE(has(choice->help, "can issue 3 more Orders this battle round.")) << choice->help;
    ASSERT_FALSE(choice->groups.empty());
    ASSERT_EQ(choice->groups[0].answers.size(), 2u);
    std::string both = choice->groups[0].answers[0].label + " | " + choice->groups[0].answers[1].label;
    EXPECT_TRUE(has(both, ", by Cadian Commander (model ")) << both;
    EXPECT_TRUE(has(both, ", by Cadian Castellan (model ")) << both;
}

TEST(M211b_OrderChoice, AnyOtherChoiceIsAsBefore) {
    Company c = company();
    paced(c.gs, order_choice(c.gs)->done_action);
    EXPECT_FALSE(order_choice(c.gs).has_value());
    EXPECT_FALSE(order_choice(placing(false)).has_value());
}

// ==== The client's claims about what the engine applies (D-244 section 7, D-201 section 5's check) ====

TEST(D244_Claims, TheBotsCommandPhaseNoticeSaysItsOfficersIssueOrdersOnlyWithOrdersInPlay) {
    const GameState gs = company().gs;
    const std::optional<PhaseNotice> astra = phase_notice(gs, Side::A);
    ASSERT_TRUE(astra);
    EXPECT_TRUE(has(astra->body, "Its OFFICERs issue Orders to its units")) << astra->body;
    const std::optional<PhaseNotice> tyranids = phase_notice(gs, Side::B);  // side B has none
    ASSERT_TRUE(tyranids);
    EXPECT_FALSE(has(tyranids->body, "Orders")) << tyranids->body;
    GameState off = gs;
    off.army_rules = Shared<ArmyRulesState>{};
    EXPECT_FALSE(has(phase_notice(off, Side::A)->body, "Orders"));
}

TEST(D244_Claims, TheHelpAllowsForWhatADatasheetsOwnRuleChanges) {
    // D-240: a COMMAND SQUAD can have two Leader units; D-234: a unit's own rule adds a Shock disembark.
    EXPECT_TRUE(has(unit_ability_help(unit_ability::Leader{}).summary, "two leaders"));
    EXPECT_TRUE(has(unit_ability_help(unit_ability::Support{}).summary, "two leaders"));
    EXPECT_TRUE(has(transports_help().summary, "a TRANSPORT's own or the unit's"));
    // D-232: Battle-shock ends an Order too.
    const std::optional<OrderChoice> choice = order_choice(company().gs);
    ASSERT_TRUE(choice);
    EXPECT_TRUE(has(choice->help, "or until its unit is Battle-shocked")) << choice->help;
}

// ==== The cards read against their texts (D-244 section 1) ====

TEST(D244_Cards, EachMisreadingOfTheBatchsCardsIsWordedAsTheRecordHolds) {
    const std::string am = "imperium_astra_militarum/";
    const std::vector<std::pair<std::string, std::vector<std::string>>> expected = {
        // A, B: every phase, and whose Reinforcements step.
        {am + "snap_to_it.json", {"The start of any phase"}},
        {am + "scramble_field.json", {"The start of your opponent's Reinforcements step"}},
        // C: a rule's own set-up is its unit's.
        {am + "servo_sentry.json", {"Just after this unit is set up on the battlefield using Deep Strike"}},
        // D: a stratagem's WHEN is of any such unit.
        {am + "withering_firepower.json", {"just after an ASTRA MILITARUM VEHICLE unit from your army has shot"}},
        // E: the OFFICER models, by keyword or by type.
        {am + "over_the_top.json", {"One OFFICER or Cadian Commander or Catachan Commander", "Tempestor Prime model in one INFANTRY unit"}},
        // F: an additional Order once per battle, and one each battle round.
        {am + "servo_scribes.json", {"It can issue 1 additional Order."}},
        // G: the other TARGETs are of its player's army, under the TARGET's own conditions.
        {am + "fields_of_fire.json",
         {"and one SQUADRON unit from your army that has not been selected to shoot this phase"}},
        {am + "coordinated_action.json", {"and 1 SQUADRON unit from your army within 6\" of that unit and visible to it"}},
        {am + "flexible_command.json", {"and any number of other such units"}},
        // H: a joined Loyal Protector leads nothing.
        {am + "loyal_protector_ogryn_bodyguard.json", {"While this model is part of an Attached unit, it can embark"}},
        // I: a choice's options by name, another record's too (Yarrick's abilities read Hero of Hades Hive's choice).
        {am + "hero_of_hades_hive.json", {"Counterstrategist"}},
        {am + "counterstrategist.json", {"if this unit has selected Counterstrategist", "if you selected Make a Surge move, it can make"}},
        {am + "decisive_command.json", {"While its unit has selected Decisive Command"}},
        // J: an Order issued to other units is its player's pick, but for every unit's.
        {am + "calm_under_fire.json", {"it can also issue that Order to 1 other SQUADRON unit"}},
        {am + "decisive_command.json", {"that Order is also issued to every other unit within 6\""}},
        // K: a marker that says token once.
        {am + "vox_relay_beacon.json", {"one of your Vox-relay Beacon tokens"}},
        // L: one mortal wound.
        {am + "minefield.json", {"for each 5+, it suffers 1 mortal wound (to a maximum of 6)"}},
        // M: the unit another rule selected.
        {am + "engine_speaker.json", {"It applies to the unit that rule selected; add 3 to its M"}},
        // N: a rule repeated, not always a core ability.
        {am + "signal_flares_designation_force.json", {"What the ability of that name does"}},
        // O: what a trigger's distance is measured from.
        {am + "fiery_vengeance.json", {"unit from your army within 6\" of this model is destroyed"}},
        {am + "one_man_army.json", {"REGIMENT unit from your army within 3\" of this unit"}},
        // P: a test for each unit selected.
        {am + "tremor_quake.json", {"each selected unit takes a Battle-shock test"}},
        // Q: units that are, have and were.
        {am + "artillery_support.json", {"enemy units that are not within 12\"", "if you selected Smoke Shells, select"}},
        // S: a die for each enemy unit, and the unit's own mortal wounds.
        {am + "on_my_position.json",
         {"Roll one D6 for each enemy unit within Engagement Range of this unit: 1: no effect; 2-6: D6 mortal wounds on that unit; "
          "this unit suffers 3D3 mortal wounds."}},
        // T: which models.
        {am + "trench_fighters.json",
         {"For its REGIMENT models: each time a model in it is destroyed, if it has not fought this phase, roll one D6, adding 2: on a 4+",
          "For its models that are not REGIMENT: each time a model in it is destroyed, if it has not fought this phase, roll one D6: on a 4+"}},
        // U: a weapon ability of any number.
        {am + "voice_of_command.json", {"Add 1 to the A of its ranged [RAPID FIRE] weapons"}},
        // V: the units an Order affects, and what an Order whose definition is a rule of theirs does.
        {am + "squadron_command.json",
         {"For each unit from your army that is affected by the On My Signal Order: your opponent's Movement phase, just after an "
          "enemy unit within 8\" of it ends a Normal or Advance move: it can make a Normal move of up to D6\" (once per turn)."}},
        // Y: how long an Order selected without an issue lasts.
        {am + "warrior_elite.json", {"until the start of your next Command phase"}},
        // Z: the kinds of move.
        {am + "tripwires.json", {"ends a Normal, Advance, Charge or Fall Back move within 8\" of this unit"}},
        // BB, CC: one weapon has, and no such unit or model.
        {am + "titan_killer_shadowsword.json", {"Its Volcano cannon against MONSTER or VEHICLE units has [DEVASTATING WOUNDS]"}},
        {am + "mount_up.json", {"if this unit has no INFANTRY unit embarked within it", "any enemy units, if it can embark within"}},
        // The same misreadings in the finished batches' cards.
        {"tyranids/spirit_leech.json", {"D3 mortal wounds on that unit (psychic, 22.03)"}},
        {"chaos_chaos_space_marines/sacrificial_dagger.json", {"This unit suffers 1 mortal wound;"}},
        {"necrons/lord_of_the_storm.json", {"Roll one D6 for each enemy unit within 12\"", "2-5: D3 mortal wounds on that unit"}},
    };
    std::vector<std::string> files;
    for (const auto& [file, words] : expected) {
        if (std::find(files.begin(), files.end(), file) == files.end()) files.push_back(file);
    }
    const std::map<std::string, std::string> cards = wh40k::test::cards_of(files);
    for (const auto& [file, words] : expected) {
        ASSERT_EQ(cards.count(file), 1u) << file;
        for (const std::string& w : words) EXPECT_TRUE(has(cards.at(file), w)) << file << ": " << w << "\n" << cards.at(file);
    }
}

TEST(D244_Cards, NoCardOfTheBatchKeepsAMisreadPhrase) {
    std::vector<std::string> files;
    for (const char* folder : {"imperium_astra_militarum", "imperium_astra_militarum_library"}) {
        std::vector<std::string> names;
        for (const auto& f : std::filesystem::directory_iterator(repo_root() / "data/rules" / folder)) {
            names.push_back(std::string(folder) + "/" + f.path().filename().string());
        }
        std::sort(names.begin(), names.end());
        files.insert(files.end(), names.begin(), names.end());
    }
    ASSERT_GT(files.size(), 230u);
    for (const auto& [file, text] : wh40k::test::cards_of(files)) {
        for (const char* phrase : {"wound(s)", "token token", "models that is", "units that is ", "units that has ", "units that was ",
                                   "Command or Movement or Shooting or Charge or Fight", "the rule's choice was option",
                                   "The start of the Reinforcements step", "omnissiahs"}) {
            EXPECT_FALSE(has(text, phrase)) << file << ": " << phrase << "\n" << text;
        }
    }
}

// ==== Screenshots ====

// Writes saves for screenshots (docs/dev/client_flags.md; --load, with --marker-at for the first missile one). On purpose:
//   WH40K_SCREEN_DIR=<dir> wh40k_client_tests --gtest_also_run_disabled_tests --gtest_filter=M211b_Screens.*
TEST(M211b_Screens, DISABLED_WriteSavesOfTheOrdersAndTheMissile) {
    const char* dir = std::getenv("WH40K_SCREEN_DIR");
    if (dir == nullptr) GTEST_SKIP() << "set WH40K_SCREEN_DIR";
    const std::filesystem::path out(dir);
    const auto save = [&out](const std::string& name, const GameState& gs) {
        save_game_file(out / (name + ".json"), GameSession(gs), SavePlayers{});
    };
    Company c = company();
    save("m211b_orders_choice", c.gs);
    issue(c.gs, kAim, c.troops);
    save("m211b_orders", c.gs);
    save("m211b_missile_placing", placing(false));
    save("m211b_missile_aim", launch(true).gs);
    const Launch l = launch(true);
    std::printf("Castellan %u, Shock Troops %u; Deathstrike %u, Termagants %u, Shock Troops %u\n", c.officer.v, c.troops.v,
                l.strike.v, l.near.v, l.troops.v);
}
