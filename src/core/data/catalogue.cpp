// M138 (D-140): reading a catalogue file's roster data and the roster queries (core/data/catalogue.hpp).

#include "core/data/catalogue.hpp"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <set>
#include <utility>

#include "core/data/load_error.hpp"
#include "core/data/unit_files.hpp"

namespace wh40k::core {

namespace {

using Json = nlohmann::json;

[[noreturn]] void fail(const std::string& where, const std::string& what) {
    throw DataError(where + ": D-140: " + what);
}

bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

bool contains(const std::vector<std::string>& v, std::string_view s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}

bool chosen(std::span<const std::string> detachments, std::string_view name) {
    return std::find(detachments.begin(), detachments.end(), name) != detachments.end();
}

// ---- strict reading ----

void check_keys(const Json& j, std::initializer_list<std::string_view> keys, const std::string& where) {
    if (!j.is_object()) fail(where, "expected an object");
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (std::find(keys.begin(), keys.end(), it.key()) == keys.end()) fail(where, "unknown field '" + it.key() + "'");
    }
}

const Json& need(const Json& j, const char* key, const std::string& where) {
    if (!j.contains(key)) fail(where, std::string("missing field '") + key + "'");
    return j.at(key);
}

std::string str(const Json& j, const char* key, const std::string& where) {
    const Json& v = need(j, key, where);
    if (!v.is_string()) fail(where, std::string("field '") + key + "' must be a string");
    return v.get<std::string>();
}

std::optional<std::string> opt_str(const Json& j, const char* key, const std::string& where) {
    if (!j.contains(key)) return std::nullopt;
    return str(j, key, where);
}

int integer(const Json& j, const char* key, const std::string& where) {
    const Json& v = need(j, key, where);
    if (!v.is_number_integer()) fail(where, std::string("field '") + key + "' must be an integer");
    return v.get<int>();
}

std::optional<int> opt_int(const Json& j, const char* key, const std::string& where) {
    if (!j.contains(key)) return std::nullopt;
    return integer(j, key, where);
}

std::optional<int> nullable_int(const Json& j, const char* key, const std::string& where) {  // present; null: no cap
    if (need(j, key, where).is_null()) return std::nullopt;
    return integer(j, key, where);
}

bool flag(const Json& j, const char* key, const std::string& where) {  // written only when true
    if (!j.contains(key)) return false;
    if (j.at(key) != true) fail(where, std::string("field '") + key + "' is true or absent");
    return true;
}

std::vector<std::string> strings(const Json& j, const char* key, const std::string& where, bool required) {
    if (!j.contains(key)) {
        if (required) fail(where, std::string("missing field '") + key + "'");
        return {};
    }
    const Json& v = j.at(key);
    if (!v.is_array()) fail(where, std::string("field '") + key + "' must be a list");
    std::vector<std::string> out;
    for (const Json& x : v) {
        if (!x.is_string()) fail(where, std::string("field '") + key + "' lists strings");
        out.push_back(x.get<std::string>());
    }
    if (!required && out.empty()) fail(where, std::string("field '") + key + "' is omitted when empty");
    return out;
}

template <typename T, typename Read>
std::vector<T> list(const Json& j, const char* key, const std::string& where, bool required, Read read) {
    if (!j.contains(key)) {
        if (required) fail(where, std::string("missing field '") + key + "'");
        return {};
    }
    const Json& v = j.at(key);
    if (!v.is_array()) fail(where, std::string("field '") + key + "' must be a list");
    if (!required && v.empty()) fail(where, std::string("field '") + key + "' is omitted when empty");
    std::vector<T> out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        out.push_back(read(v.at(i), where + "." + key + "[" + std::to_string(i) + "]"));
    }
    return out;
}

void put_opt(Json& j, const char* key, const std::optional<std::string>& v) {
    if (v) j[key] = *v;
}
void put_list(Json& j, const char* key, const std::vector<std::string>& v) {
    if (!v.empty()) j[key] = v;
}
Json nullable(const std::optional<int>& v) { return v ? Json(*v) : Json(nullptr); }

AttachmentOverride read_attachment(const Json& j, const std::string& where) {
    check_keys(j, {"leader", "bodyguards", "unread"}, where);
    return {str(j, "leader", where), strings(j, "bodyguards", where, true), strings(j, "unread", where, false)};
}
Json write_attachment(const AttachmentOverride& a) {
    Json j = {{"leader", a.leader}, {"bodyguards", a.bodyguards}};
    put_list(j, "unread", a.unread);
    return j;
}

BearerCondition read_bearer(const Json& j, const std::string& where) {
    if (!j.is_object() || j.size() != 1) fail(where, "a bearer condition has exactly one field");
    BearerCondition c;
    const auto first = j.begin();
    const std::string key = first.key();
    const Json& v = *first;
    const auto leaf = [&](BearerCondition::Kind kind) {
        if (!v.is_string()) fail(where, "a bearer '" + key + "' is a name");
        c.kind = kind;
        c.name = v.get<std::string>();
    };
    if (key == "keyword") {
        leaf(BearerCondition::Kind::Keyword);
    } else if (key == "datasheet") {
        leaf(BearerCondition::Kind::Datasheet);
    } else if (key == "model") {
        leaf(BearerCondition::Kind::Model);
    } else if (key == "all" || key == "any") {
        if (!v.is_array() || v.empty()) fail(where, "a bearer '" + key + "' lists conditions");
        c.kind = key == "all" ? BearerCondition::Kind::All : BearerCondition::Kind::Any;
        for (std::size_t i = 0; i < v.size(); ++i) {
            c.terms.push_back(read_bearer(v.at(i), where + "." + key + "[" + std::to_string(i) + "]"));
        }
    } else if (key == "not") {
        c.kind = BearerCondition::Kind::Not;
        c.terms.push_back(read_bearer(v, where + ".not"));
    } else {
        fail(where, "unknown bearer condition '" + key + "'");
    }
    return c;
}

