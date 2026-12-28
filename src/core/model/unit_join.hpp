#pragma once

// M210 (D-240): two Declare Battle Formations rules of a datasheet, read from its records' muster parts (or a scenario's
// unit) and checked by attachment_problems (core/data/attachment.hpp):
// - a unit that joins another unit of the army and counts as part of it for the rest of the battle, its Starting Strength
//   increased (Loyal Protector's COMMAND SQUAD, LA1; the Necrons' retinues of a unit led by a CRYPTEK, LT13: one form,
//   D-210's ruling 4);
// - a bodyguard unit that more than one Leader unit can lead (Unit Composition, LA2).

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace wh40k::core {

// "join": {"units": [...], "led_by": [...], "one_of": [...], "must": true}: the unit joins one unit whose datasheet has
// one of the keywords `units` (its name counts, app 02.01.01), or, with `led_by`, a bodyguard unit led by a unit with one
// of those keywords ("one other unit ... being led by a CRYPTEK model"); at most one joined unit with one of the keywords
// `one_of` in each ("a maximum of one LOYAL PROTECTOR model", "cannot have both a TOMB CRAWLERS and a CRYPTOTHRALLS
// unit"). `must`: it joins one whenever it can, and otherwise takes no part in the battle ("does not take part in the
// battle and counts as having been destroyed").
struct UnitJoin {
    std::vector<std::string> units;
    std::vector<std::string> led_by;
    std::vector<std::string> one_of;
    bool must = false;
    friend bool operator==(const UnitJoin&, const UnitJoin&) = default;
};

// "leaders": {"up_to": N, "one_of": [...]}: up to N Leader units can be attached to the unit instead of one (24.22), at
// most one of them with one of the keywords `one_of` ("provided no more than one is a COMMAND SQUAD unit").
inline constexpr int kMaxLeaderUnits = 4;

struct LeaderLimit {
    int up_to = 2;
    std::vector<std::string> one_of;
    friend bool operator==(const LeaderLimit&, const LeaderLimit&) = default;
};

// Strict: throw DataError, prefixed with `where`, on anything else.
[[nodiscard]] UnitJoin parse_unit_join(const nlohmann::json& j, const std::string& where);
[[nodiscard]] LeaderLimit parse_leader_limit(const nlohmann::json& j, const std::string& where);
[[nodiscard]] nlohmann::json unit_join_json(const UnitJoin& join);
[[nodiscard]] nlohmann::json leader_limit_json(const LeaderLimit& limit);

}  // namespace wh40k::core
