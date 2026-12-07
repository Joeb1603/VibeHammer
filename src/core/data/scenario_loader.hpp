#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/state/deployment_map.hpp"
#include "core/state/force_disposition.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::core {

// Maps a scenario's "unit_file" entry to a parsed datasheet.
using DatasheetResolver = std::function<Datasheet(const std::string& unit_file)>;

// Builds the initial GameState from a scenario (D-003: no deployment step; units start in the
// scenario's formation, D-008, with D-064's optional depth_in). Validates 02.06 composition and
// wargear options, 03.02 set-up (coherency 03.03, unengaged, no model on another model: D-064) and
// D-009 wholly within the deployment zone.
// D-081 (M74): with "deployment": "alternating" the units are built into GameState::undeployed instead (no formation,
// north and south zones only; each must have a legal spot in its zone with nothing else on the battlefield), to be
// set up by hand during the deployment step.
// D-087 (M88): an optional "terrain" block (areas and features, in inches; an area may link to a mission objective),
// checked by check_terrain_data: no formation may put a model on a Light or Dense feature.
// Throws DataError on any violation.
[[nodiscard]] GameState build_game_state(const nlohmann::json& scenario,
                                         const DatasheetResolver& resolve);
// M118 (D-120): maps a scenario's file reference ("mission": "<path>", "deployment_map": "<path>") to its JSON.
using JsonFileResolver = std::function<nlohmann::json(const std::string& path)>;
// M118 (D-120): with `files` for a scenario that names a mission file or a deployment map (D-120): "mission" may be a
// mission file's path; "deployment_map" (a deployment map file's path) with "attacker" ("A" or "B") gives the zones in
// place of the sides' "deployment_zone" strips, the battlefield must be the map's, and "deployment": "alternating" is
// required. The two-argument form refuses a file reference.
// M126 (D-128): a mission-pack scenario gives "mission_pack": {"matrix": "<path>", "dispositions": {"A": "<name>",
// "B": "<name>"}, "layout": "<path>"} in place of the battlefield, battle rounds, first turn, deployment, deployment map,
// Attacker, result, mission and terrain: the matrix's mission file with the layout's objectives and each side's primary
// from the matrix, the layout's map and terrain; the Attacker and the first turn are Side A until the roll-offs decide
// them (Stage::DetermineRoles, DetermineFirstTurn).
[[nodiscard]] GameState build_game_state(const nlohmann::json& scenario, const DatasheetResolver& resolve,
                                         const JsonFileResolver& files);

// M142 (D-144): why build_game_state refuses a unit with these abilities (a part's, D-109): an unreadable instance of a
// core ability the engine applies (D-106, D-107, D-108, D-112, D-113), rule-cited and naming `unit_name`; nullopt
// when none. build_game_state's own check, for the random rosters' pool (a datasheet whose own abilities are refused
// is never drawn).
[[nodiscard]] std::optional<std::string> refused_ability_problem(const std::vector<AbilityText>& abilities,
                                                                 const std::string& unit_name);

// M118 (D-120): a deployment map file (data/deployments/<id>.json, in inches), checked, with its geometry built for its
// own battlefield.
struct DeploymentMapFile {
    DeploymentMap map;
    Battlefield battlefield;
};
[[nodiscard]] DeploymentMapFile parse_deployment_map_file(const nlohmann::json& j, const std::string& where);
[[nodiscard]] DeploymentMapFile load_deployment_map_file(const std::filesystem::path& path);

// M126 (D-128): the mission pack's matrix file (data/missions/matrix.json, "kind": "vibehammer-mission-matrix"): the
// mission file every mission-pack game plays, its battle rounds, the primary mission card each force disposition plays
// against each (the Companion's step 2) and each matchup's recommended layouts (step 3; a matchup and its reverse share
// them).
struct MissionMatrix {
    std::string name;
    std::string mission;  // the mission file's path
    int battle_rounds = 5;
    // primaries[own][opponent]: the card file's path, by ForceDisposition's value.
    std::array<std::array<std::string, 5>, 5> primaries{};
    // The layout files' paths of each matchup, keyed by its two dispositions in kForceDispositions order.
    std::map<std::pair<ForceDisposition, ForceDisposition>, std::vector<std::string>> layouts;
};
[[nodiscard]] MissionMatrix parse_mission_matrix(const nlohmann::json& j, const std::string& where);
[[nodiscard]] const std::vector<std::string>* matchup_layouts(const MissionMatrix& matrix, ForceDisposition a,
                                                              ForceDisposition b);

// M126 (D-128): a layout file ("kind": "vibehammer-layout", in inches): a matchup's battlefield as the Companion's step 4
// sets it up: its deployment map, its typed objectives (a mission file's objective entries without VP) and its terrain
// (a scenario's terrain block). Each part is checked where a scenario's is, once the game is built.
struct LayoutFile {
    std::string name;
    std::string deployment_map;  // the deployment map file's path
    nlohmann::json objectives;
    nlohmann::json terrain;
};
[[nodiscard]] LayoutFile parse_layout_file(const nlohmann::json& j, const std::string& where);

// M129 (D-131): a layout file as a game state with no units, for the terrain editor and the layouts' tests: its
// deployment map's battlefield and zones (Side A the Attacker), its objectives (scoring no VP) and its terrain, with
// every check a mission-pack game makes on them when it is built (D-120's map, D-084's and D-131's objectives, D-087's
// terrain). Throws DataError naming the first problem.
[[nodiscard]] GameState layout_preview_state(const nlohmann::json& layout, const JsonFileResolver& files,
                                             const std::string& where = "layout");

// D-084 (M86): the "mission" block of a scenario file (custom battles copy it, custom_battle_scenario). M118 (D-120):
// or a mission file (data/missions/), which is its own block. Throws DataError if the file has neither.
[[nodiscard]] nlohmann::json load_mission_block(const std::filesystem::path& scenario_path);

// D-087 (M88): the "terrain" block of a scenario file (custom battles copy it, custom_battle_scenario). Throws
// DataError if the file has none.
[[nodiscard]] nlohmann::json load_terrain_block(const std::filesystem::path& scenario_path);

// Loads a scenario file; its "unit_file" paths are resolved against `repo_root`.
[[nodiscard]] GameState load_scenario(const std::filesystem::path& scenario_path,
                                      const std::filesystem::path& repo_root);

}  // namespace wh40k::core
