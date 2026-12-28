#include "core/model/unit_join.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>

#include "core/data/load_error.hpp"

namespace wh40k::core {

namespace {

using Json = nlohmann::json;

void only(const Json& j, std::initializer_list<const char*> keys, const std::string& where) {
    if (!j.is_object()) throw DataError(where + ": D-240: must be an object");
    for (const auto& kv : j.items()) {
        if (std::none_of(keys.begin(), keys.end(), [&kv](const char* k) { return kv.key() == k; })) {
            throw DataError(where + ": D-240: unknown key '" + kv.key() + "'");
        }
    }
}

std::vector<std::string> names(const Json& j, const char* key, const std::string& where) {
    if (!j.contains(key)) return {};
    const Json& v = j.at(key);
    if (!v.is_array() || v.empty() ||
        std::any_of(v.begin(), v.end(), [](const Json& x) { return !x.is_string() || x.get<std::string>().empty(); })) {
        throw DataError(where + ": D-240: \"" + key + "\" lists keywords (or datasheet names)");
    }
    return v.get<std::vector<std::string>>();
}

}  // namespace

UnitJoin parse_unit_join(const Json& j, const std::string& where) {
    only(j, {"units", "led_by", "one_of", "must"}, where);
    UnitJoin out;
    out.units = names(j, "units", where);
    out.led_by = names(j, "led_by", where);
    out.one_of = names(j, "one_of", where);
    if (out.units.empty() == out.led_by.empty()) {
        throw DataError(where + ": D-240: a unit joins one of the \"units\" or one \"led_by\" a unit, not both");
    }
    if (j.contains("must")) {
        if (j.at("must") != true) throw DataError(where + ": D-240: \"must\" is true or omitted");
        out.must = true;
    }
    return out;
}

LeaderLimit parse_leader_limit(const Json& j, const std::string& where) {
    only(j, {"up_to", "one_of"}, where);
    LeaderLimit out;
    if (!j.contains("up_to") || !j.at("up_to").is_number_integer() || j.at("up_to").get<std::int64_t>() < 2 ||
        j.at("up_to").get<std::int64_t>() > kMaxLeaderUnits) {
        throw DataError(where + ": D-240: \"up_to\" is a number of Leader units from 2 to 4 (24.22 allows one)");
    }
    out.up_to = j.at("up_to").get<int>();
    out.one_of = names(j, "one_of", where);
    return out;
}

Json unit_join_json(const UnitJoin& join) {
    Json j = Json::object();
    if (!join.units.empty()) j["units"] = join.units;
    if (!join.led_by.empty()) j["led_by"] = join.led_by;
    if (!join.one_of.empty()) j["one_of"] = join.one_of;
    if (join.must) j["must"] = true;
    return j;
}

Json leader_limit_json(const LeaderLimit& limit) {
    Json j{{"up_to", limit.up_to}};
    if (!limit.one_of.empty()) j["one_of"] = limit.one_of;
    return j;
}

}  // namespace wh40k::core
