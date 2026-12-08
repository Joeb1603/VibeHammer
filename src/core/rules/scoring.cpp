#include "core/rules/scoring.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "core/data/load_error.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission.hpp"
#include "core/state/mission_queries.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"
#include "core/rules/characteristics.hpp"

namespace wh40k::core {

namespace {

using Items = std::vector<std::uint32_t>;

constexpr int kMaxScoringVp = 1000;  // D-123: far above any card (the Companion caps a source at 45 VP)

std::optional<Side> side_of(Whose whose, Side you) {
    switch (whose) {
        case Whose::Any: return std::nullopt;
        case Whose::You: return you;
        case Whose::Opponent: return opponent(you);
    }
    return std::nullopt;
}

bool contains(const Items& items, std::uint32_t v) { return std::find(items.begin(), items.end(), v) != items.end(); }

void push_unique(Items& items, std::uint32_t v) {
    if (!contains(items, v)) items.push_back(v);
}

// D-121's tags: one by that army (either, when Any), made this turn when asked.
bool tag_passes(const GameState& state, Side you, const MissionSubject& subject, const TagFilter& f) {
    if (f.name.empty()) return true;
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return false;
    const std::optional<Side> by = side_of(f.by, you);
    const int now = battle_turn(state);
    return std::any_of(ms->tags.begin(), ms->tags.end(), [&](const MissionTag& t) {
        if (t.name != f.name || t.subject != subject || (by && t.owner != *by) || (f.this_turn && t.turn != now)) {
            return false;
        }
        if (!f.about_within_range) return true;
        // M128 (D-130): the unit the tag is about is on the battlefield within range of the tagged objective.
        if (!t.about || t.about->kind != SubjectKind::Unit || subject.kind != SubjectKind::Objective) return false;
        const Unit* u = state.find_unit(UnitId{t.about->index});
        if (u == nullptr || is_destroyed(*u)) return false;
        const std::vector<std::size_t> in_range = objectives_in_range(state, *u);
        return std::find(in_range.begin(), in_range.end(), std::size_t{subject.index}) != in_range.end();
    });
}

std::optional<RegionRef> region_ref(const GameState& state, ScoringRegion region, Side you) {
    switch (region) {
        case ScoringRegion::YourTerritory: return territory_of(state, you);
        case ScoringRegion::OpponentsTerritory: return territory_of(state, opponent(you));
        case ScoringRegion::YourZone: return zone_of(state, you);
        case ScoringRegion::OpponentsZone: return zone_of(state, opponent(you));
        case ScoringRegion::None:
        case ScoringRegion::NoMansLand: return std::nullopt;
    }
    return std::nullopt;
}

// D-009 / D-120: a unit within (any model) or wholly within (every model) the region.
bool unit_in_region(const GameState& state, const Unit& unit, ScoringRegion region, Side you, bool wholly) {
    if (region == ScoringRegion::NoMansLand) {
        return wholly ? unit_wholly_within_no_mans_land(state, unit) : unit_within_no_mans_land(state, unit);
    }
    const std::optional<RegionRef> r = region_ref(state, region, you);
    if (!r) return false;
    return wholly ? unit_wholly_within(*r, unit) : unit_within(*r, unit);
}

bool objective_passes(const GameState& state, Side you, std::size_t index, const ObjectiveFilter& f) {
    if (!state.mission || index >= state.mission->objectives.size()) return false;
    const ObjectiveArea& o = state.mission->objectives[index];
    if (f.index && *f.index != index) return false;
    if (const std::optional<Side> c = side_of(f.controlled_by, you); c && o.controller != *c) return false;
    if (const std::optional<Side> c = side_of(f.not_controlled_by, you); c && o.controller == *c) return false;  // D-130
    if (f.kind && o.kind != *f.kind) return false;
    if (f.home != HomeFilter::Any) {
        const std::optional<std::size_t> mine = home_objective(state, you);
        const std::optional<std::size_t> theirs = home_objective(state, opponent(you));
        const bool is_mine = mine == index;
        const bool is_theirs = theirs == index;
        switch (f.home) {
            case HomeFilter::Yours: if (!is_mine) return false; break;
            case HomeFilter::Opponents: if (!is_theirs) return false; break;
            case HomeFilter::NotYours: if (is_mine) return false; break;
            case HomeFilter::NotHome: if (is_mine || is_theirs) return false; break;
            case HomeFilter::Any: break;
        }
    }
    if (const std::optional<Side> t = side_of(f.territory, you)) {
        const std::optional<RegionRef> territory = territory_of(state, *t);
        if (!territory || !objective_within(*territory, o)) return false;  // D-120: any part within
    }
    if (f.no_mans_land && !objective_within_no_mans_land(state, o)) return false;
    if (f.not_controlled_at_turn_start && controlled_at_start_of_turn(state, index) == you) return false;
    if (!tag_passes(state, you, objective_subject(index), f.tag)) return false;
    if (!f.not_tag.name.empty() && tag_passes(state, you, objective_subject(index), f.not_tag)) return false;  // D-124
    if (f.with_markers && markers_within_range_of(state, index, side_of(*f.with_markers, you)).empty()) return false;
    return true;
}

bool area_passes(const GameState& state, Side you, std::size_t index, const AreaFilter& f) {
    if (index >= state.terrain.size()) return false;
    if (f.is_objective && !objective_of_area(state, index)) return false;
    if (f.not_within != ScoringRegion::None) {
        // M122 (D-124): no part of the area within the region (D-120's within: any part).
        const TerrainShape& shape = state.terrain[index].shape;
        if (f.not_within == ScoringRegion::NoMansLand) {
            if (area_within_no_mans_land(state, shape)) return false;
        } else if (const std::optional<RegionRef> r = region_ref(state, f.not_within, you); !r || area_within(*r, shape)) {
            return false;
        }
    }
    return tag_passes(state, you, area_subject(index), f.tag);
}

bool any_objective_passes(const GameState& state, Side you, const std::vector<std::size_t>& objectives,
                          const ObjectiveFilter& f) {
    return std::any_of(objectives.begin(), objectives.end(),
                       [&](std::size_t o) { return objective_passes(state, you, o, f); });
}

// The objective an operation marker is within range of (D-121: attached to it, or to the terrain area that is it).
std::optional<std::size_t> marker_objective(const GameState& state, const OperationMarker& m) {
    if (m.place.kind == SubjectKind::Objective) return m.place.index;
    if (m.place.kind == SubjectKind::TerrainArea) return objective_of_area(state, m.place.index);
    return std::nullopt;
}

// The terrain area an operation marker is within (D-121: attached to it, or to the objective that is it; none for a
// 40 mm marker objective).
std::optional<std::size_t> marker_area(const GameState& state, const OperationMarker& m) {
    if (m.place.kind == SubjectKind::TerrainArea) return m.place.index;
    if (m.place.kind == SubjectKind::Objective) return area_of_objective(state, m.place.index);
    return std::nullopt;
}

// M128 (D-130): within X of one or more battlefield edges (any model, D-009).
bool unit_within_any_edge(const GameState& state, const Unit& u, float mm) {
    for (const BattlefieldEdge e : {BattlefieldEdge::North, BattlefieldEdge::South, BattlefieldEdge::East,
                                    BattlefieldEdge::West}) {
        if (unit_within_edge(state, u, e, mm)) return true;
    }
    return false;
}

// A unit on the battlefield against the unit filters (side, exclusions, regions, the centre, objectives, tags, the
// terrain area of "those" markers).
bool unit_passes(const GameState& state, Side you, const Unit& u, const ScoringCount& c, const Items& those) {
    if (const std::optional<Side> s = side_of(c.side, you); s && u.side != *s) return false;
    if (c.not_aircraft_or_battle_shocked && (is_aircraft(u) || u.battle_shocked)) return false;
    // M128 (D-130): a starting strength of X or more; one or more CHARACTER models, or models with W of X or more
    // (D-106's per-model characteristics; destroyed models are removed from Unit::models); within X" of an edge.
    if (u.starting_strength < c.starting_strength_at_least) return false;
    if (c.character && std::none_of(u.models.begin(), u.models.end(), [&u](const Model& m) { return is_character(u, m); })) {
        return false;
    }
    if (c.model_wounds_at_least > 0 &&
        std::none_of(u.models.begin(), u.models.end(),
                     [&c, &u](const Model& m) { return wounds_characteristic(u, m) >= c.model_wounds_at_least; })) {
        return false;
    }
    if (c.within_edge_in > 0.0f && !unit_within_any_edge(state, u, inches_to_mm(c.within_edge_in))) return false;
    if (c.wholly_within != ScoringRegion::None && !unit_in_region(state, u, c.wholly_within, you, true)) return false;
    if (c.within != ScoringRegion::None && !unit_in_region(state, u, c.within, you, false)) return false;
    if (c.not_within != ScoringRegion::None && unit_in_region(state, u, c.not_within, you, false)) return false;
    if (c.within_centre_in > 0.0f && !unit_within_centre(state, u, inches_to_mm(c.within_centre_in))) return false;
    if (c.not_within_centre_in > 0.0f && unit_within_centre(state, u, inches_to_mm(c.not_within_centre_in))) {
        return false;
    }
    if (c.within_range && !any_objective_passes(state, you, objectives_in_range(state, u), *c.within_range)) {
        return false;
    }
    if (c.not_within_range && any_objective_passes(state, you, objectives_in_range(state, u), *c.not_within_range)) {
        return false;
    }
    if (!tag_passes(state, you, unit_subject(u.id), c.unit_tag)) return false;
    if (c.destroyed_units_of) {
        // M122 (D-124): "that destroyed one or more friendly units in the previous turn" (Punishment).
        const std::optional<Side> victims = side_of(*c.destroyed_units_of, you);
        bool destroyed = false;
        for (const Side s : {Side::A, Side::B}) {
            if (victims && s != *victims) continue;
            for (const DestroyedUnit* d : units_destroyed(state, s, c.previous_turn ? WhichTurn::Previous : WhichTurn::This)) {
                destroyed = destroyed || d->by == u.id;
            }
        }
        if (!destroyed) return false;
    }
    if (c.within_area_of_those_markers) {
        const MissionState* ms = mission_state(state);
        if (ms == nullptr) return false;
        const std::vector<std::size_t> areas = terrain_areas_within(state, u);
        bool found = false;
        for (const std::uint32_t mi : those) {
            if (mi >= ms->markers.size()) continue;
            const std::optional<std::size_t> a = marker_area(state, ms->markers[mi]);
            if (a && std::find(areas.begin(), areas.end(), *a) != areas.end()) found = true;
        }
        if (!found) return false;
    }
    return true;
}

std::vector<Side> sides_of(Whose whose, Side you) {
    if (const std::optional<Side> s = side_of(whose, you)) return {*s};
    return {Side::A, Side::B};
}

WhichTurn which_turn(const ScoringCount& c) { return c.previous_turn ? WhichTurn::Previous : WhichTurn::This; }

Items objective_items(const GameState& state, Side you, const ScoringCount& c) {
    Items out;
    if (!state.mission) return out;
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        if (objective_passes(state, you, i, c.objective)) out.push_back(static_cast<std::uint32_t>(i));
    }
    return out;
}

Items area_items(const GameState& state, Side you, const ScoringCount& c) {
    Items out;
    for (std::size_t i = 0; i < state.terrain.size(); ++i) {
        if (area_passes(state, you, i, c.area)) out.push_back(static_cast<std::uint32_t>(i));
    }
    return out;
}

Items destroyed_unit_items(const GameState& state, Side you, const ScoringCount& c) {
    Items out;
    for (const Side s : sides_of(c.side, you)) {
        for (const DestroyedUnit* d : units_destroyed(state, s, which_turn(c))) {
            if (c.by_unit_within_range &&
                (!d->by || !any_objective_passes(state, you, d->by_within_range_of, *c.by_unit_within_range))) {
                continue;
            }
            if (c.started_within_range &&
                !any_objective_passes(state, you, d->started_within_range_of, *c.started_within_range)) {
                continue;
            }
            if (c.started_within_area &&
                std::none_of(d->started_within_areas.begin(), d->started_within_areas.end(),
                             [&](std::size_t a) { return area_passes(state, you, a, *c.started_within_area); })) {
                continue;
            }
            if (d->starting_strength < c.starting_strength_at_least) continue;
            if (!tag_passes(state, you, unit_subject(d->unit), c.unit_tag)) continue;
            push_unique(out, d->unit.v);
        }
    }
    return out;
}

Items left_items(const GameState& state, Side you, const ScoringCount& c) {
    Items out;
    for (const Side s : sides_of(c.side, you)) {
        for (const LeftBattlefield* l : units_left_battlefield(state, s, which_turn(c))) {
            if (!tag_passes(state, you, unit_subject(l->unit), c.unit_tag)) continue;
            push_unique(out, l->unit.v);
        }
    }
    return out;
}

Items unit_items(const GameState& state, Side you, const ScoringCount& c, const Items& those) {
    Items out;
    for (const Unit& u : state.units) {
        if (is_destroyed(u)) continue;  // D-123: units on the battlefield
        if (unit_passes(state, you, u, c, those)) out.push_back(u.id.v);
    }
    if (c.also == AlsoUnits::None) return out;
    // M128 (D-130): also the units embarked within a TRANSPORT on the battlefield, or every unit not destroyed
    // (embarked anywhere, in strategic reserves); by unit id.
    for (const EmbarkedUnit& e : state.embarked) {
        const Unit* transport = state.find_unit(e.transport);
        const bool on_battlefield = transport != nullptr && !is_destroyed(*transport);
        if ((on_battlefield || c.also == AlsoUnits::NotDestroyed) && !is_destroyed(e.unit) &&
            unit_passes(state, you, e.unit, c, those)) {
            out.push_back(e.unit.id.v);
        }
    }
    if (c.also == AlsoUnits::NotDestroyed) {
        for (const Unit& u : state.reserves) {
            if (!is_destroyed(u) && unit_passes(state, you, u, c, those)) out.push_back(u.id.v);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// M128 (D-130): Outflank's "two or more friendly units ... are within 6" of opposite battlefield edges and one or more
// of those units is not within your territory". A pair of opposite edges (0: the west and east edges, 1: the south and
// north edges; the Designer's Note: "those parallel to each other") counts when two different units passing the
// count's unit filters are within X" of its two edges, one of each, and (with `one_not_within`) one or both of them are
// not within that region.
Items opposite_edge_items(const GameState& state, Side you, const ScoringCount& c) {
    Items out;
    ScoringCount filters = c;
    filters.within_edge_in = 0.0f;
    const float mm = inches_to_mm(c.within_edge_in);
    std::vector<const Unit*> units;
    for (const Unit& u : state.units) {
        if (!is_destroyed(u) && unit_passes(state, you, u, filters, {})) units.push_back(&u);
    }
    const std::array<std::array<BattlefieldEdge, 2>, 2> pairs{{{BattlefieldEdge::West, BattlefieldEdge::East},
                                                               {BattlefieldEdge::South, BattlefieldEdge::North}}};
    for (std::size_t p = 0; p < pairs.size(); ++p) {
        bool found = false;
        for (const Unit* a : units) {
            if (found || !unit_within_edge(state, *a, pairs[p][0], mm)) continue;
            for (const Unit* b : units) {
                if (b->id.v == a->id.v || !unit_within_edge(state, *b, pairs[p][1], mm)) continue;
                if (c.one_not_within != ScoringRegion::None &&
                    unit_in_region(state, *a, c.one_not_within, you, false) &&
                    unit_in_region(state, *b, c.one_not_within, you, false)) {
                    continue;
                }
                found = true;
                break;
            }
        }
        if (found) out.push_back(static_cast<std::uint32_t>(p));
    }
    return out;
}

Items completed_items(const GameState& state, Side you, const ScoringCount& c) {
    Items out;
    for (std::size_t a = 0; a < state.actions.size(); ++a) {
        if (state.actions[a].name != c.action) continue;
        for (const Side s : sides_of(c.side, you)) {
            if (state.actions[a].side && *state.actions[a].side != s) continue;
            for (const UnitId u : units_completed_action(state, s, a, which_turn(c))) push_unique(out, u.v);
        }
    }
    return out;
}

Items destroyed_model_items(const GameState& state, Side you, const ScoringCount& c) {
    Items out;
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    const int turn = turn_number(state, which_turn(c));
    const std::optional<Side> s = side_of(c.side, you);
    if (c.during_battle) {
        // M128 (D-130): the CHARACTER models that player has lost during the battle (D-121's count), as 0 .. n-1.
        if (!s) return out;
        for (int i = 0; i < ms->history.character_models_destroyed[side_index(*s)]; ++i) {
            out.push_back(static_cast<std::uint32_t>(i));
        }
        return out;
    }
    for (std::size_t i = 0; i < ms->history.destroyed_models.size(); ++i) {
        const DestroyedModel& m = ms->history.destroyed_models[i];
        if (m.turn != turn || (s && m.side != *s)) continue;
        if (c.character && !m.character) continue;
        if (m.wounds < c.wounds_at_least) continue;
        out.push_back(static_cast<std::uint32_t>(i));
    }
    return out;
}

Items marker_items(const GameState& state, Side you, const ScoringCount& c, const Items& those) {
    Items out;
    const MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    const std::optional<Side> owner = side_of(c.owner, you);
    for (std::size_t i = 0; i < ms->markers.size(); ++i) {
        const OperationMarker& m = ms->markers[i];
        if (owner && m.owner != *owner) continue;
        const std::optional<std::size_t> o = marker_objective(state, m);
        if (c.marker_within_range && (!o || !objective_passes(state, you, *o, *c.marker_within_range))) continue;
        if (c.marker_within_range_of_those && (!o || !contains(those, static_cast<std::uint32_t>(*o)))) continue;
        out.push_back(static_cast<std::uint32_t>(i));
    }
    return out;
}

// A presence in a table quarter: one or more units (the count's unit filters) wholly within it (Engage on All Fronts,
// Reconnaissance Sweep).
Items quarter_items(const GameState& state, Side you, const ScoringCount& c) {
    Items out;
    const std::array<RegionRef, 4> quarters = table_quarters(state);
    for (std::size_t q = 0; q < quarters.size(); ++q) {
        for (const Unit& u : state.units) {
            if (is_destroyed(u) || !unit_passes(state, you, u, c, {})) continue;
            if (unit_wholly_within(quarters[q], u)) {
                out.push_back(static_cast<std::uint32_t>(q));
                break;
            }
        }
    }
    return out;
}

struct TestResult {
    bool pass = false;
    Items items;
};

TestResult run_test(const GameState& state, Side you, const ScoringTest& t, const Items& those) {
    TestResult r;
    r.items = count_items(state, you, t.count, those);
    const int n = static_cast<int>(r.items.size());
    if (t.per) {
        r.pass = n > 0;
        return r;
    }
    bool pass = true;
    if (t.more_than) pass = n > static_cast<int>(count_items(state, you, *t.more_than, those).size());
    if (t.at_least) pass = pass && n >= *t.at_least;
    if (t.at_most) pass = pass && n <= *t.at_most;
    if (!t.more_than && !t.at_least && !t.at_most) pass = n >= 1;  // "one or more"
    r.pass = pass;
    return r;
}

RowOutcome run_row(const GameState& state, Side you, const ScoringRow& row, const Items& those) {
    RowOutcome out;
    TestResult main = run_test(state, you, row.test, those);
    out.items = main.items;
    if (!main.pass) return out;
    for (const ScoringTest& t : row.also) {
        if (!run_test(state, you, t, main.items).pass) return out;
    }
    out.achieved = true;
    out.vp = row.test.per ? row.vp * static_cast<int>(main.items.size()) : row.vp;
    return out;
}

}  // namespace

Items count_items(const GameState& state, Side side, const ScoringCount& count, const Items& those) {
    Items out;
    switch (count.set) {
        case ScoringSet::Objectives: out = objective_items(state, side, count); break;
        case ScoringSet::TerrainAreas: out = area_items(state, side, count); break;
        case ScoringSet::DestroyedUnits: out = destroyed_unit_items(state, side, count); break;
        case ScoringSet::LeftBattlefield: out = left_items(state, side, count); break;
        case ScoringSet::Units: out = unit_items(state, side, count, those); break;
        case ScoringSet::CompletedActions: out = completed_items(state, side, count); break;
        case ScoringSet::DestroyedModels: out = destroyed_model_items(state, side, count); break;
        case ScoringSet::OperationMarkers: out = marker_items(state, side, count, those); break;
        case ScoringSet::TableQuarters: out = quarter_items(state, side, count); break;
        case ScoringSet::OppositeEdges: out = opposite_edge_items(state, side, count); break;
    }
    if (count.of_those) {
        Items narrowed;
        for (const std::uint32_t v : those) {
            if (contains(out, v)) narrowed.push_back(v);
        }
        return narrowed;
    }
    return out;
}

std::vector<RowOutcome> evaluate_block(const GameState& state, Side side, const ScoringBlock& block) {
    std::vector<RowOutcome> out(block.rows.size());
    Items those;                // the chosen items of the previous group (a normal or cumulative row and its `or`s)
    bool previous_achieved = false;
    std::size_t i = 0;
    while (i < block.rows.size()) {
        std::size_t end = i + 1;
        while (end < block.rows.size() && block.rows[end].link == RowLink::Or) ++end;
        const bool needs_previous = block.rows[i].link == RowLink::Cumulative;
        std::optional<std::size_t> best;
        if (!needs_previous || previous_achieved) {
            for (std::size_t r = i; r < end; ++r) {
                out[r] = run_row(state, side, block.rows[r], those);
                if (out[r].achieved && (!best || out[r].vp > out[*best].vp)) best = r;
            }
        }
        for (std::size_t r = i; r < end; ++r) {
            if (best != r) {
                out[r].achieved = false;
                out[r].vp = 0;
            }
        }
        previous_achieved = best.has_value();
        those = best ? out[*best].items : Items{};
        i = end;
    }
    return out;
}

int block_last_round(const GameState& state, const ScoringBlock& block) {
    return block.last_round > 0 ? block.last_round : state.battle_rounds;
}

bool block_due(const GameState& state, const ScoringBlock& block, Side side, ScoringMoment moment, Side turn_side) {
    return block_due(state, block, side, moment, turn_side, state.flow.battle_round);
}

bool block_due(const GameState& state, const ScoringBlock& block, Side side, ScoringMoment moment, Side turn_side,
               int round) {
    if (block.trigger == ScoringTrigger::EndOfBattle) return moment == ScoringMoment::EndOfBattle;
    if (moment == ScoringMoment::EndOfBattle) return false;
    if (round < block.first_round || round > block_last_round(state, block)) return false;
    const bool yours = side == turn_side;
    const bool end_of_turn = moment == ScoringMoment::EndOfTurn;
    switch (block.trigger) {
        case ScoringTrigger::StartOfYourCommandPhase: return moment == ScoringMoment::StartOfCommandPhase && yours;
        case ScoringTrigger::EndOfYourCommandPhase:
            // "(or the end of your turn in the fifth battle round)": instead, in the last battle round (D-123).
            if (block.last_round_at_end_of_your_turn && round == state.battle_rounds) return end_of_turn && yours;
            return moment == ScoringMoment::EndOfCommandPhase && yours;
        case ScoringTrigger::EndOfYourTurn: return end_of_turn && yours;
        case ScoringTrigger::EndOfATurn: return end_of_turn;
        case ScoringTrigger::EndOfOpponentsTurn: return end_of_turn && !yours;
        case ScoringTrigger::EndOfOpponentsTurnOrLastRound:
            // Whichever comes first: the player taking the second turn has no opponent's turn after their own in the
            // last battle round, so the end of that round (D-123).
            if (moment == ScoringMoment::EndOfLastRound) return side == opponent(state.first_turn);
            return end_of_turn && !yours;
        case ScoringTrigger::EndOfBattle: return false;
    }
    return false;
}

ScoringCard house_scoring_card(const Mission& mission, Side side) {
    ScoringCard card;
    card.name = mission.name.empty() ? "D-084" : mission.name;
    card.side = side;
    ScoringBlock block;
    block.first_round = mission.first_scoring_round;
    block.trigger = ScoringTrigger::StartOfYourCommandPhase;
    for (std::size_t i = 0; i < mission.objectives.size(); ++i) {
        const int vp = mission.objectives[i].vp[side_index(side)];
        if (vp <= 0) continue;  // D-084: an area worth 0 VP to the side scores nothing
        ScoringRow row;
        row.test.count.set = ScoringSet::Objectives;
        row.test.count.objective.index = i;
        row.test.count.objective.controlled_by = Whose::You;
        row.vp = vp;
        block.rows.push_back(std::move(row));
    }
    card.blocks.push_back(std::move(block));
    return card;
}

// ---- D-123: the data check ----

namespace {

[[noreturn]] void fail(std::string_view where, const std::string& what) {
    throw DataError(std::string(where) + ": D-123: " + what);
}

struct Needs {
    bool mission_state = false;
    bool map = false;
    bool terrain = false;
};

void note_objective_filter(const ObjectiveFilter& f, Needs& needs) {
    if (!f.tag.name.empty() || !f.not_tag.name.empty() || f.not_controlled_at_turn_start || f.with_markers) needs.mission_state = true;
    if (f.territory != Whose::Any) needs.map = true;
}

void check_tag(const TagFilter& t, std::string_view where) {
    if (t.name.empty() && (t.by != Whose::You || t.this_turn || t.about_within_range)) {
        fail(where, "a tag filter needs the tag's name");
    }
}

void check_objective_filter(const GameState& state, const ObjectiveFilter& f, std::string_view where, Needs& needs) {
    if (f.index && (!state.mission || *f.index >= state.mission->objectives.size())) {
        fail(where, "objective " + std::to_string(*f.index) + " is not one of the mission's objectives");
    }
    check_tag(f.tag, where);
    check_tag(f.not_tag, where);
    note_objective_filter(f, needs);
}

// The count with only the filters its set takes (the rest left at their defaults).
ScoringCount allowed_part(const ScoringCount& c) {
    ScoringCount a;
    a.set = c.set;
    a.of_those = c.of_those;
    switch (c.set) {
        case ScoringSet::Objectives: a.objective = c.objective; break;
        case ScoringSet::TerrainAreas: a.area = c.area; break;
        case ScoringSet::DestroyedUnits:
            a.side = c.side;
            a.previous_turn = c.previous_turn;
            a.by_unit_within_range = c.by_unit_within_range;
            a.started_within_range = c.started_within_range;
            a.started_within_area = c.started_within_area;
            a.starting_strength_at_least = c.starting_strength_at_least;
            a.unit_tag = c.unit_tag;
            break;
        case ScoringSet::LeftBattlefield:
            a.side = c.side;
            a.previous_turn = c.previous_turn;
            a.unit_tag = c.unit_tag;
            break;
        case ScoringSet::Units:
            a.side = c.side;
            a.not_aircraft_or_battle_shocked = c.not_aircraft_or_battle_shocked;
            a.wholly_within = c.wholly_within;
            a.within = c.within;
            a.not_within = c.not_within;
            a.within_centre_in = c.within_centre_in;
            a.not_within_centre_in = c.not_within_centre_in;
            a.within_range = c.within_range;
            a.not_within_range = c.not_within_range;
            a.unit_tag = c.unit_tag;
            a.within_area_of_those_markers = c.within_area_of_those_markers;
            a.destroyed_units_of = c.destroyed_units_of;  // M122 (D-124), with its turn
            if (c.destroyed_units_of) a.previous_turn = c.previous_turn;
            a.starting_strength_at_least = c.starting_strength_at_least;  // M128 (D-130)
            a.character = c.character;
            a.model_wounds_at_least = c.model_wounds_at_least;
            a.also = c.also;
            a.within_edge_in = c.within_edge_in;
            break;
        case ScoringSet::CompletedActions:
            a.side = c.side;
            a.previous_turn = c.previous_turn;
            a.action = c.action;
            break;
        case ScoringSet::DestroyedModels:
            a.side = c.side;
            a.previous_turn = c.previous_turn;
            a.character = c.character;
            a.wounds_at_least = c.wounds_at_least;
            a.during_battle = c.during_battle;  // M128 (D-130)
            break;
        case ScoringSet::OperationMarkers:
            a.owner = c.owner;
            a.marker_within_range = c.marker_within_range;
            a.marker_within_range_of_those = c.marker_within_range_of_those;
            break;
        case ScoringSet::TableQuarters:
            a.side = c.side;
            a.not_aircraft_or_battle_shocked = c.not_aircraft_or_battle_shocked;
            a.not_within_centre_in = c.not_within_centre_in;
            break;
        case ScoringSet::OppositeEdges:  // M128 (D-130)
            a.side = c.side;
            a.not_aircraft_or_battle_shocked = c.not_aircraft_or_battle_shocked;
            a.within_edge_in = c.within_edge_in;
            a.one_not_within = c.one_not_within;
            break;
    }
    return a;
}

bool region_needs_map(ScoringRegion r) {
    return r == ScoringRegion::YourTerritory || r == ScoringRegion::OpponentsTerritory;
}

// `those`: the kind of item "those" are here (none when there are none).
void check_count(const GameState& state, Side side, const ScoringCount& c, std::optional<ItemKind> those,
                 std::optional<ScoringSet> those_set, std::string_view where, Needs& needs) {
    if (allowed_part(c) != c) {
        fail(where, "a " + std::string(scoring_set_name(c.set)) + " count takes a filter it doesn't read");
    }
    if (c.of_those && (!those || *those != item_kind(c.set))) {
        fail(where, "\"those\" " + std::string(scoring_set_name(c.set)) + " follow no count of that kind");
    }
    if (c.marker_within_range_of_those && those != ItemKind::Objective) {
        fail(where, "operation markers within range of \"those\" objectives follow no count of objectives");
    }
    if (c.within_area_of_those_markers && those_set != ScoringSet::OperationMarkers) {
        fail(where, "units within the terrain area of \"those\" markers follow no count of operation markers");
    }
    check_objective_filter(state, c.objective, where, needs);
    check_tag(c.area.tag, where);
    check_tag(c.unit_tag, where);
    if (c.area.tag.about_within_range || c.unit_tag.about_within_range ||
        (c.started_within_area && c.started_within_area->tag.about_within_range)) {
        fail(where, "only an objective's tag is about a unit within range of it (D-130)");
    }
    for (const auto* f : {&c.by_unit_within_range, &c.started_within_range, &c.within_range, &c.not_within_range,
                          &c.marker_within_range}) {
        if (*f) check_objective_filter(state, **f, where, needs);
    }
    if (c.started_within_area) check_tag(c.started_within_area->tag, where);
    if (!c.area.tag.name.empty() || !c.unit_tag.name.empty() ||
        (c.started_within_area && !c.started_within_area->tag.name.empty())) {
        needs.mission_state = true;
    }
    switch (c.set) {
        case ScoringSet::DestroyedUnits:
        case ScoringSet::LeftBattlefield:
        case ScoringSet::CompletedActions:
        case ScoringSet::DestroyedModels:
        case ScoringSet::OperationMarkers: needs.mission_state = true; break;
        default: break;
    }
    if (c.set == ScoringSet::TerrainAreas || c.started_within_area) needs.terrain = true;
    if (c.destroyed_units_of) needs.mission_state = true;
    if (region_needs_map(c.area.not_within)) needs.map = true;
    if (c.starting_strength_at_least < 0 || c.wounds_at_least < 0 || c.model_wounds_at_least < 0) {
        fail(where, "a minimum is negative");
    }
    // M128 (D-130).
    if (c.within_edge_in < 0.0f || c.within_edge_in > 100.0f || !std::isfinite(c.within_edge_in)) {
        fail(where, "a distance from the battlefield edges must be 0-100\"");
    }
    if (c.set == ScoringSet::OppositeEdges && c.within_edge_in <= 0.0f) {
        fail(where, "an opposite_edges count says how close to the edges its units are (within_edge_in)");
    }
    if (region_needs_map(c.one_not_within)) needs.map = true;
    if (c.also != AlsoUnits::None &&
        (c.wholly_within != ScoringRegion::None || c.within != ScoringRegion::None ||
         c.not_within != ScoringRegion::None || c.within_centre_in > 0.0f || c.not_within_centre_in > 0.0f ||
         c.within_range || c.not_within_range || c.within_area_of_those_markers || c.within_edge_in > 0.0f)) {
        fail(where, "a count of units not on the battlefield takes no filter on where they are (D-130)");
    }
    if (c.during_battle && (!c.character || c.side == Whose::Any || c.previous_turn || c.wounds_at_least != 0)) {
        fail(where, "\"during_battle\" counts the CHARACTER models one player has lost (D-130)");
    }
    if (c.within_centre_in < 0.0f || c.not_within_centre_in < 0.0f || c.within_centre_in > 100.0f ||
        c.not_within_centre_in > 100.0f || !std::isfinite(c.within_centre_in) ||
        !std::isfinite(c.not_within_centre_in)) {
        fail(where, "a distance from the centre must be 0-100\"");
    }
    if (region_needs_map(c.wholly_within) || region_needs_map(c.within) || region_needs_map(c.not_within)) needs.map = true;
    if (c.set == ScoringSet::CompletedActions) {
        if (c.action.empty()) fail(where, "a completed_actions count names its action");
        const bool known = std::any_of(state.actions.begin(), state.actions.end(), [&](const ActionDefinition& a) {
            return a.name == c.action && (!a.side || *a.side == side);
        });
        if (!known) fail(where, std::string("no action \"") + c.action + "\" for Side " + (side == Side::A ? "A" : "B"));
    }
}

void check_test(const GameState& state, Side side, const ScoringTest& t, std::optional<ItemKind> those,
                std::optional<ScoringSet> those_set, bool also, std::string_view where, Needs& needs) {
    check_count(state, side, t.count, those, those_set, where, needs);
    if (t.more_than) check_count(state, side, *t.more_than, those, those_set, where, needs);
    if (t.per && (t.at_least || t.at_most || t.more_than)) fail(where, "a \"per\" test has no other threshold");
    if (t.per && also) fail(where, "an \"if\" test is not \"per\"");
    if ((t.at_least && *t.at_least < 0) || (t.at_most && *t.at_most < 0)) fail(where, "a threshold is negative");
}

// M122 (D-124): a card rule beyond scoring.
void check_card_rule(const GameState& state, Side side, const CardRule& r, std::string_view where, Needs& needs) {
    const auto bad = [&where](const std::string& what) { throw DataError(std::string(where) + ": D-124: " + what); };
    needs.mission_state = true;  // every rule makes tags or markers (D-121)
    if (!is_selection(r.when)) {
        if (!r.select.empty() || !r.otherwise.empty() || !r.for_each_unit_tagged.empty() || r.place_marker ||
            r.remove_unit_tag || r.for_each_objective || r.opponent_selects) {
            bad("an \"each time\" rule selects nothing");
        }
        if (r.when == CardRuleWhen::EachTimeYourUnitDestroysAUnit && (r.tag.empty() || r.remove_opponents_markers)) {
            bad("\"each time a friendly unit destroys a unit\" tags that unit");
        }
        if (r.when == CardRuleWhen::EachTimeYourUnitEndsAMove && (!r.remove_opponents_markers || !r.tag.empty())) {
            bad("\"each time a friendly unit ends a move\" removes the opponent's operation markers");
        }
        return;
    }
    if (r.select.empty()) bad("a selection names the items to select from");
    if (r.min < 0 || r.max < 1 || r.min > r.max || r.max > 100) bad("a selection selects 0-100 items, at least one at most");
    const ItemKind kind = item_kind(r.select.front().set);
    const bool per_unit = !r.for_each_unit_tagged.empty();
    for (const std::vector<ScoringCount>* list : {&r.select, &r.otherwise}) {
        for (const ScoringCount& c : *list) {
            if (c.set != ScoringSet::Objectives && c.set != ScoringSet::TerrainAreas && c.set != ScoringSet::Units) {
                bad("a selection selects objectives, terrain areas or units on the battlefield");
            }
            if (item_kind(c.set) != kind) bad("a selection's counts select one kind of item");
            check_count(state, side, c, per_unit ? std::optional<ItemKind>(ItemKind::Objective) : std::nullopt,
                        std::nullopt, where, needs);
        }
    }
    if (!r.otherwise.empty() && (r.otherwise_count < 1 || r.otherwise_count > 100)) bad("\"otherwise\" selects 1-100");
    if (per_unit && kind != ItemKind::Objective) {
        bad("a selection for each tagged unit selects objectives (those it is within range of)");
    }
    if (r.remove_unit_tag && !per_unit) bad("only a selection for each tagged unit removes that unit's tag");
    if (r.place_marker && kind == ItemKind::Unit) bad("an operation marker is placed on an objective or a terrain area");
    if (r.tag.empty() && !r.place_marker) bad("a selection tags what it selects or places a marker on it");
    if (r.remove_opponents_markers) bad("only \"each time a friendly unit ends a move\" removes markers");
    // M128 (D-130).
    if (r.for_each_objective && (kind != ItemKind::Unit || per_unit || r.tag.empty() || r.place_marker ||
                                 !r.otherwise.empty())) {
        bad("a selection for each objective selects units and tags that objective (D-130)");
    }
    if (r.opponent_selects && (per_unit || r.for_each_objective)) {
        bad("an opponent's selection is one selection (D-130)");
    }
}

}  // namespace

void check_scoring_data(const GameState& state, std::string_view where) {
    if (!state.mission) return;
    const Mission& m = *state.mission;
    for (const VpCap* cap : {&m.vp_caps.primary, &m.vp_caps.secondary}) {
        for (const std::optional<int>* v : {&cap->battle, &cap->round}) {
            if (*v && (**v < 0 || **v > kMaxScoringVp)) fail(where, "a VP cap must be 0-" + std::to_string(kMaxScoringVp));
        }
    }
    for (std::size_t ci = 0; ci < m.cards.size(); ++ci) {
        const ScoringCard& card = m.cards[ci];
        const std::string cwhere = std::string(where) + ".cards[" + std::to_string(ci) + "]";
        if (card.name.empty()) fail(cwhere, "a card has a name");
        if (card.blocks.empty()) fail(cwhere, "card \"" + card.name + "\" has no blocks");
        if (card.cap && (*card.cap < 0 || *card.cap > kMaxScoringVp)) fail(cwhere, "a card's cap must be 0-1000");
        if (!card.vp_by_round.empty() && card.vp_by_round.size() != static_cast<std::size_t>(state.battle_rounds)) {
            fail(cwhere, "the VP scored by battle round has " + std::to_string(card.vp_by_round.size()) +
                             " entries, not one per battle round (" + std::to_string(state.battle_rounds) + ")");
        }
        std::int64_t scored = 0;
        for (const int v : card.vp_by_round) {
            if (v < 0) fail(cwhere, "VP scored are 0 or more");
            scored += v;
        }
        if (scored > (std::int64_t{1} << 30)) fail(cwhere, "the card's VP pass 2^30");
        Needs needs;
        for (std::size_t bi = 0; bi < card.blocks.size(); ++bi) {
            const ScoringBlock& b = card.blocks[bi];
            const std::string bwhere = cwhere + ".blocks[" + std::to_string(bi) + "]";
            if (b.rows.empty()) fail(bwhere, "a block has rows");
            if (b.trigger == ScoringTrigger::EndOfBattle) {
                if (b.first_round != 1 || b.last_round != 0 || b.last_round_at_end_of_your_turn) {
                    fail(bwhere, "an end-of-battle block has no battle rounds");
                }
            } else {
                if (b.first_round < 1 || b.first_round > state.battle_rounds) {
                    fail(bwhere, "first round " + std::to_string(b.first_round) + " is not a battle round (1-" +
                                     std::to_string(state.battle_rounds) + ")");
                }
                if (b.last_round != 0 && (b.last_round < b.first_round || b.last_round > state.battle_rounds)) {
                    fail(bwhere, "last round " + std::to_string(b.last_round) + " is not a battle round from " +
                                     std::to_string(b.first_round));
                }
            }
            if (b.last_round_at_end_of_your_turn && b.trigger != ScoringTrigger::EndOfYourCommandPhase) {
                fail(bwhere, "only an end-of-your-Command-phase block moves to the end of your turn in the last round");
            }
            if (b.cap && (*b.cap < 0 || *b.cap > kMaxScoringVp)) fail(bwhere, "a block's cap must be 0-1000");
            std::optional<ItemKind> previous;
            std::optional<ScoringSet> previous_set;
            for (std::size_t ri = 0; ri < b.rows.size(); ++ri) {
                const ScoringRow& row = b.rows[ri];
                const std::string rwhere = bwhere + ".rows[" + std::to_string(ri) + "]";
                if (ri == 0 && row.link != RowLink::Normal) fail(rwhere, "the first row is not an \"or\" or cumulative row");
                if (row.vp < 0 || row.vp > kMaxScoringVp) fail(rwhere, "VP must be 0-1000");
                check_test(state, card.side, row.test, previous, previous_set, false, rwhere, needs);
                for (const ScoringTest& t : row.also) {
                    check_test(state, card.side, t, item_kind(row.test.count.set), row.test.count.set, true, rwhere,
                               needs);
                }
                if (row.link != RowLink::Or) {
                    previous = item_kind(row.test.count.set);
                    previous_set = row.test.count.set;
                }
            }
        }
        for (std::size_t ri = 0; ri < card.rules.size(); ++ri) {
            check_card_rule(state, card.side, card.rules[ri], cwhere + ".rules[" + std::to_string(ri) + "]", needs);
        }
        if (needs.mission_state && !m.state) {
            fail(cwhere, "card \"" + card.name + "\" reads the mission state (\"mission_state\": true, D-121)");
        }
        if (needs.map && !state.deployment_map) {
            fail(cwhere, "card \"" + card.name + "\" reads territories, which need a deployment map (D-120)");
        }
        if (needs.terrain && state.terrain.empty()) fail(cwhere, "card \"" + card.name + "\" reads terrain areas");
    }
    // M122 (D-124): the selections owed name a card's selection rule (and, for each tagged unit, a unit of the game).
    for (const SelectionDue& d : m.selections_due) {
        const bool ok = d.card < m.cards.size() && d.rule < m.cards[d.card].rules.size() &&
                        is_selection(m.cards[d.card].rules[d.rule].when) &&
                        d.unit.has_value() == !m.cards[d.card].rules[d.rule].for_each_unit_tagged.empty() &&
                        (!d.unit || find_unit_anywhere(state, *d.unit) != nullptr) &&
                        // M128 (D-130): one per objective for a selection for each objective.
                        d.objective.has_value() == m.cards[d.card].rules[d.rule].for_each_objective &&
                        (!d.objective || *d.objective < m.objectives.size());
        if (!ok) {
            throw DataError(std::string(where) + ".selections_due: D-124: a selection owed names no card rule that selects");
        }
    }
}

}  // namespace wh40k::core
