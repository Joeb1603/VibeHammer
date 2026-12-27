#pragma once

// M38 (D-055): the client's saved settings, the start screen's game modes, and the scenario and replay lists
// it offers. Client only: nothing here is game state.

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/types/ids.hpp"

namespace wh40k::client {

enum class BotSpeed : std::uint8_t { Slow, Normal, Fast, Instant };

inline constexpr float kMinUiScale = 0.75f;  // the "UI scale" slider's range (D-038)
inline constexpr float kMaxUiScale = 2.5f;

// The start screen's ways to play, and which sides the bot plays in each (client state, never GameState).
enum class GameMode : std::uint8_t { Hotseat, VsBot, BotVsBot };

// M75 (D-082): the custom battle the army builder opens on (its last setup). An army left out (nullopt) is that side's
// stock army (side A: Chaos Space Marines, side B: Tyranids). At its defaults it is left out of the settings file, so a
// file written before M75 loads and saves unchanged.
struct CustomBattleSettings {
    std::optional<core::ArmyList> army_a;
    std::optional<core::ArmyList> army_b;
    core::Side first_turn = core::Side::A;
    core::DeploymentMode deployment = core::DeploymentMode::Auto;
    GameMode play_mode = GameMode::Hotseat;
    // M116 (D-118): 25.03's battle size of both lists (JSON "battle_size", omitted at Incursion).
    core::BattleSize battle_size = core::BattleSize::Incursion;
    // M133 (D-135): played as a mission-pack game: the dispositions and the layout (JSON "mission_pack", omitted when
    // off; its "matrix" omitted at the default, data/missions/matrix.json).
    std::optional<core::MissionPackChoice> mission_pack;

    friend bool operator==(const CustomBattleSettings&, const CustomBattleSettings&) = default;
};

// D-084 (M86): the objective scenario; custom battles play its mission.
inline constexpr const char* kObjectiveScenario = "data/scenarios/incursion_objectives_44x60.json";
// D-087 (M88): the objective scenario with terrain, the start screen's default; custom battles take its terrain.
inline constexpr const char* kTerrainScenario = "data/scenarios/incursion_terrain_44x60.json";

// Everything the start screen and the sidebar toggles set. Saved to vibehammer_settings.json next to the exe.
struct AppSettings {
    core::Side human_side = core::Side::A;  // "You play" in a game against the bot
    BotSpeed bot_speed = BotSpeed::Normal;
    std::string scenario = kTerrainScenario;  // relative to the data root (M88: the objective scenario with terrain)
    bool fixed_seed = false;    // D-038
    std::uint64_t seed = 0;
    bool show_dice = true;        // D-033
    bool skip_empty_steps = true; // D-036
    bool fix_moves = true;        // D-052
    bool auto_allocate = false;   // D-038
    bool warn_end_shooting = true;  // D-038
    bool offer_stratagems = true;   // D-096 (M95): a human is asked at each reaction window; off: declined for them
    // D-158 (playtest feedback item 1): against one bot, its dice card stays up once rolled until you press Continue,
    // even with "Show dice pop-ups" off (it then shows only the bot's cards). Missing in an older file, so on.
    bool wait_on_bot_dice = true;
    // D-181 (item 5): against one bot, a notice at the start of each of the bot's phases saying what happens in it (and
    // what you may be asked to roll), waiting for OK. Missing in an older file, so on.
    bool phase_notices = true;
    // D-185 (the playability review's item 1): a scenario whose sides are stock army lists is played with army rules
    // (scenario_army_rules.hpp). Missing in an older file, so on.
    bool army_rules = true;
    float ui_scale = 1.0f;        // the user's "UI scale" (D-028), kMinUiScale..kMaxUiScale
    CustomBattleSettings custom_battle;  // M75: the army builder's last setup
    // D-190 part 35: the first start's battle has been set (against the bot, on the mission pack), so that a battle put
    // back to CustomBattleSettings' defaults later is the player's choice and stays.
    bool first_battle_set = false;

    friend bool operator==(const AppSettings&, const AppSettings&) = default;
};

[[nodiscard]] nlohmann::json settings_to_json(const AppSettings& s);
// Each key is read on its own: a missing, unknown-valued or wrong-typed key keeps its default. Unknown keys are
// ignored, and anything that isn't an object gives all the defaults.
[[nodiscard]] AppSettings settings_from_json(const nlohmann::json& j);
// M75: "custom_battle" alone (an object; keys at their defaults left out, so the defaults give an empty object). Read
// key by key like the rest: a missing or bad key, or an army that isn't a readable army list, keeps its default.
[[nodiscard]] nlohmann::json custom_battle_to_json(const CustomBattleSettings& s);
[[nodiscard]] CustomBattleSettings custom_battle_from_json(const nlohmann::json& j);

// The defaults when the file is missing, unreadable or not JSON. Never throws.
[[nodiscard]] AppSettings load_settings(const std::filesystem::path& path);
// False if the file couldn't be written. Never throws.
bool save_settings(const std::filesystem::path& path, const AppSettings& s);

[[nodiscard]] const char* bot_speed_name(BotSpeed speed);
// The JSON and CLI spellings: "slow" / "normal" / "fast" / "instant" (M39).
[[nodiscard]] const char* bot_speed_key(BotSpeed speed);
[[nodiscard]] std::optional<BotSpeed> bot_speed_from_key(std::string_view key);
// M75: "hotseat" / "vs_bot" / "bot_vs_bot".
[[nodiscard]] const char* game_mode_key(GameMode mode);
[[nodiscard]] std::optional<GameMode> game_mode_from_key(std::string_view key);

using BotSides = std::array<bool, 2>;  // indexed by Side
[[nodiscard]] BotSides bot_sides_for(GameMode mode, core::Side human);

// The `*.json` files in `root/dir`, as paths relative to `root` (generic form, e.g.
// "data/scenarios/v1_skirmish.json"), sorted by name. Empty if the folder is missing.
[[nodiscard]] std::vector<std::string> list_json_files(const std::filesystem::path& root, const std::string& dir);
[[nodiscard]] std::vector<std::string> list_scenarios(const std::filesystem::path& root);  // data/scenarios
// The scenarios the start screen offers: list_scenarios less the old test boards (hidden_scenario), which stay in
// data/scenarios for the tests, the arena and the replays that start from them (the user's ask of 2026-12-24).
[[nodiscard]] std::vector<std::string> list_start_scenarios(const std::filesystem::path& root);
// The scenarios kept off the start screen's list: V1 skirmish, Strike, the rosters scenario and the two bot boards.
[[nodiscard]] bool hidden_scenario(const std::string& path);
[[nodiscard]] std::vector<std::string> list_replays(const std::filesystem::path& root);    // tests/replays

// A settings path (relative to the data root, or absolute) as a file to open.
[[nodiscard]] std::filesystem::path resolve_data_path(const std::filesystem::path& root, const std::string& path);

// A scenario file's display name ("name") and its two sides' names; the file name and "Side A" / "Side B" when
// the file can't be read.
struct ScenarioInfo {
    std::string name;
    std::array<std::string, 2> sides{"Side A", "Side B"};
};
[[nodiscard]] ScenarioInfo scenario_info(const std::filesystem::path& file);

}  // namespace wh40k::client
