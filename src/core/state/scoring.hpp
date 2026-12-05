#pragma once

// M121 (D-123): the scoring language. A mission card (a primary or, from M127, a secondary mission) is data: blocks of
// rows, each block scored in some battle rounds at one trigger ("End of your turn", "End of your Command phase (or the
// end of your turn in the fifth battle round)", ...), each row a condition from a fixed vocabulary of counts over the
// game and its mission state (objectives controlled, units destroyed this turn, tags, operation markers, actions
// completed, units wholly within a region, ...), its VP, and how it combines with the rows above it (07.02, 07.03,
// 08.05: the cards' rows; the Tournament Companion's "cumulative", "or" and "up to" VP). Plain value types, held in
// Mission::cards (JSON "cards", omitted when empty). The counting is in core/rules/scoring.hpp, the scoring in the
// engine (core/engine/scoring.cpp). D-084's house mission is one such card per side, built from its block
// (house_scoring_card, core/rules/scoring.hpp), so it is scored by the same engine.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/state/card_rules.hpp"
#include "core/state/mission_state.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

enum class ObjectiveKind : std::uint8_t;  // core/state/mission.hpp

// Whose, from the card's player's point of view: either player (no filter), the card's player ("you", "friendly") or
// their opponent ("your opponent", "enemy").
enum class Whose : std::uint8_t { Any, You, Opponent };
[[nodiscard]] std::string_view whose_name(Whose whose);  // also the JSON name: "any", "you", "opponent"
[[nodiscard]] std::optional<Whose> whose_from_name(std::string_view name);

// What a count counts (its items): objectives (by index), terrain areas (by index), units destroyed or that left the
// battlefield (by unit), units on the battlefield, units that completed an action, models destroyed (by the history's
// index), operation markers (by index), table quarters with a presence (0-3, battlefield_roles.hpp's order).
enum class ScoringSet : std::uint8_t {
    Objectives,
    TerrainAreas,
    DestroyedUnits,
    LeftBattlefield,
    Units,
    CompletedActions,
    DestroyedModels,
    OperationMarkers,
    TableQuarters,
    // M128 (D-130): pairs of opposite battlefield edges (0: the west and east edges, 1: the south and north edges) with
    // two different units (the count's unit filters) within X" of them, one of each edge (Outflank).
    OppositeEdges,
};
[[nodiscard]] std::string_view scoring_set_name(ScoringSet set);  // also the JSON name: "objectives", ...
[[nodiscard]] std::optional<ScoringSet> scoring_set_from_name(std::string_view name);

// The kind of item a set yields ("those" items are of one kind): units destroyed, units that left, units on the
// battlefield and units that completed an action are all units.
enum class ItemKind : std::uint8_t { Objective, TerrainArea, Unit, Model, Marker, Quarter, EdgePair };
[[nodiscard]] ItemKind item_kind(ScoringSet set);

// An objective's home filter: any, your home objective, your opponent's, excluding your home objective, excluding both.
enum class HomeFilter : std::uint8_t { Any, Yours, Opponents, NotYours, NotHome };
[[nodiscard]] std::string_view home_filter_name(HomeFilter home);  // "any", "yours", "opponents", "not_yours", "not_home"
[[nodiscard]] std::optional<HomeFilter> home_filter_from_name(std::string_view name);

// A region a unit is within or wholly within (D-120): either player's territory or deployment zone, or No Man's Land.
enum class ScoringRegion : std::uint8_t { None, YourTerritory, OpponentsTerritory, YourZone, OpponentsZone, NoMansLand };
[[nodiscard]] std::string_view scoring_region_name(ScoringRegion region);  // "your_territory", ...
[[nodiscard]] std::optional<ScoringRegion> scoring_region_from_name(std::string_view name);

// A tag the item carries (D-121): its name, by whose army, made this turn only, and (M128, D-130) for a tag on an
// objective, whether the unit it is `about` is on the battlefield within range of that objective (Burden of Trust: "while
// that unit is within range of that objective").
struct TagFilter {
    std::string name;  // empty: no filter
    Whose by = Whose::You;
    bool this_turn = false;
    bool about_within_range = false;
    friend bool operator==(const TagFilter&, const TagFilter&) = default;
};

