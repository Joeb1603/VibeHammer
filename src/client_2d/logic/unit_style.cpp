#include "unit_style.hpp"

#include <algorithm>
#include <array>

#include "core/state/deployment.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"

namespace wh40k::client {

namespace {

// D-065: ten shades per side, in the order they are handed out. Shade 1 is the pre-M55 side colour; the next
// ones change lightness first (light, then a hue step, then dark), so the first three or four units of a side
// are the easiest to tell apart. Every shade stays clear of the board (46,58,48), of its own greyed "can't act"
// look and of the white selection outline (checked in M55_UnitTint). Shades 7-10 (M67) were chosen, each in turn,
// to be the furthest from the shades before them under simulated protanopia, deuteranopia and tritanopia, keeping
// A's cool and B's warm (checked in M67_UnitShades).
constexpr std::array<Rgb, kUnitShades> kShadesA{{
    {52, 110, 200},   // 1: side blue
    {130, 180, 245},  // 2: light blue
    {60, 175, 200},   // 3: teal
    {28, 62, 140},    // 4: navy
    {120, 110, 225},  // 5: periwinkle
    {175, 215, 250},  // 6: pale blue
    {85, 45, 175},    // 7: indigo (M67)
    {160, 240, 240},  // 8: pale cyan
    {155, 125, 205},  // 9: lavender
    {200, 130, 255},  // 10: light violet
}};
constexpr std::array<Rgb, kUnitShades> kShadesB{{
    {190, 60, 60},    // 1: side red
    {245, 130, 105},  // 2: salmon
    {225, 120, 40},   // 3: orange
    {125, 28, 40},    // 4: maroon
    {205, 60, 140},   // 5: crimson pink
    {245, 180, 170},  // 6: pale pink
    {250, 225, 145},  // 7: cream (M67)
    {185, 105, 110},  // 8: dusty rose
    {110, 55, 0},     // 9: brown
    {245, 165, 10},   // 10: amber
}};

}  // namespace

Rgb side_rgb(core::Side side) { return side_shade(side, 1); }

Rgb look_rgb(core::Side side) { return side == core::Side::A ? Rgb{91, 147, 211} : Rgb{208, 88, 60}; }

Rgb side_shade(core::Side side, int index) {
    const auto& shades = side == core::Side::A ? kShadesA : kShadesB;
    const int i = index < 1 ? 0 : (index - 1) % kUnitShades;
    return shades[static_cast<std::size_t>(i)];
}

std::optional<UnitStyle> unit_style(const core::GameState& state, core::UnitId id) {
    const core::Unit* unit = state.find_unit(id);
    if (unit == nullptr) unit = core::find_undeployed(state, id);  // D-081: a unit not yet set up has its style too
    if (unit == nullptr) unit = core::find_in_reserves(state, id);  // M110 (D-112): and a unit in strategic reserves
    if (unit == nullptr) unit = core::find_unit_anywhere(state, id);  // M111 (D-113): and an embarked unit
    if (unit == nullptr) return std::nullopt;
    UnitStyle style;
    style.side_units = 0;
    // D-065: the position among the side's units in GameState::units order. D-081: units not yet set up count at their
    // id positions (the lists are in id order, so they are merged by id), so numbers don't shift as units are set up;
    // M110 (D-112): the units in strategic reserves too. With nothing undeployed or in reserves this is the same loop
    // over `units` as before.
    // M111 (D-113): the units embarked within a TRANSPORT too, merged by id the same way.
    std::vector<const core::Unit*> embarked;
    for (const core::EmbarkedUnit& e : state.embarked) embarked.push_back(&e.unit);
    std::size_t i = 0;
    std::size_t j = 0;
    std::size_t k = 0;
    std::size_t l = 0;
    while (i < state.units.size() || j < state.undeployed.size() || k < state.reserves.size() || l < embarked.size()) {
        const core::Unit* next = nullptr;
        std::size_t* from = nullptr;
        for (const auto& [list, at] : {std::pair{&state.units, &i}, std::pair{&state.undeployed, &j},
                                       std::pair{&state.reserves, &k}}) {
            if (*at < list->size() && (next == nullptr || (*list)[*at].id < next->id)) {
                next = &(*list)[*at];
                from = at;
            }
        }
        if (l < embarked.size() && (next == nullptr || embarked[l]->id < next->id)) {
            next = embarked[l];
            from = &l;
        }
        ++*from;
        const core::Unit& u = *next;
        if (u.side != unit->side) continue;
        ++style.side_units;
        if (u.id == id) style.index = style.side_units;
    }
    style.tint = side_shade(unit->side, style.index);
    // One unit on its side: no number, the name and colour as before M55 (V1 looks unchanged).
    if (style.side_units > 1) {
        style.label = std::to_string(style.index);
        style.display_name = unit->name + " " + style.label;
    } else {
        style.display_name = unit->name;
    }
    // M107 (D-109): an attached unit is named as one, its leading parts after its number ("Legionaries 1 + Chaos Lord").
    for (const core::AttachedUnit& part : unit->attached) style.display_name += " + " + part.name;
    return style;
}

std::string unit_display_name(const core::GameState& state, core::UnitId id) {
    const auto style = unit_style(state, id);
    return style ? style->display_name : "unit " + std::to_string(id.v);
}

std::string unit_player_name(const core::GameState& state, core::UnitId id) {
    const core::Unit* u = state.find_unit(id);
    if (u == nullptr) u = core::find_undeployed(state, id);
    if (u == nullptr) u = core::find_in_reserves(state, id);
    if (u == nullptr) u = core::find_unit_anywhere(state, id);
    if (u == nullptr) return "unit " + std::to_string(id.v);
    const std::string name = unit_display_name(state, id);
    const auto clash = [&](const core::Unit& other) {
        return other.side != u->side && unit_display_name(state, other.id) == name;
    };
    const bool mirrored =
        std::any_of(state.units.begin(), state.units.end(), clash) ||
        std::any_of(state.undeployed.begin(), state.undeployed.end(), clash) ||
        std::any_of(state.reserves.begin(), state.reserves.end(), clash) ||
        std::any_of(state.embarked.begin(), state.embarked.end(), [&](const core::EmbarkedUnit& e) { return clash(e.unit); });
    if (!mirrored) return name;
    return name + (u->side == core::Side::A ? " (Side A)" : " (Side B)");
}

Rgb unit_tint(const core::GameState& state, core::UnitId id) {
    const auto style = unit_style(state, id);
    return style ? style->tint : side_rgb(core::Side::A);
}

}  // namespace wh40k::client
