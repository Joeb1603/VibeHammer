#include "core/data/roster_export.hpp"

#include <cmath>
#include <cstddef>
#include <string>

#include "core/data/load_error.hpp"
#include "core/data/xml_reader.hpp"
#include "core/data/zip_reader.hpp"

namespace wh40k::core {

namespace {

using json = nlohmann::json;

[[noreturn]] void bad(std::string_view where, const std::string& what) {
    throw DataError(std::string(where) + ": " + what);
}

// An attribute as text: a string, or a number or bool in the JSON form.
std::string text_of(const json& j, const char* key) {
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) return {};
    if (it->is_string()) return it->get<std::string>();
    if (it->is_number_integer()) return std::to_string(it->get<long long>());
    if (it->is_number()) return it->dump();
    if (it->is_boolean()) return it->get<bool>() ? "true" : "false";
    return {};
}

double number_of(const json& j, const char* key, double fallback, std::string_view where) {
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) return fallback;
    if (it->is_number()) return it->get<double>();
    if (it->is_string()) {
        const std::string s = it->get<std::string>();
        try {
            std::size_t used = 0;
            const double v = std::stod(s, &used);
            if (used == s.size() && std::isfinite(v)) return v;
        } catch (const std::exception&) {
        }
    }
    bad(where, std::string("'") + key + "' is not a number");
}

// The items of a container: an array (BSData's JSON form), or an object holding the singular name (another JSON
// form of XML: {"selections": {"selection": [...]}}); absent: none.
std::vector<const json*> items(const json& j, const char* container, const char* item, std::string_view where) {
    std::vector<const json*> out;
    const auto it = j.find(container);
    if (it == j.end() || it->is_null()) return out;
    const json* list = &*it;
    if (list->is_object()) {
        const auto inner = list->find(item);
        if (inner == list->end()) {
            if (list->empty()) return out;
            bad(where, std::string("'") + container + "' holds no '" + item + "'");
        }
        list = &*inner;
        if (list->is_object()) {
            out.push_back(list);
            return out;
        }
    }
    if (!list->is_array()) bad(where, std::string("'") + container + "' is not a list");
    for (const json& x : *list) {
        if (!x.is_object()) bad(where, std::string("an item of '") + container + "' is not an element");
        out.push_back(&x);
    }
    return out;
}

std::vector<RosterCost> costs_of(const json& j, std::string_view where) {
    std::vector<RosterCost> out;
    for (const json* c : items(j, "costs", "cost", where)) {
        out.push_back(RosterCost{text_of(*c, "name"), text_of(*c, "typeId"), number_of(*c, "value", 0.0, where)});
    }
    return out;
}

RosterSelection selection_of(const json& j, std::string_view where, int depth) {
    if (depth > 64) bad(where, "selections nested too deep");
    RosterSelection s;
    s.id = text_of(j, "id");
    s.name = text_of(j, "name");
    s.entry_id = text_of(j, "entryId");
    s.entry_group_id = text_of(j, "entryGroupId");
    s.type = text_of(j, "type");
    const std::string here = std::string(where) + " > " + (s.name.empty() ? std::string("selection") : s.name);
    const double n = number_of(j, "number", 1.0, here);
    if (n < 0.0 || n > 100000.0 || n != std::floor(n)) bad(here, "'number' is not a count");
    s.number = static_cast<int>(n);
    if (s.entry_id.empty()) bad(here, "a selection without an entryId");
    s.costs = costs_of(j, here);
    for (const json* c : items(j, "categories", "category", here)) {
        s.categories.push_back(RosterCategory{text_of(*c, "name"), text_of(*c, "entryId"),
                                              text_of(*c, "primary") == "true"});
    }
    for (const json* c : items(j, "selections", "selection", here)) s.selections.push_back(selection_of(*c, here, depth + 1));
    return s;
}

