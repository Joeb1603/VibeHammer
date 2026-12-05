// M121 (D-123): the scoring language's JSON, the same in a mission file and in the state: a card's blocks, rows and
// counts, each written with only what differs from its default and read strictly (an unknown key or a filter its set
// doesn't read is refused, citing D-123). A count's "tag" is the tag of what it counts (an objective's, a terrain area's
// or a unit's), and its "within_range" the objectives its units or markers are within range of.

#include <cmath>
#include <vector>
#include <string>
#include <string_view>

#include "core/serialization/json.hpp"
#include "core/serialization/json_util.hpp"
#include "core/state/mission.hpp"

namespace wh40k::core {

namespace {

[[noreturn]] void fail(const std::string& what) { throw DataError("mission JSON: D-123: " + what); }

void only_keys(const Json& j, const std::vector<std::string_view>& keys, std::string_view what) {
    if (!j.is_object()) fail(std::string(what) + " must be an object, not " + j.dump());
    for (auto it = j.begin(); it != j.end(); ++it) {
        bool known = false;
        for (const std::string_view k : keys) known = known || k == it.key();
        if (!known) fail(std::string(what) + " has an unknown key \"" + it.key() + "\"");
    }
}

template <typename E>
E read_enum(const Json& j, std::optional<E> (*from)(std::string_view), std::string_view what) {
    if (!j.is_string()) fail(std::string(what) + " is a name, not " + j.dump());
    const std::optional<E> e = from(j.get<std::string>());
    if (!e) fail("unknown " + std::string(what) + " " + j.dump());
    return *e;
}

int read_int(const Json& j, std::string_view what) {
    if (!j.is_number_integer()) fail(std::string(what) + " must be a whole number, not " + j.dump());
    return j.get<int>();
}

bool read_bool(const Json& j, std::string_view what) {
    if (!j.is_boolean()) fail(std::string(what) + " must be true or false, not " + j.dump());
    return j.get<bool>();
}

float read_inches(const Json& j, std::string_view what) {
    if (!j.is_number()) fail(std::string(what) + " must be a number of inches, not " + j.dump());
    const float f = j.get<float>();
    if (!std::isfinite(f)) fail(std::string(what) + " must be finite");
    return f;
}

// ---- Tags ----

Json tag_json(const TagFilter& t) {
    Json j{{"name", t.name}};
    if (t.by != Whose::You) j["by"] = std::string(whose_name(t.by));
    if (t.this_turn) j["this_turn"] = true;
    if (t.about_within_range) j["about_within_range"] = true;  // M128 (D-130)
    return j;
}

TagFilter read_tag(const Json& j) {
    only_keys(j, {"name", "by", "this_turn", "about_within_range"}, "a tag");
    TagFilter t;
    if (!j.contains("name") || !j.at("name").is_string() || j.at("name").get<std::string>().empty()) {
        fail("a tag has a name");
    }
    t.name = j.at("name").get<std::string>();
    if (j.contains("by")) t.by = read_enum(j.at("by"), whose_from_name, "whose");
    if (j.contains("this_turn")) t.this_turn = read_bool(j.at("this_turn"), "this_turn");
    if (j.contains("about_within_range")) t.about_within_range = read_bool(j.at("about_within_range"), "about_within_range");
    return t;
}

// ---- Objective and area filters ----

void write_objective_filter(Json& j, const ObjectiveFilter& f) {
    if (f.index) j["index"] = *f.index;
    if (f.controlled_by != Whose::Any) j["controlled_by"] = std::string(whose_name(f.controlled_by));
    if (f.kind) j["kind"] = std::string(objective_kind_name(*f.kind));
    if (f.home != HomeFilter::Any) j["home"] = std::string(home_filter_name(f.home));
    if (f.territory != Whose::Any) j["territory"] = std::string(whose_name(f.territory));
    if (f.no_mans_land) j["no_mans_land"] = true;
    if (f.not_controlled_at_turn_start) j["not_controlled_at_turn_start"] = true;
    if (!f.tag.name.empty()) j["tag"] = tag_json(f.tag);
    if (f.with_markers) j["with_markers"] = std::string(whose_name(*f.with_markers));
    if (!f.not_tag.name.empty()) j["not_tag"] = tag_json(f.not_tag);
    if (f.not_controlled_by != Whose::Any) j["not_controlled_by"] = std::string(whose_name(f.not_controlled_by));  // D-130
}

const std::vector<std::string_view> kObjectiveKeys = {
    "index", "controlled_by", "kind", "home", "territory", "no_mans_land", "not_controlled_at_turn_start", "tag",
    "with_markers", "not_tag", "not_controlled_by"};

void read_objective_filter(const Json& j, ObjectiveFilter& f) {
    if (j.contains("index")) {
        const int i = read_int(j.at("index"), "an objective's index");
        if (i < 0) fail("an objective's index is not negative");
        f.index = static_cast<std::size_t>(i);
    }
    if (j.contains("controlled_by")) f.controlled_by = read_enum(j.at("controlled_by"), whose_from_name, "whose");
    if (j.contains("kind")) {
        const ObjectiveKind k = read_enum(j.at("kind"), objective_kind_from_name, "objective kind");
        if (k == ObjectiveKind::Unspecified) fail("an objective kind is home, central or expansion");
        f.kind = k;
    }
    if (j.contains("home")) f.home = read_enum(j.at("home"), home_filter_from_name, "home filter");
    if (j.contains("territory")) f.territory = read_enum(j.at("territory"), whose_from_name, "whose");
    if (j.contains("no_mans_land")) f.no_mans_land = read_bool(j.at("no_mans_land"), "no_mans_land");
    if (j.contains("not_controlled_at_turn_start")) {
        f.not_controlled_at_turn_start = read_bool(j.at("not_controlled_at_turn_start"), "not_controlled_at_turn_start");
    }
    if (j.contains("tag")) f.tag = read_tag(j.at("tag"));
    if (j.contains("with_markers")) f.with_markers = read_enum(j.at("with_markers"), whose_from_name, "whose");
    if (j.contains("not_tag")) f.not_tag = read_tag(j.at("not_tag"));
    if (j.contains("not_controlled_by")) f.not_controlled_by = read_enum(j.at("not_controlled_by"), whose_from_name, "whose");
}

Json objective_filter_json(const ObjectiveFilter& f) {
    Json j = Json::object();
    write_objective_filter(j, f);
    return j;
}

ObjectiveFilter read_nested_objective_filter(const Json& j) {
    only_keys(j, kObjectiveKeys, "an objective filter");
    ObjectiveFilter f;
    read_objective_filter(j, f);
    return f;
}

Json area_filter_json(const AreaFilter& f) {
    Json j = Json::object();
    if (!f.tag.name.empty()) j["tag"] = tag_json(f.tag);
    if (f.is_objective) j["is_objective"] = true;
    if (f.not_within != ScoringRegion::None) j["not_within"] = std::string(scoring_region_name(f.not_within));
    return j;
}

AreaFilter read_area_filter(const Json& j) {
    AreaFilter f;
    if (j.contains("tag")) f.tag = read_tag(j.at("tag"));
    if (j.contains("is_objective")) f.is_objective = read_bool(j.at("is_objective"), "is_objective");
    if (j.contains("not_within")) {
        const ScoringRegion r = read_enum(j.at("not_within"), scoring_region_from_name, "region");
        if (r == ScoringRegion::None) fail("not_within names a region");
        f.not_within = r;
    }
    return f;
}

// ---- Counts ----

std::vector<std::string_view> count_keys(ScoringSet set) {
    switch (set) {
        case ScoringSet::Objectives:
            return {"set", "of_those", "index", "controlled_by", "kind", "home", "territory", "no_mans_land",
                    "not_controlled_at_turn_start", "tag", "with_markers", "not_tag", "not_controlled_by"};
        case ScoringSet::TerrainAreas: return {"set", "of_those", "tag", "is_objective", "not_within"};
        case ScoringSet::DestroyedUnits:
            return {"set", "of_those", "side", "previous_turn", "by_unit_within_range", "started_within_range",
                    "started_within_area", "starting_strength_at_least", "tag"};
        case ScoringSet::LeftBattlefield: return {"set", "of_those", "side", "previous_turn", "tag"};
        case ScoringSet::Units:
            return {"set", "of_those", "side", "not_aircraft_or_battle_shocked", "wholly_within", "within",
                    "not_within", "within_centre_in", "not_within_centre_in", "within_range", "not_within_range",
                    "tag", "within_area_of_those_markers", "destroyed_units_of", "previous_turn",
                    "starting_strength_at_least", "character", "model_wounds_at_least", "also", "within_edge_in"};
        case ScoringSet::CompletedActions: return {"set", "of_those", "side", "previous_turn", "action"};
        case ScoringSet::DestroyedModels:
            return {"set", "of_those", "side", "previous_turn", "character", "wounds_at_least", "during_battle"};
        case ScoringSet::OperationMarkers: return {"set", "of_those", "owner", "within_range", "within_range_of_those"};
        case ScoringSet::TableQuarters:
            return {"set", "of_those", "side", "not_aircraft_or_battle_shocked", "not_within_centre_in"};
        case ScoringSet::OppositeEdges:  // M128 (D-130)
            return {"set", "of_those", "side", "not_aircraft_or_battle_shocked", "within_edge_in", "one_not_within"};
    }
    return {"set"};
}

Json count_json(const ScoringCount& c) {
    Json j{{"set", std::string(scoring_set_name(c.set))}};
    if (c.of_those) j["of_those"] = true;
    switch (c.set) {
        case ScoringSet::Objectives: write_objective_filter(j, c.objective); break;
        case ScoringSet::TerrainAreas: j.update(area_filter_json(c.area)); break;
        default: break;
    }
    if (c.side != Whose::Any) j["side"] = std::string(whose_name(c.side));
    if (c.previous_turn) j["previous_turn"] = true;
    if (c.by_unit_within_range) j["by_unit_within_range"] = objective_filter_json(*c.by_unit_within_range);
    if (c.started_within_range) j["started_within_range"] = objective_filter_json(*c.started_within_range);
    if (c.started_within_area) j["started_within_area"] = area_filter_json(*c.started_within_area);
    if (c.starting_strength_at_least != 0) j["starting_strength_at_least"] = c.starting_strength_at_least;
    if (!c.unit_tag.name.empty()) j["tag"] = tag_json(c.unit_tag);
    if (c.character) j["character"] = true;
    if (c.wounds_at_least != 0) j["wounds_at_least"] = c.wounds_at_least;
    if (!c.action.empty()) j["action"] = c.action;
    if (c.not_aircraft_or_battle_shocked) j["not_aircraft_or_battle_shocked"] = true;
    if (c.wholly_within != ScoringRegion::None) j["wholly_within"] = std::string(scoring_region_name(c.wholly_within));
    if (c.within != ScoringRegion::None) j["within"] = std::string(scoring_region_name(c.within));
    if (c.set != ScoringSet::TerrainAreas && c.not_within != ScoringRegion::None) j["not_within"] = std::string(scoring_region_name(c.not_within));
    if (c.within_centre_in != 0.0f) j["within_centre_in"] = c.within_centre_in;
    if (c.not_within_centre_in != 0.0f) j["not_within_centre_in"] = c.not_within_centre_in;
    if (c.within_range) j["within_range"] = objective_filter_json(*c.within_range);
    if (c.not_within_range) j["not_within_range"] = objective_filter_json(*c.not_within_range);
    if (c.within_area_of_those_markers) j["within_area_of_those_markers"] = true;
    if (c.owner != Whose::Any) j["owner"] = std::string(whose_name(c.owner));
    if (c.marker_within_range) j["within_range"] = objective_filter_json(*c.marker_within_range);
    if (c.marker_within_range_of_those) j["within_range_of_those"] = true;
    if (c.destroyed_units_of) j["destroyed_units_of"] = std::string(whose_name(*c.destroyed_units_of));
    if (c.model_wounds_at_least != 0) j["model_wounds_at_least"] = c.model_wounds_at_least;  // M128 (D-130)
    if (c.also != AlsoUnits::None) j["also"] = std::string(also_units_name(c.also));
    if (c.within_edge_in != 0.0f) j["within_edge_in"] = c.within_edge_in;
    if (c.one_not_within != ScoringRegion::None) j["one_not_within"] = std::string(scoring_region_name(c.one_not_within));
    if (c.during_battle) j["during_battle"] = true;
    return j;
}

ScoringCount read_count(const Json& j) {
    if (!j.is_object() || !j.contains("set")) fail("a count names its set: " + j.dump());
    ScoringCount c;
    c.set = read_enum(j.at("set"), scoring_set_from_name, "set");
    only_keys(j, count_keys(c.set), "a " + std::string(scoring_set_name(c.set)) + " count");
    if (j.contains("of_those")) c.of_those = read_bool(j.at("of_those"), "of_those");
    if (c.set == ScoringSet::Objectives) read_objective_filter(j, c.objective);
    if (c.set == ScoringSet::TerrainAreas) c.area = read_area_filter(j);
    if (j.contains("side")) c.side = read_enum(j.at("side"), whose_from_name, "whose");
    if (j.contains("previous_turn")) c.previous_turn = read_bool(j.at("previous_turn"), "previous_turn");
    if (j.contains("by_unit_within_range")) c.by_unit_within_range = read_nested_objective_filter(j.at("by_unit_within_range"));
    if (j.contains("started_within_range")) c.started_within_range = read_nested_objective_filter(j.at("started_within_range"));
    if (j.contains("started_within_area")) {
        only_keys(j.at("started_within_area"), {"tag", "is_objective"}, "a terrain area filter");
        c.started_within_area = read_area_filter(j.at("started_within_area"));
    }
    if (j.contains("starting_strength_at_least")) {
        c.starting_strength_at_least = read_int(j.at("starting_strength_at_least"), "starting_strength_at_least");
    }
    if (j.contains("tag") && c.set != ScoringSet::Objectives && c.set != ScoringSet::TerrainAreas) {
        c.unit_tag = read_tag(j.at("tag"));
    }
    if (j.contains("character")) c.character = read_bool(j.at("character"), "character");
    if (j.contains("wounds_at_least")) c.wounds_at_least = read_int(j.at("wounds_at_least"), "wounds_at_least");
    if (j.contains("action")) {
        if (!j.at("action").is_string()) fail("an action is named by a string");
        c.action = j.at("action").get<std::string>();
    }
    if (j.contains("not_aircraft_or_battle_shocked")) {
        c.not_aircraft_or_battle_shocked = read_bool(j.at("not_aircraft_or_battle_shocked"), "not_aircraft_or_battle_shocked");
    }
    for (const auto& [key, field] : {std::pair{"wholly_within", &c.wholly_within}, std::pair{"within", &c.within},
                                     std::pair{"not_within", &c.not_within}}) {
        if (j.contains(key) && c.set != ScoringSet::TerrainAreas) {  // a terrain area's not_within is its filter's
            const ScoringRegion r = read_enum(j.at(key), scoring_region_from_name, "region");
            if (r == ScoringRegion::None) fail(std::string(key) + " names a region");
            *field = r;
        }
    }
    if (j.contains("within_centre_in")) c.within_centre_in = read_inches(j.at("within_centre_in"), "within_centre_in");
    if (j.contains("not_within_centre_in")) {
        c.not_within_centre_in = read_inches(j.at("not_within_centre_in"), "not_within_centre_in");
    }
    if (j.contains("within_range")) {
        const ObjectiveFilter f = read_nested_objective_filter(j.at("within_range"));
        if (c.set == ScoringSet::OperationMarkers) {
            c.marker_within_range = f;
        } else {
            c.within_range = f;
        }
    }
    if (j.contains("not_within_range")) c.not_within_range = read_nested_objective_filter(j.at("not_within_range"));
    if (j.contains("within_area_of_those_markers")) {
        c.within_area_of_those_markers = read_bool(j.at("within_area_of_those_markers"), "within_area_of_those_markers");
    }
    if (j.contains("owner")) c.owner = read_enum(j.at("owner"), whose_from_name, "whose");
    if (j.contains("within_range_of_those")) {
        c.marker_within_range_of_those = read_bool(j.at("within_range_of_those"), "within_range_of_those");
    }
    if (j.contains("destroyed_units_of")) {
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
        if (c.one_not_within == ScoringRegion::None) fail("\"one_not_within\" names a region");
    }
    if (j.contains("during_battle")) c.during_battle = read_bool(j.at("during_battle"), "during_battle");
    return c;
}

// ---- Tests and rows ----

void write_test(Json& j, const ScoringTest& t) {
    j["count"] = count_json(t.count);
    if (t.per) j["per"] = true;
    if (t.at_least) j["at_least"] = *t.at_least;
    if (t.at_most) j["at_most"] = *t.at_most;
    if (t.more_than) j["more_than"] = count_json(*t.more_than);
}

void read_test(const Json& j, ScoringTest& t) {
    if (!j.contains("count")) fail("a test has a count: " + j.dump());
    t.count = read_count(j.at("count"));
    if (j.contains("per")) t.per = read_bool(j.at("per"), "per");
    if (j.contains("at_least")) t.at_least = read_int(j.at("at_least"), "at_least");
    if (j.contains("at_most")) t.at_most = read_int(j.at("at_most"), "at_most");
    if (j.contains("exactly")) {
        if (t.at_least || t.at_most) fail("\"exactly\" is not given with at_least or at_most");
        t.at_least = t.at_most = read_int(j.at("exactly"), "exactly");
    }
    if (j.contains("more_than")) t.more_than = read_count(j.at("more_than"));
}

const std::vector<std::string_view> kTestKeys = {"count", "per", "at_least", "at_most", "exactly",
                                                               "more_than"};

Json row_json(const ScoringRow& r) {
    Json j = Json::object();
    if (r.link != RowLink::Normal) j["link"] = std::string(row_link_name(r.link));
    j["vp"] = r.vp;
    write_test(j, r.test);
    if (!r.also.empty()) {
        Json also = Json::array();
        for (const ScoringTest& t : r.also) {
            Json tj = Json::object();
            write_test(tj, t);
            also.push_back(std::move(tj));
        }
        j["if"] = std::move(also);
    }
    return j;
}

ScoringRow read_row(const Json& j) {
    only_keys(j, {"link", "vp", "count", "per", "at_least", "at_most", "exactly", "more_than", "if"}, "a row");
    ScoringRow r;
    if (j.contains("link")) r.link = read_enum(j.at("link"), row_link_from_name, "row link");
    if (!j.contains("vp")) fail("a row has its VP");
    r.vp = read_int(j.at("vp"), "vp");
    read_test(j, r.test);
    if (j.contains("if")) {
        if (!j.at("if").is_array()) fail("\"if\" is a list of tests");
        for (const Json& t : j.at("if")) {
            only_keys(t, kTestKeys, "an \"if\" test");
            ScoringTest test;
            read_test(t, test);
            r.also.push_back(std::move(test));
        }
    }
    return r;
}

Json block_json(const ScoringBlock& b) {
    Json j = Json::object();
    if (b.first_round != 1) j["first_round"] = b.first_round;
    if (b.last_round != 0) j["last_round"] = b.last_round;
    j["when"] = std::string(scoring_trigger_name(b.trigger));
    if (b.last_round_at_end_of_your_turn) j["last_round_at_end_of_your_turn"] = true;
    if (b.cap) j["cap"] = *b.cap;
    Json rows = Json::array();
    for (const ScoringRow& r : b.rows) rows.push_back(row_json(r));
    j["rows"] = std::move(rows);
    return j;
}

ScoringBlock read_block(const Json& j) {
    only_keys(j, {"first_round", "last_round", "when", "last_round_at_end_of_your_turn", "cap", "rows"}, "a block");
    ScoringBlock b;
    if (j.contains("first_round")) b.first_round = read_int(j.at("first_round"), "first_round");
    if (j.contains("last_round")) b.last_round = read_int(j.at("last_round"), "last_round");
    if (!j.contains("when")) fail("a block says when it is scored (\"when\")");
    b.trigger = read_enum(j.at("when"), scoring_trigger_from_name, "trigger");
    if (j.contains("last_round_at_end_of_your_turn")) {
        b.last_round_at_end_of_your_turn = read_bool(j.at("last_round_at_end_of_your_turn"), "last_round_at_end_of_your_turn");
    }
    if (j.contains("cap")) b.cap = read_int(j.at("cap"), "cap");
    if (!j.contains("rows") || !j.at("rows").is_array()) fail("a block has a list of rows");
    for (const Json& r : j.at("rows")) b.rows.push_back(read_row(r));
    return b;
}

// ---- M122 (D-124): the card's rules beyond scoring ----

[[noreturn]] void fail_rule(const std::string& what) { throw DataError("mission JSON: D-124: " + what); }

Json counts_json(const std::vector<ScoringCount>& counts) {
    Json j = Json::array();
    for (const ScoringCount& c : counts) j.push_back(count_json(c));
    return j;
}

std::vector<ScoringCount> read_counts(const Json& j, std::string_view what) {
    if (!j.is_array()) fail_rule(std::string(what) + " is a list of counts");
    std::vector<ScoringCount> out;
    for (const Json& c : j) out.push_back(read_count(c));
    return out;
}

Json rule_json(const CardRule& r) {
    Json j{{"when", std::string(card_rule_when_name(r.when))}};
    if (!r.select.empty()) j["select"] = counts_json(r.select);
    if (r.min != 0) j["min"] = r.min;
    if (r.max != 1) j["max"] = r.max;
    if (!r.otherwise.empty()) j["otherwise"] = counts_json(r.otherwise);
    if (r.otherwise_count != 1) j["otherwise_count"] = r.otherwise_count;
    if (!r.for_each_unit_tagged.empty()) j["for_each_unit_tagged"] = r.for_each_unit_tagged;
    if (!r.tag.empty()) j["tag"] = r.tag;
    if (r.lifetime != TagLifetime::Battle) j["lifetime"] = std::string(tag_lifetime_name(r.lifetime));
    if (r.place_marker) j["place_marker"] = true;
    if (r.remove_unit_tag) j["remove_unit_tag"] = true;
    if (r.remove_opponents_markers) j["remove_opponents_markers"] = true;
    if (r.opponent_selects) j["opponent_selects"] = true;      // M128 (D-130)
    if (r.for_each_objective) j["for_each_objective"] = true;  // M128 (D-130)
    return j;
}

CardRule read_rule(const Json& j) {
    if (!j.is_object()) fail_rule("a card rule must be an object, not " + j.dump());
    for (auto it = j.begin(); it != j.end(); ++it) {
        static const std::vector<std::string_view> keys = {
            "when", "select", "min", "max", "otherwise", "otherwise_count", "for_each_unit_tagged", "tag", "lifetime",
            "place_marker", "remove_unit_tag", "remove_opponents_markers", "opponent_selects", "for_each_objective"};
        bool known = false;
        for (const std::string_view k : keys) known = known || k == it.key();
        if (!known) fail_rule("a card rule has an unknown key \"" + it.key() + "\"");
    }
    CardRule r;
    if (!j.contains("when") || !j.at("when").is_string()) fail_rule("a card rule says when it applies (\"when\")");
    const std::optional<CardRuleWhen> when = card_rule_when_from_name(j.at("when").get<std::string>());
    if (!when) fail_rule("unknown card rule moment " + j.at("when").dump());
    r.when = *when;
    if (j.contains("select")) r.select = read_counts(j.at("select"), "select");
    if (j.contains("min")) r.min = read_int(j.at("min"), "min");
    if (j.contains("max")) r.max = read_int(j.at("max"), "max");
    if (j.contains("otherwise")) r.otherwise = read_counts(j.at("otherwise"), "otherwise");
    if (j.contains("otherwise_count")) r.otherwise_count = read_int(j.at("otherwise_count"), "otherwise_count");
    for (const auto& [key, field] : {std::pair{"for_each_unit_tagged", &r.for_each_unit_tagged},
                                     std::pair{"tag", &r.tag}}) {
        if (j.contains(key)) {
            if (!j.at(key).is_string() || j.at(key).get<std::string>().empty()) {
                fail_rule(std::string(key) + " is a tag's name");
            }
            *field = j.at(key).get<std::string>();
        }
    }
    if (j.contains("lifetime")) {
        if (!j.at("lifetime").is_string()) fail_rule("a tag's lifetime is a name");
        const std::optional<TagLifetime> l = tag_lifetime_from_name(j.at("lifetime").get<std::string>());
        if (!l) fail_rule("unknown tag lifetime " + j.at("lifetime").dump());
        r.lifetime = *l;
    }
    if (j.contains("place_marker")) r.place_marker = read_bool(j.at("place_marker"), "place_marker");
    if (j.contains("remove_unit_tag")) r.remove_unit_tag = read_bool(j.at("remove_unit_tag"), "remove_unit_tag");
    if (j.contains("remove_opponents_markers")) {
        r.remove_opponents_markers = read_bool(j.at("remove_opponents_markers"), "remove_opponents_markers");
    }
    if (j.contains("opponent_selects")) r.opponent_selects = read_bool(j.at("opponent_selects"), "opponent_selects");
    if (j.contains("for_each_objective")) {
        r.for_each_objective = read_bool(j.at("for_each_objective"), "for_each_objective");
    }
    return r;
}

Json cap_json(const VpCap& c) {
    Json j = Json::object();
    if (c.battle) j["battle"] = *c.battle;
    if (c.round) j["round"] = *c.round;
    return j;
}

VpCap read_cap(const Json& j) {
    only_keys(j, {"battle", "round"}, "a VP cap");
    VpCap c;
    if (j.contains("battle")) c.battle = read_int(j.at("battle"), "battle");
    if (j.contains("round")) c.round = read_int(j.at("round"), "round");
    return c;
}

}  // namespace

void to_json(Json& j, const ScoringCard& v) {
    j = Json{{"name", v.name}, {"side", v.side}};
    if (v.kind != CardKind::Primary) j["kind"] = std::string(card_kind_name(v.kind));
    if (v.cap) j["cap"] = *v.cap;
    Json blocks = Json::array();
    for (const ScoringBlock& b : v.blocks) blocks.push_back(block_json(b));
    j["blocks"] = std::move(blocks);
    if (!v.vp_by_round.empty()) j["vp_by_round"] = v.vp_by_round;
    if (!v.rules.empty()) {
        Json rules = Json::array();
        for (const CardRule& r : v.rules) rules.push_back(rule_json(r));
        j["rules"] = std::move(rules);
    }
    if (!v.active) j["active"] = false;  // M127 (D-129): omitted when active
}

void from_json(const Json& j, ScoringCard& v) {
    only_keys(j, {"name", "side", "kind", "cap", "blocks", "vp_by_round", "rules", "active"}, "a card");
    v = ScoringCard{};
    if (!j.contains("name") || !j.at("name").is_string()) fail("a card has a name");
    v.name = j.at("name").get<std::string>();
    if (!j.contains("side") || !j.at("side").is_string() ||
        (j.at("side").get<std::string>() != "A" && j.at("side").get<std::string>() != "B")) {
        fail("card \"" + v.name + "\" names its player's side (\"A\" or \"B\")");
    }
    v.side = j.at("side").get<std::string>() == "A" ? Side::A : Side::B;
    if (j.contains("kind")) v.kind = read_enum(j.at("kind"), card_kind_from_name, "card kind");
    if (j.contains("cap")) v.cap = read_int(j.at("cap"), "cap");
    if (!j.contains("blocks") || !j.at("blocks").is_array()) fail("card \"" + v.name + "\" has a list of blocks");
    for (const Json& b : j.at("blocks")) v.blocks.push_back(read_block(b));
    if (j.contains("vp_by_round")) {
        if (!j.at("vp_by_round").is_array()) fail("vp_by_round is a list of VP");
        for (const Json& e : j.at("vp_by_round")) v.vp_by_round.push_back(read_int(e, "VP scored"));
    }
    if (j.contains("rules")) {
        if (!j.at("rules").is_array()) fail_rule("card \"" + v.name + "\" has a list of rules");
        for (const Json& r : j.at("rules")) v.rules.push_back(read_rule(r));
    }
    if (j.contains("active")) v.active = read_bool(j.at("active"), "active");  // M127 (D-129)
}

void to_json(Json& j, const VpCaps& v) {
    j = Json::object();
    if (v.primary != VpCap{}) j["primary"] = cap_json(v.primary);
    if (v.secondary != VpCap{}) j["secondary"] = cap_json(v.secondary);
    if (v.fixed_card) j["fixed_card"] = *v.fixed_card;  // M127 (D-129)
}

void from_json(const Json& j, VpCaps& v) {
    only_keys(j, {"primary", "secondary", "fixed_card"}, "the VP caps");
    v = VpCaps{};
    if (j.contains("primary")) v.primary = read_cap(j.at("primary"));
    if (j.contains("secondary")) v.secondary = read_cap(j.at("secondary"));
    if (j.contains("fixed_card")) v.fixed_card = read_int(j.at("fixed_card"), "fixed_card");
}

// ---- M127 (D-129): the secondary missions ----

namespace {

[[noreturn]] void fail_secondary(const std::string& what) { throw DataError("mission JSON: D-129: " + what); }

Json blocks_json(const std::vector<ScoringBlock>& blocks) {
    Json j = Json::array();
    for (const ScoringBlock& b : blocks) j.push_back(block_json(b));
    return j;
}

std::vector<ScoringBlock> read_blocks(const Json& j, std::string_view what) {
    if (!j.is_array()) fail_secondary(std::string(what) + " is a list of blocks");
    std::vector<ScoringBlock> out;
    for (const Json& b : j) out.push_back(read_block(b));
    return out;
}

std::vector<std::string> read_names(const Json& j, std::string_view what) {
    if (!j.is_array()) fail_secondary(std::string(what) + " is a list of card names");
    std::vector<std::string> out;
    for (const Json& n : j) {
        if (!n.is_string()) fail_secondary(std::string(what) + " is a list of card names");
        out.push_back(n.get<std::string>());
    }
    return out;
}

Json hand_json(const SecondaryHand& h) {
    Json j = Json::object();
    if (h.mode != SecondaryMode::Undecided) j["mode"] = std::string(secondary_mode_name(h.mode));
    if (!h.fixed.empty()) j["fixed"] = h.fixed;
    if (!h.deck.empty()) j["deck"] = h.deck;
    if (!h.discarded.empty()) j["discarded"] = h.discarded;
    if (!h.achieved.empty()) j["achieved"] = h.achieved;
    if (h.swap_used) j["swap_used"] = true;
    if (h.discard_cp_gained) j["discard_cp_gained"] = true;
    return j;
}

SecondaryHand read_hand(const Json& j) {
    only_keys(j, {"mode", "fixed", "deck", "discarded", "achieved", "swap_used", "discard_cp_gained"}, "a hand");
    SecondaryHand h;
    if (j.contains("mode")) h.mode = read_enum(j.at("mode"), secondary_mode_from_name, "secondary mission mode");
    if (j.contains("fixed")) h.fixed = read_names(j.at("fixed"), "fixed");
    if (j.contains("deck")) h.deck = read_names(j.at("deck"), "deck");
    if (j.contains("discarded")) h.discarded = read_names(j.at("discarded"), "discarded");
    if (j.contains("achieved")) h.achieved = read_names(j.at("achieved"), "achieved");
    if (j.contains("swap_used")) h.swap_used = read_bool(j.at("swap_used"), "swap_used");
    if (j.contains("discard_cp_gained")) h.discard_cp_gained = read_bool(j.at("discard_cp_gained"), "discard_cp_gained");
    return h;
}

}  // namespace

void to_json(Json& j, const SecondaryCard& v) {
    j = Json{{"name", v.name}};
    if (v.fixed) j["fixed"] = blocks_json(*v.fixed);
    j["tactical"] = blocks_json(v.tactical);
    const WhenDrawn& w = v.when_drawn;
    if (w != WhenDrawn{}) {
        Json wd = Json::object();
        if (w.redraw != WhenDrawnRedraw::None) wd["redraw"] = std::string(when_drawn_redraw_name(w.redraw));
        if (w.optional) wd["optional"] = true;
        if (w.first_round) wd["first_round"] = true;
        if (!w.if_active.empty()) wd["if_active"] = w.if_active;
        if (w.if_test) {
            Json t = Json::object();
            write_test(t, *w.if_test);
            wd["if"] = std::move(t);
        }
        j["when_drawn"] = std::move(wd);
    }
    if (!v.rules.empty()) {
        Json rules = Json::array();
        for (const CardRule& r : v.rules) rules.push_back(rule_json(r));
        j["rules"] = std::move(rules);
    }
}

void from_json(const Json& j, SecondaryCard& v) {
    if (!j.is_object()) fail_secondary("a secondary card is an object");
    only_keys(j, {"name", "fixed", "tactical", "when_drawn", "rules"}, "a secondary card");
    v = SecondaryCard{};
    if (!j.contains("name") || !j.at("name").is_string() || j.at("name").get<std::string>().empty()) {
        fail_secondary("a secondary card has a name");
    }
    v.name = j.at("name").get<std::string>();
    if (j.contains("fixed")) v.fixed = read_blocks(j.at("fixed"), "fixed");
    if (!j.contains("tactical")) fail_secondary("card \"" + v.name + "\" has Tactical blocks (\"tactical\")");
    v.tactical = read_blocks(j.at("tactical"), "tactical");
    if (j.contains("when_drawn")) {
        const Json& wd = j.at("when_drawn");
        if (!wd.is_object()) fail_secondary("\"when_drawn\" is an object");
        only_keys(wd, {"redraw", "optional", "first_round", "if_active", "if"}, "a WHEN DRAWN section");
        WhenDrawn& w = v.when_drawn;
        if (wd.contains("redraw")) w.redraw = read_enum(wd.at("redraw"), when_drawn_redraw_from_name, "WHEN DRAWN redraw");
        if (wd.contains("optional")) w.optional = read_bool(wd.at("optional"), "optional");
        if (wd.contains("first_round")) w.first_round = read_bool(wd.at("first_round"), "first_round");
        if (wd.contains("if_active")) {
            if (!wd.at("if_active").is_string() || wd.at("if_active").get<std::string>().empty()) {
                fail_secondary("\"if_active\" names a card");
            }
            w.if_active = wd.at("if_active").get<std::string>();
        }
        if (wd.contains("if")) {
            only_keys(wd.at("if"), kTestKeys, "a WHEN DRAWN test");
            ScoringTest t;
            read_test(wd.at("if"), t);
            w.if_test = std::move(t);
        }
    }
    if (j.contains("rules")) {
        if (!j.at("rules").is_array()) fail_secondary("card \"" + v.name + "\" has a list of rules");
        for (const Json& r : j.at("rules")) v.rules.push_back(read_rule(r));
    }
}

void to_json(Json& j, const Secondaries& v) {
    Json deck = Json::array();
    for (const SecondaryCard& c : v.deck) deck.push_back(c);
    j = Json{{"deck", std::move(deck)}, {"hands", Json::array({hand_json(v.hands[0]), hand_json(v.hands[1])})}};
    if (!v.due.empty()) {
        Json due = Json::array();
        for (const SecondaryDue& d : v.due) {
            Json e{{"side", d.side == Side::A ? "A" : "B"}, {"step", std::string(secondary_step_name(d.step))}};
            if (!d.card.empty()) e["card"] = d.card;
            if (d.moment != 0) e["moment"] = d.moment;
            due.push_back(std::move(e));
        }
        j["due"] = std::move(due);
    }
}

void from_json(const Json& j, Secondaries& v) {
    if (!j.is_object()) fail_secondary("the secondary missions are an object");
    only_keys(j, {"deck", "hands", "due"}, "the secondary missions");
    v = Secondaries{};
    if (!j.contains("deck") || !j.at("deck").is_array()) fail_secondary("the secondary missions have a deck");
    for (const Json& c : j.at("deck")) v.deck.push_back(c.get<SecondaryCard>());
    if (!j.contains("hands") || !j.at("hands").is_array() || j.at("hands").size() != 2) {
        fail_secondary("the secondary missions have a hand for each player");
    }
    for (std::size_t i = 0; i < 2; ++i) v.hands[i] = read_hand(j.at("hands").at(i));
    if (j.contains("due")) {
        if (!j.at("due").is_array()) fail_secondary("\"due\" is a list");
        for (const Json& e : j.at("due")) {
            only_keys(e, {"side", "step", "card", "moment"}, "a secondary mission due");
            SecondaryDue d;
            if (!e.contains("side") || !e.at("side").is_string() ||
                (e.at("side").get<std::string>() != "A" && e.at("side").get<std::string>() != "B")) {
                fail_secondary("a due names its player (\"A\" or \"B\")");
            }
            d.side = e.at("side").get<std::string>() == "A" ? Side::A : Side::B;
            if (!e.contains("step")) fail_secondary("a due names its step");
            d.step = read_enum(e.at("step"), secondary_step_from_name, "secondary mission step");
            if (e.contains("card")) {
                if (!e.at("card").is_string()) fail_secondary("a due's card is a name");
                d.card = e.at("card").get<std::string>();
            }
            if (e.contains("moment")) {
                const int m = read_int(e.at("moment"), "moment");
                if (m < 0 || m > 4) fail_secondary("a due's moment is 0-4");
                d.moment = static_cast<std::uint8_t>(m);
            }
            v.due.push_back(std::move(d));
        }
    }
}

}  // namespace wh40k::core
