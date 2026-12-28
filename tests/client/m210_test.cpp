// M210 (D-240): the client for the Astra Militarum long tail: a unit joined to another in the builder (Loyal Protector),
// a unit with two Leader units (Unit Composition), the new cards' words, CALLOUS SACRIFICE offered for a unit that can't
// shoot itself, and the Deathstrike selected to shoot with no weapon to place its target marker.

#include "support/astra_fixtures.hpp"

#include "action_text.hpp"
#include "army_builder.hpp"
#include "board_interaction.hpp"
#include "builder_view.hpp"
#include "stratagem_picks.hpp"

using namespace astra;
using namespace wh40k::client;

namespace {

// An Astra Militarum roster in the builder with the named datasheets.
ArmyBuilder guard(const std::vector<std::string>& names) {
    ArmyBuilder b(repo_root());
    EXPECT_EQ(b.set_faction(Side::A, kAM), std::nullopt);
    while (!b.list(Side::A).units.empty()) (void)b.remove_unit(Side::A, 0);
    if (!b.has_roster(Side::A)) {
        EXPECT_EQ(b.start_roster(Side::A), std::nullopt);
    }
    EXPECT_EQ(b.set_detachment(Side::A, "Combined Arms", true), std::nullopt);
    for (const std::string& name : names) {
        const std::vector<AddUnitView> found = b.add_list(Side::A, AddUnitFilter{name, "", false});
        const auto it = std::find_if(found.begin(), found.end(), [&](const AddUnitView& v) { return v.name == name; });
        if (it == found.end()) {
            ADD_FAILURE() << name;
            continue;
        }
        EXPECT_EQ(b.add_unit(Side::A, it->unit_file), std::nullopt) << name;
    }
    return b;
}
std::vector<std::optional<std::size_t>> offered_to(const ArmyBuilder& b, std::size_t unit) {
    std::vector<std::optional<std::size_t>> out;
    for (const AttachOptionView& o : b.attach_options(Side::A, unit)) {
        if (!o.refusal) out.push_back(o.bodyguard);
    }
    return out;
}

// Side A's Deathstrike and Cadian Shock Troops engaged with a Carnifex, at side A's first Shoot decision.
struct Line {
    GameState gs;
    UnitId strike, troops, fex, gants;
};
Line line() {
    Line l{battle({am("deathstrike", 40.0f), am("cadian_shock_troops", 15.0f)}, {carnifex(15.0f), termagants(45.0f)},
                  "Siege Regiment"),
           {}, {}, {}, {}};
    l.strike = place(l.gs, "Deathstrike", 40, 6);
    l.troops = place(l.gs, "Shock Trooper Sergeant", 10, 20);
    l.fex = place(l.gs, "Carnifex", 12, 23, Side::B);
    l.gants = place(l.gs, "Termagants", 38, 40, Side::B);
    start_game_paced(l.gs);
    drive(l.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    l.gs.command_points = {3, 3};
    return l;
}

BoardInteraction board_of(const GameState& gs) { return BoardInteraction(gs, legal_actions(gs, gs.pending->side)); }

}  // namespace

TEST(M210_Builder, ALoyalProtectorJoinsACommandSquadAndIsListedAsJoined) {
    ArmyBuilder b = guard({"Cadian Shock Troops", "Cadian Command Squad", "Ogryn Bodyguard", "Kasrkin"});
    ASSERT_EQ(b.list(Side::A).units.size(), 4u);
    EXPECT_TRUE(b.joins_another(Side::A, 2));
    EXPECT_FALSE(b.joins_another(Side::A, 1));
    using Offer = std::vector<std::optional<std::size_t>>;
    EXPECT_EQ(offered_to(b, 2), (Offer{std::nullopt, 1}));  // the Command Squad alone
    EXPECT_EQ(b.set_attachment(Side::A, 2, 1), std::nullopt);
    EXPECT_EQ(b.set_attachment(Side::A, 1, 0), std::nullopt);  // which then leads the Shock Troops
    EXPECT_TRUE(b.set_attachment(Side::A, 2, 0).has_value());
    EXPECT_EQ(b.list(Side::A).units[2].attached_to, std::optional<std::size_t>(1));
    const std::vector<UnitRow> rows = unit_rows(b, Side::A, b.problems(Side::A));
    bool found = false;
    for (const UnitRow& r : rows) found = found || has(r.notes, "joined to Cadian Command Squad");
    EXPECT_TRUE(found);
}

TEST(M210_Builder, AUnitWithUnitCompositionTakesASecondLeaderUnit) {
    ArmyBuilder b = guard({"Cadian Shock Troops", "Cadian Command Squad", "Cadian Castellan", "Cadian Castellan", "Kasrkin"});
    ASSERT_EQ(b.list(Side::A).units.size(), 5u);
    EXPECT_EQ(b.set_attachment(Side::A, 1, 0), std::nullopt);
    EXPECT_EQ(b.set_attachment(Side::A, 2, 0), std::nullopt);
    EXPECT_TRUE(b.set_attachment(Side::A, 3, 0).has_value());  // two at most
    EXPECT_EQ(b.set_attachment(Side::A, 3, 4), std::nullopt);
    EXPECT_TRUE(b.set_attachment(Side::A, 2, 4).has_value());  // the Kasrkin: one leader unit (24.22)
}

TEST(M210_Cards, TheNewRulesAreWordedAsTheyRead) {
    const Line l = line();
    const std::optional<StratagemCard> card = stratagem_card(l.gs, stratagem_named(l.gs, "CALLOUS SACRIFICE"));
    ASSERT_TRUE(card.has_value());
    EXPECT_TRUE(has(card->target, "PLATOON")) << card->target;
    EXPECT_TRUE(has(card->target, "is within Engagement Range of one or more enemy units")) << card->target;
    EXPECT_TRUE(has(card->effect, "are not considered to be within Engagement Range of it when the targets of ranged weapons"))
        << card->effect;
    EXPECT_TRUE(has(card->effect, "ach time an enemy model loses a wound while its unit is within Engagement Range of it, roll "
                                  "one D6"))
        << card->effect;
    EXPECT_TRUE(has(card->effect, "4+, one model in it is destroyed")) << card->effect;
    EXPECT_FALSE(has(card->effect, "attacking unit")) << card->effect;

    const RuleCard rule = rule_card(l.gs, record_index(l.gs, "Deathstrike Missile"), 0);
    EXPECT_TRUE(rule.optional);
    EXPECT_TRUE(has(rule.when, "has not shot with its Deathstrike Missile this battle")) << rule.when;
    EXPECT_TRUE(has(rule.effect, "f it has no Deathstrike Target marker on the battlefield, place one for it anywhere")) << rule.effect;
    EXPECT_TRUE(has(rule.effect, "move its Deathstrike Target marker to anywhere else")) << rule.effect;
}

TEST(M210_Shoot, TheDeathstrikeIsSelectedToShootWithNoWeaponForItsMarkerAlone) {
    const Line l = line();
    BoardInteraction board = board_of(l.gs);
    ASSERT_TRUE(board.clickable(l.strike));
    (void)board.click(l.gs, l.strike);
    ASSERT_NE(board.shot_plan(), nullptr);
    const GameAction none = action::Shoot{l.strike, ShootingType::Normal, {}};
    const auto offers = [&none](const BoardInteraction& b) {
        const std::vector<GameAction> steps = b.step_buttons();
        return std::find(steps.begin(), steps.end(), none) != steps.end();
    };
    EXPECT_TRUE(offers(board));
    EXPECT_TRUE(validate_action(l.gs, Side::A, none).ok());
    EXPECT_TRUE(has(action_label(l.gs, none), "with no weapons (its target marker only)")) << action_label(l.gs, none);
    // Its other weapons are still picked by clicking a target.
    EXPECT_TRUE(board.clickable(l.gants));
    board.cancel();
    EXPECT_FALSE(offers(board));
    // Not once its missile is shot, nor for another unit.
    GameState spent = l.gs;
    for (Weapon& w : unit_at(spent, l.strike).models.front().weapons) w.one_shot_spent = w.name == "Deathstrike Missile";
    BoardInteraction after = board_of(spent);
    (void)after.click(spent, l.strike);
    EXPECT_FALSE(offers(after));
}

TEST(M210_Shoot, CallousSacrificeIsOfferedForAUnitThatHasAlreadyShot) {
    Line l = line();
    const std::optional<action::UseStratagem> use = use_on(l.gs, "CALLOUS SACRIFICE", l.troops);
    ASSERT_TRUE(use.has_value());
    EXPECT_FALSE(shoot_step_stratagem_does_nothing(l.gs, *use));
    unit_at(l.gs, l.troops).phase_flags.selected_to_shoot = true;
    EXPECT_FALSE(shoot_step_stratagem_does_nothing(l.gs, *use));  // it is for the other units' attacks
}
