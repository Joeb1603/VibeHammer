import os, sys
os.chdir('/home/user/VibeHammer')

def edit(path, old, new, count=1):
    s = open(path).read()
    n = s.count(old)
    if n != count:
        print(f'FAIL {path}: found {n}: {old[:80]!r}')
        sys.exit(1)
    open(path, 'w').write(s.replace(old, new))

R = 'src/core/rules/scoring.cpp'
edit(R, '''#include <algorithm>
#include <cmath>
#include <string>''', '''#include <algorithm>
#include <array>
#include <cmath>
#include <string>''')

J = 'src/core/serialization/scoring_json.cpp'
edit(J, '''    if (t.this_turn) j["this_turn"] = true;
    return j;
}''', '''    if (t.this_turn) j["this_turn"] = true;
    if (t.about_within_range) j["about_within_range"] = true;  // M128 (D-130)
    return j;
}''')
edit(J, '''    only_keys(j, {"name", "by", "this_turn"}, "a tag");''', '''    only_keys(j, {"name", "by", "this_turn", "about_within_range"}, "a tag");''')
edit(J, '''    if (j.contains("this_turn")) t.this_turn = read_bool(j.at("this_turn"), "this_turn");
    return t;''', '''    if (j.contains("this_turn")) t.this_turn = read_bool(j.at("this_turn"), "this_turn");
    if (j.contains("about_within_range")) t.about_within_range = read_bool(j.at("about_within_range"), "about_within_range");
    return t;''')
edit(J, '''    if (!f.not_tag.name.empty()) j["not_tag"] = tag_json(f.not_tag);''', '''    if (!f.not_tag.name.empty()) j["not_tag"] = tag_json(f.not_tag);
    if (f.not_controlled_by != Whose::Any) j["not_controlled_by"] = std::string(whose_name(f.not_controlled_by));  // D-130''')
edit(J, '''    "index", "controlled_by", "kind", "home", "territory", "no_mans_land", "not_controlled_at_turn_start", "tag",
    "with_markers", "not_tag"};''', '''    "index", "controlled_by", "kind", "home", "territory", "no_mans_land", "not_controlled_at_turn_start", "tag",
    "with_markers", "not_tag", "not_controlled_by"};''')
edit(J, '''    if (j.contains("not_tag")) f.not_tag = read_tag(j.at("not_tag"));''', '''    if (j.contains("not_tag")) f.not_tag = read_tag(j.at("not_tag"));
    if (j.contains("not_controlled_by")) f.not_controlled_by = read_enum(j.at("not_controlled_by"), whose_from_name, "whose");''')
edit(J, '''            return {"set", "of_those", "index", "controlled_by", "kind", "home", "territory", "no_mans_land",
                    "not_controlled_at_turn_start", "tag", "with_markers", "not_tag"};''', '''            return {"set", "of_those", "index", "controlled_by", "kind", "home", "territory", "no_mans_land",
                    "not_controlled_at_turn_start", "tag", "with_markers", "not_tag", "not_controlled_by"};''')
edit(J, '''                    "tag", "within_area_of_those_markers", "destroyed_units_of", "previous_turn"};''',
'''                    "tag", "within_area_of_those_markers", "destroyed_units_of", "previous_turn",
                    "starting_strength_at_least", "character", "model_wounds_at_least", "also", "within_edge_in"};''')
edit(J, '''            return {"set", "of_those", "side", "previous_turn", "character", "wounds_at_least"};''',
'''            return {"set", "of_those", "side", "previous_turn", "character", "wounds_at_least", "during_battle"};''')
edit(J, '''            return {"set", "of_those", "side", "not_aircraft_or_battle_shocked", "not_within_centre_in"};''',
'''            return {"set", "of_those", "side", "not_aircraft_or_battle_shocked", "not_within_centre_in"};
        case ScoringSet::OppositeEdges:  // M128 (D-130)
            return {"set", "of_those", "side", "not_aircraft_or_battle_shocked", "within_edge_in", "one_not_within"};''')
