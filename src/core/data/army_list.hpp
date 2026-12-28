#pragma once

// D-079 part 2 (M72): army lists for custom battles. A list holds units of one faction's datasheets with their model
// counts and loadouts (02.06, 02.07); its points are computed from the BSData list data (D-079 part 1), never stored.
// army_problems applies the list rules agreed with the user (PLAN.md, "Custom battles"); custom_battle_scenario turns
// two lists into a rosters-style scenario (44"x60" portrait, Incursion, D-076's points result) for build_game_state,
// with formations from the auto-layout (zone_layout.hpp). Read-only and deterministic.

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/state/force_disposition.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// ---- The battle (agreed with the user: Incursion, set up as data/scenarios/rosters_44x60.json; M116, D-118: Strike Force
// too) ----
inline constexpr int kIncursionPointsLimit = 1000;
inline constexpr int kStrikeForcePointsLimit = 2000;  // 25.03

// M116 (D-118): 25.03 Select Battle Size: Incursion (1000 points, a unit limit of 2) or Strike Force (2000 points, 3);
// double for BATTLELINE and DEDICATED TRANSPORT units, 1 for every EPIC HERO. M139 (D-141): and the Detachment Points
// (2, 3) and the enhancement limit (2, 4).
enum class BattleSize : std::uint8_t { Incursion, StrikeForce };
[[nodiscard]] int battle_size_points(BattleSize size) noexcept;
[[nodiscard]] int battle_size_dp(BattleSize size) noexcept;                 // M139 (D-141): 25.03's DP
[[nodiscard]] int battle_size_enhancement_limit(BattleSize size) noexcept;  // M139 (D-141): 25.03's enhancement limit
[[nodiscard]] std::string_view battle_size_name(BattleSize size) noexcept;       // "Incursion", "Strike Force"
[[nodiscard]] std::string_view battle_size_json_name(BattleSize size) noexcept;  // "incursion", "strike_force"
[[nodiscard]] std::optional<BattleSize> battle_size_from_json_name(std::string_view name) noexcept;
// 25.03's unit limit for the datasheet at `size`: BSData's force limits (ListBuilding::max_copies_incursion at
// Incursion, max_copies_default, its Army Roster force, at Strike Force), and 1 for an EPIC HERO. 0 without list data.
// A format-1 list's (D-079, D-118).
[[nodiscard]] int unit_limit(const Datasheet& sheet, BattleSize size) noexcept;
// M139 (D-141): 25.03's unit limit computed from the table and the keywords (2 at Incursion, 3 at Strike Force; double
// for a BATTLELINE or DEDICATED TRANSPORT unit; 1 for an EPIC HERO), and BSData's force limit where it is lower (25.04:
// "all restrictions placed on it by the ... units"; own decision). A format-2 list's.
[[nodiscard]] int roster_unit_limit(const Datasheet& sheet, BattleSize size) noexcept;
inline constexpr float kCustomBattleWidthIn = 44.0f;
inline constexpr float kCustomBattleDepthIn = 60.0f;
inline constexpr float kCustomBattleZoneDepthIn = 12.0f;
inline constexpr int kCustomBattleRounds = 5;

// D-079 / D-081 (M74): how a custom battle's units are set up. Auto: the auto-layout's formations (D-079 part 2), as a
// scenario places its units (D-003). Hand: set up by hand, the sides alternating, during the deployment step (D-081).
enum class DeploymentMode : std::uint8_t { Auto, Hand };

// ---- Lists ----

// Models of one type with one loadout (as a scenario's model group).
struct ArmyModelGroup {
    std::string type;
    int count = 0;
    std::vector<std::string> weapons;
    friend bool operator==(const ArmyModelGroup&, const ArmyModelGroup&) = default;
};

// M139 (D-141): 25.04 Select Enhancements: the enhancement given to a unit (by name: the catalogue's enhancement of that
// name among the list's detachments; `detachment` names which where two of them have it, as D-140 found names are not
// unique) and the CHARACTER model of the unit that has it (by model type: the first model of that type). No model: an
// Upgrade given to a non-CHARACTER unit, which every model of the unit has (own decision). JSON {"name", "detachment"?,
// "model"?}.
struct ArmyEnhancement {
    std::string name;
    std::optional<std::string> detachment;
    std::optional<std::string> model;
    friend bool operator==(const ArmyEnhancement&, const ArmyEnhancement&) = default;
};