Detachment read_detachment(const Json& j, const std::string& where) {
    check_keys(j, {"name", "id", "dp", "dp_bsdata", "dispositions", "three_dp", "tags", "rules", "stratagems", "only_with",
                   "cannot_include", "errors", "attachments"},
               where);
    Detachment d;
    d.name = str(j, "name", where);
    d.id = str(j, "id", where);
    d.dp = integer(j, "dp", where);
    if (d.dp < 1 || d.dp > 3) fail(where, "25.03: a detachment costs 1 to 3 DP");
    d.dp_bsdata = opt_int(j, "dp_bsdata", where);
    for (const std::string& name : strings(j, "dispositions", where, true)) {
        const std::optional<ForceDisposition> fd = force_disposition_from_name(name);
        if (!fd) fail(where, "unknown force disposition '" + name + "'");
        d.dispositions.push_back(*fd);
    }
    if (d.dispositions.empty()) fail(where, "the Companion's step 1: a detachment gives a force disposition");
    d.three_dp = flag(j, "three_dp", where);
    d.tags = list<DetachmentTag>(j, "tags", where, false, [](const Json& t, const std::string& w) {
        check_keys(t, {"name", "max"}, w);
        return DetachmentTag{str(t, "name", w), opt_int(t, "max", w)};
    });
    d.rules = list<NamedText>(j, "rules", where, true, [](const Json& r, const std::string& w) {
        check_keys(r, {"name", "id", "text"}, w);
        NamedText t{str(r, "name", w), str(r, "text", w), {}};
        if (r.contains("id")) t.id = str(r, "id", w);  // M145 (D-147)
        return t;
    });
    d.stratagems = list<StratagemStub>(j, "stratagems", where, false, [](const Json& s, const std::string& w) {
        check_keys(s, {"wahapedia", "name", "cp", "type", "hash"}, w);
        StratagemStub st{str(s, "wahapedia", w), str(s, "name", w), integer(s, "cp", w), str(s, "type", w),
                         str(s, "hash", w)};
        if (st.cp < 0) fail(w, "15.01: a stratagem's CP cost is 0 or more");
        if (st.hash.rfind("fnv1a64:", 0) != 0) fail(w, "D-147: a hash is 'fnv1a64:' and 16 hex digits");
        return st;
    });
    d.only_with = strings(j, "only_with", where, false);
    d.cannot_include = strings(j, "cannot_include", where, false);
    d.errors = list<DetachmentError>(j, "errors", where, false, [&d](const Json& e, const std::string& w) {
        check_keys(e, {"text", "on", "warlord_in"}, w);
        DetachmentError err{str(e, "text", w), str(e, "on", w), strings(e, "warlord_in", w, false)};
        // M144 (D-146): only an error on the detachment itself reads the Warlord.
        if (!err.warlord_in.empty() && err.on != d.name) fail(w, "D-146: 'warlord_in' is on the detachment");
        return err;
    });
    d.attachments = list<AttachmentOverride>(j, "attachments", where, false, read_attachment);
    return d;
}

Json write_detachment(const Detachment& d) {
    Json j = {{"name", d.name}, {"id", d.id}, {"dp", d.dp}};
    if (d.dp_bsdata) j["dp_bsdata"] = *d.dp_bsdata;
    Json dispositions = Json::array();
    for (ForceDisposition fd : d.dispositions) dispositions.push_back(std::string(force_disposition_name(fd)));
    j["dispositions"] = dispositions;
    if (d.three_dp) j["three_dp"] = true;
    if (!d.tags.empty()) {
        Json tags = Json::array();
        for (const DetachmentTag& t : d.tags) {
            Json tj = {{"name", t.name}};
            if (t.max) tj["max"] = *t.max;
            tags.push_back(tj);
        }
        j["tags"] = tags;
    }
    Json rules = Json::array();
    for (const NamedText& r : d.rules) {
        Json rj = {{"name", r.name}};
        if (!r.id.empty()) rj["id"] = r.id;  // M145 (D-147)
        rj["text"] = r.text;
        rules.push_back(rj);
    }
    j["rules"] = rules;
    if (!d.stratagems.empty()) {  // M145 (D-147)
        Json stubs = Json::array();
        for (const StratagemStub& s : d.stratagems) {
            stubs.push_back({{"wahapedia", s.wahapedia}, {"name", s.name}, {"cp", s.cp}, {"type", s.type},
                             {"hash", s.hash}});
        }
        j["stratagems"] = stubs;
    }
    put_list(j, "only_with", d.only_with);
    put_list(j, "cannot_include", d.cannot_include);
    if (!d.errors.empty()) {
        Json errors = Json::array();
        for (const DetachmentError& e : d.errors) {
            Json ej = {{"text", e.text}, {"on", e.on}};
            put_list(ej, "warlord_in", e.warlord_in);
            errors.push_back(ej);
        }
        j["errors"] = errors;
    }
    if (!d.attachments.empty()) {
        Json a = Json::array();
        for (const AttachmentOverride& x : d.attachments) a.push_back(write_attachment(x));
        j["attachments"] = a;
    }
    return j;
}

Enhancement read_enhancement(const Json& j, const std::string& where) {
    check_keys(j, {"name", "id", "points", "detachments", "uncosted", "upgrade", "max", "bearer", "text",
                   "attachments", "unread"},
               where);
    Enhancement e;
    e.name = str(j, "name", where);
    e.id = str(j, "id", where);
    e.points = integer(j, "points", where);
    if (e.points < 0) fail(where, "an enhancement's points are not negative");
    e.detachments = strings(j, "detachments", where, true);
    if (e.detachments.empty()) fail(where, "25.04: an enhancement belongs to a detachment");
    e.uncosted = flag(j, "uncosted", where);
    e.upgrade = flag(j, "upgrade", where);
    e.max = opt_int(j, "max", where);
    if (j.contains("bearer")) e.bearer = read_bearer(j.at("bearer"), where + ".bearer");
    e.text = str(j, "text", where);
    e.attachments = list<AttachmentOverride>(j, "attachments", where, false, read_attachment);
    e.unread = opt_str(j, "unread", where);
    return e;
}

Json write_enhancement(const Enhancement& e) {
    Json j = {{"name", e.name}, {"id", e.id}, {"points", e.points}, {"detachments", e.detachments}};
    if (e.uncosted) j["uncosted"] = true;
    if (e.upgrade) j["upgrade"] = true;
    if (e.max) j["max"] = *e.max;
    if (e.bearer) j["bearer"] = *e.bearer;
    j["text"] = e.text;
    if (!e.attachments.empty()) {
        Json a = Json::array();
        for (const AttachmentOverride& x : e.attachments) a.push_back(write_attachment(x));
        j["attachments"] = a;
    }
    put_opt(j, "unread", e.unread);
    return j;
}

