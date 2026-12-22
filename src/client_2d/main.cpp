// wh40k_client_2d (M12): hotseat play and replay viewing. The client never mutates game state itself: every
// game change is a GameAction submitted through GameSession, which validates it with the engine before
// applying it (D-024). Replays are stepped through Timeline (read-only).
//
// Usage: wh40k_client_2d [--replay <file>] [--frame <n>] [--zoom <px per mm>] [--screenshot <file.png>]
//                        [--steps <n>] [--select <unit id>] [--select-model <model id>] [--seed <n>]
//                        [--scenario <file>] [--dice <n>] [--menu <0|1>] [--bot A|B|both|none]
//                        [--bot-speed slow|normal|fast|instant] [--bot-steps <n>]
//                        [--load <save.json>] [--pick-dice <i,j,...>]
//   M38 (D-055): with no flags the exe opens on the start screen and uses the settings saved next to it. Any flag
//   skips the start screen and runs with the default settings (nothing is read or saved), so scripted runs are
//   reproducible; --menu 1 shows the start screen anyway (for screenshots).
//   --steps n: in a new game, click the first decision button n times (for screenshots and smoke tests).
//   --seed n: the dice seed for the first new game (M13; the panel can change it for later games).
//   --scenario file: the scenario for new games (default data/scenarios/incursion_terrain_44x60.json, M88).
//   --dice n: 1 keeps the dice pop-ups the --steps rolls made (otherwise dropped), 2 also shows the first
//             card's faces (M20, for screenshots).
//   M39 (D-054): --bot: the sides the bot plays in the first game (default none: hotseat); --bot-speed sets its
//   pacing (D-085, M85: one bot, so no --bot-level); --bot-steps n: after --steps, run up to n bot decisions at once
//   before the first frame (it stops at a human's decision; their dice pop-ups are dropped unless --dice).
//   M45: --bot-steps prints "bot-steps: <taken> of <n> bot actions taken" to stdout (package.ps1 checks it).
//   M61: --load <save.json>: start on a saved game (the sidebar's Save / Load format), for screenshots of decisions
//   --steps can't reach. Not with --scenario, --replay or --seed. The save's players unless --bot is
//   given. A missing or unreadable file, or one that fails to load, exits with code 2.
//   M61: --pick-dice <i,j,...>: pick those wound dice (0-based) in the first re-roll pop-up, as clicks would (for
//   screenshots); it submits nothing.
//   M63: --click-units <id,id,...>: click those units on the board in the first decision it handles, as clicks would
//   (a shooter, then a target, opens the target's weapon menu next to it); it stops before a click that submits.
//   M66: --turn <model>:<deg>[:<dx>,<dy>]: in the first decision that moves that model, start dragging it (grabbed at
//   its centre), turned <deg> degrees from its facing, the cursor <dx>, <dy> inches from it (for screenshots of the
//   turn preview and the reach area at a facing); it submits nothing.
//   M75 (D-082): --builder 1 opens the army builder ("Custom battle"); --army-a <file>, --army-b <file>, --first A|B and
//   --deploy auto|hand start a custom battle with those lists (a side without one keeps its stock army), or preload
//   the builder with --builder 1. Not with --scenario, --replay or --load. In the builder, --select <unit id> selects
//   that unit (side A's units first, as the battle numbers them) and --open-slot <group>:<slot> opens one of its
//   wargear combos (for screenshots); they change nothing.
//   M76 (D-082 part 2): --deploy-unit <unit>:<dx>,<dy>[:<model>:<x>,<y>]: in the first set-up decision of that unit's side
//   (hand deployment, D-081), start placing it by hand at the engine's proposal moved (dx, dy) inches, one model
//   optionally put at (x, y) inches; --turn also starts a turned drag of a model being placed. Neither submits anything.

#include <imgui.h>
#include <raylib.h>
#include <rlImGui.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <optional>
#include <random>
#include <variant>
#include <string>
#include <tuple>
#include <vector>

#include "action_text.hpp"
#include "army_rules_view.hpp"
#include "army_builder.hpp"
#include "army_builder_screen.hpp"
#include "layout_editor_screen.hpp"
#include "mission_panel.hpp"
#include "mission_view.hpp"
#include "attack_forecast.hpp"
#include "attack_forecast_ai.hpp"
#include "attack_view.hpp"
#include "auto_actions.hpp"
#include "base_shape.hpp"
#include "battlefield_view.hpp"
#include "board_interaction.hpp"
#include "board_view.hpp"
#include "attach_plan.hpp"
#include "bot.hpp"
#include "bot_driver.hpp"
#include "bot_log.hpp"
#include "camera.hpp"
#include "casualty_order.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/movement.hpp"
#include "core/state/mission_pack.hpp"
#include "core/engine/replay.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/units.hpp"
#include "core/state/deployment.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"
#include "core/state/queries.hpp"
#include "core/version.hpp"
#include "datasheet_view.hpp"
#include "pregame_notice.hpp"
#include "decision_panel.hpp"
#include "decision_view.hpp"
#include "deploy_plan.hpp"
#include "dice_cards.hpp"
#include "dice_popup.hpp"
#include "drop_fix.hpp"
#include "event_text.hpp"
#include "help_widgets.hpp"
#include "launch_options.hpp"
#include "measure.hpp"
#include "move_plan.hpp"
#include "overlays.hpp"
#include "phase_track.hpp"
#include "reach_area.hpp"
#include "reroll_popup.hpp"
#include "saved_game.hpp"
#include "session.hpp"
#include "settings.hpp"
#include "start_screen.hpp"
#include "summaries.hpp"
#include "terrain_view.hpp"
#include "timeline.hpp"
#include "undo_groups.hpp"
#include "unit_style.hpp"
#include "watch_controls.hpp"

namespace wh40k::client {
namespace {

namespace fs = std::filesystem;

constexpr int kWindowWidth = 1400;
constexpr int kWindowHeight = 860;
// Sizes at UI scale 1 (D-028); multiplied by ui_scale().
constexpr float kPanelWidth = 440.0f;
constexpr float kHandlePx = 11.0f;
constexpr float kDragThresholdPx = 3.0f;
constexpr float kRulerText = 18.0f;
constexpr float kFontSize = 15.0f;
const Color kFixCue{255, 200, 90, 200};  // D-052: the cursor's outline and line to a fixed drop
// D-074 part 3 (03.01 Rotating a Model): Q and E turn a dragged oval this much (counter-clockwise and clockwise),
// Shift+wheel this much a notch.
constexpr float kTurnStepDeg = 15.0f;
constexpr float kFineTurnStepDeg = 5.0f;
// The folder holding data/: next to the exe when it has been copied out of the build (a zipped
// distribution), otherwise the source tree it was built from.
fs::path find_data_root() {
    const fs::path exe_dir = fs::path(GetApplicationDirectory());
    std::error_code ec;
    if (fs::exists(exe_dir / "data/scenarios", ec)) return exe_dir;
    return fs::path(WH40K_REPO_ROOT);
}
const fs::path kRepoRoot = find_data_root();
const fs::path kReplayDir = kRepoRoot / "tests/replays";
const fs::path kSavePath = kRepoRoot / "saves/game.json";              // gitignored

// D-084 (M86): custom battles play the objective mission; D-087 (M88): fought over the terrain scenario's terrain,
// whose areas link to its mission's objectives by name. M93 (D-094): so the mission comes from the terrain scenario
// (its objectives are terrain objectives, 14.01); without that file, the objective scenario's (objective markers,
// 14.01.01) on a bare battlefield; without either, none, and battles are decided on points destroyed (D-076).
void give_mission(ArmyBuilder& builder) {
    try {
        builder.load_mission(resolve_data_path(kRepoRoot, kTerrainScenario));
        builder.load_terrain(resolve_data_path(kRepoRoot, kTerrainScenario));
        return;
    } catch (const std::exception&) {
        builder.set_terrain(std::nullopt);
    }
    try {
        builder.load_mission(resolve_data_path(kRepoRoot, kObjectiveScenario));
    } catch (const std::exception&) {
        builder.set_mission(std::nullopt);
    }
}
const fs::path kExportPath = kRepoRoot / "replays/exported_replay.json";  // gitignored
// M38 (D-055): the saved settings live next to the exe (under build/ in a source build, so not in the repo).
fs::path settings_path() { return fs::path(GetApplicationDirectory()) / "vibehammer_settings.json"; }

std::string side_name(core::Side s) { return s == core::Side::A ? "Side A" : "Side B"; }

float distance_px(Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

enum class Mode { Menu, Play, Replay, Builder };  // Menu: the start screen (M38); Builder: the army builder (M75)

// M75: what the command line asked of the army builder: preloaded (--army-a, ...), opened (--builder 1) or a custom
// battle started from it.
struct LaunchCustom {
    std::optional<ArmyBuilder> builder;
    bool open_builder = false;
    bool start = false;
};

// A drag on the board: one model's next straight line, or the whole unit (the "Move unit" handle).
struct Drag {
    bool whole_unit = false;
    core::ModelId model;     // whole_unit: unused
    core::UnitId unit;
    core::Position grab;     // world position where the drag started
    core::Position current;  // world position of the cursor now
    Vector2 grab_screen{0, 0};
    // D-052 ("Fix illegal moves"): where the drag's straight line starts (the model, or the grab point for
    // the whole unit) and the region a refused drop is fixed into (none if the model can't be moved).
    core::Position from;
    std::optional<ReachRegion> fix;
    core::Position drop;             // where letting go drops now: the cursor, or the fixed spot
    std::optional<FixedDrop> fixed;  // set when `drop` is a fixed spot
    bool refused = false;            // the fix is on but found no spot for a refused drop
    // D-075: the model's centre when it was grabbed: it keeps the grab offset from the cursor (drag_drop).
    core::Position model_at_grab;
    // D-074 part 3: the facing it is dragged at (Q / E, Shift+wheel), for an oval (`can_turn`); its facing when grabbed
    // otherwise. `scripted`: started by --turn, so the mouse doesn't move it.
    bool can_turn = false;
    float facing = 0.0f;
    float start_facing = 0.0f;
    bool scripted = false;
    [[nodiscard]] bool turned() const { return can_turn && core::footprint_turn_deg(start_facing, facing) != 0.0; }
};

// M76 (D-082 part 2): a drag of the unit being placed by hand (D-081): the whole block (a press on the ghost or its
// diamond) or one model (Shift-press on it). The placement changes only when it is let go; meanwhile the ghost is drawn
// where it would be dropped, with core's verdict on that spot.
struct DeployDrag {
    bool whole_unit = true;
    core::ModelId model;           // !whole_unit: the model dragged
    core::Position grab;           // world position where the drag started
    core::Position current;        // world position of the cursor now
    Vector2 grab_screen{0, 0};
    core::Position model_at_grab;  // D-075: the model's centre when grabbed (it keeps the grab offset)
    bool can_turn = false;         // an oval, or the whole block: Q / E and Shift+wheel turn it (03.01, D-074)
    float turn_deg = 0.0f;         // how far it has been turned in this drag (counter-clockwise positive)
    bool scripted = false;         // started by --turn: the mouse doesn't move it
};

// D-035: the measuring ruler, from a left-press on nothing clickable.
struct Measure {
    core::Position start;  // world position of the press
    Vector2 grab_screen{0, 0};
};

// The fixed layout's windows (D-028): placed by the client, not the player.
constexpr ImGuiWindowFlags kFixed = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBringToFrontOnFocus;

class App {
public:
    // M38 (D-055): `settings` are the saved ones (persist: written back when they change) or, in a scripted run,
    // the defaults with the CLI's overrides (never written). The game starts on the start screen if `menu`.
    App(AppSettings settings, bool persist, std::optional<std::string> scenario_override, bool menu, BotSides bots,
        std::optional<LoadedGame> loaded = std::nullopt, LaunchCustom custom = {})
        : settings_(std::move(settings)), saved_settings_(settings_), persist_(persist), bot_sides_(bots) {
        builder_ = std::move(custom.builder);  // M75
        if (scenario_override) scenario_override_ = fs::path(*scenario_override);
        std::snprintf(path_, sizeof(path_), "%s", (kReplayDir / "m11_full_game.json").string().c_str());
        std::snprintf(save_path_, sizeof(save_path_), "%s", kSavePath.string().c_str());
        std::snprintf(export_path_, sizeof(export_path_), "%s", kExportPath.string().c_str());
        if (menu) {
            open_menu();
        } else if (loaded) {
            start_loaded(std::move(*loaded), "the --load save");  // M61
        } else if (custom.open_builder) {
            open_builder();  // M75: --builder 1
        } else if (custom.start && builder_) {
            custom_setup_ = builder_->setup();  // M75: --army-a, --army-b, --first, --deploy
            new_game();
        } else {
            new_game();
        }
    }

    bool quit_requested() const { return quit_; }

    // M38: write the settings if they changed since the last write (only in a run that persists them).
    void save_settings_if_changed() {
        if (!persist_ || settings_ == saved_settings_) return;
        saved_settings_ = settings_;  // tried once per change, so a read-only folder doesn't retry every frame
        if (!save_settings(settings_path(), settings_)) {
            status_ = "Could not save the settings to " + settings_path().string();
        }
    }

    // D-038: a fresh seed, client side (core only ever sees the seed in GameState, so it stays
    // deterministic). Small enough to read and type back in.
    static std::uint64_t random_seed() {
        std::random_device device;
        return static_cast<std::uint64_t>(device() % 1000000000u);
    }

    void new_game() {
        try {
            // M13: the dice seed is chosen at game start (shown and editable in the panel). D-038: a new
            // random one each game unless "Fixed seed" is ticked.
            if (!settings_.fixed_seed) settings_.seed = random_seed();
            if (custom_setup_ && builder_) {
                // M75 (D-082): a custom battle is rebuilt from its setup (the two lists, first turn, deployment).
                const core::GameState initial =
                    custom_battle_state(*custom_setup_, builder_->factions(), builder_->resolver(), builder_->mission(),
                                        builder_->terrain(), builder_->data_root());  // M133: a pack's files
                start_session(GameSession::new_game(initial, settings_.seed, auto_roll_sides(), auto_decline_sides()));
                notice_open_ = persist_;  // M145 (D-147): the pre-game notice, on an interactive start
                status_ = "New game: " + initial.scenario_name + ", seed " + std::to_string(settings_.seed) + ". " +
                          players_text();
                auto_actions_as_group();  // D-036
                kept_steps_ = session_->history();  // D-183: nothing played yet
                return;
            }
            const fs::path scenario = scenario_path();
            start_session(GameSession::new_game(core::load_scenario(scenario, kRepoRoot), settings_.seed,
                                                auto_roll_sides(), auto_decline_sides()));
            notice_open_ = persist_;  // M145 (D-147)
            status_ = "New game: " + scenario_info(scenario).name + ", seed " + std::to_string(settings_.seed) + ". " +
                      players_text();
            auto_actions_as_group();  // D-036
            kept_steps_ = session_->history();  // D-183: nothing played yet
        } catch (const std::exception& e) {
            status_ = std::string("Could not load the scenario: ") + e.what();
        }
    }

    // The scenario for new games: --scenario, else the setting (relative to the data root).
    fs::path scenario_path() const {
        return scenario_override_ ? *scenario_override_ : resolve_data_path(kRepoRoot, settings_.scenario);
    }

    // M38 / M39: who plays which side.
    std::string players_text() const {
        if (!bot_sides_[0] && !bot_sides_[1]) return "Hotseat: each side acts when the panel names it.";
        if (bot_sides_[0] && bot_sides_[1]) return "Bot vs bot.";
        const core::Side bot = bot_sides_[0] ? core::Side::A : core::Side::B;
        return "The bot plays " + side_name(bot) + ".";
    }

    // ---- M75 (D-082): the army builder ----
    // Creates the builder on first use, on the last setup from the settings. False (with the reason in the status) if
    // the factions or stock armies can't be loaded.
    bool ensure_builder() {
        if (builder_) return true;
        try {
            builder_.emplace(kRepoRoot);
            give_mission(*builder_);  // D-084 (M86)
            builder_->apply(settings_.custom_battle);
            return true;
        } catch (const std::exception& e) {
            status_ = std::string("Could not open the army builder: ") + e.what();
            return false;
        }
    }

    void open_builder() {
        if (!ensure_builder()) return;
        open_menu();  // the game is discarded, as for the start screen
        mode_ = Mode::Builder;
        builder_screen_.open(*builder_);
        preview_.reset();
    }

    void draw_builder() {
        const BuilderRequest r = builder_screen_.draw(*builder_, settings_, status_);
        settings_.custom_battle = builder_->settings();  // M75: the builder opens on its last setup
        if (r.datasheet) {
            preview_ = builder_->preview_unit(r.datasheet->first, r.datasheet->second);
            if (!preview_) builder_screen_.set_message("The datasheet can be shown once the unit's own problems are fixed.");
        }
        if (preview_) draw_preview();
        switch (r.kind) {
            case BuilderRequest::Kind::None: break;
            case BuilderRequest::Kind::Back: open_menu(); break;
            case BuilderRequest::Kind::Start:
                status_.clear();
                custom_setup_ = builder_->setup();
                bot_sides_ = bot_sides_for(builder_->play_mode(), settings_.human_side);
                // M107 (D-109): a bot side's Muster Armies step: its list's free leader and support units attached
                // (ai::attach_leaders, the bot's `attach` key).
                for (std::size_t i = 0; i < 2; ++i) {
                    core::ArmyList& list = custom_setup_->armies[i];
                    const core::Faction* f = core::find_faction(builder_->factions(), list.faction);
                    // M114 (D-116): 23.01: a bot side's AIRCRAFT units into strategic reserves (rules knowledge).
                    if (bot_sides_[i]) list = ai::place_aircraft(list, builder_->resolver());
                    if (bot_sides_[i] && driver_.config().attaches() && f != nullptr) {
                        list = ai::attach_leaders(list, *f, builder_->resolver());
                    }
                    // M110 (D-112): then its Deep Strike units into strategic reserves (the bot's `reserves` key).
                    if (bot_sides_[i] && driver_.config().places_reserves() && f != nullptr) {
                        list = ai::place_reserves(list, *f, builder_->resolver());
                    }
                }
                new_game();  // on failure the builder stays open with the reason
                if (mode_ != Mode::Play) custom_setup_.reset();
                break;
        }
    }

    // D-034's datasheet window for a unit of the builder (built as a one-unit battle).
    void draw_preview() {
        const ImGuiIO& io = ImGui::GetIO();
        const float em = ImGui::GetFontSize();
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.45f), ImGuiCond_Appearing,
                                ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(std::min(em * 44.0f, io.DisplaySize.x * 0.9f), std::min(em * 30.0f, io.DisplaySize.y * 0.8f)),
                                 ImGuiCond_Appearing);
        const ImVec4 colour = to_imvec(side_color(preview_->side));
        ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(colour.x * 0.6f, colour.y * 0.6f, colour.z * 0.6f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_TitleBgActive, colour);
        bool open = true;
        const std::string title = "Datasheet: " + preview_->name + "##builder_sheet";
        const bool visible = ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse);
        ImGui::PopStyleColor(2);
        if (visible) {
            // M145 (D-147): labelled from the side's rules inventory when the battle will carry it.
            std::optional<core::ArmyRulesState> rules;
            if (builder_->army_rules()) {
                try {
                    rules.emplace();
                    rules->sides[core::side_index(preview_->side)] = builder_->inventory(preview_->side);
                } catch (const std::exception&) {
                    rules.reset();
                }
            }
            draw_datasheet(datasheet_view(*preview_, rules ? &*rules : nullptr));
        }
        ImGui::End();
        if (!open) preview_.reset();
    }

    // ---- M38: the start screen ----
    void open_menu() {
        mode_ = Mode::Menu;
        custom_setup_.reset();  // M75: the builder's Start sets it again
        session_.reset();  // the current game is discarded (the Files section can save it first)
        timeline_ = Timeline{};
        ++generation_;
        ++game_generation_;  // D-181 (item 9): a new game, not an undo
        panel_.reset();
        reasons_.clear();
        drag_.reset();
        reset_deployment_editor();  // M76
        measure_.reset();
        open_sheets_.clear();
        dice_.clear();
        before_dice_.reset();
        undo_groups_.clear();
        victory_pending_ = false;
        end_warning_.reset();
        leaving_.reset();
        kept_steps_.clear();
        menu_.clear();
        board_ = BoardInteraction();
        board_key_.reset();
        clear_selection();
        bot_sides_ = {false, false};
        driver_.invalidate();  // M39: any bot decision in progress is dropped
        bot_log_.clear();      // M45
        watch_.reset();
        status_.clear();  // the start screen shows only what goes wrong there
        start_screen_.refresh(kRepoRoot);
    }

    void draw_menu() {
        StartContext ctx;
        ctx.data_root = kRepoRoot;
        std::error_code ec;
        ctx.save_exists = fs::is_regular_file(save_path_, ec);
        ctx.save_label = save_path_;
        ctx.message = status_;
        ctx.version = std::string(core::engine_version());
        const StartRequest r = start_screen_.draw(settings_, ctx);
        switch (r.kind) {
            case StartRequest::Kind::None: break;
            case StartRequest::Kind::CustomBattle: open_builder(); break;  // M75
            case StartRequest::Kind::Play:
                scenario_override_.reset();  // the start screen's scenario from now on
                custom_setup_.reset();       // M75
                bot_sides_ = bot_sides_for(r.mode, settings_.human_side);
                new_game();
                break;
            case StartRequest::Kind::ContinueSaved:
                load_game();  // M39: with the save's players block (an old save loads as hotseat)
                break;
            case StartRequest::Kind::WatchReplay:
                std::snprintf(path_, sizeof(path_), "%s", resolve_data_path(kRepoRoot, r.replay).string().c_str());
                load_replay(path_);
                break;
            case StartRequest::Kind::Quit: quit_ = true; break;
        }
    }

    void start_session(GameSession session) {
        session_.emplace(std::move(session));
        kept_steps_ = session_->history();  // D-183: a loaded game is as its file
        leaving_.reset();
        mode_ = Mode::Play;
        panel_.reset();  // the editors belong to the old session
        ++generation_;
        ++game_generation_;  // D-181 (item 9): a new game, not an undo
        reasons_.clear();
        drag_.reset();
        reset_deployment_editor();  // M76: the placement and "Auto-place the rest" belong to the old game
        open_sheets_.clear();  // D-034
        notice_open_ = false;  // M145 (D-147): opened again by a new game only
        fit_pending_ = true;
        scroll_log_ = true;
        // D-033: no pop-ups for rolls made before this session started (a load, or the game start).
        dice_.clear();
        before_dice_.reset();
        dice_seen_ = session_->log().size();
        undo_groups_.clear();  // D-039
        victory_pending_ = false;  // D-038: only a game that ends while it is played shows the pop-up
        end_warning_.reset();
        // M39 (D-054): the bot starts afresh on the new game.
        driver_.set_config(ai::BotConfig{});
        driver_.invalidate();
        watch_.reset();  // M45
        bot_reason_.clear();
        bot_log_.clear();
        sync_auto_answers();  // D-095, D-096: a loaded game may be waiting for a roll or a window
    }

    // D-095 (M94): the sides whose rolls the session makes by itself: a bot's, and a human's while the dice pop-ups are
    // off. With them on, a human's roll waits for the Roll button on its pre-roll card.
    std::array<bool, 2> auto_roll_sides() const {
        return {bot_sides_[0] || !settings_.show_dice, bot_sides_[1] || !settings_.show_dice};
    }

    // D-096 (M95): the sides whose reaction windows the session declines by itself: a bot's when its config plays no
    // stratagem, and a human's while "Offer stratagems" is off. Otherwise the window waits for the side's answer.
    std::array<bool, 2> auto_decline_sides() const {
        const bool bot_declines = !driver_.config().plays_stratagems();
        return {bot_sides_[0] ? bot_declines : !settings_.offer_stratagems,
                bot_sides_[1] ? bot_declines : !settings_.offer_stratagems};
    }

    // D-095, D-096: tells the session, and makes a roll or declines a window that is now automatic at once (in the last
    // Undo group, as the automatic steps are).
    void sync_auto_answers() {
        if (!session_) return;
        const std::array<bool, 2> rolls = auto_roll_sides();
        const std::array<bool, 2> declines = auto_decline_sides();
        for (const core::Side side : {core::Side::A, core::Side::B}) {
            session_->set_auto_roll(side, rolls[core::side_index(side)]);
            session_->set_auto_decline(side, declines[core::side_index(side)]);
            // D-097 (M96): a bot's session also declines the windows that offer only stratagems its config doesn't play.
            session_->set_declined_stratagems(side, bot_sides_[core::side_index(side)]
                                                        ? driver_.config().declined_stratagems()
                                                        : std::vector<core::Stratagem>{});
            // D-108 (M106): a bot that makes no scout move has its scout moves skipped by the session.
            session_->set_auto_skip_scouts(side, bot_sides_[core::side_index(side)] &&
                                                     !driver_.config().plays_scouts(side, session_->state().first_turn));
        }
        if (core::roll_pending(session_->state()) && session_->auto_roll(session_->pending()->side)) {
            const auto& d = std::get<core::decision::RollDice>(session_->pending()->kind);
            submit_one(core::action::RollDice{d.roll, d.unit});  // the session makes any that follow
        } else if (session_->declines_window()) {
            submit_one(core::action::DeclineStratagems{});
        } else if (session_->skips_scout_move()) {
            submit_one(*core::unrecorded_pre_battle_answer(session_->state()));  // D-108
        }
    }

    // D-096: a human's reaction window waits for its answer.
    bool human_window_waiting() const {
        return mode_ == Mode::Play && session_ && core::window_pending(session_->state()) &&
               !session_->declines_window() && !bot_sides_[core::side_index(session_->pending()->side)];
    }

    // D-096: a human's roll with a window before it (Insane Bravery) waits on the roll's face-down card (the dice
    // pop-ups on). Cheap: no card is built.
    bool window_prompt_up() const {
        if (!settings_.show_dice || !human_window_waiting() || dice_.active()) return false;
        const std::optional<core::WindowInfo> w = core::window_info(session_->state());
        return w && w->timing == core::WindowTiming::BeforeRoll;
    }

    // D-096: that roll's card.
    std::optional<DiceCard> window_prompt_card() const {
        if (!window_prompt_up()) return std::nullopt;
        return window_prompt(session_->state(), session_->log());
    }

    // D-096: whether `card` (the one showing) is the roll a human's window waits after: the last card, its roll's.
    bool card_has_window(const DiceCard& card) const {
        return dice_.current() == &card && dice_.showing_last() && human_window_waiting() &&
               is_window_card(session_->state(), card);
    }

    // D-096: the picks of a human's window, for the rolled card it waits after, or nullptr.
    StratagemPicks* card_window_picks() {
        const DiceCard* card = dice_.current();
        if (card == nullptr || !card_has_window(*card)) return nullptr;
        return take_cli_picks(panel_.stratagem_picks(*session_));
    }

    // D-096: a human's window after a roll whose card isn't showing: the window's pop-up card (cached per step).
    const DiceCard* window_popup_card() {
        if (dice_.active() || !human_window_waiting()) return nullptr;
        const std::pair<std::size_t, std::uint64_t> key{session_->history().size(), generation_};
        if (window_card_key_ != key) {
            window_card_key_ = key;
            window_card_ = window_card(session_->state(), session_->log());
        }
        return window_card_ ? &*window_card_ : nullptr;
    }