struct ArmyUnit {
    std::string unit_file;  // repo-relative, e.g. "data/units/chaos_chaos_space_marines/legionaries.json"
    std::vector<ArmyModelGroup> models;
    // D-109 (M107): 19.01: a leader or support unit attached to the bodyguard unit at this index of the list (JSON
    // "attached_to", after "unit_file", omitted when nullopt: not attached).
    std::optional<std::size_t> attached_to;
    // M110 (D-112): 20.01: placed in strategic reserves in the Declare Battle Formations step (JSON "reserves", after
    // "attached_to", omitted when false). An attached unit goes with its bodyguard's flag.
    bool reserves = false;
    // M111 (D-113): 18.01: the unit starts embarked within the TRANSPORT unit at this index of the list (JSON
    // "embarked_in", after "reserves", omitted when nullopt). An attached unit goes with its bodyguard's.
    std::optional<std::size_t> embarked_in;
    // M139 (D-141): 25.04: the enhancement given to it (format 2 only; JSON "enhancement", after "embarked_in", omitted
    // when nullopt).
    std::optional<ArmyEnhancement> enhancement;
    // M162 (D-168): the keyword a detachment's muster rule makes the unit gain (the Marks of Chaos: "you must select one
    // for that unit to gain and note it on your Army Roster"), in capitals (format 2 only; JSON "mark", after
    // "enhancement", omitted when nullopt).
    std::optional<std::string> mark;
    // M168 (D-174): the detachment rules whose muster selection selected it ("you can select up to 2 TRYGON models",
    // RecordMuster::rule), by name (format 2 only; JSON "selected", after "mark", omitted when empty).
    std::vector<std::string> selected;
    // M181b (D-199, LS1): the unit is split into two units in the Declare Battle Formations step, by its datasheet's (or a
    // linked army rule's) "split" (Old Greymanes, Let Loose the Wolves; format 2 only; JSON "split", after "selected",
    // omitted when false).
    bool split = false;
    friend bool operator==(const ArmyUnit&, const ArmyUnit&) = default;
};

// M139 (D-141): 25.04: "Select one CHARACTER model in that unit to be your Warlord": the list's unit and the model type
// (the first model of that type gains the WARLORD keyword).
struct ArmyWarlord {
    std::size_t unit = 0;
    std::string model;
    friend bool operator==(const ArmyWarlord&, const ArmyWarlord&) = default;
};

// M139 (D-141): what a format-2 list records beyond a format-1 list's units (25.01-25.04, the Companion's step 1). Each
// part may be missing while the list is being built; army_problems reports what a legal roster needs.
struct ArmyRoster {
    std::string army_faction;                     // 25.02: one faction keyword (JSON "army_faction", omitted when empty)
    std::vector<std::string> detachments;         // 25.04: by name, the faction catalogue's
    std::optional<ForceDisposition> disposition;  // the Companion's step 1 (JSON "disposition", omitted when nullopt)
    std::optional<ArmyWarlord> warlord;           // 25.04 (JSON "warlord", omitted when nullopt)
    friend bool operator==(const ArmyRoster&, const ArmyRoster&) = default;
};

// An army file: {"format":1,"kind":"vibehammer-army","name","faction","units":[{"unit_file","models":[...]}]}. D-109
// (M107): a unit may also have "attached_to" (after "unit_file"), so every older file reads and writes as before.
// M139 (D-141): format 2 adds the roster: {"format":2, ..., "battle_size"?, "army_faction"?, "detachments":[...],
// "disposition"?, "warlord"?: {"unit","model"}, "units":[{..., "enhancement"?: {"name","model"?}, "models"}]}.
struct ArmyList {
    std::string name;
    std::string faction;  // a Faction::id
    std::vector<ArmyUnit> units;
    // M116 (D-118): 25.03: the battle size it is built for (JSON "battle_size", after "faction", omitted at Incursion, so
    // every older file reads and writes as before).
    BattleSize battle_size = BattleSize::Incursion;
    // M139 (D-141): the roster of a format-2 list; nullopt: a format-1 list (D-079's checks, a free force disposition).
    std::optional<ArmyRoster> roster;
    friend bool operator==(const ArmyList&, const ArmyList&) = default;
};

struct Catalogue;  // core/data/catalogue.hpp