// ---- M152 (D-154): conditional caps ----

constexpr std::pair<CountTest, const char*> kCountTests[] = {
    {CountTest::AtLeast, "at_least"}, {CountTest::AtMost, "at_most"},   {CountTest::LessThan, "less_than"},
    {CountTest::GreaterThan, "greater_than"}, {CountTest::EqualTo, "equal_to"}, {CountTest::NotEqualTo, "not_equal_to"}};

ArmyCondition read_army_condition(const Json& j, const std::string& where) {
    if (!j.is_object() || j.size() != (j.contains("count") ? 2U : 1U)) {
        fail(where, "D-154: a condition is {\"count\": [...], <test>: n}, {\"all\"}, {\"any\"} or {\"not\"}");
    }
    ArmyCondition c;
    if (j.contains("count")) {
        c.kind = ArmyCondition::Kind::Count;
        c.count = strings(j, "count", where, true);
        bool found = false;
        for (const auto& [test, key] : kCountTests) {
            if (!j.contains(key)) continue;
            c.test = test;
            c.value = integer(j, key, where);
            found = true;
        }
        if (!found) fail(where, "D-154: a count's test is at_least, at_most, less_than, greater_than, equal_to or not_equal_to");
        return c;
    }
    if (j.contains("not")) {
        c.kind = ArmyCondition::Kind::Not;
        c.terms.push_back(read_army_condition(j.at("not"), where + ".not"));
        return c;
    }
    const char* key = j.contains("all") ? "all" : j.contains("any") ? "any" : nullptr;
    if (key == nullptr || !j.at(key).is_array() || j.at(key).size() < 2) {
        fail(where, "D-154: 'all' and 'any' list two conditions or more");
    }
    c.kind = j.contains("all") ? ArmyCondition::Kind::All : ArmyCondition::Kind::Any;
    for (std::size_t i = 0; i < j.at(key).size(); ++i) {
        c.terms.push_back(read_army_condition(j.at(key).at(i), where + "." + key + "[" + std::to_string(i) + "]"));
    }
    return c;
}

Json write_army_condition(const ArmyCondition& c) {
    switch (c.kind) {
        case ArmyCondition::Kind::Count: {
            Json j = {{"count", c.count}};
            for (const auto& [test, key] : kCountTests) {
                if (test == c.test) j[key] = c.value;
            }
            return j;
        }
        case ArmyCondition::Kind::Not:
            return {{"not", write_army_condition(c.terms.front())}};
        case ArmyCondition::Kind::All:
        case ArmyCondition::Kind::Any: {
            Json terms = Json::array();
            for (const ArmyCondition& t : c.terms) terms.push_back(write_army_condition(t));
            return {{c.kind == ArmyCondition::Kind::All ? "all" : "any", terms}};
        }
    }
    return {};
}

constexpr std::pair<CapStep::Op, const char*> kCapOps[] = {
    {CapStep::Op::Set, "set"}, {CapStep::Op::Increment, "increment"}, {CapStep::Op::Decrement, "decrement"}};

std::vector<CapStep> read_cap_steps(const Json& j, const char* key, const std::string& where) {
    std::vector<CapStep> out = list<CapStep>(j, key, where, true, [](const Json& s, const std::string& at) {
        check_keys(s, {"set", "increment", "decrement", "if", "per"}, at);
        CapStep step;
        int ops = 0;
        for (const auto& [op, name] : kCapOps) {
            if (!s.contains(name)) continue;
            step.op = op;
            step.value = integer(s, name, at);
            ++ops;
        }
        if (ops != 1) fail(at, "D-154: a step sets, increments or decrements");
        if (s.contains("if")) step.when = read_army_condition(s.at("if"), at + ".if");
        if (s.contains("per")) {
            const Json& r = s.at("per");
            const std::string rat = at + ".per";
            check_keys(r, {"count", "every", "times", "round_up"}, rat);
            step.per = CapRepeat{strings(r, "count", rat, true), integer(r, "every", rat), integer(r, "times", rat),
                                 flag(r, "round_up", rat)};
            if (step.per->every < 1 || step.op == CapStep::Op::Set) fail(rat, "D-154: a repeat is every 1 or more, not of a set");
        }
        return step;
    });
    if (out.empty() || out.front().op != CapStep::Op::Set || out.front().when || out.front().per) {
        fail(where, "D-154: a conditional cap starts with its plain value (\"set\")");
    }
    return out;
}

Json write_cap_steps(const std::vector<CapStep>& steps) {
    Json out = Json::array();
    for (const CapStep& step : steps) {
        Json j = Json::object();
        for (const auto& [op, name] : kCapOps) {
            if (op == step.op) j[name] = step.value;
        }
        if (step.when) j["if"] = write_army_condition(*step.when);
        if (step.per) {
            Json r = {{"count", step.per->count}, {"every", step.per->every}, {"times", step.per->times}};
            if (step.per->round_up) r["round_up"] = true;
            j["per"] = r;
        }
        out.push_back(j);
    }
    return out;
}

CategoryLimit read_category_limit(const Json& j, const std::string& where) {
    check_keys(j, {"category", "per", "incursion", "strike_force", "with_detachment", "unknown", "conditional",
                   "datasheets", "imported"},
               where);
    CategoryLimit l;
    l.category = str(j, "category", where);
    const std::string per = str(j, "per", where);
    if (per != "units" && per != "points") fail(where, "a limit is per \"units\" or \"points\"");
    l.per = per == "units" ? LimitPer::Units : LimitPer::Points;
    l.incursion = nullable_int(j, "incursion", where);
    l.strike_force = nullable_int(j, "strike_force", where);
    if (j.contains("with_detachment")) {
        const Json& w = j.at("with_detachment");
        if (!w.is_object() || w.empty()) fail(where, "'with_detachment' maps detachments to limits");
        for (auto it = w.begin(); it != w.end(); ++it) {
            const std::string at = where + ".with_detachment." + it.key();
            check_keys(it.value(), {"incursion", "strike_force"}, at);
            l.with_detachment.push_back(
                {it.key(), nullable_int(it.value(), "incursion", at), nullable_int(it.value(), "strike_force", at)});
        }
    }
    l.unknown = opt_str(j, "unknown", where);
    if (j.contains("conditional")) {  // M152 (D-154)
        const Json& c = j.at("conditional");
        const std::string at = where + ".conditional";
        check_keys(c, {"incursion", "strike_force"}, at);
        l.conditional = ConditionalCap{read_cap_steps(c, "incursion", at), read_cap_steps(c, "strike_force", at)};
        if (l.unknown || !l.with_detachment.empty() || l.incursion || l.strike_force) {
            fail(where, "D-154: a conditional limit has no plain caps, no detachment's and is not unknown");
        }
    }
    l.datasheets = strings(j, "datasheets", where, true);
    l.imported = integer(j, "imported", where);
    return l;
}

