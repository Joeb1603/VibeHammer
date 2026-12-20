#pragma once

// D-181 section 10 (the clarity batch, playtest item 10): one plain sentence for a rule, stratagem, ability or card,
// shown when the player hovers its name. The sentences are data, written once by hand (`data/summaries/`): the core
// stratagems' in core.json, each army rule's, detachment rule's, enhancement's and stratagem's record in
// rules/<catalogue>.json keyed by the record's file and its text's hash (a summary whose hash no longer matches the
// record's is stale and not shown). Weapon and core abilities read rules_help's words (D-037), mission cards
// card_summary's (D-161). Raylib- and ImGui-free (D-024): display only.

#include <filesystem>
#include <map>
#include <string>
#include <string_view>

#include "core/state/game_state.hpp"
#include "core/state/stratagems.hpp"

namespace wh40k::client {

class Summaries {
public:
    Summaries() = default;
    // Reads <data_root>/data/summaries/core.json and every rules/*.json there. A missing folder gives no summaries;
    // a malformed file throws (corrupt data).
    [[nodiscard]] static Summaries load(const std::filesystem::path& data_root);

    // A core stratagem's sentence, or a faction stratagem's by its record's hash; empty when there is none.
    [[nodiscard]] std::string stratagem(const core::GameState& state, core::Stratagem s) const;
    // A summary by a rule's text hash ("fnv1a64:..."); empty when there is none.
    [[nodiscard]] std::string by_hash(std::string_view hash) const;
    // The sentence for a name as the client shows it: a core stratagem ("Command Re-roll"), a rule of either side's
    // inventory ("Dark Pacts", "ABLATIVE CARAPACE"), a weapon ability ("[RAPID FIRE 1]", "Heavy"), a core ability
    // ("Feel No Pain 5+") or a mission card ("Engage on All Fronts"). A line like "+ Heavy: +1 to hit" or "Dark Pacts
    // (Lethal Hits)" is read by its name, before ':' or '('. Case is ignored. Empty when nothing matches.
    [[nodiscard]] std::string for_name(const core::GameState& state, std::string_view text) const;

    [[nodiscard]] const std::map<std::string, std::string>& core_stratagems() const { return core_; }
    [[nodiscard]] const std::map<std::string, std::string>& rules_by_hash() const { return rules_; }

private:
    std::map<std::string, std::string> core_;   // core stratagem name -> sentence
    std::map<std::string, std::string> rules_;  // record text hash -> sentence
};

// A name as for_name reads it: the leading "+ " / "- " and brackets gone, the part before ':' or " (", a trailing X
// ("1", "D3", "4+", "6\"") gone, lower case. "[RAPID FIRE 1]" -> "rapid fire"; "+ Heavy: +1 to hit" -> "heavy".
[[nodiscard]] std::string summary_key(std::string_view text);

}  // namespace wh40k::client