// M139 (D-141): the faction's catalogue as load_factions read it (load_catalogue, with its derived data). Not in the
// JSON and ignored by ==, as Catalogue::derived (D-140).
struct RuleRecords;
struct LoadedCatalogue {
    std::shared_ptr<const Catalogue> data;
    // M146 (D-148): the army rules' records (data/rules/), loaded with the catalogue; nullptr: none.
    std::shared_ptr<const RuleRecords> records;
    friend bool operator==(const LoadedCatalogue&, const LoadedCatalogue&) { return true; }
};

// One entry of data/factions.json.
struct Faction {
    std::string id;
    std::string name;
    std::string faction_keyword;          // 02.05, e.g. "Heretic Astartes"
    std::vector<std::string> unit_files;  // the datasheets an army of this faction may take
    std::string default_army;             // repo-relative army file: the stock Incursion roster
    // M116 (D-118): the stock Strike Force roster (JSON "strike_force_army", omitted when empty).
    std::string strike_force_army;
    // D-297: the Incursion list the game's builder starts a side on instead of default_army (JSON "starting_army",
    // omitted when empty: it starts on default_army). Every other reader plays default_army.
    std::string starting_army;
    // M139 (D-141): the repo-relative catalogue file a format-2 list of this faction is checked against (25.02-25.04;
    // JSON "catalogue", omitted when empty), and the catalogue as load_factions read it.
    std::string catalogue;
    LoadedCatalogue loaded;
    friend bool operator==(const Faction&, const Faction&) = default;
};

void to_json(nlohmann::json& j, const ArmyModelGroup& v);
void from_json(const nlohmann::json& j, ArmyModelGroup& v);
void to_json(nlohmann::json& j, const ArmyEnhancement& v);
void from_json(const nlohmann::json& j, ArmyEnhancement& v);
void to_json(nlohmann::json& j, const ArmyWarlord& v);
void from_json(const nlohmann::json& j, ArmyWarlord& v);
void to_json(nlohmann::json& j, const ArmyUnit& v);
void from_json(const nlohmann::json& j, ArmyUnit& v);
void to_json(nlohmann::json& j, const ArmyList& v);
// Checks the format (1, or 2 with a roster: M139, D-141) and kind "vibehammer-army".
void from_json(const nlohmann::json& j, ArmyList& v);
void to_json(nlohmann::json& j, const Faction& v);
void from_json(const nlohmann::json& j, Faction& v);

// The army file's text: keys in the format's order, 2-space indent, a final newline.
[[nodiscard]] std::string army_file_text(const ArmyList& list);
// Throw DataError on a missing, malformed or wrong-kind file.
[[nodiscard]] ArmyList load_army(const std::filesystem::path& path);
void save_army(const ArmyList& list, const std::filesystem::path& path);

// <repo_root>/data/factions.json. Throws DataError on a malformed file. M139 (D-141): each faction's "catalogue" is
// read with it (load_catalogue: a missing or malformed one throws too).
[[nodiscard]] std::vector<Faction> load_factions(const std::filesystem::path& repo_root);
[[nodiscard]] const Faction* find_faction(const std::vector<Faction>& factions, std::string_view id);

// A resolver that loads <repo_root>/<unit_file> once and keeps it (shared by copies of the resolver).
[[nodiscard]] DatasheetResolver caching_datasheet_resolver(const std::filesystem::path& repo_root);

// ---- Points (D-079) ----

// The unit's size bracket, plus each model's option points, plus the copy surcharge when `earlier_copies` copies of
// its datasheet come earlier in the army. A group whose weapons don't fit the slots adds no option points. Throws
// DataError if the datasheet has no list data.
// M181c (D-200): `army_catalogue` is the name of the army's catalogue (army_catalogue(faction)): a datasheet with
// allied points costs them in an army of another catalogue; with no catalogue known (empty: a format-1 list), the more
// of the two, so a points limit is never passed by a cheaper reading.
[[nodiscard]] int unit_points(const Datasheet& sheet, const ArmyUnit& unit, int earlier_copies,
                              std::string_view army_catalogue = {});
// M181d (D-203): the copies earlier in a list, as a copy surcharge counts them: the units of the same datasheet (its
// file), or, for a surcharge with a keyword, the units of every datasheet with that keyword. Count the units in list
// order: earlier() for a unit, then add() it. A null sheet (a datasheet that can't be resolved) counts by its file.
class CopyCounter {
public:
    [[nodiscard]] int earlier(const Datasheet* sheet, const std::string& unit_file) const;
    void add(const Datasheet* sheet, const std::string& unit_file);

private:
    std::map<std::string, int> files_;
    std::map<std::string, int> keywords_;
};