    // --pick-dice (M61, M95): the dice the first pop-up with dice to pick picks, as clicks would; once.
    StratagemPicks* take_cli_picks(StratagemPicks* picks) {
        if (picks == nullptr) return nullptr;
        for (const std::size_t i : cli_dice_picks_) picks->pick(i);
        cli_dice_picks_.clear();
        return picks;
    }

    // D-096: a window's answer. Declining is like making a roll: no Undo group of its own (Undo takes it back with the
    // input that led to its roll, D-039); a stratagem is an input of its own.
    void submit_window_answer(const core::GameAction& answer) {
        if (std::holds_alternative<core::action::DeclineStratagems>(answer)) {
            if (submit_one(answer)) run_auto_actions_now();
        } else {
            submit(answer);
        }
    }

    // D-095: a human's roll waits for its Roll button (dice pop-ups on), and no card is still showing.
    bool human_roll_waiting() const {
        return mode_ == Mode::Play && session_ && core::roll_pending(session_->state()) &&
               !session_->auto_roll(session_->pending()->side) && !bot_sides_[core::side_index(session_->pending()->side)];
    }

    // D-095: the pre-roll card of the human's roll waiting now, if any.
    std::optional<DiceCard> roll_prompt_card() const {
        if (!human_roll_waiting() || dice_.active()) return std::nullopt;
        return roll_prompt(session_->state(), session_->log());
    }

    // D-095: the player pressed Roll: the roll is made (a step of the session's, but no Undo group of its own: Undo
    // takes it back with the input that led to it, D-039), its card tumbles at once, then the automatic steps follow.
    void submit_roll(const core::GameAction& roll) {
        if (!submit_one(roll)) return;
        dice_.start_rolling();
        run_auto_actions_now();
    }

    // --dice: keep (1) or also reveal (2) the pop-ups the --steps rolls made; otherwise drop them.
    void cli_dice(int mode) {
        if (mode <= 0) dice_.clear();
        if (mode >= 2) dice_.reveal();
    }

    void save_game() {
        if (!session_) return;
        try {
            save_game_file(save_path_, *session_, SavePlayers{bot_sides_});  // M39: and its players
            kept_steps_ = session_->history();  // D-183
            status_ = std::string("Saved to ") + save_path_;
        } catch (const std::exception& e) {
            status_ = std::string("Could not save: ") + e.what();
        }
    }

    void load_game() {
        try {
            start_loaded(load_game_file(save_path_), save_path_);
        } catch (const std::exception& e) {
            status_ = std::string("Could not load the save: ") + e.what();
        }
    }

    // A loaded game, with its players (M39, D-054: an old save has no players block, so hotseat).
    void start_loaded(LoadedGame loaded, const std::string& from) {
        custom_setup_.reset();  // M75: "New game" after a load starts the scenario, as before
        bot_sides_ = loaded.players.bots;
        start_session(std::move(loaded.session));
        status_ = "Loaded " + from + " (seed " + std::to_string(session_->seed()) + "). " + players_text();
    }

    void export_replay() {
        if (!session_) return;
        try {
            const fs::path path = export_path_;
            if (path.has_parent_path()) fs::create_directories(path.parent_path());
            core::save_replay(session_->to_replay("Exported from VibeHammer: " +
                                                  std::to_string(session_->history().size()) + " steps, seed " +
                                                  std::to_string(session_->seed()) + "."),
                              path);
            status_ = "Exported replay to " + path.string();
        } catch (const std::exception& e) {
            status_ = std::string("Could not export the replay: ") + e.what();
        }
    }

    bool load_replay(const fs::path& requested) {
        fs::path path = requested;
        if (!fs::exists(path) && fs::exists(kRepoRoot / path)) path = kRepoRoot / path;
        try {
            const core::Replay replay = core::load_replay(path);
            timeline_ = Timeline::from_replay(replay, kRepoRoot, "Replay: " + path.filename().string());
            custom_setup_.reset();  // M75: "New game" from a replay starts the scenario, as before
            ++generation_;
            ++game_generation_;  // D-181 (item 9): a new game, not an undo
            frame_ = 0;
            mode_ = Mode::Replay;
            status_ = replay.description;
            fit_pending_ = true;
            scroll_log_ = true;
            return true;
        } catch (const std::exception& e) {
            status_ = std::string("Could not load replay: ") + e.what();
            return false;
        }
    }

    void go_to(std::size_t frame) {
        if (timeline_.size() == 0) return;
        frame_ = std::min(frame, timeline_.size() - 1);
        scroll_log_ = true;
    }

    // --steps: click the first decision button (never a template) `n` times. It stops at the bot's decision
    // (D-054: the human's buttons don't answer it).
    void auto_steps(int n) {
        for (int i = 0; i < n && mode_ == Mode::Play && session_ && session_->pending() && !bot_deciding(); ++i) {
            const DecisionView view = make_decision_view(session_->legal_offered());  // D-099: as the panel shows them
            if (view.buttons.empty()) break;
            if (std::holds_alternative<core::action::RollDice>(view.buttons.front())) {
                submit_roll(view.buttons.front());  // D-095: as the Roll button on the pre-roll card
            } else if (std::holds_alternative<core::action::DeclineStratagems>(view.buttons.front())) {
                submit_window_answer(view.buttons.front());  // D-096: as "Keep the roll" on the rolled card
            } else {
                submit(view.buttons.front());
            }
        }
    }

    // --bot-steps (M39): up to `n` bot decisions now, at once, before the first frame. Stops at a human's
    // decision.
    void bot_steps(int n) {
        int taken = 0;
        for (int i = 0; i < n && mode_ == Mode::Play && session_ && bot_deciding(); ++i) {
            const ai::BotChoice c = driver_.decide_now(session_->state(), session_->pending()->side);
            if (!submit_bot(c)) break;
            ++taken;
        }
        // M45: package.ps1's second smoke test checks the bot really acted.
        if (n > 0) std::printf("bot-steps: %d of %d bot actions taken\n", taken, n);
    }

    // --pick-dice (M61): the wound dice the first re-roll pop-up picks, as clicks would.
    void pick_dice(std::vector<std::size_t> dice) { cli_dice_picks_ = std::move(dice); }
    // --pick-models (M62): the models the first casualty decision picks on the board, as clicks would.
    void pick_models(std::vector<unsigned> models) { cli_model_picks_ = std::move(models); }
    // --click-units (M63): the units clicked on the board in the first decision it handles, as clicks would.
    void click_units(std::vector<unsigned> units) { cli_unit_clicks_ = std::move(units); }
    // --open-slot (M75): open that wargear combo of the builder's selected unit, for screenshots.
    void open_slot(std::optional<std::pair<std::size_t, std::size_t>> slot) {
        if (slot) builder_screen_.open_slot(slot->first, slot->second);
    }
    // --open-notice 1 (M145, D-147): the pre-game notice over the game the run starts.
    void open_notice(bool open) {
        if (open && mode_ == Mode::Play) notice_open_ = true;
    }
    // --open-stratagems (M153, D-155): the sidebar's Stratagems panel open on that side's list.
    void open_stratagems(std::optional<core::Side> side) {
        if (!side) return;
        stratagems_open_ = true;
        stratagems_side_ = *side;
    }
    // --open-add, --open-detachments (M140): open a side's add-unit list or detachment list in the builder.
    void open_builder_lists(const std::optional<std::pair<core::Side, std::string>>& add,
                            std::optional<core::Side> detachments) {
        if (add) builder_screen_.open_add(add->first, add->second);
        if (detachments) builder_screen_.open_detachments(*detachments);
    }
    // --turn (M66): a scripted drag of that model, turned, for screenshots.
    void cli_turn(std::optional<CliTurn> turn) { cli_turn_ = turn; }
    // --deploy-unit (M76): a unit placed by hand, moved, for screenshots.
    void cli_deploy_unit(std::optional<CliDeployUnit> d) { cli_deploy_ = d; }

    void select(std::optional<unsigned> unit, std::optional<unsigned> model) {
        if (mode_ == Mode::Builder && builder_ && unit && *unit >= 1) {
            // M75: the builder's unit with that id in the battle (side A's units first).
            const std::size_t a = builder_->list(core::Side::A).units.size();
            const std::size_t i = *unit - 1;
            if (i < a) {
                builder_->select(core::Side::A, i);
            } else {
                builder_->select(core::Side::B, i - a);
            }
            return;
        }
        if (unit) selected_unit_ = core::UnitId{*unit};
        if (model) selected_model_ = core::ModelId{*model};
    }

    void set_zoom(float px_per_mm) { camera_.set_zoom(px_per_mm, board_centre()); }

    // D-028: the UI scale is the screen's scale times the user's "UI scale" slider.
    void set_auto_scale(float scale) { auto_scale_ = scale; }
    float ui_scale() const { return std::clamp(auto_scale_ * settings_.ui_scale, 0.75f, 3.0f); }
    float panel_width() const { return kPanelWidth * ui_scale(); }

    void apply_scale() {
        const float s = ui_scale();
        if (s == applied_scale_) return;
        if (applied_scale_ == 0.0f) base_style_ = ImGui::GetStyle();
        ImGuiStyle& style = ImGui::GetStyle();
        style = base_style_;
        style.ScaleAllSizes(s);
        style.FontSizeBase = kFontSize;
        style.FontScaleDpi = s;
        applied_scale_ = s;
        fit_pending_ = true;
    }

    void frame() {
        if (menu_requested_) {  // M38: asked for while the last frame was drawn
            menu_requested_ = false;
            open_menu();
        }
        apply_scale();
        if (mode_ == Mode::Menu) {
            ClearBackground(Color{18, 20, 24, 255});
            draw_menu();
            save_settings_if_changed();
            return;
        }
        if (mode_ == Mode::Builder) {  // M75
            ClearBackground(Color{18, 20, 24, 255});
            draw_builder();
            save_settings_if_changed();
            return;
        }
        if (!dice_.active() && before_dice_) {
            before_dice_.reset();  // D-033: the last pop-up closed: show the game as it is now
            scroll_log_ = true;
        }
        watch_round();  // D-181 (item 9)
        watch_phase();  // D-181 (item 5)
        bot_tick();  // M39 (D-054)
        ClearBackground(Color{24, 26, 30, 255});
        if (!has_view()) {
            // No game and no replay (e.g. the scenario could not be loaded): show why, and the panel can
            // still load a save or a replay.
            const int size = static_cast<int>(kRulerText * ui_scale());
            DrawText(status_.c_str(), size, size, size, RAYWHITE);
            draw_ui();
            save_settings_if_changed();
            return;
        }
        if (fit_pending_ || IsWindowResized()) {
            camera_.fit(state().battlefield.width_mm, state().battlefield.depth_mm, board_area());
            fit_pending_ = false;
        }
        sync_board();
        // D-035: a ruler whose release happened over a window (and so was not seen) ends here.
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) measure_.reset();
        const ImGuiIO& io = ImGui::GetIO();
        if (!io.WantCaptureMouse) handle_mouse();
        if (!io.WantCaptureKeyboard) handle_keys();

        // D-029: units that can't be clicked now are drawn slightly grey.
        std::optional<core::UnitId> emphasised;
        if (!io.WantCaptureMouse && board_.waiting_for_click()) {
            if (const auto h = model_at(state(), camera_, GetMousePosition()); h && board_.clickable(h->unit->id)) {
                emphasised = h->unit->id;
            }
        }
        // M76 (D-082 part 2): the zone of a human setting a unit up is highlighted.
        const std::optional<core::Side> zone =
            deploying_human() ? std::optional<core::Side>(session_->pending()->side) : std::nullopt;
        draw_board(
            state(), camera_, [this](core::UnitId id) { return board_.greyed(id); }, emphasised, ui_scale(),
            [this](core::UnitId unit, core::ModelId model) { return board_.model_dimmed(unit, model); }, zone);
        std::vector<Ring> rings = plan_overlays(state(), selected_model_, overlays_);
        // M106 (D-108): placing a unit with Infiltrators by hand: the part of the battlefield more than 8" from the
        // enemy's zone, and 8" round each enemy model (24.20).
        const std::optional<InfiltratorsView> infiltrators =
            deploying_human() && deploy_plan_ ? infiltrators_view(state(), deploy_plan_->unit()) : std::nullopt;
        if (infiltrators) {
            if (infiltrators->open) {
                DrawRectangleRec(camera_.to_screen(*infiltrators->open),
                                 ColorAlpha(side_color(session_->pending()->side), 0.10f));
            }
            if (overlays_.engagement) rings.insert(rings.end(), infiltrators->rings.begin(), infiltrators->rings.end());
        }
        // M110 (D-112): an ingress move by hand: the 6" strips along the edges it may stand in (cut at the opponent's
        // zone before battle round 3; the whole battlefield with Deep Strike), and 8" round each enemy model (20.04).
        const std::optional<IngressView> ingress =
            deploying_human() && deploy_plan_ ? ingress_view(state(), deploy_plan_->unit()) : std::nullopt;
        if (ingress) {
            for (const core::Rect& r : ingress->open) {
                DrawRectangleRec(camera_.to_screen(r), ColorAlpha(side_color(session_->pending()->side), 0.10f));
            }
            rings.insert(rings.end(), ingress->rings.begin(), ingress->rings.end());
        }
        // M111 (D-113): a disembark set up by hand: the circle its models stay wholly within (3" or 6" round the
        // TRANSPORT model, as it was for an emergency disembark), and 8" round each enemy model after an ingress move.
        const std::optional<DisembarkView> disembark =
            deploying_human() && deploy_plan_ ? disembark_view(state(), deploy_plan_->unit()) : std::nullopt;
        if (disembark) {
            DrawCircleV(camera_.to_screen(disembark->centre), camera_.to_px(disembark->radius_mm),
                        ColorAlpha(side_color(session_->pending()->side), 0.10f));
            DrawCircleLinesV(camera_.to_screen(disembark->centre), camera_.to_px(disembark->radius_mm),
                             ColorAlpha(side_color(session_->pending()->side), 0.8f));
            rings.insert(rings.end(), disembark->rings.begin(), disembark->rings.end());
        }
        ring_circles_ = ring_circles(state(), rings, drag_overrides(), drag_facings());
        // M153 (D-155): the army rules' auras (22.01), drawn with the other rings; the units in them are marked.
        auras_ = overlays_.auras ? aura_views(state()) : std::vector<AuraView>{};
        for (const Circle& c : aura_circles(state(), auras_)) ring_circles_.push_back(c);
        // Rings stop at the battlefield edge (no model can be beyond it).
        const Rectangle field = camera_.to_screen(core::Rect{0.0f, 0.0f, state().battlefield.width_mm,
                                                             state().battlefield.depth_mm});
        BeginScissorMode(static_cast<int>(field.x), static_cast<int>(field.y), static_cast<int>(field.width),
                         static_cast<int>(field.height));
        draw_reach();  // D-040: under the rings
        draw_overlays(camera_, outline_arcs(ring_circles_), ui_scale());
        draw_ring_paths(camera_, outline_paths(ring_circles_), ui_scale());  // D-074 part 3: oval rings
        draw_aura_marks();  // M153 (D-155)
        EndScissorMode();
        draw_selection_and_moves();
        draw_deploy_ghost();  // M76: over the battlefield's models
        draw_measure();
        draw_ui();
        save_settings_if_changed();
    }