Json write_category_limit(const CategoryLimit& l) {
    Json j = {{"category", l.category},
              {"per", l.per == LimitPer::Units ? "units" : "points"},
              {"incursion", nullable(l.incursion)},
              {"strike_force", nullable(l.strike_force)}};
    if (!l.with_detachment.empty()) {
        Json w = Json::object();
        for (const DetachmentLimit& d : l.with_detachment) {
            w[d.detachment] = {{"incursion", nullable(d.incursion)}, {"strike_force", nullable(d.strike_force)}};
        }
        j["with_detachment"] = w;
    }
    put_opt(j, "unknown", l.unknown);
    if (l.conditional) {
        j["conditional"] = {{"incursion", write_cap_steps(l.conditional->incursion)},
                            {"strike_force", write_cap_steps(l.conditional->strike_force)}};
    }
    j["datasheets"] = l.datasheets;
    j["imported"] = l.imported;
    return j;
}

// M152 (D-154): an allies rule (Titanic Support, Freeblades, Dreadblades), typed by the fetch tool from Wahapedia.
RuleSource read_rule_source(const Json& j, const std::string& where) {
    RuleSource s{str(j, "rule", where), str(j, "source", where), str(j, "hash", where)};
    if (s.source.rfind("wahapedia:", 0) != 0 || s.hash.rfind("fnv1a64:", 0) != 0) {
        fail(where, "D-154: an allies rule's source is \"wahapedia:<id>\" with its text's \"fnv1a64:\" hash");
    }
    return s;
}

MusterRule read_ally_rule(const Json& r, const std::string& at) {
    check_keys(r, {"rule", "source", "hash", "allies", "swap"}, at);
    MusterRule m;
    m.source = read_rule_source(r, at);
    m.rule = m.source->rule;
    const Json& a = r.at("allies");
    const std::string aat = at + ".allies";
    check_keys(a, {"faction", "every_model", "options", "not_warlord", "no_enhancements"}, aat);
    AllyAllowance allies;
    allies.faction = str(a, "faction", aat);
    allies.every_model = str(a, "every_model", aat);
    allies.options = list<AllyOption>(a, "options", aat, true, [](const Json& o, const std::string& oat) {
        check_keys(o, {"keywords", "models"}, oat);
        AllyOption opt{strings(o, "keywords", oat, true), integer(o, "models", oat)};
        if (opt.models < 1) fail(oat, "D-154: an option allows one model or more");
        return opt;
    });
    if (allies.options.empty()) fail(aat, "D-154: an allies rule has an option");
    allies.not_warlord = flag(a, "not_warlord", aat);
    allies.no_enhancements = flag(a, "no_enhancements", aat);
    m.allies = std::move(allies);
    if (r.contains("swap")) m.swap = read_rule_source(r.at("swap"), at + ".swap");
    return m;
}

// The file's cross-references: every enhancement's detachments are the catalogue's, each detachment and enhancement
// named once.
void check_references(const Catalogue& c, const std::string& where) {
    std::set<std::string> detachments;
    for (const Detachment& d : c.detachments) {
        if (!detachments.insert(d.name).second) fail(where, "detachment '" + d.name + "' is listed twice");
    }
    for (const Enhancement& e : c.enhancements) {
        for (const std::string& d : e.detachments) {
            if (!detachments.contains(d)) fail(where, "enhancement '" + e.name + "' names no detachment '" + d + "'");
        }
    }
}

// ---- derived data (D-140) ----

using KeywordCache = std::map<std::string, DatasheetKeywords>;

const DatasheetKeywords& keywords_of(const std::filesystem::path& repo_root, const std::string& path,
                                     KeywordCache& cache) {
    if (const auto it = cache.find(path); it != cache.end()) return it->second;
    const Json j = read_json_file(repo_root / path);
    DatasheetKeywords k;
    k.name = str(j, "name", path);
    k.faction_keywords = strings(j, "faction_keywords", path, true);
    k.keywords = strings(j, "keywords", path, true);
    return cache.emplace(path, std::move(k)).first->second;
}

bool has(const std::vector<std::string>& keywords, std::string_view keyword) {
    return std::any_of(keywords.begin(), keywords.end(), [&](const std::string& k) { return iequals(k, keyword); });
}

void derive(Catalogue& c, const std::filesystem::path& repo_root, KeywordCache& cache) {
    c.derived = {};
    c.derived.loaded = true;
    if (c.library) return;
    std::map<std::string, int> counts;
    std::vector<std::string> first_seen;
    std::vector<std::string> ruled;  // M144 (D-146): a muster rule's army faction comes first (Towering Example's)
    for (const MusterRule& r : c.muster_rules) {
        if (!r.allies && !has(ruled, r.army_faction)) ruled.push_back(r.army_faction);  // M152: not an allies rule's
    }
    for (const CatalogueDatasheet& d : c.datasheets) {
        if (!d.path || c.derived.by_path.contains(*d.path)) continue;
        const DatasheetKeywords& k = keywords_of(repo_root, *d.path, cache);
        c.derived.by_path.emplace(*d.path, k);
        // 25.04: "Select one CHARACTER unit to be your Warlord's unit. This must be a unit that has the faction keyword
        // you chose as your army faction" (D-140: BSData hides the Warlord entry of a datasheet without one).
        if (!has(k.keywords, "Character") || warlord_rule(c, *d.path) == WarlordRule::Cannot) continue;
        std::vector<std::string> factions = k.faction_keywords;  // and the link's (M144, D-146)
        for (const std::string& f : d.faction_keywords) {
            if (!has(factions, f)) factions.push_back(f);
        }
        for (const std::string& f : factions) {
            if (counts[f]++ == 0) first_seen.push_back(f);
        }
    }
    std::stable_sort(first_seen.begin(), first_seen.end(), [&](const std::string& a, const std::string& b) {
        return counts.at(a) != counts.at(b) ? counts.at(a) > counts.at(b) : a < b;
    });
    for (std::string& f : first_seen) {
        if (!has(ruled, f)) ruled.push_back(std::move(f));
    }
    c.derived.army_faction_keywords = std::move(ruled);
}

}  // namespace

