#pragma once

// M210 (D-240): the battles of the Astra Militarum's long tail shared by its records' tests and the bot's (M211, D-241):
// a combat CALLOUS SACRIFICE can be used on, and a Deathstrike with its target marker.

#include <vector>

#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "support/astra_fixtures.hpp"

namespace astra {

using wh40k::test::at;
using wh40k::test::weapon_index;

// ==== LA3: CALLOUS SACRIFICE ====

// Side A's Cadian Shock Troops engaged with a Carnifex, a Leman Russ behind them; side B's Termagants far off. In side A's
// first Shooting phase, CALLOUS SACRIFICE not yet used.
struct Combat {
    GameState gs;
    UnitId troops, tank, fex, gants;
};
inline Combat combat() {
    Combat c{battle({am("cadian_shock_troops", 15.0f), am("leman_russ_battle_tank", 40.0f)}, {carnifex(15.0f), termagants(45.0f)},
                    "Siege Regiment"),
             {}, {}, {}, {}};
    c.tank = place(c.gs, "Leman Russ Battle Tank", 30, 6);
    c.troops = place(c.gs, "Shock Trooper Sergeant", 10, 20);
    c.fex = place(c.gs, "Carnifex", 12, 23, Side::B);
    c.gants = place(c.gs, "Termagants", 40, 40, Side::B);
    start_game_paced(c.gs);
    drive(c.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    c.gs.command_points = {3, 3};
    return c;
}

inline const std::string kCannon = "Leman Russ battle cannon";
inline const std::string kSacrifice = "CALLOUS SACRIFICE";

inline action::Shoot tank_shot(const GameState& gs, UnitId tank, const std::string& weapon, UnitId target) {
    const Model& m = unit_at(gs, tank).models.front();
    return action::Shoot{tank, ShootingType::Normal, {ShotDeclaration{m.id, weapon_index(m, weapon), 0, target}}};
}

// ==== LA4: the Deathstrike ====

inline const std::string kMissile = "Deathstrike Missile";

// The Deathstrike at (20, 6); side B's Termagants and a Carnifex far north, a second Termagants unit within 6" of the
// first; side A's Cadian Shock Troops near them. At side A's first Shoot decision.
struct Launch {
    GameState gs;
    UnitId strike, troops, near, other, fex;
};
inline Launch launch(bool marked) {
    Launch l{battle({am("deathstrike", 20.0f), am("cadian_shock_troops", 40.0f)}, {termagants(10.0f), termagants(25.0f), carnifex(50.0f)}),
             {}, {}, {}, {}, {}};
    l.strike = place(l.gs, "Deathstrike", 20, 6);
    l.troops = place(l.gs, "Shock Trooper Sergeant", 18, 28);
    std::vector<UnitId> gants;
    for (const Unit& u : l.gs.units) {
        if (u.side == Side::B && u.models.front().type_name == "Termagants") gants.push_back(u.id);
    }
    l.near = gants.at(0);
    l.other = gants.at(1);
    row_at(unit_at(l.gs, l.near), 18, 33);
    row_at(unit_at(l.gs, l.other), 40, 40);
    l.fex = place(l.gs, "Carnifex", 20, 37, Side::B);
    if (marked) l.gs.markers.push_back(RuleMarker{Side::A, "Deathstrike Target marker", at(20, 33), 40.0f, l.strike});
    start_game_paced(l.gs);
    drive(l.gs, [](const GameState& g) { return deciding<decision::Shoot>(g, Side::A); });
    return l;
}
inline action::Shoot fire(const GameState& gs, UnitId unit, const std::string& weapon, UnitId target) {
    const Model& m = unit_at(gs, unit).models.front();
    return action::Shoot{unit, ShootingType::Normal, {ShotDeclaration{m.id, weapon_index(m, weapon), 0, target}}};
}
inline const RuleMarker* marker_of(const GameState& gs, UnitId unit) { return target_marker(gs, unit_at(gs, unit)); }

}  // namespace astra
