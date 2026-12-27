#pragma once

// M38 (D-055): the start screen the exe opens on. D-190 part 32 (the mockups'): a rail with the ways in on the left and
// the picked page on the right: a new battle with the army builder's two lists, the ready-made scenarios, the replays,
// or the settings.

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "army_builder.hpp"
#include "new_battle.hpp"
#include "settings.hpp"

namespace wh40k::client {

// What the player chose on the start screen this frame.
struct StartRequest {
    // CustomBattle: M75, the army builder; StartBattle (part 32): the battle of the "New battle" page.
    enum class Kind { None, Play, ContinueSaved, WatchReplay, Quit, CustomBattle, StartBattle, Controls };
    Kind kind = Kind::None;
    GameMode mode = GameMode::Hotseat;  // Play
    std::string replay;                 // WatchReplay: relative to the data root
};

struct StartContext {
    std::filesystem::path data_root;  // holds data/scenarios and tests/replays
    bool save_exists = false;         // "Continue" is offered
    std::string save_label;           // where the save is
    std::string message;              // e.g. why the last choice failed
    std::string version;
    ArmyBuilder* builder = nullptr;   // the new battle's; nullptr when it couldn't be opened (the message says why)
};

class StartScreen {
public:
    // Re-reads the scenario, replay and army folders and the save (when the screen is shown).
    void refresh(const std::filesystem::path& data_root, const std::filesystem::path& save);
    // The page the army builder goes back to.
    void show_new_battle() { page_ = Page::NewBattle; }
    // Draws the screen over the whole window and edits `settings` (and the builder's battle) in place.
    StartRequest draw(AppSettings& settings, const StartContext& ctx);

private:
    enum class Page { Continue, NewBattle, Builder, Scenarios, Replays, Settings };  // the rail's order

    void draw_rail(const StartContext& ctx, float width, StartRequest& out);
    // A page's amber button: pressed, or Enter.
    [[nodiscard]] bool page_action(const std::string& label, bool enabled, float width);
    void draw_continue(const StartContext& ctx, StartRequest& out);
    void draw_builder_page(const StartContext& ctx, StartRequest& out);
    void draw_new_battle(AppSettings& s, const StartContext& ctx, StartRequest& out);
    void draw_army(ArmyBuilder& b, core::Side side, AppSettings& s, const ImVec2& size, StartRequest& out);
    void draw_change(ArmyBuilder& b, core::Side side, AppSettings& s, StartRequest& out);
    void draw_mission(ArmyBuilder& b, const ImVec2& size);
    void draw_mission_change(ArmyBuilder& b);
    void draw_play_options(AppSettings& s);
    void draw_scenarios(AppSettings& s, StartRequest& out);
    void draw_replays(StartRequest& out);
    void draw_settings(AppSettings& s);
    void sync_views(const ArmyBuilder& b, core::Side human);  // the cards and the map, made again when the battle changed

    Page page_ = Page::NewBattle;
    bool enter_ = false;  // Enter pressed this frame, with nothing else using it
    std::vector<std::string> scenarios_;
    std::vector<ScenarioInfo> infos_;  // each scenario's
    std::vector<std::string> replays_;
    std::vector<std::string> replay_dates_;  // look A (D-190, part 4): each replay's day, newest first
    std::size_t replay_index_ = 0;
    std::size_t saved_lists_ = 0;
    std::string save_summary_;
    std::string note_;  // why the last change to the battle was refused
    struct Views {
        std::array<core::ArmyList, 2> armies;
        std::optional<core::MissionPackChoice> pack;
        GameMode mode = GameMode::Hotseat;
        core::Side human = core::Side::A;
        core::BattleSize size = core::BattleSize::Incursion;
        std::array<ArmyCard, 2> cards;
        std::optional<core::GameState> map;
    };
    std::optional<Views> views_;
    int scale_percent_ = 100;
    bool scale_active_ = false;
};

}  // namespace wh40k::client