// M181c (D-200): the name of the faction's catalogue (its BSData name), empty when the faction has none loaded.
[[nodiscard]] std::string_view army_catalogue(const Faction& faction);
// Every unit's points, earlier copies counted in list order. A unit whose datasheet can't be resolved or has no list
// data counts 0 (army_problems reports it).
[[nodiscard]] int army_points(const ArmyList& list, const DatasheetResolver& resolve);
// M139 (D-141): 25.04 "When you do, increase those units' points values accordingly": the points of the enhancement
// given to the list's unit `i` (each instance of an Upgrade too), from the faction's catalogue; 0 without one, in a
// format-1 list, or when it can't be found (army_problems reports it).
[[nodiscard]] int enhancement_points(const ArmyList& list, std::size_t i, const Faction& faction);
// M139 (D-141): army_points with each unit's enhancement_points (D-076: a unit's points value).
[[nodiscard]] int army_points(const ArmyList& list, const Faction& faction, const DatasheetResolver& resolve);

// ---- Problems ----

struct ArmyProblem {
    std::optional<std::size_t> unit;  // the unit's index in the list; nullopt for the army as a whole
    std::string reason;               // rule- or decision-cited ("02.06: ...", "02.07 (D-079): ...", "D-079: ...")
    friend bool operator==(const ArmyProblem&, const ArmyProblem&) = default;
};

// D-079: why a weapon of the datasheet can't be picked: one of its profiles is refused by the engine
// (unimplemented_ability_problem: D-026, D-071, D-069), or the datasheet has no such weapon. nullopt: pickable.
[[nodiscard]] std::optional<std::string> weapon_refusal(const Datasheet& sheet, std::string_view weapon);
// D-079: the first refused weapon of an option, or nullopt when every one of its weapons is pickable.
[[nodiscard]] std::optional<std::string> option_refusal(const Datasheet& sheet, const WargearOption& option);

// The model types that have no playable loadout (every combination of slot options includes a refused weapon or
// breaks a per-model limit, or a fixed weapon is refused), in model_types order. Empty without list data.
[[nodiscard]] std::vector<std::string> unavailable_model_types(const Datasheet& sheet);

// D-079 (M75, for the army builder): the loadout a new model of `model_type` takes: the one default_unit gives it (per
// slot the BSData default if pickable, else the first pickable option; the first playable loadout if that breaks a
// per-model limit). nullopt when the type is unavailable, unknown, or the datasheet has no list data.
[[nodiscard]] std::optional<std::vector<std::string>> default_model_weapons(const Datasheet& sheet,
                                                                            std::string_view model_type);
// D-079 (M75): why `model_type` is one of unavailable_model_types (a fixed weapon refused, a slot whose every option
// is refused, or every combination breaking a per-model limit), rule-cited; nullopt when it has a playable loadout.
[[nodiscard]] std::optional<std::string> unavailable_reason(const Datasheet& sheet, std::string_view model_type);

// One unit's own problems: 02.06 counts, 02.07 slot decomposition, refused weapons, per-model and per-unit limits.
// D-144 follow-up: first, build_game_state's refusal of the datasheet (refused_ability_problem: an unreadable instance
// of a core ability the engine applies), so army_problems never accepts a list the game would refuse to start.
// (Faction, copies, points and the zone are the army's: army_problems.)
[[nodiscard]] std::vector<std::string> unit_problems(const Datasheet& sheet, const ArmyUnit& unit);

// D-079 / 02.06 / 02.07: everything that keeps `list` out of a custom battle, unit by unit, then for the army: its
// faction, at least one unit, at least one CHARACTER (agreed with the user), the copy limits at Incursion (2, 4 for
// Battleline), the points limit, and fitting its 44"x12" zone with the auto-layout. Empty: the list is legal.
// D-109 (M107): and the attachments (19.01, 24.22, 24.34: attachment_problems; 25.04: every support unit attached);
// an attached unit is laid out with its bodyguard (formed_units).
// M116 (D-118): `points_limit` 0 (the default) is the list's battle size's (25.03), and the unit limits are its.
// M139 (D-141): a format-2 list (a roster) is checked against the faction's catalogue instead (muster_problems: 25.01-
// 25.04 and the Companion's step 1; units available replace the faction's datasheet list, the Warlord the CHARACTER),
// with its units' own problems, 19.01 by the roster (bodyguards_with), the points with enhancements, reserves,
// transports and the zone as above.
[[nodiscard]] std::vector<ArmyProblem> army_problems(const ArmyList& list, const Faction& faction,
                                                     const DatasheetResolver& resolve, int points_limit = 0);

