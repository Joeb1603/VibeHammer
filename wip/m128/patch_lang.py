import os, sys
os.chdir('/home/user/VibeHammer')

def edit(path, old, new, count=1):
    s = open(path).read()
    n = s.count(old)
    if n != count:
        print(f'FAIL {path}: found {n}: {old[:80]!r}')
        sys.exit(1)
    open(path, 'w').write(s.replace(old, new))

H = 'src/core/state/scoring.hpp'
edit(H, '''    OperationMarkers,
    TableQuarters,
};''', '''    OperationMarkers,
    TableQuarters,
    // M128 (D-130): pairs of opposite battlefield edges (0: the west and east edges, 1: the south and north edges) with
    // two different units (the count's unit filters) within X" of them, one of each edge (Outflank).
    OppositeEdges,
};''')
edit(H, '''enum class ItemKind : std::uint8_t { Objective, TerrainArea, Unit, Model, Marker, Quarter };''',
'''enum class ItemKind : std::uint8_t { Objective, TerrainArea, Unit, Model, Marker, Quarter, EdgePair };''')
edit(H, '''// A tag the item carries (D-121): its name, by whose army, made this turn only.
struct TagFilter {
    std::string name;  // empty: no filter
    Whose by = Whose::You;
    bool this_turn = false;''', '''// A tag the item carries (D-121): its name, by whose army, made this turn only, and (M128, D-130) for a tag on an
// objective, whether the unit it is `about` is on the battlefield within range of that objective (Burden of Trust: "while
// that unit is within range of that objective").
struct TagFilter {
    std::string name;  // empty: no filter
    Whose by = Whose::You;
    bool this_turn = false;
    bool about_within_range = false;''')
edit(H, '''    TagFilter not_tag;                      // M122 (D-124): without this tag ("that has not been consecrated")
    friend bool operator==(const ObjectiveFilter&, const ObjectiveFilter&) = default;''',
'''    TagFilter not_tag;                      // M122 (D-124): without this tag ("that has not been consecrated")
    Whose not_controlled_by = Whose::Any;   // M128 (D-130): not controlled by that player (Forward Position's "each")
    friend bool operator==(const ObjectiveFilter&, const ObjectiveFilter&) = default;''')
edit(H, '''// A count: a set, its filters and whether it narrows "those" items''',
'''// M128 (D-130): the units a units count counts beyond those on the battlefield: none, also those embarked within a
// TRANSPORT that is on the battlefield (Beacon: "on the battlefield or embarked within a TRANSPORT on the battlefield"),
// or every unit of the army not destroyed, embarked or in strategic reserves too (Assassination: "all enemy CHARACTER
// models have been destroyed"). Such a count takes no filter on where a unit is (check_scoring_data).
enum class AlsoUnits : std::uint8_t { None, Embarked, NotDestroyed };
[[nodiscard]] std::string_view also_units_name(AlsoUnits also);  // also the JSON name: "none", "embarked", "not_destroyed"
[[nodiscard]] std::optional<AlsoUnits> also_units_from_name(std::string_view name);

// A count: a set, its filters and whether it narrows "those" items''')
edit(H, '''    int starting_strength_at_least = 0;            // destroyed units (Rules Appendix: Starting Strength)''',
'''    int starting_strength_at_least = 0;            // destroyed units, units (M128) (Rules Appendix: Starting Strength)''')
edit(H, '''    bool character = false;                        // destroyed models: CHARACTER models''',
'''    bool character = false;                        // destroyed models: CHARACTER models; units (M128): with one or more''')
edit(H, '''    std::optional<Whose> destroyed_units_of;
    friend bool operator==(const ScoringCount&, const ScoringCount&) = default;''',
'''    std::optional<Whose> destroyed_units_of;
    // M128 (D-130):
    int model_wounds_at_least = 0;                 // units: with one or more models of W at least X (Bring It Down)
    AlsoUnits also = AlsoUnits::None;              // units: also embarked or not on the battlefield (see AlsoUnits)
    float within_edge_in = 0.0f;                   // units, opposite edges: within X" of a battlefield edge (Outflank)
    ScoringRegion one_not_within = ScoringRegion::None;  // opposite edges: one of the two units not within the region
    bool during_battle = false;                    // destroyed models: the CHARACTER models lost during the battle
    friend bool operator==(const ScoringCount&, const ScoringCount&) = default;''')

C = 'src/core/state/scoring.cpp'
edit(C, '''        case ScoringSet::TableQuarters: return "table_quarters";
    }
    return "objectives";''', '''        case ScoringSet::TableQuarters: return "table_quarters";
        case ScoringSet::OppositeEdges: return "opposite_edges";
    }
    return "objectives";''')
edit(C, '''                                ScoringSet::DestroyedModels, ScoringSet::OperationMarkers, ScoringSet::TableQuarters},''',
'''                                ScoringSet::DestroyedModels, ScoringSet::OperationMarkers, ScoringSet::TableQuarters,
                                ScoringSet::OppositeEdges},''')
edit(C, '''        case ScoringSet::TableQuarters: return ItemKind::Quarter;
    }
    return ItemKind::Objective;
}''', '''        case ScoringSet::TableQuarters: return ItemKind::Quarter;
        case ScoringSet::OppositeEdges: return ItemKind::EdgePair;
    }
    return ItemKind::Objective;
}

std::string_view also_units_name(AlsoUnits also) {
    switch (also) {
        case AlsoUnits::None: return "none";
        case AlsoUnits::Embarked: return "embarked";
        case AlsoUnits::NotDestroyed: return "not_destroyed";
    }
    return "none";
}
std::optional<AlsoUnits> also_units_from_name(std::string_view name) {
    return from_name(name, std::array{AlsoUnits::None, AlsoUnits::Embarked, AlsoUnits::NotDestroyed}, also_units_name);
}''')
print('lang headers ok')
