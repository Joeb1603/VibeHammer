#pragma once

// M146 (D-148): where each record of a game's army rules attaches (D-147 section 4), computed once when the game is
// built (build_game_state), from the inventory's Record rules and the units as formed: an army rule to each unit (or
// attached part) whose datasheet links it, when the side's army faction is the record's and one of that datasheet's
// faction keywords (22.02); a datasheet ability to its datasheet's unit or part (19.04); a wargear ability to its
// bearers (22.04: a model-type entry's models of that type, a weapon entry's models that carry it); an enhancement to
// its model; a detachment rule to the army. A grant of a core ability or a keyword is written into the models then
// (Model::granted), with its source models (19.04).

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/data/datasheet.hpp"
#include "core/state/army_rules.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

struct GameState;

// One datasheet's models in a formed unit: the unit itself, or one attached part (19.01).
struct BuiltPart {
    UnitId unit;
    Side side = Side::A;
    std::string datasheet;  // its name (the inventory's `units`)
    std::vector<std::string> faction_keywords;
    std::vector<ModelId> models;
    std::vector<EntryAbility> entry_abilities;
    std::string unit_file;  // M168b (D-175): its datasheet file (a model a rule adds is of a model type there)
    // M181d (D-203): its datasheet's wargear (list building), for an option's non-weapon wargear's bearers
    std::vector<ModelWargear> wargear;
};

// Fills `rules.attachments` and the models' grants. Throws DataError when a Record rule's record is missing or stale.
void attach_records(GameState& state, ArmyRulesState& rules, const std::vector<BuiltPart>& parts);

// M168b (D-175): the grants (core abilities, keywords) of `unit`'s models brought in line with the attachments in play
// after they changed in play (Soul Link's abilities lent and given back, Horrors are Pink's datasheet switched, Split's
// models added): those of `dropped` records are taken out, then every attachment of the unit writes its own again, as
// attach_records writes them at the start (D-148).
void rewrite_unit_grants(GameState& state, UnitId unit, const std::vector<std::uint32_t>& dropped);

// M168b (D-175): the units and models the records attached can add in play, built once the records are attached
// (`state.army_rules` already `rules`): a UnitTemplate per side for each datasheet a "place_unit" step adds or a
// "use_datasheet" block switches to (resolved by `resolve`: its model types at their maximum with default wargear, the
// attachments its records would have), one per unit of the side a "place_unit" copy step's stratagem can target
// ("copy:<unit id>": its bodyguard part as it starts), and a ModelTemplate per unit holding an "add_models" step for each
// model type it adds (of the unit's datasheets); `next_unit` and `next_model` above every id in the game. A unit a
// "start_in_reserves" block holds starts in Strategic Reserves. Writes nothing when no record needs any of it.
void build_rule_templates(GameState& state, ArmyRulesState& rules, const std::vector<BuiltPart>& parts,
                          const std::function<Datasheet(const std::string&)>& resolve);

// M203 (D-233, GR1): the record a "grant": {"rule": name} block attaches: the army rule of that name, else the first
// datasheet ability (in `records`' order; own decision), else none.
[[nodiscard]] std::optional<std::size_t> granted_rule_index(const std::vector<RuleRecord>& records, const std::string& name);

// M168b (D-175): the units a "start_in_reserves" block with "uncounted" holds (Aerial Seeding): they, with the units
// embarked within them, count toward no limit on Strategic Reserves (20.01's 50%).
[[nodiscard]] std::vector<UnitId> uncounted_reserves(const ArmyRulesState& rules);

}  // namespace wh40k::core