edit(J, '''    if (c.destroyed_units_of) j["destroyed_units_of"] = std::string(whose_name(*c.destroyed_units_of));''',
'''    if (c.destroyed_units_of) j["destroyed_units_of"] = std::string(whose_name(*c.destroyed_units_of));
    if (c.model_wounds_at_least != 0) j["model_wounds_at_least"] = c.model_wounds_at_least;  // M128 (D-130)
    if (c.also != AlsoUnits::None) j["also"] = std::string(also_units_name(c.also));
    if (c.within_edge_in != 0.0f) j["within_edge_in"] = c.within_edge_in;
    if (c.one_not_within != ScoringRegion::None) j["one_not_within"] = std::string(scoring_region_name(c.one_not_within));
    if (c.during_battle) j["during_battle"] = true;''')
edit(J, '''    if (j.contains("destroyed_units_of")) {
        c.destroyed_units_of = read_enum(j.at("destroyed_units_of"), whose_from_name, "whose");
    }
    return c;''', '''    if (j.contains("destroyed_units_of")) {
        c.destroyed_units_of = read_enum(j.at("destroyed_units_of"), whose_from_name, "whose");
    }
    // M128 (D-130).
    if (j.contains("model_wounds_at_least")) {
        c.model_wounds_at_least = read_int(j.at("model_wounds_at_least"), "model_wounds_at_least");
    }
    if (j.contains("also")) c.also = read_enum(j.at("also"), also_units_from_name, "also");
    if (j.contains("within_edge_in")) c.within_edge_in = read_inches(j.at("within_edge_in"), "within_edge_in");
    if (j.contains("one_not_within")) {
        c.one_not_within = read_enum(j.at("one_not_within"), scoring_region_from_name, "region");
        if (c.one_not_within == ScoringRegion::None) fail("\\"one_not_within\\" names a region");
    }
    if (j.contains("during_battle")) c.during_battle = read_bool(j.at("during_battle"), "during_battle");
    return c;''')
# card rules JSON
edit(J, '''    if (r.remove_opponents_markers) j["remove_opponents_markers"] = true;
    return j;''', '''    if (r.remove_opponents_markers) j["remove_opponents_markers"] = true;
    if (r.opponent_selects) j["opponent_selects"] = true;      // M128 (D-130)
    if (r.for_each_objective) j["for_each_objective"] = true;  // M128 (D-130)
    return j;''')
edit(J, '''            "place_marker", "remove_unit_tag", "remove_opponents_markers"};''', '''            "place_marker", "remove_unit_tag", "remove_opponents_markers", "opponent_selects", "for_each_objective"};''')
edit(J, '''        r.remove_opponents_markers = read_bool(j.at("remove_opponents_markers"), "remove_opponents_markers");
    }
    return r;''', '''        r.remove_opponents_markers = read_bool(j.at("remove_opponents_markers"), "remove_opponents_markers");
    }
    if (j.contains("opponent_selects")) r.opponent_selects = read_bool(j.at("opponent_selects"), "opponent_selects");
    if (j.contains("for_each_objective")) {
        r.for_each_objective = read_bool(j.at("for_each_objective"), "for_each_objective");
    }
    return r;''')

# CardRule and SelectionDue
CR = 'src/core/state/card_rules.hpp'
edit(CR, '''    bool remove_opponents_markers = false;
    friend bool operator==(const CardRule&, const CardRule&) = default;''', '''    bool remove_opponents_markers = false;
    // M128 (D-130): the card player's opponent makes the selection ("Your opponent selects one objective ... to be your
    // tempting target"); what it makes is still the card player's.
    bool opponent_selects = false;
    // M128 (D-130): "For each objective, you can select one friendly unit on the battlefield to guard that objective":
    // one selection for each objective (in order), whose `tag` goes on that objective, `about` the unit selected.
    bool for_each_objective = false;
    friend bool operator==(const CardRule&, const CardRule&) = default;''')
edit(CR, '''// A selection owed (Mission::selections_due, state): card `card`'s rule `rule`, for `unit` when the rule selects for
// each tagged unit. Resolved in order, each as its player's decision (SelectCardItems).
struct SelectionDue {
    std::size_t card = 0;
    std::size_t rule = 0;
    std::optional<UnitId> unit;''', '''// A selection owed (Mission::selections_due, state): card `card`'s rule `rule`, for `unit` when the rule selects for
// each tagged unit, for `objective` (M128, D-130) when it selects for each objective. Resolved in order, each as its
// player's decision (SelectCardItems).
struct SelectionDue {
    std::size_t card = 0;
    std::size_t rule = 0;
    std::optional<UnitId> unit;
    std::optional<std::size_t> objective;''')