// D-109 (M107): the units the list forms (19.01), in list order of their bodyguards: each the index of a unit that is
// attached to no other, then the index of its leader, then of its support (when attached). An index out of range is
// left out (army_problems reports it).
// M210 (D-240): the unit of the list that unit `i` is part of: the last of the units it is attached to in turn (a unit
// that joined a unit leading another is part of that attached unit); `i` itself when it is attached to none.
[[nodiscard]] std::size_t attached_root(const ArmyList& list, std::size_t i);
[[nodiscard]] std::vector<std::vector<std::size_t>> formed_units(const ArmyList& list);

// M110 (D-112): 20.01 for a list: a unit attached to another can't carry "reserves" (it goes with its bodyguard), no
// FORTIFICATIONS unit in reserves, and the units in reserves (each formed unit's whole points) at most 50% of
// `points_limit`. Unit-level problems name the unit. Part of army_problems.
[[nodiscard]] std::vector<ArmyProblem> reserves_problems(const ArmyList& list, const DatasheetResolver& resolve,
                                                         int points_limit = 0);  // M116: 0 is the list's battle size's
// M110 (D-112): the points of the list's units in strategic reserves (each formed unit's whole points, D-109).
// M111 (D-113): with the units embarked within a TRANSPORT in reserves (20.01).
[[nodiscard]] int reserves_points(const ArmyList& list, const DatasheetResolver& resolve);

// M111 (D-113): 18.01 for a list: an "embarked_in" names another unit of the list, attached to none and embarked in none,
// a TRANSPORT with a transport capacity; the embarked unit isn't attached (it goes with its bodyguard), in reserves (it
// goes with its TRANSPORT) or a TRANSPORT; every model of it (an attached unit's by its own datasheet) is eligible, and
// the units embarked within each TRANSPORT fit its capacity; each DEDICATED TRANSPORT carries a unit (app 18.01).
// Unit-level problems name the unit. Part of army_problems.
[[nodiscard]] std::vector<ArmyProblem> transport_problems(const ArmyList& list, const DatasheetResolver& resolve);
// M179 (D-196, F7): with the faction's catalogue and records, a record's "transport_spaces" counted (D-189, TP2).
[[nodiscard]] std::vector<ArmyProblem> transport_problems(const ArmyList& list, const DatasheetResolver& resolve,
                                                          const Faction* faction);
// M111 (D-113): the list's unit at `i` starts embarked (it, or the bodyguard it is attached to, has "embarked_in").
[[nodiscard]] bool starts_embarked(const ArmyList& list, std::size_t i);

// D-079: a battle needs two different factions (agreed with the user: no mirror matches). M116 (D-118): and both lists
// built for the same battle size (25.03: "With your opponent, select one of the battle sizes").
[[nodiscard]] std::vector<std::string> battle_problems(const ArmyList& a, const ArmyList& b);

// M139 (D-141): the Tournament Companion's step 1 for a mission-pack game: why the list's side can't play `disposition`:
// a format-2 list plays the one its roster records, else one its detachments give ("selects one Force Disposition card
// available to them and records that on their roster"); nullopt when it can. A format-1 list keeps a free one (PLAN.md's
// own decision), so it is always nullopt.
[[nodiscard]] std::optional<std::string> disposition_problem(const ArmyList& list, const Faction& faction,
                                                             ForceDisposition disposition);

// ---- New units and random armies ----

// D-079: a new unit of the datasheet: its minimum size; required model types first, then the first available types
// in model_types order; each model type's loadout takes, slot by slot, the BSData default if pickable, else the first
// pickable option (unavailable model types are skipped). nullopt if the datasheet has no list data or no legal unit
// can be made that way. The unit has no unit_problems.
[[nodiscard]] std::optional<ArmyUnit> default_unit(const Datasheet& sheet, const std::string& unit_file);

struct RandomArmyStats {
    int attempts = 0;        // whole armies drawn
    int rejected = 0;        // of those, refused by army_problems (counted by reason below)
    int did_not_fit = 0;     // refused for not fitting the zone
};

