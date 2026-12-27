#include "settings.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "core/data/text_file.hpp"

namespace wh40k::client {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr std::array<const char*, 4> kSpeedKeys{"slow", "normal", "fast", "instant"};
constexpr std::array<const char*, 3> kModeKeys{"hotseat", "vs_bot", "bot_vs_bot"};
constexpr std::array<const char*, 2> kDeploymentKeys{"auto", "hand"};

// An army list in the settings, or nullopt when it isn't one (core's from_json checks its format and kind).
std::optional<core::ArmyList> read_army(const json& j, const char* key) {
    const auto it = j.find(key);
    if (it == j.end()) return std::nullopt;
    try {
        return it->get<core::ArmyList>();
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

void read_bool(const json& j, const char* key, bool& out) {
    if (const auto it = j.find(key); it != j.end() && it->is_boolean()) out = it->get<bool>();
}

void read_string(const json& j, const char* key, std::string& out) {
    if (const auto it = j.find(key); it != j.end() && it->is_string()) out = it->get<std::string>();
}

// An enum stored as one of `keys`; anything else keeps the default.
template <typename E, std::size_t N>
void read_enum(const json& j, const char* key, const std::array<const char*, N>& keys, E& out) {
    const auto it = j.find(key);
    if (it == j.end() || !it->is_string()) return;
    const std::string value = it->get<std::string>();
    for (std::size_t i = 0; i < N; ++i) {
        if (value == keys[i]) out = static_cast<E>(i);
    }
}

}  // namespace

json custom_battle_to_json(const CustomBattleSettings& s) {
    const CustomBattleSettings d;
    json j = json::object();
    if (s.army_a) j["army_a"] = *s.army_a;
    if (s.army_b) j["army_b"] = *s.army_b;
    if (s.first_turn != d.first_turn) j["first_turn"] = s.first_turn == core::Side::A ? "A" : "B";
    if (s.deployment != d.deployment) j["deployment"] = kDeploymentKeys[static_cast<std::size_t>(s.deployment)];
    if (s.play_mode != d.play_mode) j["play_mode"] = kModeKeys[static_cast<std::size_t>(s.play_mode)];
    if (s.battle_size != d.battle_size) j["battle_size"] = core::battle_size_json_name(s.battle_size);  // D-118
    if (s.mission_pack) {  // M133 (D-135)
        const core::MissionPackChoice& p = *s.mission_pack;
        json pack{{"dispositions",
                   {{"A", core::force_disposition_name(p.dispositions[0])},
                    {"B", core::force_disposition_name(p.dispositions[1])}}},
                  {"layout", p.layout}};
        if (p.matrix != core::MissionPackChoice{}.matrix) pack["matrix"] = p.matrix;
        j["mission_pack"] = std::move(pack);
    }
    return j;
}

namespace {

// M133 (D-135): the settings' mission pack, or nullopt when it isn't one.
std::optional<core::MissionPackChoice> read_mission_pack(const json& j) {
    const auto it = j.find("mission_pack");
    if (it == j.end() || !it->is_object()) return std::nullopt;
    core::MissionPackChoice p;
    read_string(*it, "matrix", p.matrix);
    read_string(*it, "layout", p.layout);
    const auto d = it->find("dispositions");
    if (d == it->end() || !d->is_object() || p.layout.empty()) return std::nullopt;
    for (const auto& [key, index] : {std::pair<const char*, std::size_t>{"A", 0}, {"B", 1}}) {
        const auto v = d->find(key);
        if (v == d->end() || !v->is_string()) return std::nullopt;
        const auto f = core::force_disposition_from_name(v->get<std::string>());
        if (!f) return std::nullopt;
        p.dispositions[index] = *f;
    }
    return p;
}

}  // namespace

CustomBattleSettings custom_battle_from_json(const json& j) {
    CustomBattleSettings s;
    if (!j.is_object()) return s;
    s.army_a = read_army(j, "army_a");
    s.army_b = read_army(j, "army_b");
    if (const auto it = j.find("first_turn"); it != j.end() && it->is_string()) {
        const std::string side = it->get<std::string>();
        if (side == "A") s.first_turn = core::Side::A;
        if (side == "B") s.first_turn = core::Side::B;
    }
    read_enum(j, "deployment", kDeploymentKeys, s.deployment);
    read_enum(j, "play_mode", kModeKeys, s.play_mode);
    if (const auto it = j.find("battle_size"); it != j.end() && it->is_string()) {  // M116 (D-118)
        if (const auto size = core::battle_size_from_json_name(it->get<std::string>())) s.battle_size = *size;
    }
    s.mission_pack = read_mission_pack(j);  // M133 (D-135)
    return s;
}

json settings_to_json(const AppSettings& s) {
    json j{
        {"human_side", s.human_side == core::Side::A ? "A" : "B"},
        {"bot_speed", kSpeedKeys[static_cast<std::size_t>(s.bot_speed)]},
        {"scenario", s.scenario},
        {"fixed_seed", s.fixed_seed},
        {"seed", s.seed},
        {"show_dice", s.show_dice},
        {"skip_empty_steps", s.skip_empty_steps},
        {"fix_moves", s.fix_moves},
        {"auto_allocate", s.auto_allocate},
        {"warn_end_shooting", s.warn_end_shooting},
        {"offer_stratagems", s.offer_stratagems},
        {"wait_on_bot_dice", s.wait_on_bot_dice},
        {"phase_notices", s.phase_notices},
        {"army_rules", s.army_rules},
        {"ui_scale", s.ui_scale},
    };
    if (s.first_battle_set) j["first_battle_set"] = true;
    // M75: only when the builder's setup isn't the default, so an older file saves unchanged.
    if (s.custom_battle != CustomBattleSettings{}) j["custom_battle"] = custom_battle_to_json(s.custom_battle);
    return j;
}

AppSettings settings_from_json(const json& j) {
    AppSettings s;
    if (!j.is_object()) return s;
    if (const auto it = j.find("human_side"); it != j.end() && it->is_string()) {
        const std::string side = it->get<std::string>();
        if (side == "A") s.human_side = core::Side::A;
        if (side == "B") s.human_side = core::Side::B;
    }
    // D-085 (M85): "bot_level" (the removed level setting; one bot) in an older file is ignored.
    read_enum(j, "bot_speed", kSpeedKeys, s.bot_speed);
    // M51 (D-062): "bot_auto_dice" (the removed auto-dice setting) in an older file is ignored.
    read_string(j, "scenario", s.scenario);
    if (s.scenario.empty()) s.scenario = AppSettings{}.scenario;
    read_bool(j, "fixed_seed", s.fixed_seed);
    if (const auto it = j.find("seed"); it != j.end() && it->is_number_unsigned()) s.seed = it->get<std::uint64_t>();
    read_bool(j, "show_dice", s.show_dice);
    read_bool(j, "skip_empty_steps", s.skip_empty_steps);
    read_bool(j, "fix_moves", s.fix_moves);
    read_bool(j, "auto_allocate", s.auto_allocate);
    read_bool(j, "warn_end_shooting", s.warn_end_shooting);
    read_bool(j, "offer_stratagems", s.offer_stratagems);  // M95: missing in an older file, so on
    read_bool(j, "wait_on_bot_dice", s.wait_on_bot_dice);  // D-158: missing in an older file, so on
    read_bool(j, "phase_notices", s.phase_notices);        // D-181 (item 5): likewise
    read_bool(j, "army_rules", s.army_rules);              // D-185 (item 1): likewise
    read_bool(j, "first_battle_set", s.first_battle_set);  // D-190 part 35: missing in an older file, so off
    if (const auto it = j.find("ui_scale"); it != j.end() && it->is_number()) {
        const double scale = it->get<double>();
        if (std::isfinite(scale)) {
            s.ui_scale = std::clamp(static_cast<float>(scale), kMinUiScale, kMaxUiScale);
        }
    }
    if (const auto it = j.find("custom_battle"); it != j.end()) s.custom_battle = custom_battle_from_json(*it);
    return s;
}

AppSettings load_settings(const fs::path& path) {
    try {
        std::ifstream in(path);
        if (!in) return AppSettings{};
        const json j = json::parse(in, nullptr, /*allow_exceptions=*/false);
        if (j.is_discarded()) return AppSettings{};
        return settings_from_json(j);
    } catch (const std::exception&) {
        return AppSettings{};
    }
}

bool save_settings(const fs::path& path, const AppSettings& s) {
    try {
        std::error_code ec;
        if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
        core::write_text_file(path, settings_to_json(s).dump(2) + '\n');  // D-183: whole or not at all
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

const char* bot_speed_name(BotSpeed speed) {
    switch (speed) {
        case BotSpeed::Slow: return "Slow";
        case BotSpeed::Normal: return "Normal";
        case BotSpeed::Fast: return "Fast";
        case BotSpeed::Instant: return "Instant";
    }
    return "?";
}

const char* bot_speed_key(BotSpeed speed) { return kSpeedKeys[static_cast<std::size_t>(speed)]; }

std::optional<BotSpeed> bot_speed_from_key(std::string_view key) {
    for (std::size_t i = 0; i < kSpeedKeys.size(); ++i) {
        if (key == kSpeedKeys[i]) return static_cast<BotSpeed>(i);
    }
    return std::nullopt;
}

const char* game_mode_key(GameMode mode) { return kModeKeys[static_cast<std::size_t>(mode)]; }

std::optional<GameMode> game_mode_from_key(std::string_view key) {
    for (std::size_t i = 0; i < kModeKeys.size(); ++i) {
        if (key == kModeKeys[i]) return static_cast<GameMode>(i);
    }
    return std::nullopt;
}

BotSides bot_sides_for(GameMode mode, core::Side human) {
    switch (mode) {
        case GameMode::Hotseat: return {false, false};
        case GameMode::VsBot: return {human != core::Side::A, human != core::Side::B};
        case GameMode::BotVsBot: return {true, true};
    }
    return {false, false};
}

std::vector<std::string> list_json_files(const fs::path& root, const std::string& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    const fs::path folder = root / dir;
    if (!fs::is_directory(folder, ec)) return out;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        if (p.extension() == ".json" && it->is_regular_file(ec)) {
            out.push_back((fs::path(dir) / p.filename()).generic_string());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> list_scenarios(const fs::path& root) { return list_json_files(root, "data/scenarios"); }

bool hidden_scenario(const std::string& path) {
    static constexpr const char* kHiddenScenarios[] = {
        "data/scenarios/v1_skirmish.json",          "data/scenarios/strike_44x60.json",
        "data/scenarios/rosters_44x60.json",        "data/scenarios/bot_termagants_first.json",
        "data/scenarios/bot_20_termagants.json",
    };
    return std::any_of(std::begin(kHiddenScenarios), std::end(kHiddenScenarios),
                       [&](const char* hidden) { return path == hidden; });
}

std::vector<std::string> list_start_scenarios(const fs::path& root) {
    std::vector<std::string> out = list_scenarios(root);
    std::erase_if(out, [](const std::string& path) { return hidden_scenario(path); });
    return out;
}

std::vector<std::string> list_replays(const fs::path& root) { return list_json_files(root, "tests/replays"); }

fs::path resolve_data_path(const fs::path& root, const std::string& path) {
    const fs::path p(path);
    return p.is_absolute() ? p : root / p;
}

ScenarioInfo scenario_info(const fs::path& file) {
    ScenarioInfo info;
    info.name = file.stem().string();
    try {
        std::ifstream in(file);
        if (!in) return info;
        const json j = json::parse(in, nullptr, /*allow_exceptions=*/false);
        if (!j.is_object()) return info;
        if (const auto it = j.find("name"); it != j.end() && it->is_string()) info.name = it->get<std::string>();
        if (const auto sides = j.find("sides"); sides != j.end() && sides->is_object()) {
            for (std::size_t i = 0; i < 2; ++i) {
                const auto side = sides->find(i == 0 ? "A" : "B");
                if (side == sides->end() || !side->is_object()) continue;
                if (const auto n = side->find("name"); n != side->end() && n->is_string()) {
                    info.sides[i] = n->get<std::string>();
                }
            }
        }
    } catch (const std::exception&) {
    }
    return info;
}

}  // namespace wh40k::client