private:
    // Something to show: a live game in Play mode, a loaded replay in Replay mode.
    bool has_view() const {
        if (mode_ == Mode::Menu || mode_ == Mode::Builder) return false;
        return mode_ == Mode::Play ? session_.has_value() : timeline_.size() > 0;
    }

    // What is drawn. Precondition: has_view(). D-033: while dice pop-ups show, the moment the dice were
    // rolled (the state before that action), so the board and bars don't run ahead of the roll.
    const core::GameState& state() const {
        if (mode_ != Mode::Play) return timeline_.frame(frame_).state;
        if (before_dice_ && waiting_for_dice()) return *before_dice_;
        return session_->state();
    }

    // D-033: dice pop-ups are open. Nothing from the next decision is drawn or accepted meanwhile: the board
    // is inactive (no target line, grey, outline, menu or clicks), there is no move handle, and the action
    // bar shows who is rolling. Everything is rebuilt for the real decision when the last card closes.
    bool waiting_for_dice() const {
        return mode_ == Mode::Play && (dice_.active() || human_roll_waiting() || window_prompt_up());
    }

    // D-054 (M39): a bot owns the pending decision. Human input (board clicks, drags, the decision panel) is
    // ignored meanwhile; the action bar shows the bot thinking, with Pause and Step.
    bool bot_deciding() const {
        return mode_ == Mode::Play && session_ && session_->pending() &&
               bot_sides_[core::side_index(session_->pending()->side)];
    }
    // The board takes no input now (dice showing, or the bot's decision).
    bool board_waits() const { return waiting_for_dice() || bot_deciding(); }

    // D-054: the bot's action as its own Undo group (with what follows automatically). False if it stopped or
    // was refused; the driver then stops and the reasons are shown.
    bool submit_bot(const ai::BotChoice& c) {
        if (c.stopped) {
            driver_.stop(c.problems);
            status_ = "The bot stopped: " + (c.problems.empty() ? c.reason : c.problems.front());
            return false;
        }
        bot_reason_ = c.reason;
        undo_groups_.begin(session_->history().size(), InputOwner::Bot);
        const std::size_t log_index = session_->log().size();  // M45: the log entry this action becomes
        const core::Side side = session_->pending()->side;
        const std::string army = session_->state().side(side).name;
        const bool ok = submit_one(c.action);
        if (ok) bot_log_.record(log_index, side, army, c);
        if (ok) run_auto_actions_now();
        undo_groups_.end(session_->history().size());
        if (!ok) {
            driver_.stop(reasons_);
            status_ = "The bot's action was refused: " + (reasons_.empty() ? std::string("?") : reasons_.front());
        }
        return ok;
    }

    // D-054: hand the driver the time and what's in the way; submit the bot's action when it is due. At Instant
    // speed several actions may go in one frame. M54: always decided on the worker thread, so a slow decision
    // never freezes the window; at Instant speed the frame waits for the worker up to kInstantFrameSeconds.
    void bot_tick() {
        if (mode_ != Mode::Play || !session_) return;
        driver_.set_speed(settings_.bot_speed);
        const bool instant = settings_.bot_speed == BotSpeed::Instant;
        driver_.set_threading(ai::BotDriver::Threading::Worker);
        constexpr double kInstantFrameSeconds = 0.015;
        const double frame_end = GetTime() + kInstantFrameSeconds;
        // M45: Step while a dice pop-up shows reveals or closes that card; M48: only a bot's card (D-059).
        if (watch_.step_closes_popup(shown_card())) dice_.advance();
        for (int i = 0; i < (instant ? 20 : 1) && bot_deciding(); ++i) {
            ai::DriverInputs in;
            in.state = &session_->state();
            in.step = session_->history().size();
            in.bot_sides = bot_sides_;
            // D-181 (items 5, 9): the phase notice and the round summary hold the bot too.
            in.popup_open = dice_.active() || end_warning_.has_value() || phase_notice_.has_value() ||
                            round_summary_.has_value() || leaving_.has_value();
            in.paused = watch_.paused();
            in.step_once = watch_.step_requested();
            std::optional<ai::BotChoice> c = driver_.tick(GetTime(), in);
            if (!c && instant && driver_.wait_for_decision(frame_end - GetTime())) c = driver_.tick(GetTime(), in);
            if (!c) return;
            watch_.delivered();
            if (!submit_bot(*c)) return;
            // D-181 (items 5, 9): a phase or battle round the action just started holds the next decision at once,
            // not a frame later, so an Instant bot never acts past a notice it should wait at.
            watch_round();
            watch_phase();
        }
    }

    // D-181 (item 5): against one bot, a notice at the start of each of its phases (the setting on). Checked each frame:
    // the (battle round, turn, phase) seen last; a new one in the bot's turn raises the notice.
    void watch_phase() {
        if (mode_ != Mode::Play || !session_ || watching() || !(bot_sides_[0] || bot_sides_[1])) return;
        const core::GameState& gs = session_->state();
        const core::Phase phase = core::phase_of(gs.flow.stage);
        const std::tuple<int, int, int> key{gs.flow.battle_round, gs.flow.turn_in_round, static_cast<int>(phase)};
        if (key == phase_seen_) return;
        phase_seen_ = key;
        if (!settings_.phase_notices || phase == core::Phase::None || gs.result) return;
        const core::Side turn = core::turn_side(gs);
        if (!bot_sides_[core::side_index(turn)]) return;
        phase_notice_ = phase_notice(gs, turn);
    }

    // D-181 (item 9): the end-of-battle-round summary: a snapshot at each battle round's start, and once the next round
    // starts (or the battle ends), what changed. Not while watching bot vs bot. Undo back into an earlier round starts
    // the snapshot again.
    void watch_round() {
        if (mode_ != Mode::Play || !session_ || watching()) return;
        // A new game drops what the last one left showing (its last round's summary, a phase notice: "New game" on the
        // victory screen while the battle's summary waits), before its own battle rounds begin.
        if (round_start_generation_ != game_generation_) {
            round_summary_.reset();
            round_summary_shown_for_end_ = false;
            round_start_.reset();
            phase_notice_.reset();
            round_start_generation_ = game_generation_;
        }
        const core::GameState& gs = session_->state();
        const int round = gs.flow.battle_round;
        if (round < 1) return;
        // Only a new game starts the snapshot again: an undo keeps the round's start (the units it lost before the undo
        // still count), unless it goes back into an earlier battle round.
        if (!round_start_ || round < round_start_->battle_round) {
            round_start_ = round_snapshot(gs);
            return;
        }
        if (!gs.result) round_summary_shown_for_end_ = false;  // an undo back from the battle's end
        const bool ended = gs.result.has_value() && !round_summary_shown_for_end_;
        if (round > round_start_->battle_round || ended) {
            // The action that ended the round may have gone on into the next one's Command phase and scored there:
            // those VP are the next round's, not this summary's (and count from the next snapshot on).
            const std::array<int, 2> next_round_vp = round > round_start_->battle_round
                                                         ? vp_since_round_started(session_->log(), round)
                                                         : std::array<int, 2>{};
            round_summary_ = round_summary(*round_start_, gs, next_round_vp);
            if (ended) round_summary_shown_for_end_ = true;
            round_start_ = round_snapshot(gs);
            for (std::size_t i = 0; i < 2; ++i) round_start_->vp[i] -= next_round_vp[i];
        }
    }

    void draw_round_summary() {
        if (!round_summary_) return;
        const RoundSummary& r = *round_summary_;
        const Rectangle area = board_area();
        const float em = ImGui::GetFontSize();
        ImGui::SetNextWindowPos(ImVec2(area.x + area.width * 0.5f, area.y + area.height * 0.35f), ImGuiCond_Always,
                                ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(em * 30.0f, 0.0f));
        ImGui::SetNextWindowFocus();
        ImGui::Begin("##round_summary", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4f);
        ImGui::Text("End of battle round %d", r.battle_round);
        ImGui::PopFont();
        if (ImGui::BeginTable("##round", 3, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 7.0f);
            ImGui::TableSetupColumn("A");
            ImGui::TableSetupColumn("B");
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            for (const core::Side side : {core::Side::A, core::Side::B}) {
                ImGui::TableNextColumn();
                ImGui::TextColored(to_imvec(side_color(side)), "%s", state().side(side).name.c_str());
            }
            const auto list = [](const std::vector<std::string>& items) {
                std::string text;
                for (const std::string& t : items) text += (text.empty() ? "" : ", ") + t;
                return text.empty() ? std::string("none") : text;
            };
            const auto row = [&](const char* label, const auto& cell) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", label);
                for (std::size_t i = 0; i < 2; ++i) {
                    ImGui::TableNextColumn();
                    ImGui::PushTextWrapPos(0.0f);
                    ImGui::TextUnformatted(cell(i).c_str());
                    ImGui::PopTextWrapPos();
                }
            };
            if (r.has_vp) {
                row("VP scored", [&](std::size_t i) {
                    return "+" + std::to_string(r.vp_scored[i]) + " (" + std::to_string(r.vp_total[i]) + " in all)";
                });
                row("Objectives held", [&](std::size_t i) { return list(r.objectives_held[i]); });
            }
            row("Units lost", [&](std::size_t i) { return list(r.units_lost[i]); });
            ImGui::EndTable();
        }
        const bool ok = ImGui::Button("OK", ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.3f)) ||
                        ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
        ImGui::End();
        if (ok) round_summary_.reset();
    }

    void draw_phase_notice() {
        if (!phase_notice_) return;
        const Rectangle area = board_area();
        const float em = ImGui::GetFontSize();
        ImGui::SetNextWindowPos(ImVec2(area.x + area.width * 0.5f, area.y + area.height * 0.3f), ImGuiCond_Always,
                                ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(em * 26.0f, 0.0f));
        ImGui::SetNextWindowFocus();
        ImGui::Begin("##phase_notice", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(to_imvec(side_color(core::turn_side(state()))), "%s", phase_notice_->title.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(phase_notice_->body.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        bool keep = settings_.phase_notices;
        if (ImGui::Checkbox("Show this at the start of each of the bot's phases", &keep)) settings_.phase_notices = keep;
        const bool ok = ImGui::Button("OK", ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.3f)) ||
                        ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
        ImGui::End();
        if (ok) phase_notice_.reset();
    }

    // M48 (D-059): the dice card showing, if any, and whether a bot rolls it.
    ShownCard shown_card() const {
        const DiceCard* card = dice_.current();
        if (card == nullptr) return ShownCard::None;
        return bot_sides_[core::side_index(card->roller)] ? ShownCard::Bots : ShownCard::Humans;
    }

    Rectangle board_area() const {
        const float top = bar_height_ + action_height_;
        return Rectangle{0.0f, top, static_cast<float>(GetScreenWidth()) - panel_width(),
                         static_cast<float>(GetScreenHeight()) - top};
    }

    // D-028: while dragging, the dragged models' rings are drawn at their preview positions.
    PositionOverrides drag_overrides() const {
        PositionOverrides out;
        if (!drag_) return out;
        const core::Unit* u = state().find_unit(drag_->unit);
        if (u == nullptr) return out;
        const float dx = drag_->drop.x - drag_->grab.x;
        const float dy = drag_->drop.y - drag_->grab.y;
        for (const core::Model& m : u->models) {
            if (drag_->whole_unit) {
                out.emplace_back(m.id, core::Position{m.position.x + dx, m.position.y + dy, m.position.z});
            } else if (m.id == drag_->model) {
                out.emplace_back(m.id, drag_->drop);
            }
        }
        return out;
    }

    // D-074 part 3: while an oval is turned in a drag, its rings turn with it.
    FacingOverrides drag_facings() const {
        if (!drag_ || drag_->whole_unit || !drag_->can_turn) return {};
        return FacingOverrides{{drag_->model, drag_->facing}};
    }

    // The path a model has moved so far this move, then a line on to `to` (a drag preview).
    void draw_path_to(const core::GameState& gs, const core::Model& m, Vector2 to, Color colour) {
        std::vector<core::Position> path = model_path(gs, m.id);
        if (path.empty()) path.push_back(m.position);
        const float width = 2.0f * ui_scale();
        for (std::size_t i = 1; i < path.size(); ++i) {
            DrawLineEx(camera_.to_screen(path[i - 1]), camera_.to_screen(path[i]), width, colour);
        }
        DrawLineEx(camera_.to_screen(path.back()), to, width, colour);
    }

    Vector2 board_centre() const {
        const Rectangle a = board_area();
        return Vector2{a.x + a.width * 0.5f, a.y + a.height * 0.5f};
    }

    // D-029: the board's click state for the current decision, rebuilt whenever the decision changes.
    void sync_board() {
        if (board_waits()) {  // D-054: the bot's decision is not offered to the human either
            // D-033: the session has already moved on to the next decision; don't offer it yet.
            board_ = BoardInteraction();
            board_key_.reset();
            menu_.clear();
            open_menu_ = false;
            menu_anchor_.reset();
            deploy_drag_.reset();  // M76: the bot's set-up is not the human's to place
            deploy_plan_.reset();
            return;
        }
        const std::size_t step = mode_ == Mode::Play ? session_->history().size() : 0;
        const BoardKey key{generation_, mode_, step};
        if (board_key_ == key) return;
        const bool first = !board_key_.has_value() && !board_built_;
        board_key_ = key;
        board_built_ = true;
        menu_.clear();
        menu_unit_.reset();
        // The session's own state, so the board always matches its legal actions (even while dice show).
        // D-099 (M97): the answers the deciding side is offered (no Explosives button when it declines the stratagem).
        board_ = mode_ == Mode::Play && session_->pending() ? BoardInteraction(session_->state(), session_->legal_offered())
                                                             : BoardInteraction();
        if (!first) tidy_selection();  // D-043: a new decision (Reset move, Commit, any submit, undo)
        sync_deploy_plan();            // M76 (D-082 part 2): the unit a human places by hand
        // --pick-models (M62): the first casualty decision's picks, once, as clicks would (screenshots, D-069).
        if (const CasualtyPicks* picks = board_.casualty_picks(); picks != nullptr && !cli_model_picks_.empty()) {
            const core::UnitId target = picks->target();
            for (const unsigned id : cli_model_picks_) board_.click_model(session_->state(), target, core::ModelId{id});
            cli_model_picks_.clear();
        } else if (board_.picking_effect() && board_.actor() && !cli_model_picks_.empty()) {
            // D-100 (M98): at 15.05 / 15.06's selection, the first id chooses that model of the stratagem's unit.
            board_.click_model(session_->state(), *board_.actor(), core::ModelId{cli_model_picks_.front()});
            cli_model_picks_.clear();
        }
        // --click-units (M63): clicks, once, as a player's would (screenshots of a target menu, D-073). A click that
        // would submit an action ends them, so nothing is submitted. A menu opens next to the last unit clicked.
        if (board_.active() && !cli_unit_clicks_.empty()) {
            for (const unsigned id : cli_unit_clicks_) {
                const core::UnitId unit{id};
                const ClickResult r = board_.click(session_->state(), unit);
                if (r.submit) break;
                selected_unit_ = unit;
                if (!r.menu.empty()) {
                    menu_ = r.menu;
                    annotate_forecasts(menu_, session_->state(), forecaster());  // D-160
                    cli_menu_frames_ = 2;  // opened a frame later: the first frames' windows would close it
                    const core::Unit* u = session_->state().find_unit(unit);
                    if (u != nullptr && !u->models.empty()) {
                        menu_anchor_ = u->models.front().position;
                        cli_menu_at_anchor_ = true;  // no mouse to open it at
                    }
                }
            }
            cli_unit_clicks_.clear();
        }
        // --turn (M66): a scripted drag, once, in the first decision that moves the model (screenshots, D-074 part 3).
        if (cli_turn_ && !drag_) {
            const core::Model* m = core::find_model(session_->state(), core::ModelId{cli_turn_->model});
            const auto moving = moving_unit();
            const core::Unit* u = core::find_unit_of_model(session_->state(), core::ModelId{cli_turn_->model});
            if (m != nullptr && moving && u != nullptr && u->id == *moving) {
                const core::Position at{m->position.x + core::inches_to_mm(cli_turn_->dx_in),
                                        m->position.y + core::inches_to_mm(cli_turn_->dy_in), 0.0f};
                start_model_drag(*u, *m, m->position, camera_.to_screen(m->position));
                drag_->scripted = true;
                if (drag_->can_turn) turn_drag(cli_turn_->deg);
                drag_->current = at;
                update_drop(*drag_);
                selected_unit_ = u->id;
                selected_model_ = m->id;
                cli_turn_.reset();
            }
        }
        // --turn (M76): on a model being placed by hand, a scripted turned drag of it (its unit is placed first if it isn't
        // the one being placed).
        if (cli_turn_ && !deploy_drag_ && deploying_human()) {
            const core::ModelId id{cli_turn_->model};
            const core::Unit* owner = nullptr;
            for (const core::Unit& u : session_->state().undeployed) {
                for (const core::Model& m : u.models) {
                    if (m.id == id) owner = &u;
                }
            }
            if (owner != nullptr && owner->side == session_->pending()->side) {
                if (!deploy_plan_ || deploy_plan_->unit() != owner->id) choose_deploy_unit(owner->id);
                if (const DeployPlan::Placed* p = deploy_plan_ ? deploy_plan_->find(id) : nullptr) {
                    DeployDrag d;
                    d.whole_unit = false;
                    d.model = id;
                    d.grab = p->position;
                    d.model_at_grab = p->position;
                    d.current = core::Position{p->position.x + core::inches_to_mm(cli_turn_->dx_in),
                                               p->position.y + core::inches_to_mm(cli_turn_->dy_in), 0.0f};
                    d.grab_screen = camera_.to_screen(p->position);
                    d.can_turn = p->base.shape != core::BaseShape::Round;
                    d.turn_deg = d.can_turn ? cli_turn_->deg : 0.0f;
                    d.scripted = true;
                    deploy_drag_ = d;
                }
                cli_turn_.reset();
            }
        }
    }

    // ---- M76 (D-082 part 2): placing a unit by hand in the deployment step (D-081) ----

    // A human sets a unit up now (not the bot's decision, nor while dice show; a replay has no editor).
    bool deploying_human() const {
        if (!(mode_ == Mode::Play && session_ && session_->pending() && !board_waits())) return false;
        const core::DecisionKind& k = session_->pending()->kind;
        if (std::holds_alternative<core::decision::DeployUnits>(k)) return true;
        // M110 (D-112): a unit from strategic reserves being set up by hand (its "by hand" button opened the editor): an
        // ingress move in Move Units (20.04) or for 15.07 Rapid Ingress, or 24.31's set-up before the battle.
        const bool reserves_decision = std::holds_alternative<core::decision::MoveUnits>(k) ||
                                       std::holds_alternative<core::decision::IngressMove>(k) ||
                                       std::holds_alternative<core::decision::PreBattleAbilities>(k);
        if (reserves_decision && deploy_plan_ && deploy_plan_->side() == session_->pending()->side &&
            core::find_in_reserves(session_->state(), deploy_plan_->unit()) != nullptr) {
            return true;
        }
        // M168b (D-175): a unit a rule sets up, placed by hand (its "by hand" button opened the editor).
        if (const auto* r = std::get_if<core::decision::SetUpByRule>(&k)) {
            return deploy_plan_ && deploy_plan_->side() == session_->pending()->side && deploy_plan_->unit() == r->unit;
        }
        // M111 (D-113): a disembarking unit set up by hand (its "by hand" button opened the editor), 18.04 / 18.05.
        const bool disembark_decision = std::holds_alternative<core::decision::DisembarkSetUp>(k) ||
                                        std::holds_alternative<core::decision::EmergencyDisembark>(k);
        return disembark_decision && deploy_plan_ && deploy_plan_->side() == session_->pending()->side &&
               core::find_embarked(session_->state(), deploy_plan_->unit()) != nullptr;
    }

    // M110 (D-112): a "by hand" button of a unit in strategic reserves: the placement editor starts at core's proposal.
    bool start_reserves_placement(const std::vector<core::GameAction>& actions) {
        if (actions.size() != 1 || !session_) return false;
        const auto* d = std::get_if<core::action::DeployUnit>(&actions.front());
        if (d == nullptr || !d->models.empty()) return false;
        // M111 (D-113): or a disembarking unit (18.04, 18.05); M168b (D-175): or a unit a rule sets up.
        const auto* by_rule = std::get_if<core::decision::SetUpByRule>(&session_->pending()->kind);
        if (core::find_in_reserves(session_->state(), d->unit) == nullptr &&
            core::find_embarked(session_->state(), d->unit) == nullptr && (by_rule == nullptr || by_rule->unit != d->unit)) {
            return false;
        }
        std::optional<DeployPlan> p = DeployPlan::start(session_->state(), d->unit);
        if (!p) return false;
        deploy_drag_.reset();
        deploy_plan_ = std::move(p);
        reasons_.clear();
        return true;
    }

    void reset_deployment_editor() {
        deploy_plan_.reset();
        deploy_drag_.reset();
        deploy_check_.reset();
        resume_deploy_.reset();
        auto_deploy_ = {false, false};
    }

    // The placement for this decision: the one in progress while it is still for a unit of the deciding side waiting to
    // be set up; else the set-up Undo just took back (to adjust it); else the deciding side's lowest-id unit, at core's
    // proposal (as the bots pick, D-081).
    void sync_deploy_plan() {
        deploy_drag_.reset();
        if (!deploying_human() || !std::holds_alternative<core::decision::DeployUnits>(session_->pending()->kind)) {
            // M110 (D-112): a placement from strategic reserves ends with the decision it was opened in.
            deploy_plan_.reset();
            resume_deploy_.reset();
            return;
        }
        const core::GameState& gs = session_->state();
        const core::Side side = session_->pending()->side;
        std::optional<DeployPlan> plan;
        if (resume_deploy_) {
            if (const core::Unit* u = core::find_undeployed(gs, resume_deploy_->unit); u != nullptr && u->side == side) {
                plan = DeployPlan::from_action(gs, *resume_deploy_);
            }
            resume_deploy_.reset();
        }
        if (!plan && deploy_plan_ && deploy_plan_->side() == side &&
            core::find_undeployed(gs, deploy_plan_->unit()) != nullptr) {
            plan = deploy_plan_;
        }
        if (!plan) {
            if (const std::optional<core::UnitId> first = first_undeployed(gs, side)) plan = DeployPlan::start(gs, *first);
        }
        deploy_plan_ = std::move(plan);
        // --deploy-unit: once, in the first set-up decision of that unit's side.
        if (cli_deploy_) {
            const core::UnitId id{cli_deploy_->unit};
            if (const core::Unit* u = core::find_undeployed(gs, id); u != nullptr && u->side == side) {
                if (std::optional<DeployPlan> p = DeployPlan::start(gs, id)) {
                    p->translate(core::inches_to_mm(cli_deploy_->dx_in), core::inches_to_mm(cli_deploy_->dy_in));
                    if (cli_deploy_->model) {
                        (void)p->move_model(core::ModelId{*cli_deploy_->model},
                                            core::Position{core::inches_to_mm(cli_deploy_->x_in),
                                                           core::inches_to_mm(cli_deploy_->y_in), 0.0f});
                    }
                    deploy_plan_ = std::move(p);
                }
                cli_deploy_.reset();
            }
        }
    }

    // A unit of the deciding side picked in the sidebar: placing it starts at core's proposal.
    void choose_deploy_unit(core::UnitId unit) {
        if (!deploying_human() || (deploy_plan_ && deploy_plan_->unit() == unit)) return;
        std::optional<DeployPlan> p = DeployPlan::start(session_->state(), unit);
        if (!p || p->side() != session_->pending()->side) return;
        deploy_drag_.reset();
        deploy_plan_ = std::move(p);
        reasons_.clear();
    }

    // The placement as it would be if the drag in progress were let go now.
    static void apply_deploy_drag(DeployPlan& plan, const DeployDrag& d, const core::Position& cursor) {
        if (d.whole_unit) {
            plan.rotate_block(d.turn_deg);
            plan.translate(cursor.x - d.grab.x, cursor.y - d.grab.y);
        } else {
            (void)plan.move_model(d.model, drag_drop(d.model_at_grab, d.grab, cursor));  // D-075: the grab offset
            (void)plan.turn_model(d.model, d.turn_deg);
        }
    }

    // The ghost as drawn: the placement with the drag in progress applied.
    std::optional<DeployPlan> deploy_preview() const {
        if (!deploying_human() || !deploy_plan_) return std::nullopt;
        DeployPlan p = *deploy_plan_;
        if (deploy_drag_) apply_deploy_drag(p, *deploy_drag_, deploy_drag_->current);
        return p;
    }

    // Core's verdict on a placement (D-024: set_up_problem_details, the engine's own check), once per placement shown.
    struct DeployCheck {
        std::uint64_t generation = 0;
        std::size_t step = 0;
        DeployPlan plan;
        std::vector<core::SetUpProblem> problems;
        std::vector<core::ModelId> at_fault;
    };
    const DeployCheck& deploy_check(const DeployPlan& plan) {
        const std::size_t step = session_->history().size();
        if (!deploy_check_ || deploy_check_->generation != generation_ || deploy_check_->step != step ||
            !(deploy_check_->plan == plan)) {
            DeployCheck c;
            c.generation = generation_;
            c.step = step;
            c.plan = plan;
            c.problems = plan.problems(session_->state());
            c.at_fault = models_at_fault(c.problems);
            deploy_check_ = std::move(c);
        }
        return *deploy_check_;
    }

    // The model of the unit being placed under `screen` (the ghost is drawn over the battlefield's models), if any.
    std::optional<core::ModelId> ghost_model_at(Vector2 screen) const {
        if (!deploying_human() || !deploy_plan_) return std::nullopt;
        return deploy_plan_->model_at(camera_.to_world(screen));
    }

    bool on_ghost_handle(Vector2 screen) const {
        return deploying_human() && deploy_plan_ &&
               distance_px(camera_.to_screen(deploy_plan_->centre()), screen) <= kHandlePx * ui_scale();
    }

    // A press on the ghost: its diamond or a model drags the whole unit, Shift on a model drags that model alone.
    bool deploy_press(Vector2 mouse) {
        const bool handle = on_ghost_handle(mouse);
        const std::optional<core::ModelId> model = ghost_model_at(mouse);
        if (!handle && !model) return false;
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        DeployDrag d;
        d.grab = camera_.to_world(mouse);
        d.current = d.grab;
        d.grab_screen = mouse;
        const DeployPlan::Placed* p = model ? deploy_plan_->find(*model) : nullptr;
        if (p != nullptr && shift && !handle) {
            d.whole_unit = false;
            d.model = p->model;
            d.model_at_grab = p->position;
            d.can_turn = p->base.shape != core::BaseShape::Round;  // D-074: an oval can be turned
        } else {
            d.whole_unit = true;
            d.can_turn = true;  // the whole block turns round its centre
        }
        deploy_drag_ = d;
        clear_selection();
        return true;
    }

    // Letting go: the placement takes the drag (nothing is submitted: "Place" does that). A press let go where it was is
    // a click, or, after Q / E, a turn where it stands.
    void deploy_release(Vector2 mouse) {
        const DeployDrag d = *deploy_drag_;
        deploy_drag_.reset();
        if (!deploy_plan_) return;
        const bool moved = distance_px(d.grab_screen, mouse) >= kDragThresholdPx * ui_scale();
        if (!moved && d.turn_deg == 0.0f) return;
        apply_deploy_drag(*deploy_plan_, d, moved ? d.current : d.grab);
        reasons_.clear();
    }

    void turn_deploy_drag(float deg) {
        if (deploy_drag_ && deploy_drag_->can_turn) deploy_drag_->turn_deg = core::normalise_facing_deg(deploy_drag_->turn_deg + deg);
    }

    // "Place" or Enter: the placement, submitted (and so validated by the engine) as one Undo group.
    void place_deploy() {
        if (!deploying_human() || !deploy_plan_ || deploy_drag_) return;
        const DeployCheck& c = deploy_check(*deploy_plan_);
        if (!c.problems.empty()) {
            reasons_.clear();
            for (const core::SetUpProblem& p : c.problems) reasons_.push_back(p.reason);
            return;
        }
        if (submit(deploy_plan_->action())) status_ = "Set up " + unit_display_name(session_->state(), deploy_plan_->unit()) + ".";
    }

    // What a board click or a menu choice led to: submit it, or offer its menu at the cursor.
    void apply(const ClickResult& r) {
        if (r.submit) submit(*r.submit);
        if (!r.menu.empty()) {
            menu_ = r.menu;
            annotate_forecasts(menu_, state(), forecaster());  // D-160
            open_menu_ = true;
            menu_anchor_ = camera_.to_world(GetMousePosition());
        }
    }

    // Every game change goes through here (and so through validate_action). True if it was applied.
    // D-036 / D-038: with skipping or automatic damage allocation on, the decisions that follow are answered
    // too.
    // D-041: forget the clicked unit and model (Cancel puts the board back as it was before the click).
    void clear_selection() {
        selected_unit_.reset();
        selected_model_.reset();
    }

    // D-039: one player input, with what follows automatically, is one Undo group.
    bool submit(const core::GameAction& action) {
        undo_groups_.begin(session_->history().size());
        const bool ok = submit_one(action);
        if (ok) run_auto_actions_now();
        undo_groups_.end(session_->history().size());
        return ok;
    }

    // D-039: several actions from one input (a whole-unit drag, an end-phase button that is several
    // actions) as one Undo group. Every rejection's reasons are kept; `stop_at_rejection` stops at the first.
    void submit_group(const std::vector<core::GameAction>& actions, bool stop_at_rejection) {
        undo_groups_.begin(session_->history().size());
        std::vector<std::string> all;
        bool any = false;
        for (const core::GameAction& a : actions) {
            const bool ok = submit_one(a);
            all.insert(all.end(), reasons_.begin(), reasons_.end());
            any = any || ok;
            if (!ok && stop_at_rejection) break;
        }
        if (any) run_auto_actions_now();
        reasons_ = std::move(all);
        undo_groups_.end(session_->history().size());
    }

    // The automatic actions on their own (a setting was just ticked, the game started): their own group.
    void auto_actions_as_group() {
        if (!session_) return;
        undo_groups_.begin(session_->history().size());
        run_auto_actions_now();
        undo_groups_.end(session_->history().size());
    }

    // M13 / D-039: undo the last group (a whole drag, a button, with what followed automatically).
    void undo_last() {
        if (!session_) return;
        const std::vector<core::ReplayStep> before = session_->history();  // M76: what this undo takes back
        // D-054: against the bot, Undo goes back to the human's last input (the bot's moves after it go too).
        if (bot_sides_[0] || bot_sides_[1]) {
            undo_groups_.undo_human(*session_);
        } else {
            undo_groups_.undo(*session_);
        }
        // M76 (D-082 part 2): Undo stops "Auto-place the rest"; a unit set up by the deciding side that it took back comes
        // back as the placement in progress, to adjust it.
        reset_deployment_editor();
        if (session_->pending() && std::holds_alternative<core::decision::DeployUnits>(session_->pending()->kind)) {
            for (std::size_t i = session_->history().size(); i < before.size(); ++i) {
                const auto* d = std::get_if<core::action::DeployUnit>(&before[i].action);
                if (d != nullptr && before[i].side == session_->pending()->side &&
                    core::find_undeployed(session_->state(), d->unit) != nullptr) {
                    resume_deploy_ = *d;
                    break;
                }
            }
        }
        driver_.invalidate();
        bot_log_.truncate(session_->log().size());  // M45: the undone actions' notes go too
        panel_.reset();  // the rebuilt state may have the same step count as the editors' old one
        ++generation_;
        reasons_.clear();
        drag_.reset();
        scroll_log_ = true;
        dice_.clear();  // D-033: no pop-ups for the replayed rolls
        before_dice_.reset();
        dice_seen_ = session_->log().size();
        victory_pending_ = false;
    }

    // D-036 / D-038: answer the decisions the settings cover, recording them for Undo.
    void run_auto_actions_now() {
        if (mode_ != Mode::Play || !session_) return;
        AutoSettings settings{settings_.skip_empty_steps, settings_.auto_allocate, bot_sides_};
        settings.auto_deploy = auto_deploy_;  // M76: "Auto-place the rest", each set-up its own Undo group
        const std::vector<core::GameAction> done = run_auto_actions_grouped(
            *session_, settings, undo_groups_, [this](const core::GameAction& a) { return submit_one(a); });
        std::string text;
        for (const core::GameAction& a : done) {
            if (!is_skip(a)) continue;  // allocation shows in the dice pop-ups and the log
            text += (text.empty() ? "Skipped (nothing worth doing): " : ", ") + action_label(session_->state(), a);
        }
        if (!text.empty()) status_ = std::move(text);
        // M76: "Auto-place the rest" leaves a unit with no legal spot to the player (D-081: Can't be set up).
        if (session_->pending() && std::holds_alternative<core::decision::DeployUnits>(session_->pending()->kind) &&
            auto_deploy_[core::side_index(session_->pending()->side)] && !bot_sides_[core::side_index(session_->pending()->side)]) {
            status_ = "Auto-place the rest stopped: no legal spot is left for the units still to place. Place them by "
                      "hand, or declare them as not set up (D-081).";
        }
    }

    bool submit_one(const core::GameAction& action) {
        core::GameState before = session_->state();
        const std::size_t log_before = session_->log().size();
        const core::ValidationResult r = session_->submit(action);
        reasons_ = r.reasons;
        if (r.ok()) {
            scroll_log_ = true;
            if (session_->state().result && !before.result) victory_pending_ = true;  // D-038
            // D-033: a pop-up for each roll the action made. While they show, the screen stays at the
            // moment of the roll (an earlier roll's moment if pop-ups were already showing).
            // D-158: with the pop-ups off, a bot's cards still show while its dice are waited on.
            const bool bot_cards_waited = settings_.wait_on_bot_dice && !watching();
            // D-181 (item 6): an attack that scored nothing has no wound or save cards. D-181 (item 21): a human's test
            // (pass or fail) shows even with the pop-ups off.
            std::vector<DiceCard> cards = drop_empty_steps(dice_cards(session_->state(), session_->log(), dice_seen_));
            std::erase_if(cards, [&](const DiceCard& card) {
                const bool bot = bot_sides_[core::side_index(card.roller)];
                return !dice_card_shown(settings_.show_dice, bot, bot_cards_waited) && !(card.verdict && !bot);
            });
            // D-159: the attack this action started, drawn while its dice show (it may be over already).
            attack_hold_.capture(attack_view_of_events(dice_.active() && before_dice_ ? *before_dice_ : before,
                                                       session_->log(), log_before));
            if (!cards.empty() && !dice_.active()) {
                before_dice_ = std::move(before);
                log_before_dice_ = log_before;
            }
            dice_.push(std::move(cards));
            dice_seen_ = session_->log().size();
        }
        return r.ok();
    }

    // D-040 / D-041: what is shaded: where the dragged model (or, when not dragging, the selected model of
    // the moving unit) can be dropped for its next straight line, or, while the whole unit is dragged, where
    // the mouse can be dropped.
    std::optional<ReachRegion> reach_region() const {
        if (!overlays_.move_range) return std::nullopt;
        const auto unit = moving_unit();
        if (!unit) return std::nullopt;
        if (drag_ && drag_->whole_unit) return unit_region(state(), *unit, drag_->grab);
        std::optional<core::ModelId> model;
        if (drag_) {
            model = drag_->model;
        } else if (const core::Unit* u = state().find_unit(*unit); u != nullptr && selected_model_) {
            for (const core::Model& m : u->models) {
                if (m.id == *selected_model_) model = m.id;
            }
        }
        if (!model) return std::nullopt;
        // D-074 part 3: at the facing it is dragged at.
        const std::optional<core::MoveReach> reach =
            drag_ ? core::move_reach(state(), *model, drag_->facing) : core::move_reach(state(), *model);
        if (!reach) return std::nullopt;
        return model_region(*reach);
    }

    // D-040: a faint fill of that region, one screen row per span.
    void draw_reach() {
        const std::optional<ReachRegion> region = reach_region();
        if (!region) {
            reach_cache_.reset();
            return;
        }
        const float px = camera_.px_per_mm();
        if (!(px > 0.0f)) return;
        const float step_mm = 1.0f / px;  // one screen pixel
        Color fill = ring_color(RingKind::MoveRange);
        fill.a = 46;
        const auto draw_spans = [&](const std::vector<ReachSpan>& spans, Color colour) {
            for (const ReachSpan& s : spans) {
                const Vector2 a = camera_.to_screen(s.x0, s.y);
                const Vector2 b = camera_.to_screen(s.x1, s.y);
                DrawRectangleRec(Rectangle{std::min(a.x, b.x), std::min(a.y, b.y), std::fabs(b.x - a.x), 1.0f}, colour);
            }
        };
        if (!region->has_shapes()) {  // round bases: worked out each frame, as before
            reach_cache_.reset();
            draw_spans(reach_spans(*region, step_mm), fill);
            // D-053: where it may go but can't end (within Engagement Range), faintly in the engagement colour.
            Color engaged = ring_color(RingKind::Engagement);
            engaged.a = 40;
            draw_spans(engaged_spans(*region, step_mm), engaged);
            return;
        }
        // D-074 part 3: shapes are found by bisection, so the spans are kept while the move, the model, the facing,
        // the zoom and (for the whole unit) the grab point are unchanged.
        ReachCache key;
        key.generation = generation_;
        key.step = session_ ? session_->history().size() : 0;
        key.whole_unit = drag_ && drag_->whole_unit;
        if (drag_ && !drag_->whole_unit) key.model = drag_->model;
        if (!drag_) key.model = selected_model_;
        if (drag_) {
            key.grab = drag_->grab;
            key.facing = drag_->facing;
        }
        key.step_mm = step_mm;
        const bool same = reach_cache_ && reach_cache_->generation == key.generation && reach_cache_->step == key.step &&
                          reach_cache_->model == key.model && reach_cache_->whole_unit == key.whole_unit &&
                          reach_cache_->grab == key.grab && reach_cache_->facing == key.facing &&
                          reach_cache_->step_mm == key.step_mm;
        if (!same) {
            key.spans = reach_spans(*region, step_mm);
            key.engaged = engaged_spans(*region, step_mm);
            reach_cache_ = std::move(key);
        }
        draw_spans(reach_cache_->spans, fill);
        Color engaged = ring_color(RingKind::Engagement);
        engaged.a = 40;
        draw_spans(reach_cache_->engaged, engaged);
    }

    // The unit being moved model by model, if it is this player's MoveModels decision.
    std::optional<core::UnitId> moving_unit() const {
        if (mode_ != Mode::Play || !session_->pending() || board_waits()) return std::nullopt;  // D-033, D-054
        if (const auto* d = std::get_if<core::decision::MoveModels>(&session_->pending()->kind)) return d->unit;
        return std::nullopt;
    }

    std::optional<Vector2> unit_handle_screen() const {
        const auto unit = moving_unit();
        if (!unit) return std::nullopt;
        const core::Unit* u = state().find_unit(*unit);
        if (u == nullptr || u->models.empty()) return std::nullopt;
        float x = 0, y = 0;
        for (const core::Model& m : u->models) {
            x += m.position.x;
            y += m.position.y;
        }
        const float n = static_cast<float>(u->models.size());
        return camera_.to_screen(x / n, y / n);
    }

    void handle_mouse() {
        const Vector2 mouse = GetMousePosition();
        const float wheel = GetMouseWheelMove();
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        if (wheel != 0.0f && deploy_drag_ && deploy_drag_->can_turn && shift) {
            turn_deploy_drag(wheel * kFineTurnStepDeg);  // M76: a placement's dragged oval or block
        } else if (wheel != 0.0f && drag_ && drag_->can_turn && shift) {
            turn_drag(wheel * kFineTurnStepDeg);  // D-074 part 3: Shift+wheel turns the dragged oval
        } else if (wheel != 0.0f) {
            camera_.zoom_by(std::pow(1.15f, wheel), mouse);  // zoom to cursor
        }
        if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) camera_.pan(GetMouseDelta());

        const auto hovered = model_at(state(), camera_, mouse);
        // M76: the ghost of a unit being placed is drawn over the battlefield's models, so it is hovered first.
        const std::optional<core::ModelId> ghost = deploy_drag_ ? std::nullopt : ghost_model_at(mouse);
        if (ghost && !measuring()) {
            draw_ghost_tooltip(*ghost);
        } else if (hovered && !drag_ && !deploy_drag_ && !measuring()) {
            draw_tooltip(*hovered);
        }
        // D-034: a right-click (not a right-drag, which pans) on a model opens its unit's datasheet.
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
            std::optional<core::UnitId> unit = hovered ? std::optional(hovered->unit->id) : std::nullopt;
            if (ghost) unit = deploy_plan_->unit();  // M76: a unit not set up yet has its datasheet too
            right_press_ = RightPress{mouse, unit};
        }
        if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT) && right_press_) {
            const RightPress p = *right_press_;
            right_press_.reset();
            if (p.unit && distance_px(p.screen, mouse) < kDragThresholdPx * ui_scale()) open_sheet(*p.unit);
        }
        if (distance_px(mouse, rest_mouse_) > 2.0f * ui_scale()) {
            rest_mouse_ = mouse;
            rest_since_ = GetTime();
        }
        const bool rested = GetTime() - rest_since_ >= 0.6;
        if (!hovered && !ghost && !drag_ && !deploy_drag_ && !measuring() && rested && !board_.picking_target() &&
            menu_.empty()) {
            draw_ring_tooltip(camera_.to_world(mouse));
        }

        // D-035: the measuring ruler ends on release; a short press is an ordinary click on empty board.
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && measure_) {
            const Measure m = *measure_;
            measure_.reset();
            if (distance_px(m.grab_screen, mouse) < kDragThresholdPx * ui_scale() && !board_waits()) {
                // M168b (D-175): a rule's marker is placed where the board is clicked (the engine checks the spot).
                if (const std::optional<core::GameAction> marker = marker_click(state(), m.start)) {
                    submit(*marker);
                } else {
                    empty_click();
                }
            }
        }

        if (board_waits()) {  // D-033 / D-054: the board waits for the dice or the bot (zoom, pan, measuring still work)
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !hovered) measure_ = Measure{camera_.to_world(mouse), mouse};
            return;
        }
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) press(mouse, hovered);
        if (drag_ && !drag_->scripted) {
            drag_->current = camera_.to_world(mouse);
            update_drop(*drag_);
        }
        if (deploy_drag_ && !deploy_drag_->scripted) deploy_drag_->current = camera_.to_world(mouse);  // M76
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && drag_) release(mouse);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && deploy_drag_) deploy_release(mouse);  // M76
    }

    // A click on empty board drops the board selection, but not a custom shot or fight being edited (D-031, D-032).
    void empty_click() {
        if (board_.custom_editor()) {
            selected_model_.reset();
            return;
        }
        board_.cancel();
        clear_selection();  // D-043
    }

    // D-043: the selection rings stay only on the unit the board is working with (its actor, the moving
    // unit, or the unit whose menu is open). Called after the events that can change that, not every
    // frame, so --select still shows a selection before any input.
    void tidy_selection() {
        if (mode_ != Mode::Play) return;
        if (!keep_selection(selected_unit_, board_.actor(), moving_unit(), menu_.empty() ? std::nullopt : menu_unit_)) {
            clear_selection();
        }
    }

    // D-035: true once a measuring press has moved past the drag threshold.
    bool measuring() const {
        return measure_ && distance_px(measure_->grab_screen, GetMousePosition()) >= kDragThresholdPx * ui_scale();
    }

    void draw_measure() {
        if (!measuring()) return;
        const float s = ui_scale();
        const Vector2 from = camera_.to_screen(measure_->start);
        const Vector2 to = GetMousePosition();
        const Color colour{120, 230, 255, 230};
        DrawLineEx(from, to, 2.5f * s, colour);
        DrawCircleV(from, 4.0f * s, colour);
        DrawCircleV(to, 4.0f * s, colour);
        const std::string text = measure_label(measure_->start, camera_.to_world(to));
        DrawText(text.c_str(), static_cast<int>(to.x + 14.0f * s), static_cast<int>(to.y - 22.0f * s),
                 static_cast<int>(kRulerText * s), colour);
    }

    void press(Vector2 mouse, const std::optional<HoveredModel>& hovered) {
        if (deploy_press(mouse)) return;  // M76: the unit being placed by hand
        const auto moving = moving_unit();
        if (const auto handle = unit_handle_screen(); handle && distance_px(*handle, mouse) <= kHandlePx * ui_scale()) {
            drag_ = Drag{true, {}, *moving, camera_.to_world(mouse), camera_.to_world(mouse), mouse};
            drag_->from = drag_->grab;
            drag_->fix = fix_region(unit_region(state(), *moving, drag_->grab));  // D-052
            update_drop(*drag_);
            return;
        }
        if (!hovered) {
            // D-035: a press on nothing clickable starts the measuring ruler; on release it is a click
            // (empty_click) unless the cursor moved past the drag threshold.
            measure_ = Measure{camera_.to_world(mouse), mouse};
            return;
        }
        const core::UnitId unit = hovered->unit->id;
        if (selected_unit_ == unit) {
            selected_model_ = hovered->model->id;  // a model in the selected unit
        } else {
            selected_unit_ = unit;
            selected_model_.reset();
        }
        if (moving && *moving == unit) {
            selected_model_ = hovered->model->id;
            start_model_drag(*hovered->unit, *hovered->model, camera_.to_world(mouse), mouse);
            return;
        }
        if (board_.picking_model()) {
            apply(board_.click_model(state(), unit, hovered->model->id));  // D-042
            tidy_selection();
            return;
        }
        if (board_.active()) {
            const ClickResult r = board_.click(state(), unit);  // D-029
            if (!r.menu.empty()) menu_unit_ = unit;
            apply(r);
        }
        tidy_selection();  // D-043: a click that started nothing leaves no rings
    }

    // One model's drag (its next straight line), grabbed at `grab` (world) / `screen`.
    void start_model_drag(const core::Unit& unit, const core::Model& m, const core::Position& grab, Vector2 screen) {
        drag_ = Drag{false, m.id, unit.id, grab, grab, screen};
        drag_->from = m.position;
        drag_->model_at_grab = m.position;  // D-075: it keeps the grab offset
        drag_->can_turn = m.base.shape != core::BaseShape::Round;  // D-074 part 3: an oval can be turned
        drag_->facing = m.facing_deg;
        drag_->start_facing = m.facing_deg;
        refresh_fix(*drag_);
        update_drop(*drag_);
    }

    // D-052 / D-074 part 3: the region a refused drop is fixed into, at the facing it is dragged at.
    void refresh_fix(Drag& d) const {
        d.fix.reset();
        if (d.whole_unit) return;
        if (const auto reach = core::move_reach(state(), d.model, d.facing)) d.fix = fix_region(model_region(*reach));
    }

    // D-074 part 3 (03.01 Rotating a Model): turns the dragged oval by `deg` (counter-clockwise positive).
    void turn_drag(float deg) {
        if (!drag_ || !drag_->can_turn) return;
        drag_->facing = core::normalise_facing_deg(drag_->facing + deg);
        refresh_fix(*drag_);
        update_drop(*drag_);
    }

    void release(Vector2 mouse) {
        const Drag d = *drag_;
        drag_.reset();
        if (distance_px(d.grab_screen, mouse) < kDragThresholdPx * ui_scale()) {
            // D-074 part 3: a drag that turned the model without moving it is a turn in place (03.01).
            if (!d.whole_unit && d.turned()) {
                if (const core::Model* m = core::find_model(state(), d.model)) {
                    submit(turned_drop(state(), d.model, m->position, d.facing).action);
                }
            }
            return;  // a click, not a drag
        }
        if (d.whole_unit) {
            // The "Move unit" handle: one ProposeModelMove per model, each validated by the engine, all one
            // Undo group (D-039). With a fixed drop (D-052), the fixed offset.
            std::vector<core::GameAction> moves;
            for (const auto& a : translate_unit(state(), d.unit, d.drop.x - d.grab.x, d.drop.y - d.grab.y)) {
                moves.push_back(a);
            }
            submit_group(moves, false);
            if (d.fixed && reasons_.empty()) status_ = fix_message(*d.fixed);
            return;
        }
        // D-052: the fixed spot, checked by the engine first. If it were refused (it shouldn't be), the drop is
        // made as it was, so the engine's reasons show as before. D-074 part 3: at the dragged facing (turn then move,
        // else move then turn, turned_drop); D-075: the model keeps the grab offset.
        if (d.fixed) {
            const core::action::ProposeModelMove fixed = turned_drop(state(), d.model, d.drop, d.facing).action;
            if (session_->check(fixed).ok()) {
                if (submit(fixed)) status_ = fix_message(*d.fixed);
                return;
            }
        }
        submit(turned_drop(state(), d.model, drag_drop(d.model_at_grab, d.grab, d.current), d.facing).action);
    }

    // D-052: where letting go drops: the cursor, or with "Fix illegal moves" on and a drop the engine would
    // refuse, the nearest spot it can go (fix_drop). Drawn while dragging, so the player sees it first.
    void update_drop(Drag& d) const {
        // D-075: a single model keeps the offset from the cursor it was grabbed with (the whole unit's handle is
        // translated by the cursor's offset already).
        const core::Position target = d.whole_unit ? d.current : drag_drop(d.model_at_grab, d.grab, d.current);
        d.drop = target;
        d.fixed.reset();
        d.refused = false;
        if (!settings_.fix_moves || !d.fix) return;
        d.fixed = fix_drop(*d.fix, d.from, target);
        if (d.fixed) {
            d.drop = d.fixed->to;
        } else {
            d.refused = drop_problem(*d.fix, target).has_value();
        }
    }

    void handle_keys() {
        // D-074 part 3 (03.01 Rotating a Model): Q and E turn the dragged oval counter-clockwise and clockwise.
        if (drag_ && drag_->can_turn) {
            if (IsKeyPressed(KEY_Q) || IsKeyPressedRepeat(KEY_Q)) turn_drag(kTurnStepDeg);
            if (IsKeyPressed(KEY_E) || IsKeyPressedRepeat(KEY_E)) turn_drag(-kTurnStepDeg);
        }
        // M76 (D-082 part 2): the same for a placement's dragged oval or block; Esc drops the drag (the ghost stays where
        // it was), Enter places the unit.
        if (deploy_drag_ && deploy_drag_->can_turn) {
            if (IsKeyPressed(KEY_Q) || IsKeyPressedRepeat(KEY_Q)) turn_deploy_drag(kTurnStepDeg);
            if (IsKeyPressed(KEY_E) || IsKeyPressedRepeat(KEY_E)) turn_deploy_drag(-kTurnStepDeg);
        }
        if (deploy_drag_ && IsKeyPressed(KEY_ESCAPE)) deploy_drag_.reset();
        if (deploying_human() && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))) place_deploy();
        if (mode_ == Mode::Play && !board_waits() && IsKeyPressed(KEY_ESCAPE)) {
            board_.cancel();
            if (!moving_unit()) clear_selection();  // D-041: as Cancel
        }
        if (mode_ == Mode::Play && session_ && (bot_sides_[0] || bot_sides_[1])) {  // M45: the watch keys
            BotSpeed& speed = settings_.bot_speed;
            if (IsKeyPressed(KEY_P)) watch_.apply(WatchCommand::TogglePause, speed);
            if (IsKeyPressed(KEY_N)) watch_.apply(WatchCommand::Step, speed);
            if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD)) watch_.apply(WatchCommand::Faster, speed);
            if (IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT)) watch_.apply(WatchCommand::Slower, speed);
        }
        if (mode_ != Mode::Replay) return;
        if (IsKeyPressed(KEY_RIGHT) || IsKeyPressedRepeat(KEY_RIGHT)) go_to(frame_ + 1);
        if ((IsKeyPressed(KEY_LEFT) || IsKeyPressedRepeat(KEY_LEFT)) && frame_ > 0) go_to(frame_ - 1);
        if (IsKeyPressed(KEY_HOME)) go_to(0);
        if (IsKeyPressed(KEY_END)) go_to(timeline_.size() - 1);
    }

    // M153 (D-155): a small mark on each model of a unit inside an aura (22.01), in the aura ring's colour.
    void draw_aura_marks() {
        if (auras_.empty()) return;
        const Color colour = ring_color(RingKind::Aura);
        for (const core::Unit& u : state().units) {
            if (!in_an_aura(auras_, u.id)) continue;
            for (const core::Model& m : u.models) {
                const Vector2 at = camera_.to_screen(m.position.x, m.position.y);
                DrawCircleV(at, 3.0f * ui_scale(), colour);
            }
        }
    }

    // D-028: what the rings under the cursor mean.
    void draw_ring_tooltip(const core::Position& at) {
        std::vector<RingKind> kinds;
        for (const Circle& c : ring_circles_) {
            const bool inside = ring_contains(c, at);  // D-074 part 3: an oval's ring by its own outline
            if (inside && std::find(kinds.begin(), kinds.end(), c.kind) == kinds.end()) kinds.push_back(c.kind);
        }
        const std::vector<std::string> terrain = terrain_tooltip(state(), at);  // M88 (D-087)
        std::vector<std::string> objectives = objective_tooltip(state(), at);  // M109 (D-111)
        for (std::string& line : mission_tooltip(state(), at)) objectives.push_back(std::move(line));  // M133 (D-135)
        const std::vector<std::string> auras = aura_tooltip(state(), auras_, at);  // M153 (D-155)
        if (kinds.empty() && terrain.empty() && objectives.empty() && auras.empty()) return;
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
        for (const RingKind k : kinds) {
            ImGui::TextColored(to_imvec(ring_color(k)), "%s", std::string(ring_name(k)).c_str());
            ImGui::TextUnformatted(std::string(ring_meaning(k)).c_str());
        }
        for (const std::string& line : auras) {  // M153 (D-155): each aura's name, what it does and who is in it
            if (line.rfind("  ", 0) == 0) {
                ImGui::TextUnformatted(line.c_str());
            } else {
                ImGui::TextColored(to_imvec(ring_color(RingKind::Aura)), "%s", line.c_str());
            }
        }
        for (const std::string& line : objectives) {
            ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "%s", line.c_str());
        }
        for (std::size_t i = 0; i < terrain.size(); ++i) {
            if (i == 0 || terrain[i].rfind("  ", 0) != 0) {
                ImGui::TextColored(ImVec4(0.85f, 0.8f, 0.6f, 1.0f), "%s", terrain[i].c_str());
            } else {
                ImGui::TextUnformatted(terrain[i].c_str());
            }
        }
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    // M88 (D-088): while picking a shooting target, why the hovered enemy unit can't be selected (13.09 Hidden, 13.10 /
    // 13.11 terrain, range...), from the engine's own reasons.
    // D-160 (playtest item 7): the expected outcome of an attack, from the bot's exact odds (read-only).
    static AttackForecaster forecaster() { return [](const core::GameState& gs, const core::GameAction& a) {
        return ai::forecast_attack(gs, a);
    }; }

    // D-160: a choice's weapon with its profile, as the weapon menus word it ("Bolt Rifle - Focused Fire").
    template <class Choice, class Option>
    static std::string weapon_label(const Choice& c, const std::vector<Option>& options) {
        std::string profile;
        for (const Option& o : options) {
            if (o.weapon == c.weapon && o.declaration.profile_index == c.profile_index) profile = o.profile;
        }
        if (profile.rfind(c.weapon, 0) == 0) return profile;
        return profile.empty() ? c.weapon : c.weapon + " (" + profile + ")";
    }

    // D-160: while picking a target, the hovered target's best weapon choice and its expected outcome there.
    std::optional<std::string> best_weapon_text(core::UnitId target) {
        if (!board_.picking_target() || board_.custom_editor() || !board_.clickable(target) || target == board_.actor()) {
            return std::nullopt;
        }
        // The key names the attacker and its shooting type too: a shooter can be switched without an action.
        const ShotPlan* shot = board_.shot_plan();
        const MeleePlan* fight = shot ? nullptr : board_.melee_plan();
        const BestWeaponKey key{target.v, shot ? shot->unit().v : (fight ? fight->unit().v : 0u),
                                shot ? static_cast<int>(shot->type()) : -1,
                                session_ ? session_->history().size() : std::size_t{0}, generation_};
        if (best_weapon_cache_ && best_weapon_cache_->first == key) return best_weapon_cache_->second;
        std::vector<core::GameAction> choices;
        std::vector<std::string> names;
        if (const ShotPlan* plan = board_.shot_plan()) {
            for (const ShotChoice& c : plan->choices()) {
                if (c.target != target) continue;
                ShotPlan p = *plan;
                p.set_default(c);
                choices.emplace_back(p.expand());
                names.push_back(weapon_label(c, plan->options()));
            }
        } else if (const MeleePlan* melee = board_.melee_plan()) {
            for (const MeleeChoice& c : melee->choices()) {
                if (c.target != target) continue;
                MeleePlan p = *melee;
                p.set_default(c);
                choices.emplace_back(p.expand());
                names.push_back(weapon_label(c, melee->options()));
            }
        }
        std::optional<std::string> text;
        if (const std::optional<BestChoice> best = best_choice(choices, target, state(), forecaster())) {
            text = "Best here: " + names[best->index] + ", " + forecast_short(best->forecast);
        }
        best_weapon_cache_ = std::make_pair(key, text);
        return text;
    }

    std::optional<std::string> refused_target_text(core::UnitId target) {
        if (board_.picking_effect()) return board_.effect_refusal(state(), target);  // D-100 (M98): the selection's
        if (!board_.picking_target() || board_.clickable(target)) return std::nullopt;
        const ShotPlan* plan = board_.shot_plan();
        if (plan == nullptr) return std::nullopt;
        const core::Unit* shooter = state().find_unit(plan->unit());
        const core::Unit* t = state().find_unit(target);
        if (shooter == nullptr || t == nullptr || t->side == shooter->side) return std::nullopt;
        return target_refusal_text(state(), plan->unit(), plan->type(), target);
    }

    // D-181 (item 15): in its player's Shoot decision, why a friendly unit can't shoot (cached per step: it tries each
    // weapon at each enemy unit). Not while picking a target.
    std::optional<std::string> cant_shoot_text(core::UnitId unit) {
        if (!session_ || board_.picking_target() || board_.picking_effect()) return std::nullopt;
        const std::tuple<std::uint32_t, std::size_t, std::uint64_t> key{unit.v, session_->history().size(), generation_};
        if (cant_shoot_cache_ && cant_shoot_cache_->first == key) return cant_shoot_cache_->second;
        cant_shoot_cache_ = std::pair{key, shooter_refusal_text(state(), unit)};
        return cant_shoot_cache_->second;
    }

    void draw_tooltip(const HoveredModel& h) {
        const core::Model& m = *h.model;
        ImGui::BeginTooltip();
        unit_swatch(h.unit->id);  // D-065
        ImGui::Text("%s (unit %u, %s)", unit_display_name(state(), h.unit->id).c_str(), h.unit->id.v,
                    side_name(h.unit->side).c_str());
        ImGui::Text("Model %u: %s", m.id.v, m.type_name.c_str());
        if (m.base.shape == core::BaseShape::Round) {
            ImGui::Text("Wounds %d/%d, base %.1f mm", m.wounds_remaining, m.characteristics.wounds, m.base.diameter_mm);
        } else {  // D-074 part 3
            ImGui::Text("Wounds %d/%d, base %.0f x %.0f mm oval, facing %.0f\u00b0", m.wounds_remaining,
                        m.characteristics.wounds, m.base.diameter_mm, m.base.length_mm, m.facing_deg);
        }
        ImGui::TextUnformatted(stat_line(m.characteristics).c_str());  // D-034
        ImGui::Text("Position (%.2f\", %.2f\")", core::mm_to_inches(m.position.x), core::mm_to_inches(m.position.y));
        if (h.unit->battle_shocked) ImGui::TextColored(ImVec4(1, 0.5f, 0.3f, 1), "Battle-shocked");
        if (const std::optional<std::string> doing = performing_text(state(), *h.unit)) {  // M108 (D-110)
            ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", doing->c_str());
        }
        for (const std::string& tag : unit_tag_lines(state(), h.unit->id)) {  // M133 (D-135): the cards' tags
            ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "Tag: %s", tag.c_str());
        }
        if (const std::optional<std::string> secures = secure_rules_text(state(), *h.unit)) {  // M109 (D-111)
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", secures->c_str());
            ImGui::PopTextWrapPos();
        }
        if (const std::optional<std::string> best = best_weapon_text(h.unit->id)) {  // D-160
            ImGui::TextColored(ImVec4(0.55f, 0.95f, 0.55f, 1.0f), "%s", best->c_str());
        }
        if (const std::optional<std::string> refused = refused_target_text(h.unit->id)) {  // M88
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "%s: %s",
                               board_.picking_effect() ? "Can't be picked" : "Can't be targeted",
                               plain_text(*refused).c_str());  // D-181: no rule codes
            ImGui::PopTextWrapPos();
        }
        if (const std::optional<std::string> cant = cant_shoot_text(h.unit->id)) {  // D-181 (item 15)
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "Can't shoot: %s", plain_text(*cant).c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::TextDisabled("Right-click: datasheet");
        ImGui::EndTooltip();
    }

    // M76 (D-082 part 2): the Game panel's units not set up yet (D-081), by side: the side setting a unit up now first.
    void draw_not_set_up(const core::GameState& s) {
        // M150 (D-152): and a unit redeployed in the Redeploy stage (app 03.02.03).
        const bool deploying = (s.flow.stage == core::Stage::Deploy || s.flow.stage == core::Stage::Redeploy) && s.pending &&
                               std::holds_alternative<core::decision::DeployUnits>(s.pending->kind);
        const core::Side now = deploying ? s.pending->side : core::Side::A;
        ImGui::Spacing();
        if (deploying) {
            ImGui::TextColored(to_imvec(side_color(now)), "%s sets up a unit (03.02, D-081)", side_name(now).c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%zu of %zu units set up. The sides take turns, the side taking the second turn first; "
                               "once one is done, the other sets up the rest.",
                               s.units.size(), s.units.size() + s.undeployed.size());
            ImGui::PopStyleColor();
        }
        for (const core::Side side : {now, core::opponent(now)}) {
            const bool pickable = deploying && side == now && deploying_human();
            bool header = false;
            for (const core::Unit& u : s.undeployed) {  // in id order (D-081)
                if (u.side != side) continue;
                if (!header) {
                    header = true;
                    const std::string title = side_name(side) + " not set up yet" +
                                              (pickable ? " (click one to place it):" : ":");
                    ImGui::TextColored(to_imvec(side_color(side), pickable ? 1.0f : 0.7f), "%s", title.c_str());
                }
                unit_swatch(u.id);  // D-065: the shade and number it will have on the board
                const std::string text =
                    unit_display_name(s, u.id) + " (" + std::to_string(u.id.v) + "): " + models_and_points_text(u);
                if (pickable) {
                    ImGui::PushID(static_cast<int>(u.id.v));
                    if (ImGui::Selectable(text.c_str(), deploy_plan_ && deploy_plan_->unit() == u.id)) {
                        choose_deploy_unit(u.id);
                    }
                    ImGui::SetItemTooltip("Place %s (unit %u) by hand.", unit_display_name(s, u.id).c_str(), u.id.v);
                    ImGui::PopID();
                } else {
                    ImGui::TextDisabled("%s", text.c_str());
                }
            }
        }
    }

    // ---- D-034: datasheet windows ----
    void open_sheet(core::UnitId unit) {
        if (std::find(open_sheets_.begin(), open_sheets_.end(), unit) == open_sheets_.end()) {
            open_sheets_.push_back(unit);
        }
        ImGui::SetWindowFocus(sheet_title(unit).c_str());  // bring an already open sheet to the front
    }

    // M76 audit: a unit not set up yet (D-081) has its datasheet too.
    const core::Unit* sheet_unit(core::UnitId id) const {
        const core::Unit* u = state().find_unit(id);
        return u != nullptr ? u : core::find_undeployed(state(), id);
    }

    std::string sheet_title(core::UnitId id) const {
        const core::Unit* u = sheet_unit(id);
        return "Datasheet: " + (u ? unit_display_name(state(), id) : std::string("unit")) + "##sheet" + std::to_string(id.v);
    }

    // M145 (D-147): the pre-game notice, as a battle starts: what of each army's rules the game applies.
    void draw_notice() {
        const PregameNotice n = pregame_notice(state());
        const ImGuiIO& io = ImGui::GetIO();
        const float em = ImGui::GetFontSize();
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.45f), ImGuiCond_Appearing,
                                ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(std::min(em * 48.0f, io.DisplaySize.x * 0.9f),
                                        n.army_rules ? std::min(em * 34.0f, io.DisplaySize.y * 0.85f) : 0.0f),
                                 ImGuiCond_Appearing);
        if (!ImGui::IsPopupOpen("Before the battle")) ImGui::OpenPopup("Before the battle");
        if (!ImGui::BeginPopupModal("Before the battle", nullptr, ImGuiWindowFlags_NoCollapse)) return;
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(n.summary.c_str());
        if (n.army_rules) {
            const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
            ImGui::BeginChild("##notice_rules", ImVec2(0.0f, -footer), ImGuiChildFlags_Borders);
            const auto rule_line = [](const NoticeRule& r) {
                ImGui::Bullet();
                ImGui::TextUnformatted(r.name.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("%s", r.reason.c_str());
            };
            for (const core::Side side : {core::Side::A, core::Side::B}) {
                const NoticeSide& ns = n.sides[core::side_index(side)];
                ImGui::PushStyleColor(ImGuiCol_Text, to_imvec(side_color(side)));
                ImGui::SeparatorText(ns.title.c_str());
                ImGui::PopStyleColor();
                ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.5f, 1.0f), "%s", ns.applied.c_str());
                if (!ns.army.empty()) {
                    ImGui::TextUnformatted("The army:");
                    ImGui::Indent();
                    for (const NoticeRule& r : ns.army) rule_line(r);
                    ImGui::Unindent();
                }
                for (const NoticeUnit& u : ns.units) {
                    ImGui::TextUnformatted((u.name + ":").c_str());
                    ImGui::Indent();
                    for (const NoticeRule& r : u.rules) rule_line(r);
                    ImGui::Unindent();
                }
            }
            ImGui::EndChild();
        }
        ImGui::PopTextWrapPos();
        if (ImGui::Button("Begin", ImVec2(em * 8.0f, 0.0f))) {
            notice_open_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void draw_datasheets() {
        const Rectangle area = board_area();
        std::vector<core::UnitId> keep;
        for (std::size_t i = 0; i < open_sheets_.size(); ++i) {
            const core::UnitId id = open_sheets_[i];
            const core::Unit* u = sheet_unit(id);
            if (u == nullptr) continue;  // not in this game
            const float em = ImGui::GetFontSize();
            const float offset = em * 2.0f * static_cast<float>(id.v % 4);
            ImGui::SetNextWindowPos(ImVec2(area.x + em + offset, area.y + em + offset), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(ImVec2(em * 44.0f, em * 30.0f), ImGuiCond_FirstUseEver);
            const ImVec4 colour = to_imvec(side_color(u->side));
            ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(colour.x * 0.6f, colour.y * 0.6f, colour.z * 0.6f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_TitleBgActive, colour);
            bool open = true;
            const bool visible = ImGui::Begin(sheet_title(id).c_str(), &open, ImGuiWindowFlags_NoCollapse);
            ImGui::PopStyleColor(2);
            if (visible) {
                draw_datasheet(datasheet_view(*u, state().army_rules ? &*state().army_rules : nullptr),
                               army_rule_lines(state(), *u));  // M153 (D-155)
            }
            ImGui::End();
            if (open) keep.push_back(id);
        }
        open_sheets_ = std::move(keep);
    }

    // M153 (D-155): `in_effect`: the army rules in effect on the unit now (army_rule_lines; empty with them off).
    static void draw_datasheet(const DatasheetView& v, const std::vector<std::string>& in_effect = {}) {
        ImGui::Text("%s, %s", v.side.c_str(), v.models.c_str());
        // M107 (D-109): an attached unit's parts (19.01).
        if (!v.parts.empty()) ImGui::TextDisabled("Attached unit (19.01):");
        for (const std::string& p : v.parts) {
            ImGui::Bullet();
            ImGui::TextUnformatted(p.c_str());
        }
        if (v.battle_shocked) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1, 0.5f, 0.3f, 1), "Battle-shocked");
        }
        constexpr ImGuiTableFlags kTable = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
        if (ImGui::BeginTable("##stats", 8, kTable)) {
            for (const char* h : {"Model", "M", "T", "Sv", "InSv", "W", "Ld", "OC"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            for (const DatasheetStatRow& r : v.stats) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%s x%d", r.model_type.c_str(), r.count);
                for (const std::string* s : {&r.move, &r.toughness, &r.save, &r.invuln_save, &r.wounds, &r.leadership,
                                             &r.objective_control}) {
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(s->c_str());
                }
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("Hover a weapon ability or keyword to see what it does.");
        weapon_table("Ranged weapons", "BS", v.ranged);
        weapon_table("Melee weapons", "WS", v.melee);
        ImGui::SeparatorText("Abilities");
        ImGui::PushTextWrapPos(0.0f);
        for (const DatasheetAbility& a : v.abilities) {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.4f, 1.0f), "%s", a.name.c_str());
            if (a.help) {  // M103 (D-105): a core ability; hovering the note shows its rule
                ImGui::SameLine();
                ImGui::TextDisabled("(core ability, %s)", a.help->rule.c_str());
                help_tooltip_for_last_item({*a.help});
            }
            // M145 (D-147): whether the game applies it, and why not.
            ImGui::TextColored(a.applied ? ImVec4(0.5f, 0.9f, 0.5f, 1.0f) : ImVec4(0.75f, 0.75f, 0.75f, 1.0f), "%s",
                               a.label.c_str());
            ImGui::TextUnformatted(a.text.c_str());
            ImGui::Spacing();
        }
        if (!in_effect.empty()) {  // M153 (D-155): each with its source
            ImGui::SeparatorText("Army rules in effect now");
            for (const std::string& line : in_effect) {
                ImGui::Bullet();
                ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.85f, 1.0f), "%s", line.c_str());
            }
        }
        ImGui::SeparatorText("Keywords (hover for what they mean)");
        draw_help_tokens(v.keyword_help, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        ImGui::TextDisabled("Faction:");
        ImGui::SameLine();
        draw_help_tokens(v.faction_keyword_help, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
        ImGui::PopTextWrapPos();
    }

    static void weapon_table(const char* title, const char* skill, const std::vector<DatasheetWeaponRow>& rows) {
        if (rows.empty()) return;
        ImGui::SeparatorText(title);
        constexpr ImGuiTableFlags kTable = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
        if (!ImGui::BeginTable(title, 9, kTable)) return;
        for (const char* h : {"Weapon", "Range", "A", skill, "S", "AP", "D", "Abilities", "Models"}) {
            ImGui::TableSetupColumn(h);
        }
        ImGui::TableHeadersRow();
        for (const DatasheetWeaponRow& r : rows) {
            ImGui::TableNextRow();
            for (const std::string* s : {&r.name, &r.range, &r.attacks, &r.skill, &r.strength, &r.armour_penetration,
                                         &r.damage}) {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(s->c_str());
                // D-069: hovering a random A or D explains Random Characteristics.
                if (s == &r.attacks && r.attacks_help) help_tooltip_for_last_item({*r.attacks_help});
                if (s == &r.damage && r.damage_help) help_tooltip_for_last_item({*r.damage_help});
            }
            // D-037: each ability is hoverable; abilities this game doesn't apply are orange.
            ImGui::TableNextColumn();
            for (std::size_t i = 0; i < r.ability_help.size(); ++i) {
                if (i > 0) ImGui::SameLine();
                const HelpEntry& h = r.ability_help[i];
                ImGui::TextColored(h.in_this_game ? ImVec4(0.6f, 0.85f, 1.0f, 1.0f) : effect_colour(EffectKind::NotInGame),
                                   "%s", h.title.c_str());
                help_tooltip_for_last_item({h});
            }
            ImGui::TableNextColumn();
            ImGui::Text("%d", r.carried_by);
        }
        ImGui::EndTable();
    }

    // M76 (D-082 part 2): the unit being placed by hand, as a ghost where it would be dropped: core's verdict on that
    // spot marks the models at fault in red, with the first reason under (or over) the unit; the diamond moves it.
    void draw_deploy_ghost() {
        const std::optional<DeployPlan> shown = deploy_preview();
        if (!shown || shown->models().empty()) return;
        const DeployCheck& check = deploy_check(*shown);
        std::optional<core::ModelId> emphasised;
        if (deploy_drag_ && !deploy_drag_->whole_unit) emphasised = deploy_drag_->model;
        if (!deploy_drag_) emphasised = ghost_model_at(GetMousePosition());
        std::vector<GhostBase> bases;
        for (const DeployPlan::Placed& p : shown->models()) {
            const bool fault = std::find(check.at_fault.begin(), check.at_fault.end(), p.model) != check.at_fault.end();
            bases.push_back(GhostBase{p.pose(), fault, emphasised == p.model});
        }
        const auto style = unit_style(state(), shown->unit());
        draw_ghost_unit(camera_, bases, unit_color(state(), shown->unit()), style ? style->label : std::string(), ui_scale());
        const float s = ui_scale();
        // D-074 part 3: a single oval turned in the drag shows where it stood, at its old facing.
        if (deploy_drag_ && !deploy_drag_->whole_unit && deploy_drag_->turn_deg != 0.0f) {
            if (const DeployPlan::Placed* was = deploy_plan_->find(deploy_drag_->model)) {
                draw_base_outline(camera_, was->pose(), 0.0f, 1.0f, Color{255, 255, 255, 110});
            }
            if (const DeployPlan::Placed* now = shown->find(deploy_drag_->model)) {
                draw_base_outline(camera_, now->pose(), 0.0f, 1.5f * s, YELLOW);
            }
        }
        if (deploy_drag_ && deploy_drag_->can_turn) draw_turn_hint(GetMousePosition());  // D-181 (item 19)
        // The "Move unit" handle (as in a move), at the block's centre.
        const Vector2 h = camera_.to_screen(shown->centre());
        DrawPoly(h, 4, kHandlePx * s, 45.0f, Color{255, 220, 80, 230});
        DrawPolyLines(h, 4, kHandlePx * s, 45.0f, BLACK);
        if (check.problems.empty()) return;
        // The first reason, centred under the unit (over it when that would leave the board's area).
        float top = FLT_MAX;
        float bottom = -FLT_MAX;
        for (const DeployPlan::Placed& p : shown->models()) {
            const Vector2 c = camera_.to_screen(p.position);
            const float r = camera_.to_px(core::circumscribed_radius(p.base));
            top = std::min(top, c.y - r);
            bottom = std::max(bottom, c.y + r);
        }
        std::string text = check.problems.front().reason;
        if (check.problems.size() > 1) text += "  (+" + std::to_string(check.problems.size() - 1) + " more)";
        const int size = static_cast<int>(kRulerText * 0.9f * s);
        const Rectangle area = board_area();
        const float w = static_cast<float>(MeasureText(text.c_str(), size));
        float y = bottom + 8.0f * s;
        if (y + static_cast<float>(size) > area.y + area.height) y = top - 8.0f * s - static_cast<float>(size);
        const float x = std::clamp(h.x - w * 0.5f, area.x + 4.0f * s, std::max(area.x + 4.0f * s, area.x + area.width - w - 4.0f * s));
        DrawRectangleRec(Rectangle{x - 4.0f * s, y - 3.0f * s, w + 8.0f * s, static_cast<float>(size) + 6.0f * s},
                         Color{40, 10, 10, 200});
        DrawText(text.c_str(), static_cast<int>(x), static_cast<int>(y), size, Color{255, 140, 140, 255});
    }

    // M76: a model of the unit being placed under the cursor.
    void draw_ghost_tooltip(core::ModelId id) {
        const DeployPlan::Placed* p = deploy_plan_ ? deploy_plan_->find(id) : nullptr;
        const core::Unit* u = deploy_plan_ ? core::find_undeployed(state(), deploy_plan_->unit()) : nullptr;
        if (u == nullptr && deploy_plan_) u = core::find_in_reserves(state(), deploy_plan_->unit());  // M110 (D-112)
        if (u == nullptr && deploy_plan_) {
            if (const core::EmbarkedUnit* e = core::find_embarked(state(), deploy_plan_->unit())) u = &e->unit;  // D-113
        }
        if (p == nullptr || u == nullptr) return;
        std::string type;
        for (const core::Model& m : u->models) {
            if (m.id == id) type = m.type_name;
        }
        ImGui::BeginTooltip();
        unit_swatch(u->id);  // D-065
        ImGui::Text("%s (unit %u, %s): being placed", unit_display_name(state(), u->id).c_str(), u->id.v,
                    side_name(u->side).c_str());
        ImGui::Text("Model %u: %s", id.v, type.c_str());
        if (p->base.shape == core::BaseShape::Round) {
            ImGui::Text("Base %.1f mm", p->base.diameter_mm);
        } else {
            ImGui::Text("Base %.0f x %.0f mm oval, facing %.0f\u00b0", p->base.diameter_mm, p->base.length_mm, p->facing_deg);
        }
        ImGui::Text("Position (%.2f\", %.2f\")", core::mm_to_inches(p->position.x), core::mm_to_inches(p->position.y));
        ImGui::TextDisabled("Drag: move the unit. Shift-drag: this model alone. Right-click: datasheet");
        ImGui::EndTooltip();
    }

    // D-181 (item 19): while a model that can turn (an oval base, or a whole unit's block) is dragged, how to turn it, just
    // under the ruler by the cursor.
    void draw_turn_hint(Vector2 at) {
        const float s = ui_scale();
        const char* text = "Q / E or Shift+wheel: turn";
        const int size = static_cast<int>(kRulerText * 0.9f * s);
        const int w = MeasureText(text, size);
        const float x = at.x + 14.0f * s;
        const float y = at.y + 4.0f * s;
        DrawRectangleRec(Rectangle{x - 3.0f * s, y - 2.0f * s, static_cast<float>(w) + 6.0f * s, static_cast<float>(size) + 4.0f * s},
                         Color{15, 15, 20, 200});
        DrawText(text, static_cast<int>(x), static_cast<int>(y), size, Color{255, 225, 120, 255});
    }

    void draw_ruler(Vector2 at, const std::optional<Ruler>& r) {
        if (!r) return;
        char text[96];
        // D-074 part 3: the move's description says when the model turned ("turned 45° then 1.50\" / 8.00\"").
        if (r->turned_deg >= 0.05f) {
            std::snprintf(text, sizeof(text), r->moved_mm > 0.0f ? "turned %.0f\u00b0 then %.2f\" / %.2f\""
                                                                 : "turned %.0f\u00b0, %.2f\" / %.2f\"",
                          static_cast<double>(r->turned_deg),
                          static_cast<double>(core::mm_to_inches(r->moved_mm)),
                          static_cast<double>(core::mm_to_inches(r->max_mm)));
        } else {
            std::snprintf(text, sizeof(text), "%.2f\" / %.2f\"", static_cast<double>(core::mm_to_inches(r->moved_mm)),
                          static_cast<double>(core::mm_to_inches(r->max_mm)));
        }
        const float s = ui_scale();
        DrawText(text, static_cast<int>(at.x + 14.0f * s), static_cast<int>(at.y - 22.0f * s),
                 static_cast<int>(kRulerText * s), r->over ? RED : RAYWHITE);
    }

    // D-159 (playtest item 5): who is attacking whom: a line from each attacking model to the target unit, coloured by
    // weapon (the batch resolved now bright, the rest faint), and a banner over the board naming the attacker, its
    // targets and the weapon now; kept up while the attack's dice cards still show (the bot's too).
    void draw_attack_lines() {
        attack_hold_.update(state(), dice_.current() != nullptr);
        const std::optional<AttackView>& view = attack_hold_.view();
        if (!view) return;
        const float s = ui_scale();
        // D-181 (item 11): the attacking unit and its targets highlighted while the dice roll: a ring round each model,
        // the attacker's in its side's colour and the targets' in a pulsing orange.
        {
            const core::GameState& gs = state();
            const float pulse = 0.65f + 0.35f * std::sin(static_cast<float>(GetTime()) * 5.0f);
            const auto ring = [&](core::UnitId id, Color colour) {
                if (const core::Unit* u = gs.find_unit(id)) {
                    for (const core::Model& m : u->models) {
                        draw_base_outline(camera_, core::pose_of(m), 5.0f * s, 3.0f * s, colour);
                    }
                }
            };
            const Rgb side = side_rgb(view->side);
            ring(view->attacker, Color{side.r, side.g, side.b, 230});
            std::vector<core::UnitId> targets;
            for (const AttackLine& l : view->lines) {
                if (std::find(targets.begin(), targets.end(), l.target) == targets.end()) targets.push_back(l.target);
            }
            for (const core::UnitId t : targets) {
                ring(t, Color{255, 150, 40, static_cast<unsigned char>(255.0f * pulse)});
            }
        }
        for (const AttackLine& l : view->lines) {
            const Rgb c = view->weapons[static_cast<std::size_t>(l.weapon)].colour;
            const auto alpha = static_cast<unsigned char>(l.state == AttackLineState::Now       ? 255
                                                         : l.state == AttackLineState::Waiting ? 140
                                                                                               : 60);
            const float width = (l.state == AttackLineState::Now ? 3.0f : 1.75f) * s;
            const Color colour{c.r, c.g, c.b, alpha};
            const Vector2 a = camera_.to_screen(l.from);
            const Vector2 b = camera_.to_screen(l.to);
            DrawLineEx(a, b, width, colour);
            // An arrowhead at the target's end.
            const float dx = b.x - a.x;
            const float dy = b.y - a.y;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len > 12.0f * s) {
                const float ux = dx / len;
                const float uy = dy / len;
                const float head = 10.0f * s;
                const Vector2 back{b.x - ux * head, b.y - uy * head};
                DrawTriangle(b, Vector2{back.x + uy * head * 0.5f, back.y - ux * head * 0.5f},
                             Vector2{back.x - uy * head * 0.5f, back.y + ux * head * 0.5f}, colour);
                DrawTriangle(b, Vector2{back.x - uy * head * 0.5f, back.y + ux * head * 0.5f},
                             Vector2{back.x + uy * head * 0.5f, back.y - ux * head * 0.5f}, colour);
            }
        }
        // The banner, centred at the top of the board, with a colour key when there are several weapons.
        const Rectangle area = board_area();
        const int size = static_cast<int>(kRulerText * 1.05f * s);
        const float pad = 6.0f * s;
        const float title_w = static_cast<float>(MeasureText(view->banner.c_str(), size));
        float key_w = 0.0f;
        if (view->weapons.size() > 1) {
            for (const AttackWeapon& w : view->weapons) {
                key_w += static_cast<float>(size) + 4.0f * s + static_cast<float>(MeasureText(w.name.c_str(), size)) + 14.0f * s;
            }
        }
        const float w = std::max(title_w, key_w);
        const float rows = view->weapons.size() > 1 ? 2.0f : 1.0f;
        const float x = area.x + std::max(4.0f * s, (area.width - w) * 0.5f);
        const float y = area.y + 8.0f * s;
        const Rgb side = side_rgb(view->side);
        DrawRectangleRec(Rectangle{x - pad, y - pad, w + 2.0f * pad, rows * (static_cast<float>(size) + 4.0f * s) + 2.0f * pad - 4.0f * s},
                         Color{15, 15, 20, 215});
        DrawRectangleLinesEx(Rectangle{x - pad, y - pad, w + 2.0f * pad,
                                       rows * (static_cast<float>(size) + 4.0f * s) + 2.0f * pad - 4.0f * s},
                             2.0f * s, Color{side.r, side.g, side.b, 255});
        DrawText(view->banner.c_str(), static_cast<int>(x + (w - title_w) * 0.5f), static_cast<int>(y), size, RAYWHITE);
        if (view->weapons.size() > 1) {
            float kx = x + (w - key_w) * 0.5f;
            const float ky = y + static_cast<float>(size) + 4.0f * s;
            for (const AttackWeapon& wp : view->weapons) {
                DrawRectangleRec(Rectangle{kx, ky + 2.0f * s, static_cast<float>(size) - 4.0f * s, static_cast<float>(size) - 4.0f * s},
                                 Color{wp.colour.r, wp.colour.g, wp.colour.b, 255});
                kx += static_cast<float>(size) + 4.0f * s;
                DrawText(wp.name.c_str(), static_cast<int>(kx), static_cast<int>(ky), size, Color{220, 220, 220, 255});
                kx += static_cast<float>(MeasureText(wp.name.c_str(), size)) + 14.0f * s;
            }
        }
    }

    // The selected and highlighted units, the move in progress and the drag preview (draw_selection_and_moves's parts).
    void draw_selection_and_moves() {
        const core::GameState& gs = state();
        draw_attack_lines();  // D-159
        draw_highlights(gs);
        draw_target_line(gs);
        for (const core::UnitId id : board_.chosen_targets()) outline_unit(gs, id, Color{255, 90, 90, 255});
        draw_chosen_models(gs);
        draw_casualty_marks(gs);
        draw_selection(gs);
        draw_move_in_progress(gs);
        draw_drag_preview(gs);
    }

    // A unit's models outlined in a colour.
    void outline_unit(const core::GameState& gs, core::UnitId id, Color colour) {
        if (const core::Unit* u = gs.find_unit(id)) {
            for (const core::Model& m : u->models) {
                if (m.base.shape != core::BaseShape::Round) {  // D-074 part 3: round the oval at its facing
                    draw_base_outline(camera_, core::pose_of(m), 3.25f * ui_scale(), 2.5f * ui_scale(), colour);
                    continue;
                }
                const float r = camera_.to_px(m.base.diameter_mm * 0.5f) + 3.0f * ui_scale();
                DrawRing(camera_.to_screen(m.position), r - ui_scale(), r + 1.5f * ui_scale(), 0.0f, 360.0f, 48,
                         colour);
            }
        }
    }

    // The acting unit, and the units a human's window or a hovered button offers.
    void draw_highlights(const core::GameState& gs) {
        if (board_.actor() && !moving_unit()) outline_unit(gs, *board_.actor(), YELLOW);
        // M96 (D-097): a human's window that follows no roll: the units its buttons offer, outlined in gold (the hovered
        // button's brighter), so "Termagants 2" can be found on the board.
        if (human_window_waiting()) {
            if (StratagemPicks* picks = panel_.stratagem_picks(*session_); picks != nullptr && picks->reaction_window()) {
                const std::optional<core::UnitId> hovered = panel_.hovered_reaction_unit();
                for (const ReactionChoice& c : picks->reactions(gs)) {
                    outline_unit(gs, c.unit, hovered == c.unit ? Color{255, 215, 0, 255} : Color{255, 215, 0, 120});
                }
            }
        } else if (session_ && session_->pending() && !bot_deciding()) {
            const core::DecisionKind& kind = session_->pending()->kind;
            // M97 (D-099): an Explosives button hovered at the Shoot step: its unit in gold.
            if (const auto hovered = panel_.hovered_reaction_unit();
                hovered && std::holds_alternative<core::decision::Shoot>(kind)) {
                outline_unit(gs, *hovered, Color{255, 215, 0, 255});
            }
            // M97 (D-099): the selection's button hovered: the enemy unit in gold, and the model with a gold ring.
            if (const auto& e = panel_.hovered_effect(); e && std::holds_alternative<core::decision::SelectModelAndEnemy>(kind)) {
                outline_unit(gs, e->enemy, Color{255, 215, 0, 255});
                if (const core::Model* m = core::find_model(gs, e->model)) {
                    draw_base_outline(camera_, core::pose_of(*m), 3.75f * ui_scale(), 3.5f * ui_scale(),
                                      Color{255, 215, 0, 255});
                }
            }
        }
    }

    void draw_target_line(const core::GameState& gs) {
        // D-029: while picking a target, a line from the acting unit to the cursor.
        if (board_.picking_target() && board_.actor()) {
            if (const core::Unit* u = gs.find_unit(*board_.actor()); u != nullptr && !u->models.empty()) {
                float x = 0, y = 0;
                for (const core::Model& m : u->models) {
                    x += m.position.x;
                    y += m.position.y;
                }
                const float n = static_cast<float>(u->models.size());
                const bool menu_open = !menu_.empty() && menu_anchor_.has_value();
                const Vector2 mouse = menu_open ? camera_.to_screen(*menu_anchor_) : GetMousePosition();
                const float s = ui_scale();
                DrawLineEx(camera_.to_screen(x / n, y / n), mouse, 2.5f * s, Color{255, 220, 80, 200});
                if (!menu_open) {
                    DrawText("Pick a target", static_cast<int>(mouse.x + 16.0f * s),
                             static_cast<int>(mouse.y + 8.0f * s), static_cast<int>(kRulerText * s),
                             Color{255, 220, 80, 230});
                }
            }
        }
    }

    // The model chosen at 15.05 / 15.06's selection, and the model chosen for removal.
    void draw_chosen_models(const core::GameState& gs) {
        // D-100 (M98): the model chosen at 15.05 / 15.06's selection: filled and ringed in gold, outside the unit's
        // selection rings (D-042's red ring and cross mean removal).
        if (const auto chosen = board_.effect_model()) {
            if (const core::Model* m = core::find_model(gs, *chosen)) {
                fill_base(camera_, core::pose_of(*m), Color{255, 215, 0, 120});
                draw_base_outline(camera_, core::pose_of(*m), 6.5f * ui_scale(), 3.0f * ui_scale(),
                                  Color{255, 215, 0, 255});
            }
        }
        // D-042: the model chosen for removal (coherency).
        if (const auto chosen = board_.chosen_model()) {
            if (const core::Model* m = core::find_model(gs, *chosen); m != nullptr && m->base.shape != core::BaseShape::Round) {
                // D-074 part 3: the ring and the cross at the oval's facing.
                draw_base_outline(camera_, core::pose_of(*m), 3.75f * ui_scale(), 3.5f * ui_scale(),
                                  Color{255, 90, 90, 255});
                draw_base_cross(camera_, core::pose_of(*m), 3.0f * ui_scale(), Color{255, 90, 90, 230});
            } else if (m != nullptr) {
                const float r = camera_.to_px(m->base.diameter_mm * 0.5f) + 3.0f * ui_scale();
                DrawRing(camera_.to_screen(m->position), r - ui_scale(), r + 2.5f * ui_scale(), 0.0f, 360.0f, 48,
                         Color{255, 90, 90, 255});
                DrawLineEx(camera_.to_screen(m->position.x - m->base.diameter_mm * 0.35f, m->position.y - m->base.diameter_mm * 0.35f),
                           camera_.to_screen(m->position.x + m->base.diameter_mm * 0.35f, m->position.y + m->base.diameter_mm * 0.35f),
                           3.0f * ui_scale(), Color{255, 90, 90, 230});
                DrawLineEx(camera_.to_screen(m->position.x - m->base.diameter_mm * 0.35f, m->position.y + m->base.diameter_mm * 0.35f),
                           camera_.to_screen(m->position.x + m->base.diameter_mm * 0.35f, m->position.y - m->base.diameter_mm * 0.35f),
                           3.0f * ui_scale(), Color{255, 90, 90, 230});
            }
        }
    }

    void draw_casualty_marks(const core::GameState& gs) {
        // D-051: what the casualty picks so far do: a red ring and cross for a model that dies, an orange ring
        // for one that only loses wounds, with the wounds lost beside it.
        if (const CasualtyPicks* picks = board_.casualty_picks()) {
            const float s = ui_scale();
            for (const CasualtyMark& mark : picks->marks()) {
                const core::Model* m = core::find_model(gs, mark.model);
                if (m == nullptr) continue;
                const Color colour = mark.destroyed ? Color{255, 90, 90, 255} : Color{255, 170, 60, 255};
                const Vector2 c = camera_.to_screen(m->position);
                const bool oval = m->base.shape != core::BaseShape::Round;
                // D-074 part 3: an oval's ring at its facing; the text beside its widest extent.
                const float r = camera_.to_px(oval ? core::circumscribed_radius(m->base) : m->base.diameter_mm * 0.5f) +
                                3.0f * s;
                // D-069: a provisional mark (reached only after an earlier random roll) has a thin ring.
                if (oval) {
                    draw_base_outline(camera_, core::pose_of(*m), 3.0f * s + (mark.provisional ? 0.5f : 1.5f) * s - 0.5f * s,
                                      (mark.provisional ? 1.5f : 3.5f) * s, colour);
                } else {
                    DrawRing(c, r - s, r + (mark.provisional ? 0.5f : 2.5f) * s, 0.0f, 360.0f, 48, colour);
                }
                if (mark.destroyed && oval) {
                    draw_base_cross(camera_, core::pose_of(*m), 6.0f * s, BLACK);
                    draw_base_cross(camera_, core::pose_of(*m), 3.0f * s, colour);
                } else if (mark.destroyed) {
                    // A black outline under the red cross, so it shows on red (Termagant) bases too.
                    const float k = m->base.diameter_mm * 0.35f;
                    const Vector2 a0 = camera_.to_screen(m->position.x - k, m->position.y - k);
                    const Vector2 a1 = camera_.to_screen(m->position.x + k, m->position.y + k);
                    const Vector2 b0 = camera_.to_screen(m->position.x - k, m->position.y + k);
                    const Vector2 b1 = camera_.to_screen(m->position.x + k, m->position.y - k);
                    DrawLineEx(a0, a1, 6.0f * s, BLACK);
                    DrawLineEx(b0, b1, 6.0f * s, BLACK);
                    DrawLineEx(a0, a1, 3.0f * s, colour);
                    DrawLineEx(b0, b1, 3.0f * s, colour);
                }
                // D-069: "-7?" is the most a random D can do (the preview's stand-in).
                const std::string text = "-" + std::to_string(mark.wounds_lost) + (mark.stand_in ? "?" : "");
                const int tx = static_cast<int>(c.x + r + 2.0f * s);
                const int ty = static_cast<int>(c.y - r);
                const int size = static_cast<int>(kRulerText * s);
                DrawText(text.c_str(), tx + 1, ty + 1, size, BLACK);  // shadow, for the same reason
                DrawText(text.c_str(), tx, ty, size, colour);
            }
        }
    }

    void draw_selection(const core::GameState& gs) {
        if (!selected_unit_) return;
        if (const core::Unit* u = gs.find_unit(*selected_unit_)) {
            for (const core::Model& m : u->models) {
                const bool chosen = selected_model_ == m.id;
                if (m.base.shape != core::BaseShape::Round) {  // D-074 part 3: at its facing
                    draw_base_outline(camera_, core::pose_of(m), 3.0f, 1.0f, chosen ? YELLOW : WHITE);
                    if (chosen) draw_base_outline(camera_, core::pose_of(m), 5.0f, 1.0f, YELLOW);
                    continue;
                }
                const float r = camera_.to_px(m.base.diameter_mm * 0.5f) + 3.0f;
                DrawCircleLinesV(camera_.to_screen(m.position), r, chosen ? YELLOW : WHITE);
                if (chosen) DrawCircleLinesV(camera_.to_screen(m.position), r + 2.0f, YELLOW);
            }
        }
    }

    // The move in progress (ghost markers at the start positions and the proposed paths) and the unit's handle.
    void draw_move_in_progress(const core::GameState& gs) {
        if (const core::Unit* u = gs.flow.move ? gs.find_unit(gs.flow.move->unit) : nullptr) {  // M76 audit: checked
            for (const core::Model& m : u->models) {
                const std::vector<core::Position> path = model_path(gs, m.id);
                if (path.size() < 2) continue;
                if (m.base.shape != core::BaseShape::Round) {  // D-074 part 3: where it started, at its start facing
                    const core::BasePose was{path.front(), m.base, core::move_start_facing_deg(gs, m.id).value_or(0.0f)};
                    fill_base(camera_, was, Color{255, 255, 255, 40});
                    draw_base_outline(camera_, was, 0.0f, 1.0f, Color{255, 255, 255, 140});
                } else {
                    const float r = camera_.to_px(m.base.diameter_mm * 0.5f);
                    DrawCircleV(camera_.to_screen(path.front()), r, Color{255, 255, 255, 40});
                    DrawCircleLinesV(camera_.to_screen(path.front()), r, Color{255, 255, 255, 140});
                }
                for (std::size_t i = 1; i < path.size(); ++i) {
                    DrawLineEx(camera_.to_screen(path[i - 1]), camera_.to_screen(path[i]), 2.0f,
                               Color{255, 255, 255, 160});
                }
            }
        }
        if (const auto handle = unit_handle_screen()) {
            const Vector2 h = *handle;
            DrawPoly(h, 4, kHandlePx * ui_scale(), 45.0f, Color{255, 220, 80, 230});
            DrawPolyLines(h, 4, kHandlePx * ui_scale(), 45.0f, BLACK);
        }
    }

    // The drag preview and the live ruler.
    void draw_drag_preview(const core::GameState& gs) {
        if (!drag_) return;
        const Vector2 cursor = camera_.to_screen(drag_->current);
        const Vector2 dropped = camera_.to_screen(drag_->drop);
        // D-052: a red ghost when the fix found no spot for a refused drop.
        const Color ghost = drag_->refused ? Color{230, 60, 60, 110} : Color{255, 255, 255, 70};
        if (drag_->whole_unit) {
            const float dx = drag_->drop.x - drag_->grab.x;
            const float dy = drag_->drop.y - drag_->grab.y;
            const core::Unit* u = gs.find_unit(drag_->unit);
            std::optional<Ruler> worst;
            for (const core::Model& m : u != nullptr ? u->models : std::vector<core::Model>{}) {  // M76 audit
                const core::Position to{m.position.x + dx, m.position.y + dy, 0.0f};
                draw_path_to(gs, m, camera_.to_screen(to), Color{255, 255, 255, 160});
                fill_base(camera_, core::BasePose{to, m.base, m.facing_deg}, Color{255, 255, 255, 60});
                const auto r = ruler(gs, m.id, to);
                if (r && (!worst || r->moved_mm > worst->moved_mm)) worst = r;
            }
            draw_ruler(cursor, worst);
        } else {
            const core::Model* m = nullptr;
            if (const core::Unit* u = gs.find_unit(drag_->unit)) {  // M76 audit: checked
                for (const core::Model& x : u->models) {
                    if (x.id == drag_->model) m = &x;
                }
            }
            if (m != nullptr) {
                // D-075: the model keeps its grab offset; the raw drop (before a fix) is there, not at the cursor.
                const core::Position target = drag_drop(drag_->model_at_grab, drag_->grab, drag_->current);
                const Vector2 aimed = camera_.to_screen(target);
                draw_path_to(gs, *m, dropped, YELLOW);
                const core::BasePose ghost_pose{drag_->drop, m->base, drag_->can_turn ? drag_->facing : 0.0f};
                if (drag_->turned()) {
                    // D-074 part 3 (03.01): the turn preview: the area the turn sweeps where it is made (at the
                    // line's start, or at its end when only move-then-turn is accepted), and the footprint at the
                    // new facing.
                    const TurnedDrop how = turned_drop(gs, m->id, drag_->drop, drag_->facing);
                    const core::Position pivot = how.how == TurnedDrop::How::MoveThenTurn ? drag_->drop : m->position;
                    draw_world_loop(camera_,
                                    turn_swept_outline(m->base, pivot, drag_->start_facing, drag_->facing),
                                    1.5f * ui_scale(), Color{255, 220, 80, 150});
                    draw_base_outline(camera_, core::BasePose{pivot, m->base, drag_->start_facing}, 0.0f, 1.0f,
                                      Color{255, 255, 255, 90});
                }
                fill_base(camera_, ghost_pose, ghost);
                if (drag_->can_turn) draw_base_outline(camera_, ghost_pose, 0.0f, 1.5f * ui_scale(), YELLOW);
                draw_ruler(cursor, ruler(gs, m->id, drag_->drop,
                                         drag_->can_turn ? std::optional<float>(drag_->facing) : std::nullopt));
                if (drag_->can_turn) draw_turn_hint(cursor);  // D-181 (item 19)
                if (drag_->fixed) {
                    draw_base_outline(camera_, core::BasePose{target, m->base, ghost_pose.facing_deg}, 0.0f, 1.0f,
                                      kFixCue);
                    DrawLineEx(aimed, dropped, 1.5f * ui_scale(), kFixCue);
                    DrawCircleLinesV(aimed, 4.0f * ui_scale(), kFixCue);
                }
            }
        }
        // D-052: the cursor and where the fixed drop will go (the whole unit's handle).
        if (drag_->fixed && drag_->whole_unit) {
            DrawLineEx(cursor, dropped, 1.5f * ui_scale(), kFixCue);
            DrawCircleLinesV(cursor, 4.0f * ui_scale(), kFixCue);
        }
    }

    // ---- fixed layout (D-028): the phase bar over the board, the sidebar on the right ----

    // D-037: one menu choice: its label, then a weapon's stats and what its abilities do to this volley
    // (green: applies, grey: doesn't), with the abilities' help on hover. True if it was clicked.
    static bool menu_entry(const MenuEntry& e) {
        const std::string forecast = e.forecast ? (e.best ? "Best here. " : "") + forecast_text(*e.forecast) : std::string();
        if (e.detail.empty() && e.effects.empty() && forecast.empty()) {
            const bool clicked = ImGui::Selectable(e.label.c_str());
            help_tooltip_for_last_item(e.help);
            return clicked;
        }
        const float spacing = ImGui::GetTextLineHeightWithSpacing();
        const std::size_t lines = 1 + (e.detail.empty() ? 0 : 1) + (forecast.empty() ? 0 : 1) + e.effects.size();
        float width = ImGui::CalcTextSize(e.label.c_str()).x;
        width = std::max(width, ImGui::CalcTextSize(e.detail.c_str()).x);
        width = std::max(width, ImGui::CalcTextSize(forecast.c_str()).x);
        for (const EffectLine& l : e.effects) width = std::max(width, ImGui::CalcTextSize(("+ " + l.text).c_str()).x);
        const ImVec2 start = ImGui::GetCursorPos();
        const float height = spacing * static_cast<float>(lines) - ImGui::GetStyle().ItemSpacing.y;
        const bool clicked = ImGui::Selectable("##entry", false, ImGuiSelectableFlags_None, ImVec2(width, height));
        help_tooltip_for_last_item(e.help);
        const ImVec2 end = ImGui::GetCursorPos();
        ImGui::SetCursorPos(start);
        ImGui::TextUnformatted(e.label.c_str());
        if (!e.detail.empty()) ImGui::TextDisabled("%s", e.detail.c_str());
        if (!forecast.empty()) {  // D-160: the expected outcome at the target, green on the best choice
            ImGui::TextColored(e.best ? ImVec4(0.45f, 0.95f, 0.45f, 1.0f) : ImVec4(0.8f, 0.8f, 0.6f, 1.0f), "%s",
                               forecast.c_str());
        }
        draw_effect_lines(e.effects);
        ImGui::SetCursorPos(end);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        return clicked;
    }

    // D-029: the menu a board click offers (move types, weapons, fight types).
    void draw_unit_menu() {
        if (cli_menu_frames_ > 0 && --cli_menu_frames_ == 0 && !menu_.empty()) open_menu_ = true;  // --click-units
        if (open_menu_) {
            ImGui::OpenPopup("##unit_menu");
            open_menu_ = false;
        }
        if (cli_menu_at_anchor_ && menu_anchor_) {  // --click-units (M63): at the unit, as a click there would
            const Vector2 at = camera_.to_screen(*menu_anchor_);
            ImGui::SetNextWindowPos(ImVec2(at.x, at.y));
        }
        if (!ImGui::BeginPopup("##unit_menu")) {
            if (!menu_.empty() && cli_menu_frames_ == 0) {
                menu_.clear();  // closed by a click off it, or Esc
                menu_anchor_.reset();
                cli_menu_at_anchor_ = false;
                menu_unit_.reset();
                tidy_selection();  // D-043
            }
            return;
        }
        std::optional<MenuEntry> picked;
        for (std::size_t i = 0; i < menu_.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (menu_[i].custom || menu_[i].cancel) ImGui::Separator();
            if (menu_entry(menu_[i])) picked = menu_[i];
            ImGui::PopID();
        }
        ImGui::EndPopup();
        if (picked) {
            menu_.clear();
            menu_anchor_.reset();
            cli_menu_at_anchor_ = false;
            if (picked->cancel) clear_selection();  // D-041: as before the click
            menu_unit_.reset();
            apply(board_.choose(state(), *picked));
            tidy_selection();  // D-043
        }
    }

    void draw_ui() {
        const float w = static_cast<float>(GetScreenWidth());
        const float h = static_cast<float>(GetScreenHeight());
        if (has_view()) draw_unit_menu();
        if (has_view()) {
            draw_phase_window(w);
            draw_action_window(w, h);
            if (!reasons_.empty()) draw_reasons(w - panel_width());
        }
        ImGui::SetNextWindowPos(ImVec2(w - panel_width(), 0.0f));
        ImGui::SetNextWindowSize(ImVec2(panel_width(), h));
        ImGui::Begin("##sidebar", nullptr, kFixed);
        draw_sidebar();
        ImGui::End();
        if (has_view()) draw_datasheets();  // D-034
        if (mode_ == Mode::Play && notice_open_) draw_notice();  // M145 (D-147)
        if (has_view() && !notice_open_) draw_decision_cards();  // M153 (D-155)
        // D-181 (item 4): the roll box goes beside the board.
        if (has_view()) {
            const Vector2 a = camera_.to_screen(0.0f, 0.0f);
            const Vector2 b = camera_.to_screen(state().battlefield.width_mm, state().battlefield.depth_mm);
            dice_.set_board(Rectangle{std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)});
        }
        set_up_hover();
        // D-183: while "Leave this game?" asks, nothing else pops up: a dice card, a notice or the round summary takes the
        // focus when it is drawn, which would close the question, and Enter or Space would answer it behind.
        const bool asking = leaving_.has_value();
        draw_dice_popups(asking);
        draw_window_prompts(asking);
        draw_twin_linked_popup(asking);
        if (mode_ == Mode::Play && !asking) {
            draw_end_warning();  // D-038
            draw_victory();
            if (!dice_.active() && round_summary_) {
                draw_round_summary();  // D-181 (item 9): before the next round's first notice
            } else if (!dice_.active()) {
                draw_phase_notice();  // D-181 (item 5): after the last card of the phase before
            }
        }
        draw_leave_warning();  // D-183: from a replay too, while a game waits behind it
    }

    void draw_phase_window(float w) {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float bar = ImGui::GetFrameHeightWithSpacing() * 2.0f + style.WindowPadding.y * 2.0f;
        if (bar != bar_height_) {
            bar_height_ = bar;
            fit_pending_ = true;
        }
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(w - panel_width(), bar_height_));
        ImGui::Begin("##phasebar", nullptr, kFixed | ImGuiWindowFlags_NoScrollbar);
        draw_phase_bar();
        ImGui::End();
    }

    // D-030: the action bar under the phase bar.
    void draw_action_window(float w, float h) {
        const ImGuiStyle& style = ImGui::GetStyle();
        // D-030: the action bar under the phase bar. A fixed height (long content goes in popups and
        // tooltips) so the board never refits while a decision is made. M70: four rows (three and a half
        // before), measured to hold the casualty decision at the default window size: the 1.25x headline, a
        // three-line hint and the "Damage left to allocate" box.
        const float action = ImGui::GetFrameHeightWithSpacing() * 4.0f + style.WindowPadding.y * 2.0f;
        if (action != action_height_) {
            action_height_ = action;
            fit_pending_ = true;
        }
        ImGui::SetNextWindowPos(ImVec2(0.0f, bar_height_));
        const bool grows = mode_ == Mode::Play && board_.custom_editor();
        ImGuiWindowFlags action_flags = kFixed;
        if (grows) {
            // D-031, D-032: a custom shot or fight may need more rows; the bar then overlays the board's top
            // instead of resizing it, so the board doesn't refit.
            ImGui::SetNextWindowSizeConstraints(ImVec2(w - panel_width(), action_height_),
                                                ImVec2(w - panel_width(), h * 0.45f));
            action_flags |= ImGuiWindowFlags_AlwaysAutoResize;
        } else {
            ImGui::SetNextWindowSize(ImVec2(w - panel_width(), action_height_));
        }
        // D-030: outlined and tinted in the colour of the side that must act now (01.03), so it is
        // obvious whose input the game is waiting for.
        ImVec4 bg(0.13f, 0.14f, 0.17f, 1.0f);
        const std::optional<core::Side> acting = action_side();
        const bool deciding = acting.has_value();
        if (deciding) {
            const ImVec4 c = to_imvec(side_color(*acting));
            constexpr float kTint = 0.22f;
            bg = ImVec4(bg.x + (c.x - bg.x) * kTint, bg.y + (c.y - bg.y) * kTint, bg.z + (c.z - bg.z) * kTint, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_Border, c);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 3.0f * ui_scale());
        }
        ImGui::PushStyleColor(ImGuiCol_WindowBg, bg);
        ImGui::Begin("##actionbar", nullptr, action_flags);
        ImGui::PopStyleColor();
        if (deciding) {
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }
        draw_action_content();
        action_drawn_height_ = ImGui::GetWindowHeight();
        ImGui::End();
    }

    // The side that must act now: while dice show, the side rolling them (so the bar matches the pop-up, D-033).
    std::optional<core::Side> action_side() const {
        std::optional<core::Side> acting;
        if (mode_ == Mode::Play) {
            if (const DiceCard* card = dice_.current()) {
                acting = card->roller;
            } else if (state().pending) {
                acting = state().pending->side;  // D-095: a pre-roll card's roller is the pending side
            }
        }
        return acting;
    }

    // The action bar's content: the dice, the bot, the decision or the replay controls.
    void draw_action_content() {
        if (mode_ == Mode::Play) {
            if (watching()) draw_watch_bar();  // M45: always there in bot vs bot
            if (const DiceCard* card = dice_.current()) {
                // D-033: the next decision waits for the dice pop-ups. D-096: the last card may carry a window.
                draw_rolling(*card, card_has_window(*card)
                                        ? "Keep the roll, or pick a die and use Command Re-roll, in the pop-up."
                                        : nullptr);
            } else if (const std::optional<DiceCard> prompt = roll_prompt_card()) {
                draw_rolling(*prompt);  // D-095: the roll waits for the Roll button on its card
            } else if (const std::optional<DiceCard> before = window_prompt_card()) {
                draw_rolling(*before, "Roll, or use Insane Bravery, in the pop-up.");  // D-096
            } else if (bot_deciding()) {
                draw_bot_thinking();  // D-054
            } else {
                draw_decision();
            }
        } else {
            draw_replay_controls();
        }
    }

    void set_up_hover() {
        if (!hover_set_) {  // D-181 section 10: one-sentence summaries on hover
            auto hover = [this](std::string_view text) {
                return session_ ? summaries_.for_name(state(), text) : std::string();
            };
            dice_.set_hover(hover);
            panel_.set_hover(hover);
            hover_set_ = true;
        }
    }

    // asking: "Leave this game?" is open (D-183), and holds back every other pop-up.
    void draw_dice_popups(bool asking) {
        // D-033: the dice pop-up, over everything else.
        if (has_view() && mode_ == Mode::Play && !asking) {
            // D-096 (M95): the rolled card of a roll a human's window waits after carries the window's buttons.
            StratagemPicks* picks = card_window_picks();
            if (const auto answer = dice_.draw(board_area(), ui_scale(), bot_dice_pace(), picks)) submit_window_answer(*answer);
        }
        // D-095 (M94): a human's roll before it is made: its card face down, with the Roll button.
        if (has_view() && !end_warning_ && !asking) {
            if (const std::optional<DiceCard> prompt = roll_prompt_card()) {
                if (dice_.draw_prompt(board_area(), ui_scale(), *prompt)) {
                    const auto& d = std::get<core::decision::RollDice>(session_->pending()->kind);
                    submit_roll(core::action::RollDice{d.roll, d.unit});
                }
            }
        }
    }

    void draw_window_prompts(bool asking) {
        // D-096 (M95): a human's window. Before a roll (Insane Bravery), on the roll's face-down card; after a roll whose
        // card isn't showing, in the window's pop-up.
        if (has_view() && mode_ == Mode::Play && session_ && !end_warning_ && !asking && !bot_deciding()) {
            if (const std::optional<DiceCard> before = window_prompt_card()) {
                if (StratagemPicks* picks = panel_.stratagem_picks(*session_)) {
                    const WindowPromptChoice choice = dice_.draw_window_prompt(board_area(), ui_scale(), *before, *picks);
                    if (choice == WindowPromptChoice::Stratagem) {
                        if (const auto bravery = picks->insane_bravery()) submit(*bravery);
                    } else if (choice == WindowPromptChoice::Roll && submit_one(core::action::DeclineStratagems{})) {
                        // Roll: the window declined, then the roll made, as the pre-roll card's Roll makes it.
                        if (core::roll_pending(session_->state()) && !session_->auto_roll(session_->pending()->side)) {
                            const auto& d = std::get<core::decision::RollDice>(session_->pending()->kind);
                            submit_roll(core::action::RollDice{d.roll, d.unit});
                        } else {
                            run_auto_actions_now();
                        }
                    }
                }
            } else if (const DiceCard* card = window_popup_card()) {
                if (StratagemPicks* picks = take_cli_picks(panel_.stratagem_picks(*session_))) {
                    if (const auto answer = dice_.draw_window(board_area(), ui_scale(), *card, *picks)) {
                        submit_window_answer(*answer);
                    }
                }
            }
        }
    }

    void draw_twin_linked_popup(bool asking) {
        // M61 (D-072): the [TWIN-LINKED] re-roll pop-up, once the dice have been shown, for a human's decision.
        if (has_view() && mode_ == Mode::Play && session_ && !dice_.active() && !bot_deciding() && !end_warning_ && !asking) {
            if (RerollPicks* picks = panel_.reroll_picks(*session_)) {
                for (const std::size_t i : cli_dice_picks_) picks->toggle(i);  // --pick-dice: once, as clicks
                cli_dice_picks_.clear();
                if (const auto chosen = draw_reroll_popup(board_area(), ui_scale(), state(), *picks)) submit(*chosen);
            }
        }
    }

    static ImVec4 to_imvec(Color c, float alpha = 1.0f) {
        return ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, alpha);
    }

    // D-065: a square of the unit's shade with its number, as drawn on the board, followed by SameLine. Draws
    // nothing when its side has one unit (no number there, and the sidebar stays as it was).
    void unit_swatch(core::UnitId id) {
        const auto style = unit_style(state(), id);
        if (!style || style->label.empty()) return;
        const float em = ImGui::GetTextLineHeight();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + em, p.y + em), ImGui::GetColorU32(to_imvec(to_color(style->tint))), 2.0f);
        const ImVec2 t = ImGui::CalcTextSize(style->label.c_str());
        const ImVec2 at(p.x + (em - t.x) * 0.5f, p.y + (em - t.y) * 0.5f);
        dl->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 255), style->label.c_str());
        dl->AddText(at, IM_COL32(255, 255, 255, 255), style->label.c_str());
        ImGui::Dummy(ImVec2(em, em));
        ImGui::SameLine();
    }

    // A label on a coloured background that does nothing when clicked.
    static void chip(const char* label, ImVec4 colour) {
        ImGui::PushStyleColor(ImGuiCol_Button, colour);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colour);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, colour);
        ImGui::Button(label);
        ImGui::PopStyleColor(3);
    }

    void draw_phase_bar() {
        const core::GameState& s = state();
        const PhaseTrack t = phase_track(s);
        const float gap = ImGui::GetFontSize() * 1.5f;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(round_text(t).c_str());  // D-081, D-108
        if (t.result) {
            ImGui::SameLine(0.0f, gap);
            ImGui::TextColored(ImVec4(0.5f, 1, 0.5f, 1), "Game over: %s", t.result->c_str());
            return;
        }
        if (t.turn) {
            ImGui::SameLine(0.0f, gap);
            const std::string turn = side_name(*t.turn) + "'s turn: " + s.side(*t.turn).name;
            chip(turn.c_str(), to_imvec(side_color(*t.turn)));
        }
        // The phase track: done phases dimmed, the current one highlighted in the turn side's colour.
        ImGui::SameLine(0.0f, gap);
        for (std::size_t i = 0; i < kTurnPhases.size(); ++i) {
            if (i > 0) {
                ImGui::SameLine();
                ImGui::TextDisabled(">");
                ImGui::SameLine();
            }
            const std::string name(core::phase_name(kTurnPhases[i]));
            if (t.phase_index && i == *t.phase_index) {
                chip(name.c_str(), to_imvec(side_color(t.turn.value_or(core::Side::A))));
            } else if (t.phase_index && i < *t.phase_index) {
                ImGui::TextDisabled("%s", name.c_str());
            } else {
                ImGui::TextUnformatted(name.c_str());
            }
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Step:");
        ImGui::SameLine();
        ImGui::TextUnformatted(plain_text(t.step).c_str());  // D-181: no rule code
        if (t.waiting_for) {
            ImGui::SameLine(0.0f, gap);
            const std::string waiting = "Waiting for " + side_name(*t.waiting_for);
            chip(waiting.c_str(), to_imvec(side_color(*t.waiting_for), 0.85f));
        }
        ImGui::SameLine(0.0f, gap);
        ImGui::TextDisabled("CP: Side A %d, Side B %d", s.command_points[0], s.command_points[1]);
    }

    void draw_sidebar() {
        draw_toolbar();
        if (!has_view()) {
            draw_files();
            return;
        }
        const float frame = ImGui::GetFrameHeightWithSpacing();
        // D-030: the decision (or the replay controls) is in the action bar over the board.
        // M133 (D-135): the Mission panel, first in a mission-pack game (its cards are the game's VP), else after Game.
        const std::optional<MissionPanelView> mission = mission_panel_view(state());
        const bool pack = core::is_mission_pack(state());
        const auto draw_mission = [&mission] {
            if (mission && ImGui::CollapsingHeader("Mission", ImGuiTreeNodeFlags_DefaultOpen)) draw_mission_panel(*mission);
        };
        if (pack) draw_mission();
        if (stratagems_open_) ImGui::SetNextItemOpen(false, ImGuiCond_Once);  // M153: --open-stratagems shows the list
        if (ImGui::CollapsingHeader("Game", ImGuiTreeNodeFlags_DefaultOpen)) draw_game_info();
        if (!pack) draw_mission();
        // M153 (D-155): each side's stratagems (15.01), with army rules on.
        if (state().army_rules) {
            if (stratagems_open_) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
            if (ImGui::CollapsingHeader("Stratagems")) draw_stratagem_list();
        }
        ImGui::SeparatorText("Log");
        const float files_h = files_open_ ? frame * 6.0f : frame;
        const float log_h = std::max(frame * 4.0f, ImGui::GetContentRegionAvail().y - files_h);
        ImGui::BeginChild("##log", ImVec2(0.0f, log_h));
        draw_logs();
        ImGui::EndChild();
        draw_files();
    }

    // M153 (D-155): a side's faction stratagems and the core ten, each usable now (green) or why not; the card on hover.
    void draw_stratagem_list() {
        if (ImGui::RadioButton("Side A", stratagems_side_ == core::Side::A)) stratagems_side_ = core::Side::A;
        ImGui::SameLine();
        if (ImGui::RadioButton("Side B", stratagems_side_ == core::Side::B)) stratagems_side_ = core::Side::B;
        ImGui::SameLine();
        ImGui::TextDisabled("%d CP", state().command_points[core::side_index(stratagems_side_)]);
        ImGui::PushTextWrapPos(0.0f);
        bool core_heading = false;
        for (const StratagemRow& row : stratagem_list(state(), stratagems_side_)) {
            if (!row.faction && !core_heading) {
                ImGui::SeparatorText("Core stratagems");
                core_heading = true;
            }
            const ImVec4 colour = row.usable ? ImVec4(0.45f, 0.95f, 0.45f, 1.0f) : ImVec4(0.75f, 0.75f, 0.75f, 1.0f);
            ImGui::TextColored(colour, "%s (%dCP)", row.card.name.c_str(), row.card.cp);
            if (ImGui::IsItemHovered()) draw_card_tooltip(row.card, summaries_.for_name(state(), row.card.name));
            ImGui::Indent();
            ImGui::TextDisabled("%s", row.why.c_str());
            ImGui::Unindent();
        }
        ImGui::PopTextWrapPos();
    }

    static void draw_card_tooltip(const StratagemCard& card, const std::string& summary = {}) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
        if (!summary.empty()) {  // D-181 section 10: the sentence first
            ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", summary.c_str());
            ImGui::Separator();
        }
        draw_stratagem_card(card, {});
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    // M153 (D-155): a card's WHEN / TARGET / EFFECT (15.01), as the printed cards set them out.
    static void draw_stratagem_card(const StratagemCard& card, const std::string& discount) {
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.4f, 1.0f), "%s", card.name.c_str());
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.55f, 0.8f, 1.0f, 1.0f), "%dCP", card.cp);
        if (!discount.empty()) ImGui::TextColored(ImVec4(0.55f, 0.8f, 1.0f, 1.0f), "%s", discount.c_str());
        for (const auto& [label, text] : {std::pair<const char*, const std::string*>{"WHEN:", &card.when},
                                          {"TARGET:", &card.target}, {"EFFECT:", &card.effect}}) {
            ImGui::TextDisabled("%s", label);
            ImGui::SameLine();
            ImGui::TextWrapped("%s", text->c_str());
        }
    }

    static void draw_rule_card(const RuleCard& card) {
        ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.85f, 1.0f), "%s", card.name.c_str());
        std::string notes = card.optional ? "optional" : "";
        if (!card.limit.empty()) notes += (notes.empty() ? "" : ", ") + card.limit;
        if (!notes.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", notes.c_str());
        }
        for (const auto& [label, text] : {std::pair<const char*, const std::string*>{"WHEN:", &card.when},
                                          {"FOR:", &card.who}, {"EFFECT:", &card.effect}}) {
            ImGui::TextDisabled("%s", label);
            ImGui::SameLine();
            ImGui::TextWrapped("%s", text->c_str());
        }
    }

    // M153 (D-155): the cards of what a human's pending decision is about (decision_cards), beside the action bar at
    // the board's top right: a window's stratagems and rules, the Shoot step's stratagems, a running rule's own decision.
    void draw_decision_cards() {
        if (mode_ != Mode::Play || !state().pending || bot_sides_[core::side_index(state().pending->side)]) return;
        const std::vector<DecisionCard> cards = decision_cards(state());
        if (cards.empty()) return;
        const Rectangle area = board_area();
        const float em = ImGui::GetFontSize();
        const float width = em * 22.0f;
        ImGui::SetNextWindowPos(ImVec2(area.x + area.width - width - em * 0.5f, area.y + em * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, area.height * 0.8f));
        ImGui::SetNextWindowBgAlpha(0.92f);
        if (ImGui::Begin("Cards (hover a button for its words)##cards", nullptr,
                         ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse)) {
            ImGui::PushTextWrapPos(0.0f);
            for (std::size_t i = 0; i < cards.size(); ++i) {
                if (i > 0) ImGui::Separator();
                if (cards[i].stratagem) draw_stratagem_card(*cards[i].stratagem, cards[i].discount);
                if (cards[i].rule) draw_rule_card(*cards[i].rule);
            }
            ImGui::PopTextWrapPos();
        }
        ImGui::End();
    }

    void draw_toolbar() {
        if (ImGui::Button("Main menu")) leave_game(Leave::MainMenu);  // M38: this game is discarded
        ImGui::SetItemTooltip("Back to the start screen. Asks first if you have played since the game was last saved.");
        ImGui::SameLine();
        if (ImGui::Button("New game")) leave_game(Leave::NewGame);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        ImGui::InputScalar("seed", ImGuiDataType_U64, &settings_.seed);
        ImGui::SameLine();
        ImGui::Checkbox("Fixed seed", &settings_.fixed_seed);  // D-038
        ImGui::SetItemTooltip("Off: each new game gets a random seed. On: new games use the seed in the box.");
        const bool playing = mode_ == Mode::Play && session_.has_value();
        if (playing) {
            ImGui::SameLine();
            const bool vs_bot = bot_sides_[0] || bot_sides_[1];
            ImGui::BeginDisabled(!session_->can_undo() || (vs_bot && !undo_groups_.has_human_group(*session_)));
            if (ImGui::Button("Undo")) undo_last();  // D-039: the last input, with what followed it (D-054)
            ImGui::SetItemTooltip("Undo your last action (a whole drag or button), and anything done "
                                  "automatically after it.");
            ImGui::EndDisabled();
            ImGui::TextDisabled("This game's seed: %llu", static_cast<unsigned long long>(session_->seed()));
        }
        if (!status_.empty()) ImGui::TextWrapped("%s", status_.c_str());
    }

    // The sidebar's game information: the mission, the units, and the display and play options.
    void draw_game_info() {
        const core::GameState& s = state();
        draw_mission_info(s);
        draw_points_and_terrain(s);
        draw_unit_list(s);
        draw_bot_pause();
        draw_play_options();
        draw_view_controls();
    }

    // The deployment map, VP, secured objectives and the rules that secure objectives or allow a surge move.
    void draw_mission_info(const core::GameState& s) {
        if (const std::optional<std::string> dep = deployment_text(s)) {  // M118 (D-120): the deployment map
            ImGui::TextWrapped("%s", dep->c_str());
            ImGui::SetItemTooltip("D-120: the deployment map's zones are drawn in each side's colour, the dashed line "
                                  "splits the battlefield into the two territories, and each objective shows its kind "
                                  "(H home, ringed in its owner's colour; C central; E expansion).");
        }
        if (const std::optional<std::string> vp = victory_points_text(s)) {  // D-084 (M86): VP so far
            ImGui::TextWrapped("%s", vp->c_str());
            ImGui::SetItemTooltip("D-084: in your own Command phase from battle round %d, you score each objective "
                                  "you control (the area's VP for your side, shown on the board as A/B). After "
                                  "battle round %d you also get %d VP per full %d points destroyed (the kills shown "
                                  "are what the points destroyed give now). Unless a side is wiped out, the most VP "
                                  "wins; equal VP is decided on points destroyed.",
                                  s.mission->first_scoring_round, s.battle_rounds, s.mission->kill_vp,
                                  s.mission->kill_points);
        }
        if (const std::optional<std::string> secured = secured_objectives_text(s)) {  // M109 (D-111): 14.03
            ImGui::TextWrapped("%s", secured->c_str());
            const HelpEntry help = secured_objective_help();
            ImGui::SetItemTooltip("%s (%s)", help.summary.c_str(), help.rule.c_str());
        }
        if (!s.secure_rules.empty()) {  // M109 (D-111): the rules that secure objectives
            ImGui::TextDisabled("Rules that secure objectives: %zu (hover)", s.secure_rules.size());
            if (ImGui::BeginItemTooltip()) {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
                for (const core::SecureRule& r : s.secure_rules) {
                    const HelpEntry help = secure_rule_help(r);
                    ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "%s", help.title.c_str());
                    ImGui::TextUnformatted(help.summary.c_str());
                }
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
        if (!s.surge_rules.empty()) {  // M113 (D-115): the rules that allow a surge move
            ImGui::TextDisabled("Rules that allow a surge move: %zu (hover)", s.surge_rules.size());
            if (ImGui::BeginItemTooltip()) {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
                for (const core::SurgeRule& r : s.surge_rules) {
                    const HelpEntry help = surge_rule_help(r);
                    ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1.0f), "%s", help.title.c_str());
                    ImGui::TextUnformatted(help.summary.c_str());
                }
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
    }

    void draw_points_and_terrain(const core::GameState& s) {
        if (const std::optional<std::string> points = points_destroyed_text(s)) {  // D-076 (M67): the running totals
            ImGui::TextUnformatted(points->c_str());
            ImGui::SetItemTooltip("D-076: unless a side is wiped out, the side that has destroyed more points wins "
                                  "after battle round %d; equal points is a draw. A destroyed unit counts its full "
                                  "points, a damaged one its points x wounds lost / starting wounds.",
                                  s.battle_rounds);
            ImGui::Spacing();
        }
        // M88 (D-087): the terrain areas (hover the board for each one's rules).
        if (const std::vector<std::string> terrain = terrain_summary(s); !terrain.empty()) {
            ImGui::TextUnformatted("Terrain");
            ImGui::SetItemTooltip("D-087 / 13: areas with light or dense features are obscuring (13.10); dense walls "
                                  "block sight (13.11) and stop all but INFANTRY/BEASTS/SWARM/MOBILE (13.06 over 2\"); "
                                  "no model ends a move on a light or dense feature. INFANTRY/BEASTS/SWARM within an "
                                  "area have the benefit of cover (13.08) and in a dense one are hidden beyond 15\" "
                                  "unless they shot this turn or last (13.09). Hover an area on the board for details.");
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            for (const std::string& line : terrain) ImGui::TextWrapped("%s", line.c_str());
            ImGui::PopStyleColor();
            ImGui::Spacing();
        }
    }

    // The units on the battlefield, not set up yet, in strategic reserves and embarked.
    void draw_unit_list(const core::GameState& s) {
        // D-081: the units set up so far (in id order, as before; a unit that couldn't be set up is among them, with no
        // models).
        for (const core::Unit& u : s.units) {
            ImGui::TextColored(to_imvec(side_color(u.side)), "%s", side_name(u.side).c_str());
            if (mode_ == Mode::Play && bot_sides_[static_cast<std::size_t>(u.side)]) {  // M38
                ImGui::SameLine();
                ImGui::TextDisabled("(bot)");
                ImGui::SetItemTooltip("The bot plays this side (D-054).");
            }
            ImGui::SameLine();
            unit_swatch(u.id);  // D-065: the board's shade and number
            ImGui::Text("%s (unit %u): %zu/%d models%s", unit_display_name(s, u.id).c_str(), u.id.v, u.models.size(),
                        u.starting_strength, u.battle_shocked ? ", battle-shocked" : "");
        }
        // M76 (D-082 part 2): the units not set up yet are listed, never left out: the side setting one up now first (a
        // click on one starts placing it, for a human), then the other side's, greyed.
        if (!s.undeployed.empty()) draw_not_set_up(s);
        if (!s.reserves.empty()) {
            // M110 (D-112): the units in strategic reserves (20.01), not on the battlefield, each side's.
            ImGui::Spacing();
            for (const core::Side side : {core::Side::A, core::Side::B}) {
                const std::vector<std::string> lines = reserves_lines(s, side);
                if (lines.empty()) continue;
                ImGui::TextColored(to_imvec(side_color(side), 0.8f), "%s in strategic reserves:", side_name(side).c_str());
                ImGui::SetItemTooltip("%s (%s)", strategic_reserves_help().summary.c_str(),
                                      strategic_reserves_help().rule.c_str());
                for (const std::string& line : lines) ImGui::BulletText("%s", line.c_str());
            }
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", reserves_note(s).c_str());
            ImGui::PopStyleColor();
        }
        if (!s.embarked.empty()) {
            // M111 (D-113): the units embarked within a TRANSPORT (18.01, 18.02), not on the battlefield, each side's.
            ImGui::Spacing();
            for (const core::Side side : {core::Side::A, core::Side::B}) {
                const std::vector<std::string> lines = embarked_lines(s, side);
                if (lines.empty()) continue;
                ImGui::TextColored(to_imvec(side_color(side), 0.8f), "%s embarked:", side_name(side).c_str());
                ImGui::SetItemTooltip("%s (%s)", transports_help().summary.c_str(), transports_help().rule.c_str());
                for (const std::string& line : lines) {
                    ImGui::Bullet();
                    ImGui::TextWrapped("%s", line.c_str());  // a long line wraps at the panel's width
                }
            }
        }
    }

    void draw_bot_pause() {
        if (mode_ == Mode::Play && (bot_sides_[0] || bot_sides_[1])) {  // M48 (D-059): the bot block, near the top
            ImGui::Spacing();
            bool paused = watch_.paused();
            if (ImGui::Checkbox("Pause the bots (P)", &paused)) watch_.set_paused(paused);  // client state, not saved
            ImGui::SetItemTooltip("The bots stop before their next action; their dice wait for a click. Unpaused, "
                                  "the bot's dice pop-ups roll and continue by themselves (a click on the pop-up or "
                                  "the board skips the wait). Step (in the bar above the board, key N) still does "
                                  "one action. Not kept between games.");
        }
    }

    // The rings shown on the board and the play options (the dice pop-ups, stratagems, automatic answers).
    void draw_play_options() {
        ImGui::Spacing();
        ImGui::TextDisabled("Rings, shown when relevant (hover for details):");
        overlay_toggle(RingKind::MoveRange, &overlays_.move_range);
        overlay_toggle(RingKind::Engagement, &overlays_.engagement);
        overlay_toggle(RingKind::Coherency, &overlays_.coherency);
        overlay_toggle(RingKind::WeaponRange, &overlays_.ranges);
        overlay_toggle(RingKind::ChargeDistance, &overlays_.charge);
        if (state().army_rules) overlay_toggle(RingKind::Aura, &overlays_.auras);  // M153 (D-155)
        ImGui::Spacing();
        if (ImGui::Checkbox("Show dice pop-ups", &settings_.show_dice)) {
            if (!settings_.show_dice) dice_.clear();  // D-033
            sync_auto_answers();                      // D-095: with them off, your rolls are made for you
        }
        ImGui::SetItemTooltip("Show each dice roll in a pop-up. On: you make your own rolls with its Roll button. "
                              "Off: your rolls are made for you, as the bot's always are.");
        if (ImGui::Checkbox("Wait for me on the bot's dice", &settings_.wait_on_bot_dice) &&
            !settings_.wait_on_bot_dice && !settings_.show_dice) {
            dice_.clear();  // D-158: nothing else shows a card now
        }
        ImGui::SetItemTooltip("Against the bot, each of its rolls stays on screen until you press Continue (Enter or "
                              "Space), so you can see what it rolled; also with the dice pop-ups off. Off: its dice go "
                              "on by themselves at the bot's speed.");
        if (ImGui::Checkbox("Offer stratagems", &settings_.offer_stratagems)) sync_auto_answers();  // D-096
        ImGui::SetItemTooltip("Ask you whenever you can use a stratagem: Command Re-roll just after one of your rolls, "
                              "Insane Bravery just before a battle-shock roll (15.02, 15.04); in your opponent's turn, "
                              "Fire Overwatch at the end of their Movement phase, Heroic Intervention at the end of their "
                              "Charge phase, Counteroffensive just after one of their units has fought and Smokescreen "
                              "at the start of their Shooting phase (15.08, 15.11, 15.12, 15.10); Epic Challenge just "
                              "after one of your CHARACTER units is selected to fight (15.03). Off: you are never asked, "
                              "and keep your CP.");
        if (ImGui::Checkbox("Skip steps with nothing to do", &settings_.skip_empty_steps) && settings_.skip_empty_steps) auto_actions_as_group();
        ImGui::SetItemTooltip("When ending the step or passing is the only thing a side can do, do it for them.");
        ImGui::Checkbox("Fix illegal moves", &settings_.fix_moves);  // D-052
        ImGui::SetItemTooltip("A model dropped where it can't go (too far, off the battlefield, on a model, into an "
                              "enemy model, not closer) goes to the nearest spot it can, shown while dragging. "
                              "Ending within Engagement Range is left for Commit to check.");
        if (ImGui::Checkbox("Allocate damage automatically", &settings_.auto_allocate) && settings_.auto_allocate) auto_actions_as_group();
        // M47: on its own checkbox (it followed the bot block, so with a bot it was on the last bot checkbox).
        ImGui::SetItemTooltip("The defending side's allocation order and casualty order take their defaults (05.03, "
                              "05.04) instead of asking. The default casualty order: %s",
                              kDefaultCasualtyOrderText);
        ImGui::Checkbox("Warn before ending shooting with shots left", &settings_.warn_end_shooting);
        ImGui::SetItemTooltip("Ask before ending the Shooting phase while a unit still has a target it can shoot.");
    }

    // Fit board, the UI scale and the controls' reminder.
    void draw_view_controls() {
        ImGui::Spacing();
        if (ImGui::Button("Fit board")) fit_pending_ = true;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        // D-038: the scale changes only when the slider is let go. Changing it while dragging resized the
        // slider under the mouse, so the value ran away.
        if (!scale_slider_active_) scale_percent_ = static_cast<int>(std::lround(settings_.ui_scale * 100.0f));
        ImGui::SliderInt("UI scale", &scale_percent_, static_cast<int>(kMinUiScale * 100.0f),
                         static_cast<int>(kMaxUiScale * 100.0f), "%d%%");
        scale_slider_active_ = ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) settings_.ui_scale = static_cast<float>(scale_percent_) / 100.0f;
        ImGui::TextDisabled("click a unit to act, left-drag: move, right-click: datasheet, right-drag: pan, wheel: zoom, Esc: cancel");
        // D-074 part 3: the turn keys.
        ImGui::TextDisabled("while dragging an oval base: Q / E turn it 15\u00b0, Shift+wheel 5\u00b0 (03.01)");
    }

    static void overlay_toggle(RingKind kind, bool* value) {
        const std::string label(ring_name(kind));
        ImGui::PushID(label.c_str());
        // M50 (D-061): the row (swatch, checkbox, summary) is one group, so hovering any part of it shows the
        // full meaning, wrapped like the board's ring tooltip (SetItemTooltip doesn't wrap).
        ImGui::BeginGroup();
        const float size = ImGui::GetFrameHeight();
        ImGui::ColorButton("##swatch", to_imvec(ring_color(kind)),
                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(size, size));
        ImGui::SameLine();
        ImGui::Checkbox(label.c_str(), value);
        ImGui::Indent(size + ImGui::GetStyle().ItemSpacing.x);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", std::string(ring_summary(kind)).c_str());
        ImGui::PopStyleColor();
        ImGui::Unindent(size + ImGui::GetStyle().ItemSpacing.x);
        ImGui::EndGroup();
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextColored(to_imvec(ring_color(kind)), "%s", label.c_str());
            ImGui::TextUnformatted(std::string(ring_meaning(kind)).c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }

    void draw_files() {
        files_open_ = ImGui::CollapsingHeader("Files: save, load, replays");
        if (!files_open_) return;
        const bool playing = mode_ == Mode::Play && session_.has_value();
        ImGui::InputText("##save", save_path_, sizeof(save_path_));
        ImGui::SameLine();
        ImGui::BeginDisabled(!playing);
        if (ImGui::Button("Save")) save_game();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Load")) load_game();
        ImGui::InputText("##export", export_path_, sizeof(export_path_));
        ImGui::SameLine();
        ImGui::BeginDisabled(!playing);
        if (ImGui::Button("Export replay")) export_replay();
        ImGui::EndDisabled();
        ImGui::InputText("##path", path_, sizeof(path_));
        if (ImGui::Button("Load replay")) load_replay(path_);
        ImGui::SameLine();
        if (fs::is_directory(kReplayDir) && ImGui::BeginCombo("##replays", "tests/replays")) {
            std::vector<fs::path> files;
            for (const auto& entry : fs::directory_iterator(kReplayDir)) {
                if (entry.path().extension() == ".json") files.push_back(entry.path());
            }
            std::sort(files.begin(), files.end());
            for (const auto& f : files) {
                if (ImGui::Selectable(f.filename().string().c_str())) {
                    std::snprintf(path_, sizeof(path_), "%s", f.string().c_str());
                    load_replay(f);
                }
            }
            ImGui::EndCombo();
        }
    }

    // D-054: a bot's own dice roll and continue by themselves while the bots aren't paused (M51, D-062),
    // paced by the bot speed (Enter, or a click on the pop-up or the bare board, skips the wait; M48). A human's
    // dice wait for the human as before. M49 (D-060): a paced card shows no Roll / Continue button (the pop-up
    // draws them exactly when this returns nullopt, dice_buttons_shown).
    std::optional<DicePace> bot_dice_pace() const {
        const DiceCard* card = dice_.current();
        if (card == nullptr ||
            !watch_.card_paced(bot_sides_[core::side_index(card->roller)])) {
            return std::nullopt;
        }
        return DicePace{ai::bot_dice_roll_pause_seconds(settings_.bot_speed),
                        ai::bot_dice_dwell_seconds(settings_.bot_speed),
                        bot_dice_wait_for_continue(settings_.wait_on_bot_dice, watching())};  // D-158
    }

    // M45: Watch bot vs bot (both sides are bots).
    bool watching() const { return mode_ == Mode::Play && session_ && bot_sides_[0] && bot_sides_[1]; }

    // M48 (D-059): a tooltip for an item in the action bar. It waits for a longer rest than the default and
    // opens below the bar's bottom edge, so it never covers the bot's status or reason lines.
    static void bar_tooltip(const char* text) {
        if (!ImGui::IsItemHovered(ImGuiHoveredFlags_Stationary | ImGuiHoveredFlags_DelayNormal |
                                  ImGuiHoveredFlags_NoSharedDelay | ImGuiHoveredFlags_AllowWhenDisabled)) {
            return;
        }
        const float bar_bottom = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
        ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, bar_bottom + ImGui::GetStyle().ItemSpacing.y));
        if (ImGui::BeginTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
            ImGui::TextUnformatted(text);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }

    // M45 (D-054): Step and the bot speed; in the watch bar and, against one bot, while it thinks or rolls.
    // M48 (D-059): Pause moved to the sidebar ("Pause the bots (P)"); Step comes first, so it never shifts.
    void draw_watch_buttons() {
        BotSpeed& speed = settings_.bot_speed;
        if (ImGui::Button("Step")) watch_.apply(WatchCommand::Step, speed);
        bar_tooltip("The bot's next action now, also while paused; with the bot's dice showing, its next roll "
                    "(key N). Pause the bots in the sidebar (key P).");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        int index = static_cast<int>(speed);
        if (ImGui::Combo("Bot speed", &index, "Slow\0Normal\0Fast\0Instant\0")) speed = static_cast<BotSpeed>(index);
        bar_tooltip("Changes the bot's pace at once (keys + and -). Slow is three times as long as Normal.");
    }

    // M45: the watch bar on top of the action bar in bot vs bot: what is playing, and the controls.
    // M48 (D-059): Step first, then the speed, then what is playing and its status.
    void draw_watch_bar() {
        draw_watch_buttons();
        ImGui::SameLine();
        chip("Watching bot vs bot", ImVec4(0.30f, 0.33f, 0.40f, 1.0f));
        ImGui::SameLine();
        const std::string status =
            session_->state().result ? std::string("Game over") : watch_status(watch_, settings_.bot_speed);
        if (watch_.paused()) {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", status.c_str());
        } else {
            ImGui::TextDisabled("%s", status.c_str());
        }
        ImGui::Separator();
    }

    // M45: a bot reason, short (the action and the main reason), with the full reason as its tooltip.
    static void bot_reason_text(const char* prefix, const std::string& reason) {
        const std::string text = std::string(prefix) + ai::short_reason(reason);
        ImGui::TextWrapped("%s", text.c_str());
        bar_tooltip(reason.c_str());  // M48: after a longer rest, below the bar
    }

    // D-054: the action bar while the bot decides: who, what it is about to do, Step and the speed (M48).
    void draw_bot_thinking() {
        const core::Side side = session_->pending()->side;
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
        const std::string tag = "Bot (" + session_->state().side(side).name + ")";
        chip(tag.c_str(), to_imvec(side_color(side)));
        ImGui::SameLine(0.0f, ImGui::GetFontSize() * 0.6f);
        ImGui::AlignTextToFramePadding();
        if (driver_.stopped()) {
            ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.5f, 1.0f), "has stopped");
        } else {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", watch_.paused() ? "is paused" : "is thinking...");
        }
        ImGui::PopFont();
        if (!watching()) draw_watch_buttons();  // in bot vs bot they are on the watch bar
        const std::optional<std::string> next = driver_.pending_reason();
        if (driver_.stopped()) {
            std::string text;
            for (const std::string& r : driver_.stop_reasons()) text += (text.empty() ? "" : "; ") + r;
            if (!text.empty()) ImGui::TextWrapped("%s", text.c_str());
        } else if (next) {
            bot_reason_text("Next: ", *next);  // M45: short, the full reason as a tooltip
        } else if (!bot_reason_.empty()) {
            bot_reason_text("Last: ", bot_reason_);
        }
    }

    // D-033: the action bar while a dice pop-up is open: who is rolling and what for, matching the pop-up.
    void draw_rolling(const DiceCard& card, const char* window_hint = nullptr) {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
        const std::string tag =
            side_name(card.roller) + (card.card_draw ? " draws: " : " rolls: ") + state().side(card.roller).name;
        chip(tag.c_str(), to_imvec(side_color(card.roller)));
        ImGui::SameLine(0.0f, ImGui::GetFontSize() * 0.6f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", plain_text(card.title).c_str());  // D-181: no rule code
        ImGui::PopFont();
        // M48 (D-059): against one bot, its Step / speed row stays while its dice show (the same row as in
        // draw_bot_thinking), so it doesn't vanish and come back. In bot vs bot it is on the watch bar.
        if (!watching() && shown_card() == ShownCard::Bots) draw_watch_buttons();
        // M49 (D-060): a bot's card that rolls by itself has no Roll button to point at.
        const char* how = window_hint != nullptr ? window_hint
                          : bot_dice_pace()      ? (bot_dice_pace()->wait_for_continue
                                                        ? "The bot rolls its own dice; press Continue once you've seen them."
                                                        : "The bot rolls its own dice.")
                          : card.card_draw       ? "Draw the card in the pop-up."  // D-158
                                                 : "Roll the dice in the pop-up.";
        const std::string hint = plain_text((card.purpose.empty() ? std::string() : card.purpose + ". ") + how);
        ImGui::TextWrapped("%s", hint.c_str());
    }

    void draw_decision() {
        if (deploying_human() && deploy_plan_) {  // M76 (D-082 part 2): placing a unit by hand
            draw_deploy_decision();
            return;
        }
        // D-039: "Undo last step" in a move, while the last input moved this unit's models.
        panel_.set_undo_step_available(undo_groups_.last_group_is_move_step(*session_));
        const std::vector<core::GameAction> actions = panel_.draw(*session_, selected_model_, &board_);
        if (panel_.take_undo_step_request()) {
            undo_last();
            return;
        }
        if (start_reserves_placement(actions)) return;  // M110 (D-112): an ingress move by hand
        if (panel_.take_cancel_request()) clear_selection();  // D-041
        // D-038: ending the Shooting phase while a unit can still shoot asks first.
        const bool ends_shooting = std::any_of(actions.begin(), actions.end(), [](const core::GameAction& a) {
            return std::holds_alternative<core::action::EndShootStep>(a);
        });
        if (ends_shooting && settings_.warn_end_shooting && !units_that_can_still_shoot(session_->legal()).empty()) {
            end_warning_ = actions;
            open_end_warning_ = true;
            return;
        }
        submit_all(actions);
    }

    // M76 (D-082 part 2): the action bar while a human places a unit; every button's game change goes through submit.
    void draw_deploy_decision() {
        const std::optional<DeployPlan> shown = deploy_preview();  // the drag in progress, if any, is what is judged
        if (!shown) return;
        const std::vector<core::SetUpProblem> problems = deploy_check(*shown).problems;
        const core::UnitId unit = shown->unit();
        const core::Side side = session_->pending()->side;
        switch (panel_.draw_deploy(*session_, *shown, problems)) {
            case DecisionPanel::DeployRequest::None: break;
            case DecisionPanel::DeployRequest::Place: place_deploy(); break;
            case DecisionPanel::DeployRequest::AutoPlace:
                if (const auto a = deploy_choices(session_->legal(), unit).auto_place) submit(*a);
                break;
            case DecisionPanel::DeployRequest::CannotSetUp:
                if (const auto c = deploy_choices(session_->legal(), unit).cannot_set_up) submit(*c);
                break;
            case DecisionPanel::DeployRequest::AutoPlaceRest:
                // Each of this side's set-ups from now on, at core's proposals, while it is its turn (one Undo group
                // each); the other side still decides its own.
                auto_deploy_[core::side_index(side)] = true;
                auto_actions_as_group();
                break;
            case DecisionPanel::DeployRequest::Reset:
                deploy_drag_.reset();
                if (std::optional<DeployPlan> p = DeployPlan::start(session_->state(), unit)) deploy_plan_ = std::move(p);
                reasons_.clear();
                break;
            case DecisionPanel::DeployRequest::Ranks:  // D-181 (item 2)
                if (deploy_plan_) {
                    deploy_drag_.reset();
                    // The front towards the battlefield's centre: north or south, or east or west on a map whose
                    // zones are on the short edges.
                    const core::Position middle{state().battlefield.width_mm * 0.5f, state().battlefield.depth_mm * 0.5f,
                                                0.0f};
                    deploy_plan_->arrange_in_ranks(panel_.deploy_ranks(), 0.25f * core::MM_PER_INCH, middle);
                }
                break;
            case DecisionPanel::DeployRequest::Back:  // M110 (D-112): back to the decision (the unit stays in reserves)
                deploy_drag_.reset();
                deploy_plan_.reset();
                reasons_.clear();
                break;
        }
    }

    // In order; stop at the first one rejected (the end-phase button can be several). One Undo group.
    void submit_all(const std::vector<core::GameAction>& actions) {
        if (actions.size() == 1) {
            submit(actions.front());
            return;
        }
        if (!actions.empty()) submit_group(actions, true);
    }

    // D-038: "<units> can still shoot. End the Shooting phase anyway?"
    void draw_end_warning() {
        if (open_end_warning_) {
            ImGui::OpenPopup("Units can still shoot");
            open_end_warning_ = false;
        }
        const ImVec2 centre(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
        ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal("Units can still shoot", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        std::string names;
        if (session_) {
            for (const core::UnitId id : units_that_can_still_shoot(session_->legal())) {
                const core::Unit* u = session_->state().find_unit(id);
                names += (names.empty() ? "" : ", ") + (u != nullptr ? u->name : "unit " + std::to_string(id.v));
            }
        }
        ImGui::Text("%s can still shoot at a target.", names.empty() ? "A unit" : names.c_str());
        ImGui::TextUnformatted("End the Shooting phase anyway?");
        ImGui::Spacing();
        bool close = false;
        if (ImGui::Button("End phase")) {
            const std::vector<core::GameAction> actions = end_warning_.value_or(std::vector<core::GameAction>{});
            end_warning_.reset();
            close = true;
            if (session_) submit_all(actions);
        }
        ImGui::SameLine();
        if (ImGui::Button("Keep shooting") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            end_warning_.reset();
            close = true;
        }
        ImGui::Checkbox("Warn me about this", &settings_.warn_end_shooting);
        if (close || !end_warning_) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // D-183: "Main menu" and "New game" ask first when the game would lose play that isn't saved.
    enum class Leave { MainMenu, NewGame };
    void leave_game(Leave to) {
        if (session_ && would_lose_play(*session_, kept_steps_)) {
            leaving_ = to;
            open_leave_warning_ = true;
        } else {
            leave_now(to);
        }
    }
    void leave_now(Leave to) {
        leaving_.reset();
        if (to == Leave::MainMenu) menu_requested_ = true;
        else new_game();
    }

    void draw_leave_warning() {
        if (open_leave_warning_) {
            ImGui::OpenPopup("Leave this game?");
            open_leave_warning_ = false;
        }
        if (leaving_ && !ImGui::IsPopupOpen("Leave this game?")) leaving_.reset();  // closed unanswered: keep playing
        const ImVec2 centre(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
        ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal("Leave this game?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::TextUnformatted("What you played since the last save will be lost.");
        ImGui::Spacing();
        const std::optional<Leave> to = leaving_;
        bool leave = false;
        if (ImGui::Button("Save and leave")) {
            save_game();
            leave = session_ && !would_lose_play(*session_, kept_steps_);  // a failed save stays (the status says why)
            leaving_.reset();
        }
        ImGui::SetItemTooltip("Saves to %s first.", save_path_);
        ImGui::SameLine();
        if (ImGui::Button("Leave without saving")) leave = true;
        ImGui::SameLine();
        if (ImGui::Button("Keep playing") || ImGui::IsKeyPressed(ImGuiKey_Escape)) leaving_.reset();
        if (leave || !leaving_) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        if (leave && to) leave_now(*to);
    }

    // D-038: the game ended while it was played: who won and why, once the last dice pop-up is closed.
    void draw_victory() {
        if (victory_pending_ && !dice_.active() && session_ && session_->state().result) {
            ImGui::OpenPopup("##victory");
            victory_pending_ = false;
        }
        const ImVec2 centre(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
        ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal("##victory", nullptr,
                                    ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
            return;
        }
        const std::optional<GameOverText> text = session_ ? game_over_text(session_->state()) : std::nullopt;
        if (text) {
            const ImVec4 colour = text->winner ? to_imvec(side_color(*text->winner)) : ImVec4(0.9f, 0.9f, 0.9f, 1.0f);
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 2.2f);
            ImGui::TextColored(colour, "%s", text->title.c_str());
            ImGui::PopFont();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
            if (text->vp) ImGui::TextUnformatted(text->vp->c_str());          // D-084 (M86): both sides' VP
            if (text->points) ImGui::TextUnformatted(text->points->c_str());  // D-076 (M67): both totals
            ImGui::TextDisabled("%s", text->reason.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::Spacing();
        bool new_one = false;
        if (ImGui::Button("New game")) new_one = true;
        ImGui::SameLine();
        bool to_menu = false;
        if (ImGui::Button("Main menu")) to_menu = true;  // M38
        ImGui::SameLine();
        if (ImGui::Button("Close") || !text) ImGui::CloseCurrentPopup();
        if (new_one || to_menu) ImGui::CloseCurrentPopup();
        if (to_menu) menu_requested_ = true;
        ImGui::EndPopup();
        if (new_one) new_game();
    }

    // D-030: the last rejection, rule-cited, in a red strip over the top of the board (so the board doesn't
    // move when it appears).
    void draw_reasons(float width) {
        ImGui::SetNextWindowPos(ImVec2(0.0f, bar_height_ + std::max(action_height_, action_drawn_height_)));
        ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, ImGui::GetIO().DisplaySize.y * 0.4f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.32f, 0.08f, 0.08f, 0.94f));
        ImGui::Begin("##reasons", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar |
                         ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PopStyleColor();
        ImGui::TextColored(ImVec4(1, 0.6f, 0.6f, 1), "Not allowed:");
        ImGui::SameLine();
        if (ImGui::SmallButton("Dismiss")) reasons_.clear();
        ImGui::PushTextWrapPos(width - ImGui::GetStyle().WindowPadding.x);
        for (const std::string& r : reasons_) ImGui::BulletText("%s", r.c_str());
        ImGui::PopTextWrapPos();
        ImGui::End();
    }

    void draw_replay_controls() {
        const std::size_t last = timeline_.size() - 1;
        if (ImGui::Button("|<")) go_to(0);
        ImGui::SameLine();
        if (ImGui::Button("<") && frame_ > 0) go_to(frame_ - 1);
        ImGui::SameLine();
        if (ImGui::Button(">")) go_to(frame_ + 1);
        ImGui::SameLine();
        if (ImGui::Button(">|")) go_to(last);
        ImGui::SameLine();
        ImGui::Text("%zu / %zu", frame_, last);
        ImGui::SameLine();
        int slider = static_cast<int>(frame_);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::SliderInt("##frame", &slider, 0, static_cast<int>(last))) go_to(static_cast<std::size_t>(slider));
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", timeline_.frame(frame_).label.c_str());
        ImGui::PopFont();
        std::string info = timeline_.source();
        if (state().pending) info += "  |  Waiting for: " + core::describe(state(), *state().pending);  // M61
        ImGui::TextDisabled("%s", info.c_str());
        if (!timeline_.error().empty()) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", timeline_.error().c_str());
        }
    }

    // The log as display lines, rebuilt only when the log changes (not formatted every frame).
    struct LogLine {
        std::string text;
        bool label = false;  // a step header (drawn dimmed)
        bool roll = false;   // shown on the Dice tab
        const ai::BotLogNote* bot = nullptr;  // M45: a line of the bot's note (its side's colour, the reason's tooltip)
    };

    // M45: about how many characters fit on a log line (the bot's notes are wrapped to it).
    std::size_t log_line_chars() const {
        const float avg = ImGui::CalcTextSize("abcdefghijklmnopqrstuvwxyz").x / 26.0f;
        const float width =
            panel_width() - 3.0f * ImGui::GetStyle().WindowPadding.x - ImGui::GetStyle().ScrollbarSize;
        return static_cast<std::size_t>(std::max(20.0f, width / std::max(1.0f, avg)));
    }

    void refresh_log_cache() {
        // D-033: while dice show, the log stops before the roll's action, so it doesn't give the results away.
        std::size_t count = frame_ + 1;
        if (mode_ == Mode::Play) count = before_dice_ && dice_.active() ? log_before_dice_ : session_->log().size();
        const LogKey key{generation_, mode_, count, bot_log_.notes().size(), log_line_chars()};
        if (log_key_ == key) return;
        log_key_ = key;
        log_lines_.clear();
        auto add_entry = [&](const std::string& label, bool first, const std::vector<core::GameEvent>& events) {
            if (!first) log_lines_.push_back(LogLine{"-- " + label, true, false});
            for (const auto& e : events) log_lines_.push_back(LogLine{format_event(e), false, is_roll_event(e)});
        };
        if (mode_ == Mode::Play) {
            const std::size_t chars = log_line_chars();
            for (std::size_t i = 0; i < count; ++i) {
                log_lines_.push_back(LogLine{"-- " + session_->log()[i].label, true, false});
                // M45: the bot's note for this action (a move's placements and commit share its start's note).
                if (const ai::BotLogNote* note = bot_log_.at(i)) {
                    bool first = true;
                    for (std::string& part : ai::wrap_words(note->line, chars)) {
                        log_lines_.push_back(LogLine{(first ? "" : "    ") + part, false, false, note});
                        first = false;
                    }
                }
                for (const auto& e : session_->log()[i].events) {
                    log_lines_.push_back(LogLine{format_event(e), false, is_roll_event(e)});
                }
            }
        } else {
            for (std::size_t f = 0; f <= frame_; ++f) {
                add_entry(timeline_.frame(f).label, f == 0, timeline_.frame(f).events);
            }
        }
        dice_lines_.clear();
        for (std::size_t i = 0; i < log_lines_.size(); ++i) {
            if (log_lines_[i].roll) dice_lines_.push_back(i);
        }
    }

    void draw_log_lines(bool dice_only) {
        const int n = static_cast<int>(dice_only ? dice_lines_.size() : log_lines_.size());
        ImGuiListClipper clipper;  // only the visible lines are drawn
        clipper.Begin(n);
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const LogLine& line = log_lines_[dice_only ? dice_lines_[static_cast<std::size_t>(i)]
                                                           : static_cast<std::size_t>(i)];
                if (line.label) {
                    ImGui::TextDisabled("%s", line.text.c_str());
                } else if (line.bot != nullptr) {
                    draw_bot_log_line(line);
                } else {
                    ImGui::TextUnformatted(line.text.c_str());
                }
            }
        }
    }

    // M45: a line of the bot's note, in its side's colour; the tooltip has the full reason.
    static void draw_bot_log_line(const LogLine& line) {
        const ai::BotLogNote& note = *line.bot;
        ImGui::TextColored(to_imvec(side_color(note.side)), "%s", line.text.c_str());
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
            ImGui::TextUnformatted(note.reason.c_str());
            if (note.entries.size() > 1) ImGui::TextDisabled("%zu actions of one plan.", note.entries.size());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }

    void draw_logs() {
        refresh_log_cache();
        if (ImGui::BeginTabBar("logs")) {
            for (const bool dice : {false, true}) {
                if (ImGui::BeginTabItem(dice ? "Dice" : "Events")) {
                    ImGui::BeginChild(dice ? "dice" : "events");
                    draw_log_lines(dice);
                    if (scroll_log_) ImGui::SetScrollHereY(1.0f);
                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }
            }
            ImGui::EndTabBar();
        }
        scroll_log_ = false;
    }

    struct LogKey {
        std::uint64_t generation = 0;
        Mode mode = Mode::Play;
        std::size_t count = 0;
        std::size_t bot_notes = 0;   // M45
        std::size_t line_chars = 0;  // M45: the bot's notes are wrapped to the panel
        friend bool operator==(const LogKey&, const LogKey&) = default;
    };

    Mode mode_ = Mode::Play;
    std::uint64_t generation_ = 0;  // bumped whenever the session or replay is replaced or rebuilt
    std::optional<LogKey> log_key_;
    std::vector<LogLine> log_lines_;
    std::vector<std::size_t> dice_lines_;
    std::optional<GameSession> session_;
    Timeline timeline_;
    std::size_t frame_ = 0;
    BoardCamera camera_;
    OverlayToggles overlays_;
    DecisionPanel panel_;
    struct BoardKey {
        std::uint64_t generation = 0;
        Mode mode = Mode::Play;
        std::size_t step = 0;
        friend bool operator==(const BoardKey&, const BoardKey&) = default;
    };
    BoardInteraction board_;            // D-029: clicks on the board for the current decision
    std::optional<BoardKey> board_key_;  // the decision board_ was built for
    std::vector<MenuEntry> menu_;        // the open click menu's entries
    bool open_menu_ = false;
    std::optional<core::UnitId> menu_unit_;  // D-043: the unit whose click opened the menu
    bool board_built_ = false;               // D-043: the first board (keeps a --select selection)
    std::optional<core::Position> menu_anchor_;  // where the open menu's click was (the target line ends there)
    Vector2 rest_mouse_{0.0f, 0.0f};             // ring tooltips wait for the cursor to rest
    double rest_since_ = 0.0;
    std::optional<core::UnitId> selected_unit_;
    std::optional<core::ModelId> selected_model_;
    std::optional<Drag> drag_;
    std::optional<Measure> measure_;  // D-035
    struct RightPress {
        Vector2 screen;
        std::optional<core::UnitId> unit;  // the unit under the cursor when the right button went down
    };
    std::optional<RightPress> right_press_;  // D-034: a right-click opens a datasheet, a right-drag pans
    std::vector<core::UnitId> open_sheets_;  // D-034: the open datasheet windows
    std::vector<std::string> reasons_;  // the last rejection, rule-cited
    DicePopup dice_;                    // D-033: the rolls waiting to be shown
    Summaries summaries_ = Summaries::load(kRepoRoot);  // D-181 section 10
    bool hover_set_ = false;
    AttackViewHold attack_hold_;        // D-159: the attack drawn on the board, kept while its dice show
    // D-181 (item 5): the (battle round, turn, phase) last seen, and the notice showing.
    std::tuple<int, int, int> phase_seen_{-1, -1, -1};
    std::optional<PhaseNotice> phase_notice_;
    // D-181 (item 9): the snapshot at the current battle round's start, the summary showing, and whether the battle's
    // end has had its summary.
    std::optional<RoundSnapshot> round_start_;
    std::uint64_t round_start_generation_ = 0;
    std::uint64_t game_generation_ = 0;  // bumped when the game or replay is replaced (generation_ without the undos)
    std::optional<RoundSummary> round_summary_;
    bool round_summary_shown_for_end_ = false;
    // D-181 (item 15): the hovered friendly unit's reason it can't shoot, by (unit, steps taken, game).
    std::optional<std::pair<std::tuple<std::uint32_t, std::size_t, std::uint64_t>, std::optional<std::string>>>
        cant_shoot_cache_;
    // D-160: the hovered target's best weapon line, by (target, steps taken).
    // D-160: the target, the attacker, its shooting type (-1 when fighting), the history's length and the session.
    using BestWeaponKey = std::tuple<std::uint32_t, std::uint32_t, int, std::size_t, std::uint64_t>;
    std::optional<std::pair<BestWeaponKey, std::optional<std::string>>> best_weapon_cache_;
    std::optional<core::GameState> before_dice_;  // the state drawn while they show (before the roll's action)
    std::size_t log_before_dice_ = 0;   // the log entries shown while they show
    std::size_t dice_seen_ = 0;         // log entries already turned into dice pop-ups
    UndoGroups undo_groups_;            // D-039: the player's inputs, for Undo and "Undo last step"
    std::optional<std::vector<core::GameAction>> end_warning_;  // D-038: the end-phase actions waiting on it
    bool open_end_warning_ = false;
    std::vector<core::ReplayStep> kept_steps_;  // D-183: the game's steps when it was last saved, loaded or started
    std::optional<Leave> leaving_;              // D-183: what "Leave this game?" leaves for
    bool open_leave_warning_ = false;
    bool victory_pending_ = false;      // D-038: the game ended while played; show the pop-up
    int scale_percent_ = 100;           // D-038: the UI scale slider's value while dragged
    bool scale_slider_active_ = false;
    bool fit_pending_ = true;
    bool scroll_log_ = true;
    bool files_open_ = false;
    float bar_height_ = 0.0f;     // the phase bar's height, measured each frame
    float action_height_ = 0.0f;  // the action bar's height under it (D-030)
    float action_drawn_height_ = 0.0f;  // its height as drawn this frame (taller in the custom-shot editor)
    float auto_scale_ = 1.0f;     // the screen's scale (D-028)
    float applied_scale_ = 0.0f;  // the scale the ImGui style was last built for
    ImGuiStyle base_style_;
    std::vector<Circle> ring_circles_;  // this frame's rings, for the board tooltip
    std::vector<AuraView> auras_;       // M153 (D-155): this frame's auras, for the board's marks and tooltip
    bool stratagems_open_ = false;      // M153 (D-155): --open-stratagems
    core::Side stratagems_side_ = core::Side::A;
    char path_[512] = {};
    char save_path_[512] = {};
    char export_path_[512] = {};
    std::string status_;
    // M38 (D-055): every option (the start screen's and the sidebar's toggles, the seed, the UI scale) lives here.
    AppSettings settings_;
    AppSettings saved_settings_;  // as last written to the settings file
    bool persist_ = false;        // false in a scripted (CLI) run: the settings file is never touched
    bool notice_open_ = false;    // M145 (D-147): the pre-game notice is showing
    std::optional<fs::path> scenario_override_;  // --scenario
    BotSides bot_sides_{false, false};  // M38: which sides the bot plays (client state, not GameState; D-054)
    ai::BotDriver driver_;              // M39 (D-054): paces the bot's decisions
    WatchControls watch_;               // M45: Pause, Step and the speed; M48: Pause is in the sidebar
    std::string bot_reason_;            // why the bot did its last action
    ai::BotLog bot_log_;                // M45: the bot's reasons in the log (client state only, never saved)
    StartScreen start_screen_;
    std::optional<ArmyBuilder> builder_;           // M75: the army builder, created on first use
    ArmyBuilderScreen builder_screen_;
    std::optional<CustomBattleSetup> custom_setup_;  // M75: this game's custom battle ("New game" rebuilds it)
    std::optional<core::Unit> preview_;             // M75: the builder's datasheet window
    bool menu_requested_ = false;  // "Main menu" was clicked; the start screen opens next frame
    bool quit_ = false;            // the start screen's Quit
    std::vector<std::size_t> cli_dice_picks_;  // --pick-dice (M61), applied once
    std::optional<std::pair<std::size_t, std::uint64_t>> window_card_key_;  // D-096: the step window_card_ is for
    std::optional<DiceCard> window_card_;  // D-096: the window's pop-up card
    std::vector<unsigned> cli_model_picks_;    // --pick-models (M62), applied once
    std::vector<unsigned> cli_unit_clicks_;    // --click-units (M63), applied once
    bool cli_menu_at_anchor_ = false;          // --click-units opened the menu: draw it at its anchor
    int cli_menu_frames_ = 0;                  // --click-units: frames until its menu opens
    std::optional<CliTurn> cli_turn_;          // --turn (M66), applied once
    std::optional<CliDeployUnit> cli_deploy_;  // --deploy-unit (M76), applied once
    // M76 (D-082 part 2): placing a unit by hand (D-081). Client state only: nothing is in GameState until "Place".
    std::optional<DeployPlan> deploy_plan_;     // the unit being placed, where it would be set up
    std::optional<DeployDrag> deploy_drag_;     // a drag of it in progress
    std::optional<DeployCheck> deploy_check_;   // core's verdict on the placement last shown
    std::optional<core::action::DeployUnit> resume_deploy_;  // a set-up Undo took back, to place again
    std::array<bool, 2> auto_deploy_{};         // "Auto-place the rest", per side (cleared by Undo and a new game)
    // D-074 part 3: the shaded area's spans, kept while what they show is unchanged (shapes are found by bisection).
    struct ReachCache {
        std::size_t generation = 0;
        std::size_t step = 0;
        std::optional<core::ModelId> model;
        bool whole_unit = false;
        core::Position grab;
        float facing = 0.0f;
        float step_mm = 0.0f;
        std::vector<ReachSpan> spans;
        std::vector<ReachSpan> engaged;
    };
    std::optional<ReachCache> reach_cache_;
};

}  // namespace
}  // namespace wh40k::client

