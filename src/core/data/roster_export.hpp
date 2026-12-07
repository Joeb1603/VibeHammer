#pragma once

// M141 (D-143): a roster exported by BattleScribe or New Recruit, read into a typed tree. BattleScribe's roster schema
// (rosterSchema 2.03, which New Recruit writes too): a roster has forces, a force (of a catalogue) has selections, a
// selection has an entryId (the chain of BSData entry and link ids it was made from, joined by "::"), an optional
// entryGroupId, a number, a type (unit, model, upgrade), costs, categories and its own selections. Three containers:
// a .ros (the XML), a .rosz (a zip holding one .ros) and New Recruit's JSON export (the same schema in BSData's JSON
// form: an element's attributes as keys, its repeated children as an array under the container's name; D-143: assumed,
// not checked against a real export). Takes bytes, touches no file; strict on the structure it reads (a DataError),
// and it ignores what it doesn't read (profiles, rules, publications).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace wh40k::core {

struct RosterCost {  // a cost: "pts", "Detachment Points", ...
    std::string name;
    std::string type_id;
    double value = 0.0;
    friend bool operator==(const RosterCost&, const RosterCost&) = default;
};

struct RosterCategory {  // a category the selection has (its BSData category entry)
    std::string name;
    std::string entry_id;
    bool primary = false;
    friend bool operator==(const RosterCategory&, const RosterCategory&) = default;
};

struct RosterSelection {
    std::string id;              // the roster's own id of the selection
    std::string name;
    std::string entry_id;        // "linkId::entryId" (BattleScribe's chain); see entry_id_parts
    std::string entry_group_id;  // the selection entry group it was selected in ("" when none)
    std::string type;            // "unit", "model", "upgrade" (as written)
    int number = 1;              // BattleScribe: the total over its parent's number (D-143)
    std::vector<RosterCost> costs;
    std::vector<RosterCategory> categories;
    std::vector<RosterSelection> selections;
    friend bool operator==(const RosterSelection&, const RosterSelection&) = default;
};

struct RosterForce {
    std::string id;
    std::string name;            // "Army Roster"
    std::string entry_id;        // the force entry's id
    std::string catalogue_id;    // BSData's catalogue id (Catalogue::id)
    std::string catalogue_name;  // "Chaos - Chaos Space Marines"
    std::vector<RosterSelection> selections;
    std::vector<RosterForce> forces;  // forces within it
    friend bool operator==(const RosterForce&, const RosterForce&) = default;
};

enum class RosterFormat : std::uint8_t { Ros, Rosz, Json };
[[nodiscard]] std::string_view roster_format_name(RosterFormat f) noexcept;  // ".ros", ".rosz", "JSON"

struct RosterExport {
    RosterFormat format = RosterFormat::Ros;
    std::string name;
    std::string game_system_id;
    std::string generated_by;  // BattleScribe's battleScribeVersion, or New Recruit's generatedBy, when given
    std::vector<RosterCost> costs;
    std::vector<RosterForce> forces;
    friend bool operator==(const RosterExport&, const RosterExport&) = default;
};

// The roster from the JSON form ({"roster": {...}}: xml_to_json's output, or New Recruit's JSON). Throws DataError.
[[nodiscard]] RosterExport roster_from_json(const nlohmann::json& j, std::string_view where = "roster");
// Reads an export's bytes: a zip ("PK"), XML ('<') or JSON ('{'), told apart by their first bytes. Throws DataError on
// anything else, a zip without exactly one .ros, malformed XML, JSON or zip data, or a document that isn't a roster.
[[nodiscard]] RosterExport parse_roster_export(std::string_view bytes, std::string_view where = "roster");

// BattleScribe's entryId chain split at "::" ("a::b" -> {"a", "b"}); empty parts left out.
[[nodiscard]] std::vector<std::string> entry_id_parts(std::string_view entry_id);

}  // namespace wh40k::core