// ---- JSON ----

void to_json(Json& j, const BearerCondition& v) {
    switch (v.kind) {
        case BearerCondition::Kind::Keyword: j = {{"keyword", v.name}}; return;
        case BearerCondition::Kind::Datasheet: j = {{"datasheet", v.name}}; return;
        case BearerCondition::Kind::Model: j = {{"model", v.name}}; return;
        case BearerCondition::Kind::All:
        case BearerCondition::Kind::Any: {
            Json terms = Json::array();
            for (const BearerCondition& t : v.terms) terms.push_back(t);
            j = {{v.kind == BearerCondition::Kind::All ? "all" : "any", terms}};
            return;
        }
        case BearerCondition::Kind::Not: j = {{"not", v.terms.at(0)}}; return;
    }
}

void from_json(const Json& j, BearerCondition& v) { v = read_bearer(j, "bearer"); }

void to_json(Json& j, const Catalogue& v) {
    j = Json::object();
    j["kind"] = "vibehammer-catalogue";
    j["source"] = {{"repo", v.source.repo},
                   {"commit", v.source.commit},
                   {"catalogue", v.source.catalogue},
                   {"fetched", v.source.fetched},
                   {"note", v.source.note}};
    j["name"] = v.name;
    j["id"] = v.id;
    j["library"] = v.library;
    Json links = Json::array();
    for (const CatalogueLink& l : v.links) {
        links.push_back({{"name", l.name}, {"file", l.file}, {"import_root_entries", l.import_root_entries}});
    }
    j["links"] = links;
    Json sheets = Json::array();
    for (const CatalogueDatasheet& d : v.datasheets) {
        Json s = {{"name", d.name}, {"id", d.id}};
        put_opt(s, "path", d.path);
        put_opt(s, "via", d.via);
        put_opt(s, "excluded", d.excluded);
        put_opt(s, "error", d.error);
        put_list(s, "faction_keywords", d.faction_keywords);
        put_list(s, "keywords", d.keywords);
        sheets.push_back(s);
    }
    j["datasheets"] = sheets;
    if (v.library) return;  // D-139 section 1: a library has no roster data
    Json detachments = Json::array();
    for (const Detachment& d : v.detachments) detachments.push_back(write_detachment(d));
    j["detachments"] = detachments;
    Json enhancements = Json::array();
    for (const Enhancement& e : v.enhancements) enhancements.push_back(write_enhancement(e));
    j["enhancements"] = enhancements;
    Json warlord = Json::array();
    for (const WarlordEntry& w : v.warlord) {
        warlord.push_back(
            {{"datasheet", w.datasheet}, {"path", w.path}, {"rule", std::string(warlord_rule_name(w.rule))}, {"why", w.why}});
    }
    j["warlord"] = warlord;
    Json allies = Json::array();
    for (const CatalogueAlly& a : v.allies) allies.push_back({{"catalogue", a.catalogue}, {"datasheets", a.datasheets}});
    j["allies"] = allies;
    Json limits = Json::array();
    for (const CategoryLimit& l : v.category_limits) limits.push_back(write_category_limit(l));
    j["category_limits"] = limits;
    if (!v.army_rules.empty()) {  // M144 (D-146)
        Json rules = Json::array();
        for (const ArmyRule& r : v.army_rules) rules.push_back({{"name", r.name}, {"id", r.id}, {"text", r.text}});
        j["army_rules"] = rules;
    }
    if (!v.muster_rules.empty()) {
        Json rules = Json::array();
        const auto source = [](const RuleSource& x) {
            return Json{{"rule", x.rule}, {"source", x.source}, {"hash", x.hash}};
        };
        for (const MusterRule& r : v.muster_rules) {
            if (r.allies) {  // M152 (D-154)
                Json j2 = source(*r.source);
                const AllyAllowance& a = *r.allies;
                Json options = Json::array();
                for (const AllyOption& o : a.options) options.push_back({{"keywords", o.keywords}, {"models", o.models}});
                Json allowance = {{"faction", a.faction}, {"every_model", a.every_model}, {"options", options}};
                if (a.not_warlord) allowance["not_warlord"] = true;
                if (a.no_enhancements) allowance["no_enhancements"] = true;
                j2["allies"] = allowance;
                if (r.swap) j2["swap"] = source(*r.swap);
                rules.push_back(j2);
                continue;
            }
            rules.push_back({{"rule", r.rule},
                             {"army_faction", r.army_faction},
                             {"no_detachments", r.no_detachments},
                             {"warlord_without_character", r.warlord_without_character},
                             {"disposition", std::string(force_disposition_name(r.disposition))}});
        }
        j["muster_rules"] = rules;
    }
}

void from_json(const Json& j, Catalogue& v) { v = parse_catalogue(j); }

