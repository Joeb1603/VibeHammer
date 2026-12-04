// M123 (D-125): reading a primary mission card file and attaching it to a game (core/data/primary_cards.hpp).

#include "core/data/primary_cards.hpp"

#include <algorithm>
#include <string_view>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/serialization/json.hpp"

namespace wh40k::core {

namespace {

using Json = nlohmann::json;

[[noreturn]] void fail(const std::string& where, const std::string& what) {
    throw DataError(where + ": D-125: " + what);
}

ForceDisposition read_deck(const Json& j, const char* key, const std::string& where) {
    if (!j.contains(key) || !j.at(key).is_string()) fail(where, std::string("a card names its '") + key + "'");
    const std::optional<ForceDisposition> d = force_disposition_from_name(j.at(key).get<std::string>());
    if (!d) fail(where, "unknown force disposition " + j.at(key).dump());
    return *d;
}

}  // namespace

PrimaryCardFile parse_primary_card(const Json& j, Side side, const std::string& where) {
    if (!j.is_object()) fail(where, "a card file is an object");
    for (auto it = j.begin(); it != j.end(); ++it) {
        static constexpr std::string_view kKeys[] = {"kind", "rule", "source", "name", "deck", "opponent_deck",
                                                     "blocks", "rules", "actions"};
        if (std::find(std::begin(kKeys), std::end(kKeys), it.key()) == std::end(kKeys)) {
            fail(where, "unknown field '" + it.key() + "'");
        }
    }
    if (!j.contains("kind") || j.at("kind") != "vibehammer-primary-card") {
        fail(where, "a primary card file's kind is \"vibehammer-primary-card\"");
    }
    for (const char* key : {"rule", "source"}) {
        if (j.contains(key) && !j.at(key).is_string()) fail(where, std::string("field '") + key + "' must be a string");
    }
    PrimaryCardFile out;
    out.deck = read_deck(j, "deck", where);
    out.opponent_deck = read_deck(j, "opponent_deck", where);
    Json card = Json::object();
    for (const char* key : {"name", "blocks", "rules"}) {
        if (j.contains(key)) card[key] = j.at(key);
    }
    card["side"] = side;
    try {
        out.card = card.get<ScoringCard>();
    } catch (const DataError& e) {
        throw DataError(where + ": " + e.what());
    } catch (const nlohmann::json::exception& e) {
        fail(where, e.what());
    }
    if (out.card.name.empty()) fail(where, "a card has a name");
    if (j.contains("actions")) {
        if (!j.at("actions").is_array()) fail(where, "'actions' is a list of actions");
        for (const Json& a : j.at("actions")) {
            if (a.is_object() && a.contains("side")) fail(where, "a card's action is its player's: no 'side'");
            ActionDefinition def;
            try {
                def = a.get<ActionDefinition>();
            } catch (const DataError& e) {
                throw DataError(where + ": " + e.what());
            } catch (const nlohmann::json::exception& e) {
                fail(where, e.what());
            }
            def.side = side;
            out.actions.push_back(std::move(def));
        }
    }
    return out;
}

PrimaryCardFile load_primary_card(const std::filesystem::path& path, Side side) {
    return parse_primary_card(read_json_file(path), side, "primary card '" + path.generic_string() + "'");
}

void attach_primary_card(GameState& gs, const PrimaryCardFile& card) {
    if (!gs.mission) throw DataError("primary card '" + card.card.name + "': D-125: the game has no mission");
    gs.mission->cards.push_back(card.card);
    for (const ActionDefinition& a : card.actions) {
        // A mirror match: the same action on both players' cards is one action both can perform (own decision).
        const auto same = std::find_if(gs.actions.begin(), gs.actions.end(), [&a](const ActionDefinition& b) {
            ActionDefinition x = b;
            x.side = a.side;
            return x == a;
        });
        if (same != gs.actions.end() && same->side && same->side != a.side) {
            same->side.reset();
            continue;
        }
        gs.actions.push_back(a);
    }
}

}  // namespace wh40k::core