RosterForce force_of(const json& j, std::string_view where, int depth) {
    if (depth > 8) bad(where, "forces nested too deep");
    RosterForce f;
    f.id = text_of(j, "id");
    f.name = text_of(j, "name");
    f.entry_id = text_of(j, "entryId");
    f.catalogue_id = text_of(j, "catalogueId");
    f.catalogue_name = text_of(j, "catalogueName");
    const std::string here = std::string(where) + " > " + (f.name.empty() ? std::string("force") : f.name);
    if (f.catalogue_id.empty()) bad(here, "a force without a catalogueId");
    for (const json* c : items(j, "selections", "selection", here)) f.selections.push_back(selection_of(*c, here, 0));
    for (const json* c : items(j, "forces", "force", here)) f.forces.push_back(force_of(*c, here, depth + 1));
    return f;
}

bool ends_with_ros(const std::string& name) {
    if (name.size() < 4) return false;
    std::string tail = name.substr(name.size() - 4);
    for (char& c : tail) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return tail == ".ros";
}

}  // namespace

std::string_view roster_format_name(RosterFormat f) noexcept {
    switch (f) {
        case RosterFormat::Ros: return ".ros";
        case RosterFormat::Rosz: return ".rosz";
        case RosterFormat::Json: return "JSON";
    }
    return "?";
}

RosterExport roster_from_json(const json& j, std::string_view where) {
    if (!j.is_object() || !j.contains("roster") || !j["roster"].is_object()) {
        bad(where, "not a BattleScribe or New Recruit roster (no 'roster' element)");
    }
    const json& r = j["roster"];
    RosterExport e;
    e.name = text_of(r, "name");
    e.game_system_id = text_of(r, "gameSystemId");
    e.generated_by = text_of(r, "generatedBy");
    if (e.generated_by.empty() && r.contains("battleScribeVersion")) {
        e.generated_by = "BattleScribe " + text_of(r, "battleScribeVersion");
    }
    e.costs = costs_of(r, where);
    for (const json* f : items(r, "forces", "force", where)) e.forces.push_back(force_of(*f, where, 0));
    if (e.forces.empty()) bad(where, "the roster has no force");
    return e;
}

RosterExport parse_roster_export(std::string_view bytes, std::string_view where) {
    std::size_t at = 0;
    if (bytes.substr(0, 3) == "\xEF\xBB\xBF") at = 3;
    while (at < bytes.size() && (bytes[at] == ' ' || bytes[at] == '\t' || bytes[at] == '\n' || bytes[at] == '\r')) ++at;
    if (bytes.substr(0, 2) == "PK") {
        const std::vector<ZipEntry> files = read_zip(bytes, where);
        const ZipEntry* ros = nullptr;
        int count = 0;
        for (const ZipEntry& z : files) {
            if (ends_with_ros(z.name)) {
                ros = &z;
                ++count;
            }
        }
        if (count == 0 && files.size() == 1) {
            ros = &files.front();
            count = 1;
        }
        if (count != 1) {
            bad(where, "a .rosz holds one .ros; this zip holds " + std::to_string(count) + " (D-143)");
        }
        RosterExport e = parse_roster_export(ros->data, std::string(where) + ": " + ros->name);
        if (e.format != RosterFormat::Ros) bad(where, "the zip's " + ros->name + " is not a .ros (XML)");
        e.format = RosterFormat::Rosz;
        return e;
    }
    if (at < bytes.size() && bytes[at] == '<') {
        RosterExport e = roster_from_json(xml_to_json(bytes, where), where);
        e.format = RosterFormat::Ros;
        return e;
    }
    if (at < bytes.size() && bytes[at] == '{') {
        json j = json::parse(bytes.begin(), bytes.end(), nullptr, false);
        if (j.is_discarded()) bad(where, "malformed JSON");
        RosterExport e = roster_from_json(j, where);
        e.format = RosterFormat::Json;
        return e;
    }
    bad(where, "not a roster export (.ros, .rosz or New Recruit's JSON, D-143)");
}

std::vector<std::string> entry_id_parts(std::string_view entry_id) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= entry_id.size()) {
        const std::size_t sep = entry_id.find("::", start);
        const std::size_t end = sep == std::string_view::npos ? entry_id.size() : sep;
        if (end > start) out.emplace_back(entry_id.substr(start, end - start));
        if (sep == std::string_view::npos) break;
        start = sep + 2;
    }
    return out;
}

}  // namespace wh40k::core
