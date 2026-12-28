#pragma once

// M146 (D-148): small battles with army rules on, for the record tests: a 60"x44" scenario of the units given (side A
// Chaos Space Marines, side B Tyranids, each unit in a row at the front of its zone), the stock Strike Force lists'
// inventories added (add_army_rules: their rules, the records of those applied), test-only records added beside them,
// and helpers to place models and read an attack's profile.

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/attacks.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "test_helpers.hpp"

namespace wh40k::test {

inline const std::vector<core::Faction>& stock_factions() {
    static const std::vector<core::Faction> f = core::load_factions(repo_root());
    return f;
}

inline const core::DatasheetResolver& stock_resolver() {
    static const core::DatasheetResolver r = core::caching_datasheet_resolver(repo_root());
    return r;
}

inline const core::ArmyList& stock_list(const std::string& file) {
    static std::map<std::string, core::ArmyList> lists;
    auto it = lists.find(file);
    if (it == lists.end()) it = lists.emplace(file, core::load_army(repo_root() / file)).first;
    return it->second;
}

inline const core::ArmyList& csm_strike_force() { return stock_list("data/armies/chaos_space_marines_strike_force.json"); }
inline const core::ArmyList& tyranids_strike_force() { return stock_list("data/armies/tyranids_strike_force.json"); }

struct ModelsJson {
    std::string type;
    int count = 1;
    std::vector<std::string> weapons;
};

// A scenario unit: its file under data/units/, its models, a row at the front of its zone at `centre_x_in`.
inline nlohmann::json unit_json(const std::string& file, const std::vector<ModelsJson>& models, float centre_x_in) {
    nlohmann::json ms = nlohmann::json::array();
    for (const ModelsJson& m : models) ms.push_back({{"type", m.type}, {"count", m.count}, {"weapons", m.weapons}});
    return {{"unit_file", "data/units/" + file},
            {"models", ms},
            {"formation", {{"ranks", 2}, {"gap_in", 0}, {"centre_x_in", centre_x_in}, {"anchor", "zone_front"}}}};
}

inline nlohmann::json small_battle(const std::vector<nlohmann::json>& a, const std::vector<nlohmann::json>& b) {
    return {{"name", "M146 test battle"},
            {"battlefield", {{"width_in", 60}, {"depth_in", 44}}},
            {"battle_rounds", 5},
            {"first_turn", "A"},
            {"sides",
             {{"A", {{"name", "Chaos Space Marines"}, {"deployment_zone", {{"edge", "south"}, {"depth_in", 12}}}, {"units", a}}},
              {"B", {{"name", "Tyranids"}, {"deployment_zone", {{"edge", "north"}, {"depth_in", 12}}}, {"units", b}}}}}};
}

// The stock Strike Force lists' army rules (CSM side A, Tyranids side B, or the lists given) added to `scenario`.
inline nlohmann::json with_stock_rules(nlohmann::json scenario, const core::ArmyList& a = csm_strike_force(),
                                       const core::ArmyList& b = tyranids_strike_force()) {
    core::add_army_rules(scenario, a, b, stock_factions(), stock_resolver());
    return scenario;
}

// M148 (D-150): the stock lists' rules M148 applies by their records (triggered rules).
inline const std::vector<std::string>& m148_rule_names() {
    static const std::vector<std::string> names{"Dark Pacts",         "Focus of Hatred",    "Empyric Wellspring",
                                                "Chance for Glory",   "Despoilers",         "Eye of Abaddon",
                                                "Warmaster's Gift",   "Shadow in the Warp", "Death Scream",
                                                "Resilient Organism", "Adaptive Biology"};
    return names;
}

// M149 (D-151): the stock lists' rules M149 applies by their records (stratagems and 15.01.01's cost changes).
inline const std::vector<std::string>& m149_rule_names() {
    static const std::vector<std::string> names{
        "LET THE GALAXY BURN", "CONTEMPTUOUS DISREGARD", "ENDLESS IRE",        "INFERNAL VIGOUR",
        "FLESHY CURSE",        "WREATHED IN WARPFLAME",  "ADRENAL SURGE",      "RAPID REGENERATION",
        "ENDLESS SWARM",       "Lord of Chaos",          "Will of the Hive Mind"};
    return names;
}

// M150 (D-152): the stock lists' rules M150 applies by their records (moves out of sequence, Fights First granted).
// Eager for Vengeance and Alien Cunning are enhancements no stock list takes (a test takes them).
inline const std::vector<std::string>& m150_rule_names() {
    static const std::vector<std::string> names{"Skulking Horrors", "MILLENNIA OF EXPERIENCE", "BRINGERS OF DESPAIR",
                                                "OVERRUN"};
    return names;
}

// M151 (D-153): the stock lists' rules M151 applies by their records (the long tail): Hyper Adaptations' choice at the
// start of the first battle round, its stratagem and the others.
inline const std::vector<std::string>& m151_rule_names() {
    static const std::vector<std::string> names{"Hyper Adaptions", "PREDATORY IMPERATIVE", "DEATH FRENZY", "BLACK CRUSADE",
                                                "Damaged: 1-5 Wounds Remaining"};
    return names;
}

// M168 (D-174, Codex on PR 125): the rules M168 applies by its 40 new records (the long tail, part 1). The replays of
// M162-M167 build their games from the stock lists' rules, among them some of these (Eye of the Gods in Pactbound
// Zealots, the Norn Assimilator's Singular Purpose, ...): their generators leave these out (without_records), so each
// file stays byte for byte the game it recorded.
inline const std::vector<std::string>& m168_rule_names() {
    static const std::vector<std::string> names{
        // Chaos Space Marines (19)
        "BRUTAL ATTRITION", "Brutal Example", "Creations of Bile", "Crown of Worms", "DETONATOR", "Executioner",
        "Exploding Horrors", "EYE OF THE GODS", "GLUT OF SOULS", "Horrible Fascination (Psychic)", "Malign Sacrifice",
        "Masters of Misdirection", "Mutated Bodyguard", "Raider's Due", "SELFLESS DEMISE", "SPECIMENS FOR THE SPIDER",
        "Tally of Pestilence", "TO THE FAVOURED THE SPOILS", "Unrestrained Terror (Aura)",
        // Tyranids (21 files; Protean Purpose's army rule and its detachment's share the name)
        "ABLATIVE CARAPACE", "Biophagic Flow (Aura)", "BROODGUARD IMPULSE", "CORROSIVE VISCERA", "Hunting Grounds",
        "IRRESISTIBLE WILL", "Keywords", "Leader-beasts", "Neurocytes", "Null Nodules", "Paroxysm (Psychic)",
        "PRESERVATION IMPERATIVE", "Protean Purpose", "RECLAIM BIOMASS", "Regenerating Monstrosity", "Singular Purpose",
        "Swallow Whole", "SWARMING ASSAULT", "Terror from the Deep", "Vanguard Prime"};
    return names;
}

// M168b (D-175): the rules M168b applies by its 32 new records (the long tail, part 2). The replays of M162-M167 build
// their games from detachments among whose rules are some of these (Mortal Thralls in Chaos Cult, Unending Waves in
// Unending Swarm, ...): their generators leave these out as well as M168's (later_rule_names), so each file stays byte
// for byte the game it recorded.
inline const std::vector<std::string>& m168b_rule_names() {
    static const std::vector<std::string> names{
        // Chaos Space Marines (17 names; Split is the Pink and the Blue Horrors')
        "Chirurgeon", "Delightful Agonies", "Falsehood", "Flying Horror", "Formless Horror", "Fortification",
        "Guns Blazing", "Horrors are Pink. Horrors are Blue. Where once there was one, now there are two.",
        "Malign Cover", "MERCILESS PURSUIT", "MORTAL THRALLS", "SCREAMING DESCENT", "Shadow Form", "Siege Shield",
        "Slashing Dive", "Soul Link", "Split",
        // Tyranids (14)
        "Aerial Seeding", "CATALYTIC BIOFORTIFICATION", "Floating Death", "IMPERATIVE DOMINANCE", "Parasitic Infection",
        "Psychostatic Disruption (Aura)", "REPLENISHING SWARMS", "Seed Mucolids", "Seed Spore Mines", "Spore Mine Cysts",
        "Surprise Assault", "SYNAPTIC GOADING", "TUNNEL NETWORK", "UNENDING WAVES"};
    return names;
}

// The rules applied after M167 (M168's and M168b's), left out of the M162-M167 replays' games.
inline std::vector<std::string> later_rule_names() {
    std::vector<std::string> names = m168_rule_names();
    names.insert(names.end(), m168b_rule_names().begin(), m168b_rule_names().end());
    return names;
}

// M208 (D-238): the names of the rules M208 applies by its 33 records (batch 4.5's last detachment rules, stratagems,
// enhancements and datasheet abilities), left out of m207_orders.json's game by its generator, as M168's above.
inline const std::vector<std::string>& m208_rule_names() {
    static const std::vector<std::string> names{
        "Airborne Insertion", "Artillery Support", "Bold Leadership", "Ceaseless Cannonade", "COURAGEOUS DIVERSION",
        "Death Mask of Ollanius", "Designated Targets", "Embarking", "ENGINE OF WRATH", "FIELDS OF FIRE",
        "Fiery Vengeance", "Final Duty", "Fire Zone Purge", "FURIOUS FUSILLADE", "Guerrilla Honours",
        "HASTY EXTRACTION", "IMPOSING ARRIVAL", "Jungle Fighters", "Keywords", "Master Manoeuvrist", "MINEFIELD",
        "MOVE OUT", "Remorseless Barrage", "SCOUTING OUTRIDERS", "Servo-sentry", "Smoke Grenades",
        "STALWART PROTECTOR", "SUMP-SMOG SCREEN", "Tough to Kill", "Tripwires", "Vanguard Honours"};
    return names;
}

// M209 (D-239): the names of the rules M209 applies by its records (the hulls' and the wargear's), left out of the games of
// m207_orders.json and m208_hasty_extraction.json by their generators (its Leman Russ Commander's "Orders" line shares its
// name with M207's records and is in neither game).
inline const std::vector<std::string>& m209_rule_names() {
    static const std::vector<std::string> names{
        "Alchemyk Counteragents", "Armour Obliteration", "Armoured Spearhead", "Banehammer", "Close-quarters Warfare",
        "Close-range Titan Killer", "Concussive Wave", "Damaged: 1-4 Wounds Remaining", "Damaged: 1-8 Wounds Remaining",
        "Death Befitting An Officer", "Death Korps of Krieg Medi-pack", "Earthshaker Rounds", "Flak Battery",
        "Flush Them Out", "Furious Barrage", "Gung-ho Executioners", "Line-breaker", "Medi-pack", "Melta mine",
        "Mobile Command Vehicle", "Mount Up!", "Rapid Deployment", "Regimental Standard", "Remote mine",
        "Rolling Fortress", "Slabshield", "Suppression Bombardment", "Tank-killer", "Titan-killer", "Transport Support",
        "Tremor Quake", "Urban Warfare", "Vox-caster", "Vox-net", "Withering Hail"};
    return names;
}

// M210 (D-240): the names of the rules M210 applies by its records (the long tail), left out of the games of
// m207_orders.json, m208_hasty_extraction.json and m209_tremor_quake.json by their generators.
inline const std::vector<std::string>& m210_rule_names() {
    static const std::vector<std::string> names{"CALLOUS SACRIFICE", "Deathstrike Missile", "Loyal Protector",
                                                "Unit Composition"};
    return names;
}

// M148 (D-150): `scenario`'s army rules with the rules named listed as not applied and their records left out (as before
// the milestone that applies them), so an earlier milestone's tests of its own rules play as they did.
inline nlohmann::json without_records(nlohmann::json scenario, const std::vector<std::string>& names) {
    core::ArmyRulesState rules = scenario.at("army_rules").get<core::ArmyRulesState>();
    std::vector<core::RuleKey> dropped;
    for (core::SideInventory& side : rules.sides) {
        for (core::InventoryRule& r : side.rules) {
            if ((r.status != core::RuleStatus::Record && r.status != core::RuleStatus::HandWritten) ||
                std::find(names.begin(), names.end(), r.name) == names.end()) {
                continue;
            }
            r.status = core::RuleStatus::NotApplied;
            r.reason = "D-147: no record yet";
            dropped.push_back(r.key);
        }
    }
    std::erase_if(rules.records, [&dropped](const core::RuleRecord& r) {
        return std::any_of(dropped.begin(), dropped.end(), [&r](const core::RuleKey& k) { return core::record_is_for(r, k); });
    });
    scenario["army_rules"] = rules;
    return scenario;
}

// M148 (D-150): the stock lists' rules as M147 applied them (M148's triggered rules left out), for M147's tests of its
// re-rolls, whose flows the new windows (a Dark Pact on selection, the focus of hatred's re-roll, Shadow in the Warp in
// each Command phase) would interleave. M149 (D-151): M149's stratagems and cost changes left out too (their windows,
// a 0CP use with Will of the Hive Mind, would interleave as well). M150 (D-152): and M150's (Skulking Horrors' window
// after a move). M151 (D-153): and M151's (Hyper Adaptations' choice at the start of the first battle round).
inline nlohmann::json with_m147_rules(nlohmann::json scenario, const core::ArmyList& a = csm_strike_force(),
                                      const core::ArmyList& b = tyranids_strike_force()) {
    std::vector<std::string> names = m148_rule_names();
    names.insert(names.end(), m149_rule_names().begin(), m149_rule_names().end());
    names.insert(names.end(), m150_rule_names().begin(), m150_rule_names().end());
    names.insert(names.end(), m151_rule_names().begin(), m151_rule_names().end());  // M151 (D-153)
    return without_records(with_stock_rules(std::move(scenario), a, b), names);
}

// A list whose unit `index` takes the enhancement `name` (25.04), so its inventory lists it (an enhancement is listed
// when the list takes it; the record attaches to the scenario's model that has it).
inline core::ArmyList taking(core::ArmyList list, std::size_t index, const std::string& name, const std::string& model) {
    list.units.at(index).enhancement = core::ArmyEnhancement{name, std::nullopt, model};
    return list;
}

// A test-only record (tests/data/rules/<name>.json) added to `scenario`'s army rules as applied for `side`, attached to
// the units of the datasheets `units` (a datasheet or wargear ability) or the army (none).
inline core::RuleRecord test_record(const std::string& name) {
    return core::parse_rule_record(core::read_json_file(repo_root() / "tests/data/rules" / (name + ".json")), name);
}

inline void add_test_record(nlohmann::json& scenario, core::Side side, const std::string& name,
                            const std::vector<std::string>& units) {
    const core::RuleRecord r = test_record(name);
    core::InventoryRule rule{r.key, name, r.hash, units, core::RuleStatus::Record, "D-148: by its record"};
    nlohmann::json& rules = scenario["army_rules"];
    rules[side == core::Side::A ? "A" : "B"]["rules"].push_back(nlohmann::json(rule));
    if (!rules.contains("records")) rules["records"] = nlohmann::json::array();
    rules["records"].push_back(r.json);
}

inline core::GameState build(const nlohmann::json& scenario) {
    return core::build_game_state(scenario, stock_resolver());
}

// The first unit with a model of that type (side `side`).
inline core::Unit& unit_with(core::GameState& gs, core::Side side, const std::string& type) {
    for (core::Unit& u : gs.units) {
        if (u.side != side) continue;
        for (const core::Model& m : u.models) {
            if (m.type_name == type) return u;
        }
    }
    throw std::logic_error("no unit with a " + type);
}

inline core::Model& model_of(core::Unit& u, const std::string& type) {
    for (core::Model& m : u.models) {
        if (m.type_name == type) return m;
    }
    throw std::logic_error("no " + type + " in " + u.name);
}

// The unit's models in ranks of five along x from (x_in, y_in), each 0.5" from the next (edge to edge, so in
// coherency, 03.03); the later ranks toward -y (`rank_dir` -1) or +y (+1).
inline void row_at(core::Unit& u, float x_in, float y_in, int rank_dir = -1) {
    float widest = 0.0f;
    for (const core::Model& m : u.models) widest = std::max(widest, m.base.diameter_mm);
    const float step = widest + in(0.5f);
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        core::Model& m = u.models[i];
        const float r = m.base.diameter_mm / 2.0f;
        const float x = in(x_in) + r + static_cast<float>(i % 5) * step;
        const float y = in(y_in) + static_cast<float>(rank_dir) * static_cast<float>(i / 5) * step;
        m.position = core::Position{x, y, 0.0f};
    }
}