int main(int argc, char** argv) {
    using namespace wh40k::client;
    LaunchOptions options;
    std::optional<LoadedGame> loaded;
    LaunchCustom custom;
    try {
        options = parse_launch_args(std::vector<std::string>(argv + 1, argv + argc));
        if (options.load) {
            // M61: loaded before the window opens, so a bad file exits with code 2 like a bad flag value.
            LoadedGame game = load_launch_save(*options.load, kRepoRoot);
            game.players = launch_players(game.players, options);
            loaded.emplace(std::move(game));
        }
        if (options.builder || options.custom_battle()) {
            // M75: the builder before the window opens, so a bad list exits with code 2 like a bad flag value.
            custom.builder.emplace(kRepoRoot);
            give_mission(*custom.builder);  // D-084 (M86)
            apply_launch_armies(options, *custom.builder);
            custom.open_builder = options.builder;
            custom.start = !options.builder;
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "wh40k_client_2d: %s\n", e.what());
        return 2;
    }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    const std::string title = "VibeHammer " + std::string(wh40k::core::engine_version());
    // M70: --window opens at that size (for screenshots of a small window) and is not maximized.
    InitWindow(options.window ? options.window->width : kWindowWidth,
               options.window ? options.window->height : kWindowHeight, title.c_str());
    // The monitor's refresh rate (165 Hz panels and the like), 60 when it can't be read; animations run on GetTime().
    const int refresh_hz = GetMonitorRefreshRate(GetCurrentMonitor());
    SetTargetFPS(refresh_hz > 0 ? refresh_hz : 60);
    SetExitKey(KEY_NULL);  // Esc cancels a board selection (D-029), it doesn't quit
    rlImGuiSetup(true);

    // D-028: open maximized and scale the UI to the screen: the larger of the monitor's DPI scale and its
    // height relative to 1080 pixels (some high-DPI screens report a DPI scale of 1).
    if (!options.window) MaximizeWindow();
    const int monitor = GetCurrentMonitor();
    const float dpi = GetWindowScaleDPI().y;
    const float by_height = static_cast<float>(GetMonitorHeight(monitor)) / 1080.0f;
    // A crisp UI font where the system has one; ImGui 1.92 rasterises it at whatever size is used.
    const fs::path ui_font = "C:/Windows/Fonts/segoeui.ttf";
    std::error_code font_error;
    if (fs::exists(ui_font, font_error)) {
        ImGuiIO& io = ImGui::GetIO();
        io.FontDefault = io.Fonts->AddFontFromFileTTF(ui_font.string().c_str(), kFontSize);
    }

    if (options.layout_editor) {
        // M129 (D-131): the terrain editor, its own loop.
        const float scale = std::max({1.0f, dpi, by_height});
        ImGuiStyle& style = ImGui::GetStyle();
        style.ScaleAllSizes(scale);
        style.FontSizeBase = kFontSize;
        style.FontScaleDpi = scale;
        LayoutEditorOptions editor{*options.layout_editor, options.reference, options.reference_board,
                                   options.screenshot, std::nullopt};
        if (options.select_unit) editor.select = *options.select_unit;
        const int code = run_layout_editor(editor, kRepoRoot, scale);
        rlImGuiShutdown();
        CloseWindow();
        return code;
    }

    // M38 (D-055): with no flags, the start screen and the saved settings. Any flag: a scripted run with the
    // defaults and the flags' overrides, which never reads or writes the settings file.
    const bool scripted = argc > 1;
    AppSettings settings = scripted ? AppSettings{} : load_settings(settings_path());
    if (options.seed) {
        settings.fixed_seed = true;  // D-038: --seed fixes it
        settings.seed = *options.seed;
    }
    if (options.bot_speed) settings.bot_speed = *options.bot_speed;
    if (options.dice_popups) settings.show_dice = *options.dice_popups;  // M95: the pop-up-free paths
    App app(settings, !scripted, options.scenario, !scripted || options.menu, options.bots, std::move(loaded),
            std::move(custom));
    app.set_auto_scale(std::max({1.0f, dpi, by_height}));
    if (options.replay) app.load_replay(*options.replay);
    if (options.frame) app.go_to(*options.frame);
    app.auto_steps(options.steps);
    app.bot_steps(options.bot_steps);  // M39
    app.cli_dice(options.dice);
    app.select(options.select_unit, options.select_model);
    app.pick_dice(options.pick_dice);  // M61
    app.pick_models(options.pick_models);  // M62
    app.click_units(options.click_units);  // M63
    app.cli_turn(options.turn);            // M66
    app.cli_deploy_unit(options.deploy_unit);  // M76
    app.open_slot(options.open_slot);      // M75
    app.open_builder_lists(options.open_add, options.open_detachments);  // M140
    app.open_notice(options.open_notice);  // M145
    app.open_stratagems(options.open_stratagems);  // M153

    // --screenshot: render a few frames (ImGui needs them for layout), save the last one, exit.
    int frames_left = options.screenshot ? 4 : -1;
    bool zoom_applied = false;
    while (!WindowShouldClose() && !app.quit_requested() && frames_left != 0) {
        BeginDrawing();
        rlImGuiBegin();
        app.frame();
        // After the first fit. M66: in a --screenshot run, every frame (the window may still be resized, and a resize
        // fits the board again).
        if (options.zoom && (!zoom_applied || options.screenshot)) {
            app.set_zoom(*options.zoom);
            zoom_applied = true;
        }
        rlImGuiEnd();
        if (frames_left == 1) {
            Image shot = LoadImageFromScreen();
            ExportImage(shot, options.screenshot->c_str());
            UnloadImage(shot);
        }
        EndDrawing();
        if (frames_left > 0) --frames_left;
    }

    app.save_settings_if_changed();
    rlImGuiShutdown();
    CloseWindow();
    return 0;
}