Catalogue parse_catalogue(const Json& j, const std::string& where) {
    check_keys(j, {"kind", "source", "name", "id", "library", "links", "datasheets", "detachments", "enhancements",
                   "warlord", "allies", "category_limits", "army_rules", "muster_rules"},
               where);
    if (str(j, "kind", where) != "vibehammer-catalogue") fail(where, "a catalogue file's kind is \"vibehammer-catalogue\"");
    Catalogue c;
    {
        const std::string at = where + ".source";
        const Json& s = need(j, "source", where);
        check_keys(s, {"repo", "commit", "catalogue", "fetched", "note"}, at);
        c.source = {str(s, "repo", at), str(s, "commit", at), str(s, "catalogue", at), str(s, "fetched", at),
                    str(s, "note", at)};
    }
    c.name = str(j, "name", where);
    c.id = str(j, "id", where);
    if (!need(j, "library", where).is_boolean()) fail(where, "field 'library' must be true or false");
    c.library = j.at("library").get<bool>();
    c.links = list<CatalogueLink>(j, "links", where, true, [](const Json& l, const std::string& w) {
        check_keys(l, {"name", "file", "import_root_entries"}, w);
        if (!need(l, "import_root_entries", w).is_boolean()) fail(w, "'import_root_entries' must be true or false");
        return CatalogueLink{str(l, "name", w), str(l, "file", w), l.at("import_root_entries").get<bool>()};
    });
    c.datasheets = list<CatalogueDatasheet>(j, "datasheets", where, true, [](const Json& d, const std::string& w) {
        check_keys(d, {"name", "id", "path", "via", "excluded", "error", "faction_keywords", "keywords"}, w);
        CatalogueDatasheet s{str(d, "name", w),         str(d, "id", w),          opt_str(d, "path", w),
                             opt_str(d, "via", w),      opt_str(d, "excluded", w), opt_str(d, "error", w),
                             strings(d, "faction_keywords", w, false), strings(d, "keywords", w, false)};
        if (!s.keywords.empty() && s.faction_keywords.empty()) fail(w, "D-154: a link's keywords come with its faction's");
        if (s.path.has_value() == (s.excluded.has_value() || s.error.has_value())) {
            fail(w, "D-137: an offered datasheet has a path, or is excluded or failed");
        }
        if (!s.faction_keywords.empty() && !s.path) fail(w, "D-146: only a converted datasheet has faction keywords");
        return s;
    });
    static constexpr const char* kRosterKeys[] = {"detachments", "enhancements", "warlord", "allies",
                                                  "category_limits"};
    for (const char* key : kRosterKeys) {
        if (j.contains(key) == c.library) {
            fail(where, std::string("D-139: a faction catalogue has '") + key + "' and a library has not");
        }
    }
    if (c.library) {
        if (j.contains("army_rules") || j.contains("muster_rules")) fail(where, "D-146: a library has no army rules");
        return c;
    }
    c.detachments = list<Detachment>(j, "detachments", where, true, read_detachment);
    c.enhancements = list<Enhancement>(j, "enhancements", where, true, read_enhancement);
    c.warlord = list<WarlordEntry>(j, "warlord", where, true, [](const Json& w, const std::string& at) {
        check_keys(w, {"datasheet", "path", "rule", "why"}, at);
        const std::string rule = str(w, "rule", at);
        if (rule != "must" && rule != "cannot") fail(at, "a Warlord rule is \"must\" or \"cannot\"");
        return WarlordEntry{str(w, "datasheet", at), str(w, "path", at),
                            rule == "must" ? WarlordRule::Must : WarlordRule::Cannot, str(w, "why", at)};
    });
    c.allies = list<CatalogueAlly>(j, "allies", where, true, [](const Json& a, const std::string& at) {
        check_keys(a, {"catalogue", "datasheets"}, at);
        return CatalogueAlly{str(a, "catalogue", at), integer(a, "datasheets", at)};
    });
    c.category_limits = list<CategoryLimit>(j, "category_limits", where, true, read_category_limit);
    c.army_rules = list<ArmyRule>(j, "army_rules", where, false, [](const Json& r, const std::string& at) {
        check_keys(r, {"name", "id", "text"}, at);
        return ArmyRule{str(r, "name", at), str(r, "id", at), str(r, "text", at)};
    });
    c.muster_rules = list<MusterRule>(j, "muster_rules", where, false, [](const Json& r, const std::string& at) {
        if (r.contains("allies")) return read_ally_rule(r, at);  // M152 (D-154)
        check_keys(r, {"rule", "army_faction", "no_detachments", "warlord_without_character", "disposition"}, at);
        MusterRule m;
        m.rule = str(r, "rule", at);
        m.army_faction = str(r, "army_faction", at);
        for (const char* key : {"no_detachments", "warlord_without_character"}) {
            if (!need(r, key, at).is_boolean()) fail(at, std::string("'") + key + "' must be true or false");
        }
        m.no_detachments = r.at("no_detachments").get<bool>();
        m.warlord_without_character = r.at("warlord_without_character").get<bool>();
        const std::optional<ForceDisposition> fd = force_disposition_from_name(str(r, "disposition", at));
        if (!fd) fail(at, "unknown force disposition '" + str(r, "disposition", at) + "'");
        m.disposition = *fd;
        // D-146: the one form read (Towering Example): every part of it.
        if (!m.no_detachments || !m.warlord_without_character) fail(at, "D-146: a muster rule is Towering Example's form");
        return m;
    });
    check_references(c, where);
    return c;
}

Catalogue load_catalogue(const std::filesystem::path& repo_root, const std::string& file) {
    KeywordCache cache;
    Catalogue c = parse_catalogue(read_json_file(repo_root / file), file);
    derive(c, repo_root, cache);
    return c;
}