// Filters on objectives (the objectives set, and nested: "within range of one or more <objectives>").
struct ObjectiveFilter {
    std::optional<std::size_t> index;       // that objective only (D-084's rows)
    Whose controlled_by = Whose::Any;       // 14.02 (Any: no filter)
    std::optional<ObjectiveKind> kind;      // D-120: central, expansion, home
    HomeFilter home = HomeFilter::Any;
    Whose territory = Whose::Any;           // within that player's territory (D-120's within)
    bool no_mans_land = false;              // within No Man's Land
    bool not_controlled_at_turn_start = false;  // the card's player did not control it at the start of the turn (D-121)
    TagFilter tag;
    std::optional<Whose> with_markers;      // one or more operation markers (that player's; Any: either) within range
    TagFilter not_tag;                      // M122 (D-124): without this tag ("that has not been consecrated")
    Whose not_controlled_by = Whose::Any;   // M128 (D-130): not controlled by that player (Forward Position's "each")
    friend bool operator==(const ObjectiveFilter&, const ObjectiveFilter&) = default;
};

// Filters on terrain areas (the terrain areas set, and nested: "started the turn within a terrain area that is ...").
struct AreaFilter {
    TagFilter tag;
    bool is_objective = false;  // the area is an objective (14.01)
    // M122 (D-124): no part of the area within the region ("terrain areas not within your deployment zone", D-120).
    ScoringRegion not_within = ScoringRegion::None;
    friend bool operator==(const AreaFilter&, const AreaFilter&) = default;
};

// M128 (D-130): the units a units count counts beyond those on the battlefield: none, also those embarked within a
// TRANSPORT that is on the battlefield (Beacon: "on the battlefield or embarked within a TRANSPORT on the battlefield"),
// or every unit of the army not destroyed, embarked or in strategic reserves too (Assassination: "all enemy CHARACTER
// models have been destroyed"). Such a count takes no filter on where a unit is (check_scoring_data).
enum class AlsoUnits : std::uint8_t { None, Embarked, NotDestroyed };
[[nodiscard]] std::string_view also_units_name(AlsoUnits also);  // also the JSON name: "none", "embarked", "not_destroyed"
[[nodiscard]] std::optional<AlsoUnits> also_units_from_name(std::string_view name);

// A count: a set, its filters and whether it narrows "those" items (the rows above's, or, in an `if` test, its row's).
// Only the filters of its set apply (check_scoring_data refuses the rest).
struct ScoringCount {
    ScoringSet set = ScoringSet::Objectives;
    bool of_those = false;
    ObjectiveFilter objective;                     // Objectives
    AreaFilter area;                               // TerrainAreas
    Whose side = Whose::Any;                       // units, destroyed units and models, left, completed: whose
    bool previous_turn = false;                    // destroyed / left / completed / models: the previous turn
    std::optional<ObjectiveFilter> by_unit_within_range;     // destroyed by a unit within range of such an objective
    std::optional<ObjectiveFilter> started_within_range;     // destroyed units that started the turn within range
    std::optional<AreaFilter> started_within_area;           // destroyed units that started the turn within such an area
    int starting_strength_at_least = 0;            // destroyed units, units (M128) (Rules Appendix: Starting Strength)
    TagFilter unit_tag;                            // units, destroyed, left: a tag on the unit
    bool character = false;                        // destroyed models: CHARACTER models; units (M128): with one or more
    int wounds_at_least = 0;                       // destroyed models: W of at least
    std::string action;                            // completed actions: the action's name (16.01, D-122)
    bool not_aircraft_or_battle_shocked = false;   // units, quarters: excluding AIRCRAFT and battle-shocked units
    ScoringRegion wholly_within = ScoringRegion::None;   // units, quarters
    ScoringRegion within = ScoringRegion::None;          // units
    ScoringRegion not_within = ScoringRegion::None;      // units
    float within_centre_in = 0.0f;                 // units: within X" of the centre of the battlefield
    float not_within_centre_in = 0.0f;             // units, quarters: not within X" of the centre
    std::optional<ObjectiveFilter> within_range;         // units: within range of one or more such objectives
    std::optional<ObjectiveFilter> not_within_range;     // units: within range of no such objective
    bool within_area_of_those_markers = false;     // units: within a terrain area one of "those" markers is within
    Whose owner = Whose::Any;                      // operation markers: whose
    std::optional<ObjectiveFilter> marker_within_range;  // markers within range of such an objective
    bool marker_within_range_of_those = false;     // markers within range of one of "those" objectives
    // M122 (D-124): units that destroyed one or more of that player's units this turn (or the previous one) (Punishment).
    std::optional<Whose> destroyed_units_of;
    // M128 (D-130):
    int model_wounds_at_least = 0;                 // units: with one or more models of W at least X (Bring It Down)
    AlsoUnits also = AlsoUnits::None;              // units: also embarked or not on the battlefield (see AlsoUnits)
    float within_edge_in = 0.0f;                   // units, opposite edges: within X" of a battlefield edge (Outflank)
    ScoringRegion one_not_within = ScoringRegion::None;  // opposite edges: one of the two units not within the region
    bool during_battle = false;                    // destroyed models: the CHARACTER models lost during the battle
    friend bool operator==(const ScoringCount&, const ScoringCount&) = default;
};