JS = 'src/core/serialization/json.cpp'
edit(JS, '''            if (d.unit) dj["unit"] = d.unit->v;
            dues.push_back(std::move(dj));''', '''            if (d.unit) dj["unit"] = d.unit->v;
            if (d.objective) dj["objective"] = *d.objective;  // M128 (D-130): omitted when absent
            dues.push_back(std::move(dj));''')
edit(JS, '''            if (d.contains("unit")) due.unit = UnitId{d.at("unit").get<std::uint32_t>()};
            v.selections_due.push_back(due);''', '''            if (d.contains("unit")) due.unit = UnitId{d.at("unit").get<std::uint32_t>()};
            if (d.contains("objective")) due.objective = d.at("objective").get<std::size_t>();  // M128 (D-130)
            v.selections_due.push_back(due);''')

# decision and action
D = 'src/core/state/decision.hpp'
edit(D, '''struct SelectCardItems {
    std::size_t card = 0;
    std::size_t rule = 0;
    std::optional<UnitId> unit;
    friend bool operator==(const SelectCardItems&, const SelectCardItems&) = default;''', '''struct SelectCardItems {
    std::size_t card = 0;
    std::size_t rule = 0;
    std::optional<UnitId> unit;
    std::optional<std::size_t> objective;  // M128 (D-130): the objective a selection for each objective is for
    friend bool operator==(const SelectCardItems&, const SelectCardItems&) = default;''')
A = 'src/core/engine/actions.hpp'
edit(A, '''struct SelectCardItems {
    std::size_t card = 0;
    std::size_t rule = 0;
    std::optional<UnitId> unit;
    std::vector<std::uint32_t> items;
    friend bool operator==(const SelectCardItems&, const SelectCardItems&) = default;''', '''struct SelectCardItems {
    std::size_t card = 0;
    std::size_t rule = 0;
    std::optional<UnitId> unit;
    std::vector<std::uint32_t> items;
    std::optional<std::size_t> objective;  // M128 (D-130): the objective a selection for each objective is for
    friend bool operator==(const SelectCardItems&, const SelectCardItems&) = default;''')
EJ = 'src/core/serialization/engine_json.cpp'
edit(EJ, '''                if (a.unit) j["unit"] = *a.unit;  // omitted when absent
                j["items"] = a.items;''', '''                if (a.unit) j["unit"] = *a.unit;  // omitted when absent
                j["items"] = a.items;
                if (a.objective) j["objective"] = *a.objective;  // M128 (D-130): omitted when absent''')
edit(EJ, '''        SelectCardItems s{j.at("card").get<std::size_t>(), j.at("rule").get<std::size_t>(), std::nullopt,
                          j.at("items").get<std::vector<std::uint32_t>>()};  // D-124
        if (j.contains("unit")) s.unit = j.at("unit").get<UnitId>();''', '''        SelectCardItems s{j.at("card").get<std::size_t>(), j.at("rule").get<std::size_t>(), std::nullopt,
                          j.at("items").get<std::vector<std::uint32_t>>(), std::nullopt};  // D-124
        if (j.contains("unit")) s.unit = j.at("unit").get<UnitId>();
        if (j.contains("objective")) s.objective = j.at("objective").get<std::size_t>();  // M128 (D-130)''')
FJ = 'src/core/serialization/flow_json.cpp'
edit(FJ, '''                if (k.unit) j["unit"] = *k.unit;  // omitted when absent
            } else if constexpr (std::is_same_v<T, decision::ResolveSecondary>) {''', '''                if (k.unit) j["unit"] = *k.unit;  // omitted when absent
                if (k.objective) j["objective"] = *k.objective;  // M128 (D-130): omitted when absent
            } else if constexpr (std::is_same_v<T, decision::ResolveSecondary>) {''')
edit(FJ, '''        decision::SelectCardItems d{j.at("card").get<std::size_t>(), j.at("rule").get<std::size_t>(), std::nullopt};
        if (j.contains("unit")) d.unit = j.at("unit").get<UnitId>();  // D-124''', '''        decision::SelectCardItems d{j.at("card").get<std::size_t>(), j.at("rule").get<std::size_t>(), std::nullopt,
                                    std::nullopt};
        if (j.contains("unit")) d.unit = j.at("unit").get<UnitId>();  // D-124
        if (j.contains("objective")) d.objective = j.at("objective").get<std::size_t>();  // M128 (D-130)''')
print('json ok')