std::vector<std::string> catalogue_files(const std::filesystem::path& repo_root) {
    std::vector<std::string> out;
    const std::filesystem::path dir = repo_root / "data/catalogues";
    if (!std::filesystem::is_directory(dir)) throw DataError("D-140: no folder " + dir.string());
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        if (e.is_regular_file() && e.path().extension() == ".json") {
            out.push_back("data/catalogues/" + e.path().filename().generic_string());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<Catalogue> load_catalogues(const std::filesystem::path& repo_root, bool factions_only) {
    KeywordCache cache;
    std::vector<Catalogue> out;
    for (const std::string& file : catalogue_files(repo_root)) {
        Catalogue c = parse_catalogue(read_json_file(repo_root / file), file);
        if (factions_only && c.library) continue;
        derive(c, repo_root, cache);
        out.push_back(std::move(c));
    }
    return out;
}

const Catalogue* find_catalogue(const std::vector<Catalogue>& catalogues, std::string_view name) {
    const auto it = std::find_if(catalogues.begin(), catalogues.end(), [&](const Catalogue& c) { return c.name == name; });
    return it == catalogues.end() ? nullptr : &*it;
}

// ---- Queries ----

const Detachment* find_detachment(const Catalogue& c, std::string_view name) {
    const auto it = std::find_if(c.detachments.begin(), c.detachments.end(),
                                 [&](const Detachment& d) { return d.name == name; });
    return it == c.detachments.end() ? nullptr : &*it;
}

const Enhancement* find_enhancement(const Catalogue& c, std::string_view name, std::string_view detachment) {
    const auto it = std::find_if(c.enhancements.begin(), c.enhancements.end(), [&](const Enhancement& e) {
        return e.name == name && (detachment.empty() || contains(e.detachments, detachment));
    });
    return it == c.enhancements.end() ? nullptr : &*it;
}

const CatalogueDatasheet* find_offered(const Catalogue& c, std::string_view name) {
    const auto it = std::find_if(c.datasheets.begin(), c.datasheets.end(),
                                 [&](const CatalogueDatasheet& d) { return d.name == name; });
    return it == c.datasheets.end() ? nullptr : &*it;
}

const std::vector<std::string>& army_faction_keywords(const Catalogue& c) { return c.derived.army_faction_keywords; }

const MusterRule* muster_rule(const Catalogue& c, std::string_view army_faction) {
    const auto it = std::find_if(c.muster_rules.begin(), c.muster_rules.end(), [&](const MusterRule& r) {
        return !r.allies && iequals(r.army_faction, army_faction);
    });
    return it == c.muster_rules.end() ? nullptr : &*it;
}

std::vector<const MusterRule*> ally_rules(const Catalogue& c) {
    std::vector<const MusterRule*> out;
    for (const MusterRule& r : c.muster_rules) {
        if (r.allies) out.push_back(&r);
    }
    return out;
}

std::vector<std::string> offered_keywords(const Catalogue& c, std::string_view unit_file, const Datasheet& sheet) {
    std::vector<std::string> out;
    const auto add = [&](const std::vector<std::string>& from) {
        for (const std::string& k : from) {
            if (std::none_of(out.begin(), out.end(), [&](const std::string& x) { return iequals(x, k); })) out.push_back(k);
        }
    };
    add(sheet.keywords);
    add(offered_faction_keywords(c, unit_file, sheet));
    if (const CatalogueDatasheet* d = offered_at(c, unit_file)) add(d->keywords);
    return out;
}

const CatalogueDatasheet* offered_at(const Catalogue& c, std::string_view unit_file) {
    const std::string path = unfrozen_path(canonical_unit_file(std::string(unit_file)));
    const auto it = std::find_if(c.datasheets.begin(), c.datasheets.end(),
                                 [&](const CatalogueDatasheet& d) { return d.path && unfrozen_path(*d.path) == path; });
    return it == c.datasheets.end() ? nullptr : &*it;
}

std::vector<std::string> offered_faction_keywords(const Catalogue& c, std::string_view unit_file, const Datasheet& sheet) {
    std::vector<std::string> out = sheet.faction_keywords;
    if (const CatalogueDatasheet* d = offered_at(c, unit_file)) {
        for (const std::string& f : d->faction_keywords) {
            if (!has(out, f)) out.push_back(f);
        }
    }
    return out;
}

std::vector<ForceDisposition> roster_dispositions(const Catalogue& c, std::string_view army_faction,
                                                  std::span<const std::string> detachments) {
    // M144 (D-146): Towering Example: "Your army has the Take and Hold force disposition."
    if (const MusterRule* r = muster_rule(c, army_faction)) return {r->disposition};
    return available_dispositions(c, detachments);
}

std::vector<ForceDisposition> available_dispositions(const Catalogue& c, std::span<const std::string> detachments) {
    std::vector<ForceDisposition> out;
    for (ForceDisposition fd : kForceDispositions) {
        const bool given = std::any_of(detachments.begin(), detachments.end(), [&](const std::string& name) {
            const Detachment* d = find_detachment(c, name);
            return d != nullptr && std::find(d->dispositions.begin(), d->dispositions.end(), fd) != d->dispositions.end();
        });
        if (given) out.push_back(fd);
    }
    return out;
}

std::optional<std::string> unit_availability_problem(const Catalogue& c, std::span<const std::string> detachments,
                                                     const CatalogueDatasheet& sheet) {
    if (!sheet.path) {
        return "25.04 (D-137): " + sheet.name + " is not available to " + c.name + ": " +
               (sheet.excluded ? "excluded (" + *sheet.excluded + ")" : "not converted (" + sheet.error.value_or("") + ")");
    }
    std::vector<std::string> only;  // the detachments it is available only with
    for (const Detachment& d : c.detachments) {
        if (contains(d.cannot_include, sheet.name) && chosen(detachments, d.name)) {
            return "25.04 (D-139): the " + d.name + " detachment cannot include " + sheet.name;
        }
        if (contains(d.only_with, sheet.name)) only.push_back(d.name);
    }
    if (only.empty() || std::any_of(only.begin(), only.end(), [&](const std::string& d) { return chosen(detachments, d); })) {
        return std::nullopt;
    }
    std::string names;
    for (std::size_t i = 0; i < only.size(); ++i) names += (i == 0 ? "" : " or ") + only[i];
    return "25.04 (D-139): " + sheet.name + " is available only with the " + names + " detachment";
}

std::vector<const CatalogueDatasheet*> available_units(const Catalogue& c, std::span<const std::string> detachments) {
    std::vector<const CatalogueDatasheet*> out;
    for (const CatalogueDatasheet& d : c.datasheets) {
        if (!unit_availability_problem(c, detachments, d)) out.push_back(&d);
    }
    return out;
}

std::optional<int> category_limit_cap(const CategoryLimit& limit, BattleSize size,
                                      std::span<const std::string> detachments) {
    for (const DetachmentLimit& d : limit.with_detachment) {
        if (chosen(detachments, d.detachment)) return size == BattleSize::Incursion ? d.incursion : d.strike_force;
    }
    return size == BattleSize::Incursion ? limit.incursion : limit.strike_force;
}

bool army_condition_holds(const ArmyCondition& condition, std::span<const std::string> army) {
    switch (condition.kind) {
        case ArmyCondition::Kind::Count: {
            const auto n = static_cast<int>(std::count_if(army.begin(), army.end(), [&](const std::string& name) {
                return contains(condition.count, name);
            }));
            switch (condition.test) {
                case CountTest::AtLeast: return n >= condition.value;
                case CountTest::AtMost: return n <= condition.value;
                case CountTest::LessThan: return n < condition.value;
                case CountTest::GreaterThan: return n > condition.value;
                case CountTest::EqualTo: return n == condition.value;
                case CountTest::NotEqualTo: return n != condition.value;
            }
            return false;
        }
        case ArmyCondition::Kind::All:
            return std::all_of(condition.terms.begin(), condition.terms.end(),
                               [&](const ArmyCondition& t) { return army_condition_holds(t, army); });
        case ArmyCondition::Kind::Any:
            return std::any_of(condition.terms.begin(), condition.terms.end(),
                               [&](const ArmyCondition& t) { return army_condition_holds(t, army); });
        case ArmyCondition::Kind::Not:
            return !army_condition_holds(condition.terms.front(), army);
    }
    return false;
}

std::optional<int> category_limit_cap(const CategoryLimit& limit, BattleSize size, std::span<const std::string> detachments,
                                      std::span<const std::string> army) {
    if (!limit.conditional) return category_limit_cap(limit, size, detachments);
    // M152 (D-154): BSData's modifiers in order on the constraint's value; a repeat counts the army's units.
    int cap = 0;
    for (const CapStep& step : size == BattleSize::Incursion ? limit.conditional->incursion : limit.conditional->strike_force) {
        if (step.when && !army_condition_holds(*step.when, army)) continue;
        int value = step.value;
        if (step.per) {
            const auto n = static_cast<int>(std::count_if(army.begin(), army.end(), [&](const std::string& name) {
                return contains(step.per->count, name);
            }));
            const int repeats = step.per->round_up ? (n + step.per->every - 1) / step.per->every : n / step.per->every;
            value *= repeats * step.per->times;
        }
        switch (step.op) {
            case CapStep::Op::Set: cap = value; break;
            case CapStep::Op::Increment: cap += value; break;
            case CapStep::Op::Decrement: cap -= value; break;
        }
    }
    if (cap < 0) return std::nullopt;  // BSData's -1: no maximum
    return cap;
}

std::vector<const Enhancement*> enhancements_of(const Catalogue& c, std::string_view detachment) {
    const std::string name(detachment);
    return enhancements_of(c, std::span<const std::string>(&name, 1));
}

std::vector<const Enhancement*> enhancements_of(const Catalogue& c, std::span<const std::string> detachments) {
    std::vector<const Enhancement*> out;
    for (const Enhancement& e : c.enhancements) {
        const bool of = std::any_of(e.detachments.begin(), e.detachments.end(),
                                    [&](const std::string& d) { return chosen(detachments, d); });
        if (of) out.push_back(&e);
    }
    return out;
}

BearerFacts bearer_facts(const Datasheet& sheet, std::string_view model_type) {
    BearerFacts f{sheet.name, std::string(model_type), sheet.keywords};
    f.keywords.insert(f.keywords.end(), sheet.faction_keywords.begin(), sheet.faction_keywords.end());
    return f;
}

bool bearer_allows(const BearerCondition& condition, const BearerFacts& facts) {
    switch (condition.kind) {
        case BearerCondition::Kind::Keyword:  // 02.05; app 02.01.01: the datasheet name acts as a keyword
            return has(facts.keywords, condition.name) || iequals(facts.datasheet, condition.name);
        case BearerCondition::Kind::Datasheet: return facts.datasheet == condition.name;
        case BearerCondition::Kind::Model: return facts.model_type == condition.name;
        case BearerCondition::Kind::All:
            return std::all_of(condition.terms.begin(), condition.terms.end(),
                               [&](const BearerCondition& t) { return bearer_allows(t, facts); });
        case BearerCondition::Kind::Any:
            return std::any_of(condition.terms.begin(), condition.terms.end(),
                               [&](const BearerCondition& t) { return bearer_allows(t, facts); });
        case BearerCondition::Kind::Not: return !bearer_allows(condition.terms.at(0), facts);
    }
    return false;
}

std::string bearer_text(const BearerCondition& condition) {
    switch (condition.kind) {
        case BearerCondition::Kind::Keyword: return condition.name;
        case BearerCondition::Kind::Datasheet: return condition.name + " (datasheet)";
        case BearerCondition::Kind::Model: return condition.name + " (model)";
        case BearerCondition::Kind::Not: return "not " + bearer_text(condition.terms.at(0));
        case BearerCondition::Kind::All:
        case BearerCondition::Kind::Any: {
            const char* joint = condition.kind == BearerCondition::Kind::All ? " and " : " or ";
            std::string out = "(";
            for (std::size_t i = 0; i < condition.terms.size(); ++i) {
                out += (i == 0 ? "" : joint) + bearer_text(condition.terms[i]);
            }
            return out + ")";
        }
    }
    return "";
}

std::optional<std::string> enhancement_bearer_problem(const Enhancement& e, const Datasheet& sheet,
                                                      std::string_view model_type) {
    if (!e.bearer || bearer_allows(*e.bearer, bearer_facts(sheet, model_type))) return std::nullopt;
    return "25.04 (D-139): " + e.name + " can be given only to " + bearer_text(*e.bearer) + "; the " +
           std::string(model_type) + " model of " + sheet.name + " is not";
}

std::vector<std::string> bodyguards_with(const Catalogue& c, std::span<const std::string> detachments,
                                         const Enhancement* enhancement, const Datasheet& leader) {
    const auto override_of = [&](const std::vector<AttachmentOverride>& list) -> const AttachmentOverride* {
        const auto it = std::find_if(list.begin(), list.end(),
                                     [&](const AttachmentOverride& a) { return a.leader == leader.name; });
        return it == list.end() ? nullptr : &*it;
    };
    if (enhancement != nullptr) {
        if (const AttachmentOverride* a = override_of(enhancement->attachments)) return a->bodyguards;
    }
    for (const std::string& name : detachments) {
        if (const Detachment* d = find_detachment(c, name)) {
            if (const AttachmentOverride* a = override_of(d->attachments)) return a->bodyguards;
        }
    }
    return leader.bodyguards;
}

WarlordRule warlord_rule(const Catalogue& c, std::string_view unit_file) {
    // M143 (D-145): a frozen copy is the datasheet it was copied from.
    const std::string path = unfrozen_path(canonical_unit_file(unit_file));
    const auto it = std::find_if(c.warlord.begin(), c.warlord.end(),
                                 [&](const WarlordEntry& w) { return unfrozen_path(w.path) == path; });
    return it == c.warlord.end() ? WarlordRule::May : it->rule;
}

std::string_view warlord_rule_name(WarlordRule rule) noexcept {
    switch (rule) {
        case WarlordRule::May: return "may";
        case WarlordRule::Must: return "must";
        case WarlordRule::Cannot: return "cannot";
    }
    return "may";
}

}  // namespace wh40k::core
