// M127 (D-129): reading a secondary mission card file and attaching a deck to a game (core/data/secondary_cards.hpp).

#include "core/data/secondary_cards.hpp"

#include <algorithm>
#include <string_view>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/serialization/json.hpp"

namespace wh40k::core {

namespace {

using Json = nlohmann::json;

[[noreturn]] void fail(const std::string& where, const std::string& what) {
    throw DataError(where + ": D-129: " + what);
}

}  // namespace

SecondaryCardFile parse_secondary_card(const Json& j, const std::string& where) {
    if (!j.is_object()) fail(where, "a card file is an object");
    for (auto it = j.begin(); it != j.end(); ++it) {
        static constexpr std::string_view kKeys[] = {"kind", "rule", "source", "name", "fixed",
                                                     "tactical", "when_drawn", "rules", "actions"};
        if (std::find(std::begin(kKeys), std::end(kKeys), it.key()) == std::end(kKeys)) {
            fail(where, "unknown field '" + it.key() + "'");
        }
    }
    if (!j.contains("kind") || j.at("kind") != "vibehammer-secondary-card") {
        fail(where, "a secondary card file's kind is \"vibehammer-secondary-card\"");
    }
    for (const char* key : {"rule", "source"}) {
        if (j.contains(key) && !j.at(key).is_string()) fail(where, std::string("field '") + key + "' must be a string");
    }
    SecondaryCardFile out;
    Json card = Json::object();
    for (const char* key : {"name", "fixed", "tactical", "when_drawn", "rules"}) {
        if (j.contains(key)) card[key] = j.at(key);
    }
    try {
        out.card = card.get<SecondaryCard>();
    } catch (const DataError& e) {
        throw DataError(where + ": " + e.what());
    } catch (const nlohmann::json::exception& e) {
        fail(where, e.what());
    }
    if (j.contains("actions")) {
        if (!j.at("actions").is_array()) fail(where, "'actions' is a list of actions");
        for (const Json& a : j.at("actions")) {
            if (a.is_object() && (a.contains("side") || a.contains("secondary"))) {
                fail(where, "a card's action is its player's: no 'side' or 'secondary'");
            }
            ActionDefinition def;
            try {
                def = a.get<ActionDefinition>();
            } catch (const DataError& e) {
                throw DataError(where + ": " + e.what());
            } catch (const nlohmann::json::exception& e) {
                fail(where, e.what());
            }
            def.secondary = out.card.name;
            out.actions.push_back(std::move(def));
        }
    }
    return out;
}

SecondaryCardFile load_secondary_card(const std::filesystem::path& path) {
    return parse_secondary_card(read_json_file(path), "secondary card '" + path.generic_string() + "'");
}

void attach_secondary_deck(GameState& gs, const std::vector<SecondaryCardFile>& cards) {
    if (!gs.mission) throw DataError("secondary deck: D-129: the game has no mission");
    if (gs.mission->secondaries) throw DataError("secondary deck: D-129: the game already has a secondary deck");
    Secondaries s;
    for (const SecondaryCardFile& c : cards) {
        s.deck.push_back(c.card);
        for (const ActionDefinition& a : c.actions) gs.actions.push_back(a);
    }
    gs.mission->secondaries = std::move(s);
}

}  // namespace wh40k::core