// A test on a count: "per" (VP for each item), at least / at most / exactly N, or more than another count. A row
// without any is "one or more" (at least 1).
struct ScoringTest {
    ScoringCount count;
    bool per = false;
    std::optional<int> at_least;
    std::optional<int> at_most;
    std::optional<ScoringCount> more_than;  // "more <items> than <other items>" (the other count's own filters)
    friend bool operator==(const ScoringTest&, const ScoringTest&) = default;
};

// How a row combines with the rows above (the Companion's Card Terminology): a normal row scores on its own; an `or`
// row is an alternative to the row above (one of them scores: the highest VP achieved, own decision); a `cumulative`
// row scores only if the row above did, and then both score.
enum class RowLink : std::uint8_t { Normal, Or, Cumulative };
[[nodiscard]] std::string_view row_link_name(RowLink link);  // "normal", "or", "cumulative"
[[nodiscard]] std::optional<RowLink> row_link_from_name(std::string_view name);

struct ScoringRow {
    RowLink link = RowLink::Normal;
    ScoringTest test;
    std::vector<ScoringTest> also;  // "if ...": every one must hold (their "those" are this row's items)
    int vp = 0;                     // per item when the test is "per"
    friend bool operator==(const ScoringRow&, const ScoringRow&) = default;
};

// When a block is scored (the cards' "When"), relative to the card's player.
enum class ScoringTrigger : std::uint8_t {
    EndOfYourTurn,
    EndOfYourCommandPhase,
    EndOfATurn,                       // either player's turn
    EndOfOpponentsTurn,
    EndOfOpponentsTurnOrLastRound,    // "or the end of the fifth battle round (whichever comes first)"
    EndOfBattle,
    StartOfYourCommandPhase,          // D-084's house mission (08.01)
};
[[nodiscard]] std::string_view scoring_trigger_name(ScoringTrigger trigger);  // "end_of_your_turn", ...
[[nodiscard]] std::optional<ScoringTrigger> scoring_trigger_from_name(std::string_view name);

// A block: the battle rounds it is scored in (first_round .. last_round; 0: to the last battle round), its trigger, its
// rows, and an optional "up to N VP" for one scoring of it. `last_round_at_end_of_your_turn`: "End of your Command
// phase (or the end of your turn in the fifth battle round)": in the last battle round it is scored at the end of
// your turn instead (own decision, D-123).
struct ScoringBlock {
    int first_round = 1;
    int last_round = 0;
    ScoringTrigger trigger = ScoringTrigger::EndOfYourTurn;
    bool last_round_at_end_of_your_turn = false;
    std::vector<ScoringRow> rows;
    std::optional<int> cap;
    friend bool operator==(const ScoringBlock&, const ScoringBlock&) = default;
};

// A card's kind: the Companion's two sources of VP (each with its caps, Mission::vp_caps).
enum class CardKind : std::uint8_t { Primary, Secondary };
[[nodiscard]] std::string_view card_kind_name(CardKind kind);  // "primary", "secondary"
[[nodiscard]] std::optional<CardKind> card_kind_from_name(std::string_view name);

// A mission card held by one player: its blocks, an optional cap over the battle, and the VP it has scored in each
// battle round (state: vp_by_round[r - 1]; end-of-battle VP count in the last battle round, own decision).
struct ScoringCard {
    std::string name;
    Side side = Side::A;
    CardKind kind = CardKind::Primary;
    std::vector<ScoringBlock> blocks;
    std::optional<int> cap;
    std::vector<int> vp_by_round;
    std::vector<CardRule> rules;  // M122 (D-124): the card's rules beyond scoring (JSON "rules", omitted when empty)
    // M127 (D-129): a secondary card no longer active (discarded or achieved, or shuffled back into the deck) is not
    // scored and its rules don't apply; it stays for its VP (the caps). JSON "active": false, omitted when true.
    bool active = true;
    friend bool operator==(const ScoringCard&, const ScoringCard&) = default;
};

// The Companion's maximums per source of VP (VP over them are ignored): over the battle and per battle round.
struct VpCap {
    std::optional<int> battle;
    std::optional<int> round;
    friend bool operator==(const VpCap&, const VpCap&) = default;
};
struct VpCaps {
    VpCap primary;
    VpCap secondary;
    // M127 (D-129): "a maximum of 20VP per Fixed Secondary Mission card" (each Fixed card's cap). JSON "fixed_card".
    std::optional<int> fixed_card;
    friend bool operator==(const VpCaps&, const VpCaps&) = default;
    [[nodiscard]] bool empty() const { return *this == VpCaps{}; }
};

}  // namespace wh40k::core
