#pragma once

// The cards of record files as the client words them (M183, D-209; M211b, D-244), for the tests that read a card against
// its source text. Client tests only (wh40k_client_logic).

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/rules/record_effects.hpp"
#include "core/state/stratagems.hpp"
#include "stratagem_picks.hpp"
#include "support/army_rules_helpers.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

namespace wh40k::test {

// Every card of the named record files (paths under data/rules/), one game for all, keyed by the file's path: a
// stratagem's WHEN, TARGET and EFFECT, a rule's cards each as WHEN | WHO | EFFECT.
inline std::map<std::string, std::string> cards_of(const std::vector<std::string>& files) {
    using namespace wh40k::core;
    using namespace wh40k::client;
    using Json = nlohmann::json;
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    for (const std::string& file : files) {
        const std::filesystem::path f = repo_root() / "data/rules" / file;
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        InventoryRule rule{r.key, "card:" + file, r.hash, {}, RuleStatus::Record, "D-148: by its record"};
        scenario["army_rules"]["A"]["rules"].push_back(Json(rule));
        scenario["army_rules"]["records"].push_back(r.json);
    }
    const GameState gs = build(scenario);
    std::map<std::string, std::string> out;
    for (std::uint32_t r = 0; r < gs.army_rules->records.size(); ++r) {
        const std::string name = record_name(gs, r);
        if (name.rfind("card:", 0) != 0) continue;
        const RuleRecord& record = gs.army_rules->records[r];
        std::string& all = out[name.substr(5)];
        if (record.stratagem) {
            const std::optional<StratagemCard> sc = stratagem_card(gs, record_stratagem(r));
            if (sc) all += sc->when + " | " + sc->target + " | " + sc->effect + "\n";
            continue;
        }
        if (!record.json.contains("effects")) continue;
        for (std::uint32_t e = 0; e < record.json.at("effects").size(); ++e) {
            const RuleCard card = rule_card(gs, r, e);
            all += card.when + " | " + card.who + " | " + card.effect + "\n";
        }
    }
    return out;
}

}  // namespace wh40k::test