// D-079: a random legal army of the faction (deterministic in `seed`, SplitMix64): a random CHARACTER first, then
// random units (random size, model types and pickable loadouts within the limits) while the points and copy limits
// allow, in a shuffled order. Capped retries; if none is legal, the faction's first CHARACTER datasheet's
// default_unit alone. Always legal (army_problems is empty).
// The seed of a side's random army in a random-armies battle with `seed` (wh40k_bot_arena --random-armies 1: side A
// Chaos Space Marines, side B Tyranids), so the arena and the tests draw the same armies.
[[nodiscard]] constexpr std::uint64_t random_army_seed(Side side, std::uint64_t seed) noexcept {
    return side == Side::A ? seed : seed ^ 0x5DEECE66Dull;
}

// M116 (D-118): built for `size` (its points and unit limits; the list's battle_size).
[[nodiscard]] ArmyList random_army(const Faction& faction, const DatasheetResolver& resolve, std::uint64_t seed,
                                   BattleSize size = BattleSize::Incursion, RandomArmyStats* stats = nullptr);
// An Incursion army (its unit limits) within `points_limit` (as before M116; the random armies' lower-limit tests).
[[nodiscard]] ArmyList random_army(const Faction& faction, const DatasheetResolver& resolve, std::uint64_t seed,
                                   int points_limit, RandomArmyStats* stats = nullptr);

// ---- The battle ----

// D-079: a custom battle as a rosters-style scenario for build_game_state: 44"x60" portrait, 12" zones south (A) and
// north (B), 5 battle rounds, `first_turn`, result "points_destroyed" (D-076), every unit with its points and an
// auto-layout formation. Side names are the army names, else the faction names. Throws DataError if the factions are
// the same or unknown, or either list has army_problems. D-081 (M74): with DeploymentMode::Hand the scenario has
// "deployment": "alternating" and no formations (the units are set up by hand); everything else is the same.
// D-084 (M86): with `mission` (a scenario file's "mission" block, load_mission_block) the battle plays the objective
// mission instead: "result": "mission" and that block. Without it (the default) the scenario is as before.
// D-087 (M88): with `terrain` (a scenario file's "terrain" block, load_terrain_block) the battlefield has that terrain.
// Without it (the default) the scenario is as before.
[[nodiscard]] nlohmann::json custom_battle_scenario(const ArmyList& a, const ArmyList& b, Side first_turn,
                                                    const std::vector<Faction>& factions,
                                                    const DatasheetResolver& resolve,
                                                    DeploymentMode mode = DeploymentMode::Auto,
                                                    const nlohmann::json* mission = nullptr,
                                                    const nlohmann::json* terrain = nullptr);

// M133 (D-135): a custom battle played as a mission-pack game (M126, D-128): the matrix file, each side's force
// disposition (by side_index) and one of the matrix's layouts for that matchup (its path).
struct MissionPackChoice {
    std::string matrix = "data/missions/matrix.json";
    std::array<ForceDisposition, 2> dispositions{ForceDisposition::TakeAndHold, ForceDisposition::TakeAndHold};
    std::string layout;
    // M157 (D-163): the bot arena's stock lists on the matrix with army rules on (the user's answer 11): a side whose
    // roster plays the pairing's force disposition whatever its detachments give (disposition_problem not checked).
    // Only the arena sets it; the builder and the client never do.
    std::array<bool, 2> disposition_free{false, false};
    friend bool operator==(const MissionPackChoice&, const MissionPackChoice&) = default;
};

// M133 (D-135): the custom battle of the two lists as a mission-pack scenario for build_game_state: the lists' units
// with their points, attachments, reserves and transports (no formations: a mission-pack game is set up by hand, the
// Defender first, D-128), side names as custom_battle_scenario's, and a "mission_pack" block of `pack` (the matrix's
// mission, the layout's battlefield, objectives and terrain, the roll-offs for the roles and the first turn);
// "points_limit" (25.03) when a unit is in strategic reserves. Throws DataError as custom_battle_scenario does, and
// build_game_state checks the pack (an unknown file, a layout not of the matchup).
[[nodiscard]] nlohmann::json mission_pack_battle_scenario(const ArmyList& a, const ArmyList& b,
                                                          const std::vector<Faction>& factions,
                                                          const DatasheetResolver& resolve,
                                                          const MissionPackChoice& pack);

}  // namespace wh40k::core