// The unit's models in a row below `anchor`, its first model's edge `gap_in` from the anchor's (round bases).
inline void row_below(core::Unit& u, const core::Model& anchor, float gap_in) {
    const float r = u.models.front().base.diameter_mm / 2.0f;
    const float y = anchor.position.y - anchor.base.diameter_mm / 2.0f - in(gap_in) - r;
    const float x = anchor.position.x - r;
    row_at(u, core::mm_to_inches(x), core::mm_to_inches(y));
}

inline std::size_t weapon_index(const core::Model& m, const std::string& name) {
    for (std::size_t i = 0; i < m.weapons.size(); ++i) {
        if (m.weapons[i].name == name) return i;
    }
    throw std::logic_error("no weapon " + name);
}

inline const core::WeaponProfile& weapon_of(const core::Model& m, const std::string& name) {
    return m.weapons[weapon_index(m, name)].profiles.front();
}

// The profile of one model's attacks with `weapon` at `target`, as its batch is gathered (04.03).
inline core::AttackProfile attack_profile(const core::GameState& gs, const core::Model& m, const std::string& weapon,
                                          const core::Unit& target, core::AttackContext context,
                                          void (*edit)(core::WeaponSelection&) = nullptr) {
    core::WeaponSelection sel = core::select_weapon_target(gs, m.id, weapon_index(m, weapon), 0, target.id);
    if (edit != nullptr) edit(sel);
    const std::vector<core::WeaponSelection> sels{sel};
    return core::gather_attack_batches(gs, sels, context).at(0).profile;
}

}  // namespace wh40k::test
