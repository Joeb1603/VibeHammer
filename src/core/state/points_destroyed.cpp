#include "core/state/points_destroyed.hpp"

#include <algorithm>
#include <limits>
#include <numeric>
#include <string>
#include <vector>

#include "core/data/load_error.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/state/army_rules.hpp"

namespace wh40k::core {

namespace {

[[noreturn]] void fail(std::string_view where, const std::string& what) {
    throw DataError(std::string(where) + ": D-076: " + what);
}

std::string unit_label(const Unit& u) { return "unit " + std::to_string(u.id.v) + " '" + u.name + "'"; }

// D-109 (M107): an attached unit's parts each count as a unit here (D-076 per part): the bodyguard's own (the unit's
// points and starting wounds less its leading parts'), then each leading part. A unit that isn't attached is one part.
struct PointsPart {
    std::string name;
    int points = 0;
    int starting_wounds = 0;
    std::int64_t wounds_remaining = 0;
    bool destroyed = false;
};

std::vector<PointsPart> points_parts(const Unit& u) {
    PointsPart own{u.name, bodyguard_points(u), bodyguard_starting_wounds(u), 0, true};
    std::vector<PointsPart> out;
    for (const AttachedUnit& a : u.attached) out.push_back(PointsPart{a.name, a.points, a.starting_wounds, 0, true});
    for (const Model& m : u.models) {
        const AttachedUnit* part = attached_part_of(u, m.id);
        PointsPart& p = part == nullptr ? own : out[static_cast<std::size_t>(part - u.attached.data())];
        p.wounds_remaining += std::max(0, m.wounds_remaining);
        p.destroyed = false;
    }
    out.insert(out.begin(), own);
    return out;
}

}  // namespace

std::int64_t sum_of_wounds_characteristics(const Unit& unit) {
    std::int64_t sum = 0;
    // D-147: the datasheet's W as data (D-076's points per part are set at load), not a value in play.
    for (const Model& m : unit.models) sum += std::max(0, m.characteristics.wounds);
    return sum;
}

int wounds_lost(const Unit& unit) {
    std::int64_t remaining = 0;
    for (const Model& m : unit.models) remaining += std::max(0, m.wounds_remaining);
    const std::int64_t lost = std::int64_t{unit.starting_wounds} - remaining;
    return static_cast<int>(std::clamp<std::int64_t>(lost, 0, unit.starting_wounds));
}

namespace {

// D-183: whether `u` (or a part of an attached unit) is of a unit a rule can add in play (D-175's templates), worth no
// points. Only once the game has started: every unit of the initial state is its army's.
bool added_by_rule(const GameState& state, const Unit& u) {
    if (state.flow.stage == Stage::NotStarted || !state.army_rules) return false;
    const std::vector<UnitTemplate>& templates = state.army_rules->templates;
    return std::any_of(templates.begin(), templates.end(),
                       [&u](const UnitTemplate& t) { return t.side == u.side && t.unit.name == u.name; });
}

}  // namespace

void check_points_data(const GameState& state, std::string_view where) {
    std::int64_t total = 0;
    std::int64_t denominator = 1;
    // D-081 (M74): the units not yet set up count too (a hand-deployment scenario as loaded has every unit there).
    std::vector<const Unit*> all;
    all.reserve(state.units.size() + state.undeployed.size() + state.reserves.size());
    for (const Unit& u : state.units) all.push_back(&u);
    for (const Unit& u : state.undeployed) all.push_back(&u);
    for (const Unit& u : state.reserves) all.push_back(&u);  // M110 (D-112): the units in strategic reserves too
    for (const EmbarkedUnit& e : state.embarked) all.push_back(&e.unit);  // M111 (D-113): the embarked units too
    // D-109 (M107): an attached unit's parts each have both or neither, and count in the denominator on their own.
    std::vector<Unit> parts;
    for (const Unit* unit : all) {
        if (unit->attached.empty()) continue;
        for (const PointsPart& p : points_parts(*unit)) {
            Unit part;
            part.id = unit->id;
            part.side = unit->side;
            part.name = p.name;
            part.points = p.points;
            part.starting_wounds = p.starting_wounds;
            parts.push_back(std::move(part));
        }
    }
    std::vector<const Unit*> checked;
    for (const Unit* unit : all) {
        if (unit->attached.empty()) checked.push_back(unit);
    }
    for (const Unit& p : parts) checked.push_back(&p);
    for (const Unit* unit : checked) {
        const Unit& u = *unit;
        if (u.points < 0 || u.points > kMaxUnitPoints) {
            fail(where, unit_label(u) + " has points " + std::to_string(u.points) + "; points must be a positive integer of at most " +
                            std::to_string(kMaxUnitPoints));
        }
        if (u.starting_wounds < 0) {
            fail(where, unit_label(u) + " has starting wounds " + std::to_string(u.starting_wounds) + "; they must be positive");
        }
        if ((u.points == 0) != (u.starting_wounds == 0)) {
            fail(where, unit_label(u) + " has points " + std::to_string(u.points) + " and starting wounds " +
                            std::to_string(u.starting_wounds) + "; a unit has both or neither");
        }
        if (u.points == 0) {
            if (added_by_rule(state, u)) continue;  // D-183: worth no points (D-175)
            if (state.result_rule == ResultRule::PointsDestroyed) {
                fail(where, unit_label(u) + " has no points; result \"points_destroyed\" needs the points of every unit");
            }
            if (state.result_rule == ResultRule::Mission) {  // D-084: kill VP and the tiebreak count points
                fail(where, unit_label(u) + " has no points; result \"mission\" needs the points of every unit");
            }
            continue;
        }
        total += u.points;
        // The lcm, refused before it could pass the bound (so it never overflows).
        const std::int64_t step = u.starting_wounds / std::gcd(denominator, std::int64_t{u.starting_wounds});
        if (denominator > kPointsLimit / step) {
            fail(where, "the units' starting wounds have a least common multiple over 2^59, too large to count points exactly");
        }
        denominator *= step;
    }
    if (total > 0 && denominator > kPointsLimit / total) {
        fail(where, "the least common multiple of the units' starting wounds (" + std::to_string(denominator) +
                        ") times their total points (" + std::to_string(total) +
                        ") is over 2^59, too large to count points exactly");
    }
}

// The units the tally counts: those in `units`, and (M111, D-113) those embarked within a TRANSPORT, which can lose
// wounds there (a Combat Disembark's hazard rolls, 18.04) and are destroyed there with a transport left in reserves.
namespace {
std::vector<const Unit*> tallied_units(const GameState& state) {
    std::vector<const Unit*> out;
    out.reserve(state.units.size() + state.embarked.size());
    for (const Unit& u : state.units) out.push_back(&u);
    for (const EmbarkedUnit& e : state.embarked) out.push_back(&e.unit);
    return out;
}
}  // namespace

std::int64_t points_denominator(const GameState& state) {
    std::int64_t denominator = 1;
    for (const Unit* u : tallied_units(state)) {
        for (const PointsPart& p : points_parts(*u)) {  // D-109: per part
            if (p.points <= 0 || p.starting_wounds <= 0) continue;
            denominator = std::lcm(denominator, std::int64_t{p.starting_wounds});
        }
    }
    return denominator;
}

PointsTally points_destroyed(const GameState& state) {
    PointsTally t;
    t.denominator = points_denominator(state);
    t.battle_round = state.flow.battle_round;
    for (const Unit* unit : tallied_units(state)) {
        const Unit& u = *unit;
        // D-109 (M107): an attached unit's parts each count on their own (a slain leader its full points).
        for (const PointsPart& p : points_parts(u)) {
            if (p.points <= 0 || p.starting_wounds <= 0) continue;
            // D-076: a destroyed unit counts its full points; any other unit points x wounds lost / starting wounds,
            // here over the common denominator: points x (D / starting wounds) x wounds lost, at most points x D.
            const std::int64_t lost =
                p.destroyed ? std::int64_t{p.starting_wounds}
                            : std::clamp<std::int64_t>(std::int64_t{p.starting_wounds} - p.wounds_remaining, 0,
                                                       p.starting_wounds);
            const std::int64_t scale = t.denominator / p.starting_wounds;  // exact: D is a multiple of it
            t.destroyed[side_index(opponent(u.side))] += std::int64_t{p.points} * scale * lost;
        }
    }
    t.display = points_display(t.destroyed, t.denominator);
    return t;
}

std::string points_decimal(std::int64_t numerator, std::int64_t denominator, int decimals) {
    std::int64_t whole = numerator / denominator;
    std::int64_t rest = numerator % denominator;
    std::vector<int> digits;
    for (int i = 0; i < decimals; ++i) {
        rest *= 10;  // < 10 x denominator <= 10 x 2^59 < 2^63
        digits.push_back(static_cast<int>(rest / denominator));
        rest %= denominator;
    }
    if (2 * rest >= denominator) {  // round half up, carrying into the whole part
        std::size_t i = digits.size();
        while (i > 0 && digits[i - 1] == 9) digits[--i] = 0;
        if (i > 0) {
            ++digits[i - 1];
        } else {
            ++whole;
        }
    }
    while (!digits.empty() && digits.back() == 0) digits.pop_back();
    std::string out = std::to_string(whole);
    if (!digits.empty()) {
        out += '.';
        for (const int d : digits) out += static_cast<char>('0' + d);
    }
    return out;
}

std::array<std::string, 2> points_display(const std::array<std::int64_t, 2>& numerators, std::int64_t denominator) {
    // Two unequal totals differ by at least 1 / denominator >= 2^-59 > 10^-18, so by 18 places they read apart.
    for (int decimals = 2;; ++decimals) {
        std::array<std::string, 2> out{points_decimal(numerators[0], denominator, decimals),
                                       points_decimal(numerators[1], denominator, decimals)};
        if (numerators[0] == numerators[1] || out[0] != out[1] || decimals >= 19) return out;
    }
}

}  // namespace wh40k::core
