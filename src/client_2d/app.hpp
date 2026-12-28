// wh40k_client_2d's App (split out of main.cpp): the window's state and its methods, defined in app_*.cpp by area.
// Internal to the executable.
#pragma once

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
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <variant>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include "action_text.hpp"
#include "army_rules_view.hpp"
#include "stratagem_drawer.hpp"
#include "army_builder.hpp"
#include "army_builder_screen.hpp"
#include "layout_editor_screen.hpp"
#include "mission_panel.hpp"
#include "mission_view.hpp"
#include "attack_forecast.hpp"
#include "attack_forecast_ai.hpp"
#include "reaction_forecast_ai.hpp"
#include "turn_story.hpp"
#include "head_to_head_ai.hpp"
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
#include "firing_plan.hpp"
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
#include "theme.hpp"
#include "timeline.hpp"
#include "undo_groups.hpp"
#include "unit_status.hpp"
#include "unit_style.hpp"
#include "warhead_view.hpp"
#include "watch_controls.hpp"

namespace wh40k::client::app {

namespace fs = std::filesystem;

inline constexpr int kWindowWidth = 1400;
inline constexpr int kWindowHeight = 860;
// Sizes at UI scale 1 (D-028); multiplied by ui_scale().
inline constexpr float kPanelWidth = 320.0f;
inline constexpr float kRightWidth = 380.0f;
inline constexpr float kHandlePx = 11.0f;
inline constexpr float kDragThresholdPx = 3.0f;
inline constexpr float kRulerText = 18.0f;
inline constexpr float kFontSize = 15.0f;
inline constexpr float kTargetMarkerMm = 40.0f;  // M211b (D-244): the marker under the mouse, as D-240's record sizes it
inline const Color kMissileReach{208, 88, 60, 255};  // M211b: the 6" the Deathstrike's missile reaches
inline const Color kFixCue{255, 200, 90, 200};  // D-052: the cursor's outline and line to a fixed drop
// D-074 part 3 (03.01 Rotating a Model): Q and E turn a dragged oval this much (counter-clockwise and clockwise),
// Shift+wheel this much a notch.
inline constexpr float kTurnStepDeg = 15.0f;
inline constexpr float kFineTurnStepDeg = 5.0f;
// The folder holding data/: next to the exe when it has been copied out of the build (a zipped
// distribution), otherwise the source tree it was built from.
inline fs::path find_data_root() {
    const fs::path exe_dir = fs::path(GetApplicationDirectory());
    std::error_code ec;
    if (fs::exists(exe_dir / "data/scenarios", ec)) return exe_dir;
    return fs::path(WH40K_REPO_ROOT);
}
inline const fs::path kRepoRoot = find_data_root();
inline const fs::path kReplayDir = kRepoRoot / "tests/replays";
inline const fs::path kSavePath = kRepoRoot / "saves/game.json";              // gitignored

// D-084 (M86): custom battles play the objective mission; D-087 (M88): fought over the terrain scenario's terrain,
// whose areas link to its mission's objectives by name. M93 (D-094): so the mission comes from the terrain scenario
// (its objectives are terrain objectives, 14.01); without that file, the objective scenario's (objective markers,
// 14.01.01) on a bare battlefield; without either, none, and battles are decided on points destroyed (D-076).
inline void give_mission(ArmyBuilder& builder) {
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
inline constexpr double kReplayStepSeconds = 0.5;  // D-190 part 39: Play
inline const fs::path kReplayFolder = kRepoRoot / "replays";                       // exported ones; gitignored
// M38 (D-055): the saved settings live next to the exe (under build/ in a source build, so not in the repo).
inline fs::path settings_path() { return fs::path(GetApplicationDirectory()) / "vibehammer_settings.json"; }

inline std::string side_name(core::Side s) { return s == core::Side::A ? "Side A" : "Side B"; }

inline float distance_px(Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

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
inline constexpr ImGuiWindowFlags kFixed = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBringToFrontOnFocus;

// Look A (D-190): `text` cut to `width` in the current font with "..." at its end, never splitting a UTF-8 character;
// `*cut` (nullptr: not wanted) says whether it was cut (the caller puts the whole text on hover).
[[nodiscard]] std::string fit_one_line(const std::string& text, float width, bool* cut = nullptr);
// D-190 part 26: `text` on at most `most` lines of `width`, broken at spaces; the last one cut as fit_one_line cuts.
[[nodiscard]] std::vector<std::string> wrap_lines(const std::string& text, float width, std::size_t most);

class App {
public:
    // M38 (D-055): `settings` are the saved ones (persist: written back when they change) or, in a scripted run,
    // the defaults with the CLI's overrides (never written). The game starts on the start screen if `menu`.
    App(AppSettings settings, bool persist, std::optional<std::string> scenario_override, bool menu, BotSides bots,
        std::optional<LoadedGame> loaded = std::nullopt, LaunchCustom custom = {});

    bool quit_requested() const { return quit_; }

    // M38: write the settings if they changed since the last write (only in a run that persists them).
    void save_settings_if_changed();

    // D-038: a fresh seed, client side (core only ever sees the seed in GameState, so it stays
    // deterministic). Small enough to read and type back in.
    static std::uint64_t random_seed();

    void new_game();

    // The scenario for new games: --scenario, else the setting (relative to the data root).
    fs::path scenario_path() const;

    // M38 / M39: who plays which side.
    std::string players_text() const;

    // ---- M75 (D-082): the army builder ----
    // Creates the builder on first use, on the last setup from the settings. False (with the reason in the status) if
    // the factions or stock armies can't be loaded.
    bool ensure_builder();

    void open_builder();

    void start_custom_battle();  // the builder's battle: the bots' own steps, then the new game
    void draw_builder();

    // D-034's datasheet window for a unit of the builder (built as a one-unit battle).
    void draw_preview();

    // ---- M38: the start screen ----
    void open_menu();

    void draw_menu();

    void start_session(GameSession session);

    // D-095 (M94): the sides whose rolls the session makes by itself: a bot's, and a human's while the dice pop-ups are
    // off. With them on, a human's roll waits for the Roll button on its pre-roll card.
    std::array<bool, 2> auto_roll_sides() const;

    // D-096 (M95): the sides whose reaction windows the session declines by itself: a bot's when its config plays no
    // stratagem, and a human's while "Offer stratagems" is off. Otherwise the window waits for the side's answer.
    std::array<bool, 2> auto_decline_sides() const;

    // D-095, D-096: tells the session, and makes a roll or declines a window that is now automatic at once (in the last
    // Undo group, as the automatic steps are).
    void sync_auto_answers();

    // D-096: a human's reaction window waits for its answer.
    bool human_window_waiting() const;

    // D-096: a human's roll with a window before it (Insane Bravery) waits on the roll's face-down card (the dice
    // pop-ups on). Cheap: no card is built.
    bool window_prompt_up() const;
    const std::optional<core::WindowInfo>& window_now() const;  // D-282: core::window_info, once per step

    // D-096: that roll's card.
    std::optional<DiceCard> window_prompt_card() const;

    // D-096: whether `card` (the one showing) is the roll a human's window waits after: the last card, its roll's.
    bool card_has_window(const DiceCard& card) const;

    // D-096: the picks of a human's window, for the rolled card it waits after, or nullptr.
    StratagemPicks* card_window_picks();

    // D-096: a human's window after a roll whose card isn't showing: the window's pop-up card (cached per step).
    const DiceCard* window_popup_card();

    // --pick-dice (M61, M95): the dice the first pop-up with dice to pick picks, as clicks would; once.
    StratagemPicks* take_cli_picks(StratagemPicks* picks);

    // D-096: a window's answer. Declining is like making a roll: no Undo group of its own (Undo takes it back with the
    // input that led to its roll, D-039); a stratagem is an input of its own.
    void submit_window_answer(const core::GameAction& answer);

    // D-095: a human's roll waits for its Roll button (dice pop-ups on), and no card is still showing.
    bool human_roll_waiting() const;

    // D-095: the pre-roll card of the human's roll waiting now, if any.
    std::optional<DiceCard> roll_prompt_card() const;

    // D-095: the player pressed Roll: the roll is made (a step of the session's, but no Undo group of its own: Undo
    // takes it back with the input that led to it, D-039), its card tumbles at once, then the automatic steps follow.
    void submit_roll(const core::GameAction& roll);

    // --dice: keep (1) or also reveal (2) the pop-ups the --steps rolls made; otherwise drop them.
    void cli_dice(int mode);

    void save_game();

    void load_game();

    // A loaded game, with its players (M39, D-054: an old save has no players block, so hotseat).
    void start_loaded(LoadedGame loaded, const std::string& from);

    void export_replay();

    bool load_replay(const fs::path& requested);

    void go_to(std::size_t frame);

    // --steps: click the first decision button (never a template) `n` times. It stops at the bot's decision
    // (D-054: the human's buttons don't answer it).
    void auto_steps(int n);

    // --bot-steps (M39): up to `n` bot decisions now, at once, before the first frame. Stops at a human's
    // decision.
    void bot_steps(int n);

    // --pick-dice (M61): the wound dice the first re-roll pop-up picks, as clicks would.
    void pick_dice(std::vector<std::size_t> dice) { cli_dice_picks_ = std::move(dice); }
    // --pick-models (M62): the models the first casualty decision picks on the board, as clicks would.
    void pick_models(std::vector<unsigned> models) { cli_model_picks_ = std::move(models); }
    // --click-units (M63): the units clicked on the board in the first decision it handles, as clicks would.
    void click_units(std::vector<unsigned> units) { cli_unit_clicks_ = std::move(units); }
    // --marker-at (M211b): the spot a marker being placed is drawn at, in inches, as if the mouse were there.
    void marker_at(std::optional<core::Position> at) { cli_marker_at_ = at; }
    // --open-slot (M75): open that wargear combo of the builder's selected unit, for screenshots.
    void open_slot(std::optional<std::pair<std::size_t, std::size_t>> slot);
    // --open-notice 1 (M145, D-147): the pre-game notice over the game the run starts.
    void open_notice(bool open);
    // --open-stratagems (M153, D-155): the sidebar's Stratagems panel open on that side's list.
    void open_stratagems(std::optional<core::Side> side);
    // D-190 part 5: --open-sheet: the unit's datasheet open from the first frame.
    void cli_open_sheet(core::UnitId unit) { open_sheet_ = unit; }
    // --open-add, --open-detachments (M140): open a side's add-unit list or detachment list in the builder.
    void open_builder_lists(const std::optional<std::pair<core::Side, std::string>>& add,
                            std::optional<core::Side> detachments);
    // --turn (M66): a scripted drag of that model, turned, for screenshots.
    void cli_turn(std::optional<CliTurn> turn) { cli_turn_ = turn; }
    // --deploy-unit (M76): a unit placed by hand, moved, for screenshots.
    void cli_deploy_unit(std::optional<CliDeployUnit> d) { cli_deploy_ = d; }

    void select(std::optional<unsigned> unit, std::optional<unsigned> model);

    void set_zoom(float px_per_mm) { camera_.set_zoom(px_per_mm, board_centre()); }

    // D-028: the UI scale is the screen's scale times the user's "UI scale" slider.
    void set_auto_scale(float scale) { auto_scale_ = scale; }
    float ui_scale() const { return std::clamp(auto_scale_ * settings_.ui_scale, 0.75f, 3.0f); }
    // Look A (D-190): the left column's width (the mission, the army, the log) and the action panel's on the right.
    // D-190: the two columns at the UI scale, narrowed together so they never take more than 55% of the window: the
    // board keeps the rest at any scale and window width (Codex's review of PR 143).
    float panel_width() const { return kPanelWidth * column_scale(); }
    float right_width() const { return kRightWidth * column_scale(); }
    float column_scale() const {
        const float most = 0.55f * static_cast<float>(GetScreenWidth()) / (kPanelWidth + kRightWidth);
        return std::min(ui_scale(), most);
    }

    void apply_scale();

    void frame();

private:
    // Something to show: a live game in Play mode, a loaded replay in Replay mode.
    bool has_view() const;

    // What is drawn. Precondition: has_view(). D-033: while dice pop-ups show, the moment the dice were
    // rolled (the state before that action), so the board and bars don't run ahead of the roll.
    const core::GameState& state() const;
    // Whether state() is the snapshot held while dice cards show (D-033): a cache keyed by the log's size keys this too.
    [[nodiscard]] bool showing_held_state() const;
    // D-185: the start of the game shown (the session's initial state, or a replay's first frame), for naming a unit
    // or model no longer in play; nullptr without one.
    const core::GameState* shown_start() const;

    // D-033: dice pop-ups are open. Nothing from the next decision is drawn or accepted meanwhile: the board
    // is inactive (no target line, grey, outline, menu or clicks), there is no move handle, and the action
    // bar shows who is rolling. Everything is rebuilt for the real decision when the last card closes.
    bool waiting_for_dice() const;

    // D-054 (M39): a bot owns the pending decision. Human input (board clicks, drags, the decision panel) is
    // ignored meanwhile; the action bar shows the bot thinking, with Pause and Step.
    bool bot_deciding() const;
    // The board takes no input now (dice showing, or the bot's decision).
    bool board_waits() const { return waiting_for_dice() || bot_deciding(); }

    // D-054: the bot's action as its own Undo group (with what follows automatically). False if it stopped or
    // was refused; the driver then stops and the reasons are shown.
    bool submit_bot(const ai::BotChoice& c);

    // D-054: hand the driver the time and what's in the way; submit the bot's action when it is due. At Instant
    // speed several actions may go in one frame. M54: always decided on the worker thread, so a slow decision
    // never freezes the window; at Instant speed the frame waits for the worker up to kInstantFrameSeconds.
    void bot_tick();

    // D-181 (item 5): against one bot, a notice at the start of each of its phases (the setting on). Checked each frame:
    // the (battle round, turn, phase) seen last; a new one in the bot's turn raises the notice.
    void watch_phase();

    // D-181 (item 9): the end-of-battle-round summary: a snapshot at each battle round's start, and once the next round
    // starts (or the battle ends), what changed. Not while watching bot vs bot. Undo back into an earlier round starts
    // the snapshot again.
    void watch_round();

    void draw_round_summary();

    void draw_phase_notice();
    [[nodiscard]] bool phase_notice_shown() const;
    void draw_turn_story();
    void draw_command_head();

    // M48 (D-059): the dice card showing, if any, and whether a bot rolls it.
    ShownCard shown_card() const;

    Rectangle board_area() const;
    Rectangle action_area() const;  // Look A (D-190): the right column, where the dice cards go

    // D-028: while dragging, the dragged models' rings are drawn at their preview positions.
    PositionOverrides drag_overrides() const;

    // D-074 part 3: while an oval is turned in a drag, its rings turn with it.
    FacingOverrides drag_facings() const;

    // The path a model has moved so far this move, then a line on to `to` (a drag preview).
    void draw_path_to(const core::GameState& gs, const core::Model& m, Vector2 to, Color colour);

    Vector2 board_centre() const;

    // D-029: the board's click state for the current decision, rebuilt whenever the decision changes.
    void sync_board();

    // ---- M76 (D-082 part 2): placing a unit by hand in the deployment step (D-081) ----

    // A human sets a unit up now (not the bot's decision, nor while dice show; a replay has no editor).
    bool deploying_human() const;

    // M110 (D-112): a "by hand" button of a unit in strategic reserves: the placement editor starts at core's proposal.
    [[nodiscard]] PlacingView placing_view();  // D-190 part 38
    bool start_reserves_placement(const std::vector<core::GameAction>& actions);

    void reset_deployment_editor();

    // The placement for this decision: the one in progress while it is still for a unit of the deciding side waiting to
    // be set up; else the set-up Undo just took back (to adjust it); else the deciding side's lowest-id unit, at core's
    // proposal (as the bots pick, D-081).
    void sync_deploy_plan();

    // A unit of the deciding side picked in the sidebar: placing it starts at core's proposal.
    void choose_deploy_unit(core::UnitId unit);

    // The placement as it would be if the drag in progress were let go now.
    static void apply_deploy_drag(DeployPlan& plan, const DeployDrag& d, const core::Position& cursor);

    // The ghost as drawn: the placement with the drag in progress applied.
    std::optional<DeployPlan> deploy_preview() const;

    // Core's verdict on a placement (D-024: set_up_problem_details, the engine's own check), once per placement shown.
    struct DeployCheck {
        std::uint64_t generation = 0;
        std::size_t step = 0;
        DeployPlan plan;
        std::vector<core::SetUpProblem> problems;
        std::vector<core::ModelId> at_fault;
    };
    const DeployCheck& deploy_check(const DeployPlan& plan);

    // The model of the unit being placed under `screen` (the ghost is drawn over the battlefield's models), if any.
    std::optional<core::ModelId> ghost_model_at(Vector2 screen) const;

    bool on_ghost_handle(Vector2 screen) const;

    // A press on the ghost: its diamond or a model drags the whole unit, Shift on a model drags that model alone.
    bool deploy_press(Vector2 mouse);

    // Letting go: the placement takes the drag (nothing is submitted: "Place" does that). A press let go where it was is
    // a click, or, after Q / E, a turn where it stands.
    void deploy_release(Vector2 mouse);

    void turn_deploy_drag(float deg);

    // "Place" or Enter: the placement, submitted (and so validated by the engine) as one Undo group.
    void place_deploy();

    // What a board click or a menu choice led to: submit it, or offer its menu at the cursor.
    void apply(const ClickResult& r);

    // Every game change goes through here (and so through validate_action). True if it was applied.
    // D-036 / D-038: with skipping or automatic damage allocation on, the decisions that follow are answered
    // too.
    // D-041: forget the clicked unit and model (Cancel puts the board back as it was before the click).
    void clear_selection();

    // D-039: one player input, with what follows automatically, is one Undo group.
    bool submit(const core::GameAction& action);

    // D-039: several actions from one input (a whole-unit drag, an end-phase button that is several
    // actions) as one Undo group. Every rejection's reasons are kept; `stop_at_rejection` stops at the first.
    void submit_group(const std::vector<core::GameAction>& actions, bool stop_at_rejection);

    // The automatic actions on their own (a setting was just ticked, the game started): their own group.
    void auto_actions_as_group();

    // M13 / D-039: undo the last group (a whole drag, a button, with what followed automatically).
    void undo_last();

    // D-036 / D-038: answer the decisions the settings cover, recording them for Undo.
    void run_auto_actions_now();

    bool submit_one(const core::GameAction& action);

    // D-040 / D-041: what is shaded: where the dragged model (or, when not dragging, the selected model of
    // the moving unit) can be dropped for its next straight line, or, while the whole unit is dragged, where
    // the mouse can be dropped.
    std::optional<ReachRegion> reach_region() const;

    // D-040: a faint fill of that region, one screen row per span.
    void draw_reach();

    // The unit being moved model by model, if it is this player's MoveModels decision.
    std::optional<core::UnitId> moving_unit() const;

    std::optional<Vector2> unit_handle_screen() const;

    void handle_mouse();

    // A click on empty board drops the board selection, but not a custom shot or fight being edited (D-031, D-032).
    void empty_click();

    // D-043: the selection rings stay only on the unit the board is working with (its actor, the moving
    // unit, or the unit whose menu is open). Called after the events that can change that, not every
    // frame, so --select still shows a selection before any input.
    void tidy_selection();

    // D-035: true once a measuring press has moved past the drag threshold.
    bool measuring() const;

    void draw_measure();

    void press(Vector2 mouse, const std::optional<HoveredModel>& hovered);

    // One model's drag (its next straight line), grabbed at `grab` (world) / `screen`.
    void start_model_drag(const core::Unit& unit, const core::Model& m, const core::Position& grab, Vector2 screen);

    // D-052 / D-074 part 3: the region a refused drop is fixed into, at the facing it is dragged at.
    void refresh_fix(Drag& d) const;

    // D-074 part 3 (03.01 Rotating a Model): turns the dragged oval by `deg` (counter-clockwise positive).
    void turn_drag(float deg);

    void release(Vector2 mouse);

    // D-052: where letting go drops: the cursor, or with "Fix illegal moves" on and a drop the engine would
    // refuse, the nearest spot it can go (fix_drop). Drawn while dragging, so the player sees it first.
    void update_drop(Drag& d) const;

    void handle_keys();

    // M153 (D-155): a small mark on each model of a unit inside an aura (22.01), in the aura ring's colour.
    void draw_aura_marks();
    // M211b (D-244): the Deathstrike's target marker (D-240): the 6" its missile reaches and the units in it.
    void draw_warheads();
    void draw_warhead(const core::GameState& gs, const WarheadView& v, bool strong);
    void draw_missile_aim(const core::GameState& gs, const core::GameAction& action);

    // D-028: what the rings under the cursor mean.
    void draw_ring_tooltip(const core::Position& at);

    // M88 (D-088): while picking a shooting target, why the hovered enemy unit can't be selected (13.09 Hidden, 13.10 /
    // 13.11 terrain, range...), from the engine's own reasons.
    // D-160 (playtest item 7): the expected outcome of an attack, from the bot's exact odds (read-only).
    static AttackForecaster forecaster();
    // Look A (D-190): the head-to-head of the selected unit with a hovered enemy unit, in its hover.
    void draw_head_to_head(core::UnitId hovered);
    // D-190 part 26: the VP the selected unit's side would add by destroying a hovered enemy unit this turn (kept until
    // the game changes; core's destroy_value copies the state).
    int hover_vp(const core::Unit& target);
    const std::optional<HeadToHead>& head_to_head_now(core::UnitId yours, core::UnitId theirs);

    // D-160: while picking a target, the hovered target's best weapon choice and its expected outcome there.
    std::optional<std::string> best_weapon_text(core::UnitId target);

    std::optional<std::string> refused_target_text(core::UnitId target);

    // D-181 (item 15): in its player's Shoot decision, why a friendly unit can't shoot (cached per step: it tries each
    // weapon at each enemy unit). Not while picking a target.
    std::optional<std::string> cant_shoot_text(core::UnitId unit);

    void draw_tooltip(const HoveredModel& h);

    // M76 (D-082 part 2): the Game panel's units not set up yet (D-081), by side: the side setting a unit up now first.

    // ---- D-034: datasheet windows ----
    void open_sheet(core::UnitId unit);

    // M76 audit: a unit not set up yet (D-081) has its datasheet too.
    const core::Unit* sheet_unit(core::UnitId id) const;

    // M145 (D-147): the pre-game notice, as a battle starts: what of each army's rules the game applies.
    void draw_notice();

    // D-190 part 26: the open unit's datasheet as one flat panel over the dimmed game (Esc, a click outside or its
    // button closes it; a right-click on another unit opens that unit's).
    void draw_datasheets();
    // What the game adds to a unit's datasheet; the builder's has only the scores.
    struct SheetNotes {
        std::string badge;  // the unit's number
        ImVec4 colour = theme::kLine;
        std::string army;
        std::vector<std::string> in_effect;  // the army rules in effect on it now (army_rule_lines, D-155)
        std::vector<UsedRule> used;
        // An ability's one-sentence summary by its name (D-190), empty when it has none.
        std::function<std::string(std::string_view)> summary;
        std::optional<UnitScores> scores;     // part 5
        std::vector<std::string> unit_rules;  // its Combat Doctrines and psychic levels now (D-201)
        std::vector<std::string> mission;     // the cards' tags on it and the VP it is worth
    };
    // False once the player closes it.
    static bool draw_sheet_panel(const DatasheetView& v, const SheetNotes& notes);
    static bool draw_datasheet(const DatasheetView& v, const SheetNotes& notes);
    static void draw_sheet_abilities(const DatasheetView& v, const SheetNotes& notes);
    // D-190 part 5: a unit's rough scores, kept while the unit is unchanged.
    const std::optional<UnitScores>& scores_of(const core::Unit& unit);

    static void weapon_table(const DatasheetView& v);

    // M76 (D-082 part 2): the unit being placed by hand, as a ghost where it would be dropped: core's verdict on that
    // spot marks the models at fault in red, with the first reason under (or over) the unit; the diamond moves it.
    void draw_deploy_ghost();

    // M76: a model of the unit being placed under the cursor.
    void draw_ghost_tooltip(core::ModelId id);

    // D-181 (item 19): while a model that can turn (an oval base, or a whole unit's block) is dragged, how to turn it, just
    // under the ruler by the cursor.
    void draw_turn_hint(Vector2 at);

    void draw_ruler(Vector2 at, const std::optional<Ruler>& r);

    // D-159 (playtest item 5): who is attacking whom: a line from each attacking model to the target unit, coloured by
    // weapon (the batch resolved now bright, the rest faint), and, with several weapons, a colour key over the board
    // (Look A, D-190: no banner; the dice card names the attacker, the target and the weapon); kept up while the
    // attack's dice cards still show (the bot's too).
    void draw_attack_lines();
    // Where a model's shot is drawn: along a line of sight it has (D-190 part 27), else (indirect fire, a fight) to the
    // target's closest model.
    [[nodiscard]] std::optional<core::SightLine> shot_line(const core::GameState& gs, core::ModelId model,
                                                           core::UnitId target, bool needs_sight);
    void draw_fire_preview(const core::GameState& gs);  // D-190: the hovered weapon choice's shots

    // The selected and highlighted units, the move in progress and the drag preview (draw_selection_and_moves's parts).
    void draw_selection_and_moves();

    // A unit's models outlined in a colour.
    void outline_unit(const core::GameState& gs, core::UnitId id, Color colour);

    // The acting unit, and the units a human's window or a hovered button offers.
    void draw_highlights(const core::GameState& gs);

    void draw_target_line(const core::GameState& gs);

    // The model chosen at 15.05 / 15.06's selection, and the model chosen for removal.
    void draw_chosen_models(const core::GameState& gs);

    void draw_casualty_marks(const core::GameState& gs);

    void draw_selection(const core::GameState& gs);

    // The move in progress (ghost markers at the start positions and the proposed paths) and the unit's handle.
    void draw_move_in_progress(const core::GameState& gs);

    // The drag preview and the live ruler.
    void draw_drag_preview(const core::GameState& gs);

    // ---- fixed layout (D-028): the phase bar over the board, the sidebar on the right ----

    // D-037: one menu choice: its label, then a weapon's stats and what its abilities do to this volley
    // (green: applies, grey: doesn't), with the abilities' help on hover. True if it was clicked.
    bool menu_entry(const MenuEntry& e, bool* hovered = nullptr) const;

    // D-029: the menu a board click offers (move types, weapons, fight types).
    void draw_unit_menu();
    // Look A part 9 (D-190): the unit menu (a target's weapons, a unit's choices) in the action panel, not over the board.
    void draw_panel_menu();
    void draw_target_block(std::optional<std::size_t> focus);
    // M211b (D-244): the units the missile hits, its own side's as losses; `listed`: those shown above already.
    void draw_missile_hits(const MissileHits& hits, const std::vector<core::UnitId>& listed);
    void draw_missile_spot();
    void missile_row(core::UnitId unit, bool own, const AttackForecast* f);
    void draw_command_plan();
    void close_unit_menu();

    // D-190 part 29: the firing plan (app_firing_plan.cpp): each weapon of the shooter with its target, before it fires.
    struct FiringPanel {
        std::pair<std::size_t, std::uint64_t> at{};  // the step (and generation_) the view was made at
        core::action::Shoot shot{};                  // what Fire does now
        bool whole_unit = true;                      // the tab
        bool seen_whole_unit = true;                 // the one the view was made for
        std::size_t row = 0;                         // the row H holds and Tab leaves
        float list_w = 0.0f;                         // the rows' lists: wide enough for the longest target's name
        bool list_open = false;                      // a row's list of targets is open: Esc closes it, not the plan
        FiringPlanView view;
        std::vector<AttackForecast> forecasts;
        std::vector<core::SightLine> blocked;        // from the models terrain hides the picked target from
    };
    // The open plan's view, made again when the plan, the tab or the step changes; nullptr when none is open.
    FiringPanel* firing_panel();
    [[nodiscard]] bool firing_plan_shown() const;  // in the action panel
    // Whether board_ was made for the session's current step: an Undo or a load in the middle of a frame leaves it a
    // frame behind, and its plan may name units and embarked models that aren't there any more.
    [[nodiscard]] bool board_current() const;
    [[nodiscard]] bool firing_keys() const;
    void draw_firing_plan();
    void draw_firing_row(FiringPanel& f, std::size_t i, ShotPlan& plan);
    void draw_firing_deck(ShotPlan& plan);
    void draw_firing_foot();
    void leave_firing_plan();
    void draw_firing_lines(const core::GameState& gs);
    // The units it fires at with what goes at each, for their tags on the board.
    [[nodiscard]] std::vector<std::pair<core::UnitId, std::string>> firing_words();

    void draw_ui();

    // Look A (D-190): the top bar across the window: the phase bar, CP, Undo, Settings and the menu.
    void draw_top_bar(float w);
    void draw_top_bar_end(float controls_x);
    [[nodiscard]] float top_bar_controls_width() const;  // CP, Undo, Settings and Menu
    [[nodiscard]] std::optional<core::Side> human_side() const;
    // The Settings window (rings, play options, view), opened from the top bar.
    void draw_menu_popups();
    // The step and whose input the game waits for, at the top of the action panel.
    void draw_step_line();
    // Look A part 7 (D-190): the bar under the board saying what to do next, with the keys (the mockups' bottom bar).
    void draw_next_bar();
    [[nodiscard]] float next_bar_height() const;
    // The selected unit under the decision in the action panel.
    void draw_selected_unit();
    [[nodiscard]] bool menu_footer_shown() const;
    [[nodiscard]] bool menu_is_melee() const;
    // The heights the left column's two parts need, as drawn last frame (D-190 part 24).
    float armies_height_ = 0.0f;
    std::optional<core::UnitId> list_hovered_unit_;  // the army list's row under the mouse (last frame)
    float mission_height_ = 0.0f;
    float they_want_height_ = 0.0f;  // the mission panel's box of what they want, as last drawn
    [[nodiscard]] bool move_panel_shown() const;
    void draw_menu_footer();
    // The click menu's entry chosen: the menu closes and the board takes the choice (D-029, D-041, D-043).
    void choose_menu_entry(MenuEntry picked);
    // The rings' toggles, in Settings.
    void draw_rings();

    // D-030: the action bar under the phase bar.
    void draw_action_window(float w, float h);

    // The side that must act now: while dice show, the side rolling them (so the bar matches the pop-up, D-033).
    std::optional<core::Side> action_side() const;

    // The action bar's content: the dice, the bot, the decision or the replay controls.
    void draw_action_content();

    void set_up_hover();

    // asking: "Leave this game?" is open (D-183), and holds back every other pop-up.
    void draw_dice_popups(bool asking);

    void draw_window_prompts(bool asking);

    void draw_twin_linked_popup(bool asking);

    static ImVec4 to_imvec(Color c, float alpha = 1.0f);

    // D-065: a square of the unit's shade with its number, as drawn on the board, followed by SameLine. Draws
    // nothing when its side has one unit (no number there, and the sidebar stays as it was).
    void unit_swatch(core::UnitId id);

    // A label on a coloured background that does nothing when clicked.
    static void chip(const char* label, ImVec4 colour);

    void draw_phase_bar(float controls_x);

    void draw_sidebar();
    void draw_log_window();       // D-185 (item 3)
    void draw_controls_window();  // D-185 (item 9)
    bool can_undo_now() const;    // D-185: Undo's button and Ctrl+Z

    // D-190 part 28: the stratagem drawer over the action panel (S, or the CP in the top bar): a side's stratagems
    // (M153, D-155) usable now with their uses, later this turn and not this turn, then its Combat Doctrines.
    void toggle_stratagems();
    [[nodiscard]] float drawer_width() const;
    void draw_stratagem_drawer();
    bool draw_drawer_card(const DrawerCard& card, float strength);  // true when one of its uses was submitted
    void draw_doctrine_list(core::Side side);
    void draw_order_list(core::Side side);  // M211b (D-244)
    // "Havocs 3 vs Tyrannofex 5: 3.0 -> 4.0 damage" for a use at the unit whose weapon choice is in focus; empty: none.
    const std::string& use_gain(const DrawerUse& use);

    // Look A (D-190): the Mission panel's forecast per card, made again only when the game has moved on.
    const std::vector<CardForecast>& card_forecasts_now();
    // Look A part 11 (D-190): the Command phase's plan of the human player whose turn it is (nullopt otherwise), made
    // again only when the game has moved on, as card_forecasts_now.
    const std::optional<CommandPlan>& command_plan_now();
    // The Mission panel's view (mission_panel_view), made again only when the game has moved on.
    const std::optional<MissionPanelView>& mission_view_now();
    void draw_plan_marks();

    static void draw_card_tooltip(const StratagemCard& card, const std::string& summary = {});

    // M153 (D-155): a card's WHEN / TARGET / EFFECT (15.01), as the printed cards set them out.
    static void draw_stratagem_card(const StratagemCard& card, const std::string& discount);

    static void draw_rule_card(const RuleCard& card);

    // M153 (D-155): the cards of what a human's pending decision is about (decision_cards), beside the action bar at
    // the board's top right: a window's stratagems and rules, the Shoot step's stratagems, a running rule's own decision.
    // Look A (D-190, part 3): the cards under the action panel's buttons, or, while a dice card covers the panel
    // (`floating`), in a window beside it as before.
    void draw_decision_cards(bool floating);
    [[nodiscard]] bool dice_cover_panel();

    // D-190 part 39: the Menu's list, and one of its lines (its key at the right, what it does on hover).
    void draw_menu_items();
    bool menu_item(const char* name, const char* key, const char* help, bool enabled = true);
    // A unit that is not on the battlefield, in the army list: its number, name and points.
    void off_board_row(const ReserveLine& line, const std::string& note);

    // The sidebar's game information: the mission, the units, and the display and play options.
    void draw_game_info();

    // The deployment map, VP, secured objectives and the rules that secure objectives or allow a surge move.
    void draw_mission_info(const core::GameState& s, bool in_tooltip = false);

    void draw_points_and_terrain(const core::GameState& s, bool in_tooltip = false);

    // The units on the battlefield, not set up yet, in strategic reserves and embarked.
    void draw_unit_list(const core::GameState& s);
    // Look A (D-190): one side's tab of the army list.
    void draw_army(const core::GameState& s, core::Side side);

    void draw_bot_pause();

    // The rings shown on the board and the play options (the dice pop-ups, stratagems, automatic answers).
    void draw_play_options();

    // Fit board, the UI scale and the controls' reminder.
    void draw_view_controls();

    static void overlay_toggle(RingKind kind, bool* value);

    void draw_files();

    // D-054: a bot's own dice roll and continue by themselves while the bots aren't paused (M51, D-062),
    // paced by the bot speed (Enter, or a click on the pop-up or the bare board, skips the wait; M48). A human's
    // dice wait for the human as before. M49 (D-060): a paced card shows no Roll / Continue button (the pop-up
    // draws them exactly when this returns nullopt, dice_buttons_shown).
    std::optional<DicePace> bot_dice_pace() const;

    // M45: Watch bot vs bot (both sides are bots).
    bool watching() const { return mode_ == Mode::Play && session_ && bot_sides_[0] && bot_sides_[1]; }

    // M48 (D-059): a tooltip for an item in the action bar. It waits for a longer rest than the default and
    // opens beside the panel, over the board, so it never covers the bot's status or reason lines.
    static void bar_tooltip(const char* text);

    // M45 (D-054): Step and the bot speed; in the watch bar and, against one bot, while it thinks or rolls.
    // M48 (D-059): Pause moved to the sidebar ("Pause the bots (P)"); Step comes first, so it never shifts.
    void draw_watch_buttons();

    // M45: the watch bar on top of the action bar in bot vs bot: what is playing, and the controls.
    // M48 (D-059): Step first, then the speed, then what is playing and its status.
    void draw_watch_bar();

    // M45: a bot reason, short (the action and the main reason), with the full reason as its tooltip.
    static void bot_reason_text(const char* prefix, const std::string& reason);

    // D-054: the action bar while the bot decides: who, what it is about to do, Step and the speed (M48).
    void draw_bot_thinking();

    // D-033: the action bar while a dice pop-up is open: who is rolling and what for, matching the pop-up.
    void draw_rolling(const DiceCard& card, const char* window_hint = nullptr);

    void draw_decision();
    void sync_dragged_card();

    // M76 (D-082 part 2): the action bar while a human places a unit; every button's game change goes through submit.
    void draw_deploy_decision();
    void auto_place_rest();

    // In order; stop at the first one rejected (the end-phase button can be several). One Undo group.
    void submit_all(const std::vector<core::GameAction>& actions);

    // D-038: "<units> can still shoot. End the Shooting phase anyway?"
    void draw_end_warning();

    // D-183: "Main menu" and "New game" ask first when the game would lose play that isn't saved.
    enum class Leave { MainMenu, NewGame };
    void leave_game(Leave to);
    void leave_now(Leave to);

    void draw_leave_warning();

    // D-038: the game ended while it was played: who won and why, once the last dice pop-up is closed.
    void draw_victory();

    // D-030: the last rejection, rule-cited, in a red strip over the top of the board (so the board doesn't
    // move when it appears).
    void draw_reasons(float width);

    void draw_replay_controls();
    void toggle_replay();  // D-190 part 39: Play or Pause

    // The log as display lines, rebuilt only when the log changes (not formatted every frame).
    struct LogLine {
        std::string text;
        bool label = false;  // a step header (drawn dimmed)
        const ai::BotLogNote* bot = nullptr;  // M45: a line of the bot's note (its side's colour, the reason's tooltip)
    };

    // M45: about how many characters fit on a log line (the bot's notes are wrapped to it).
    std::size_t log_line_chars() const;

    void refresh_log_cache();

    void draw_log_lines();

    // M45: a line of the bot's note, in its side's colour; the tooltip has the full reason.
    static void draw_bot_log_line(const LogLine& line);

    // D-190 part 26, the mockups' battle log: a drawer over the left of the window, a line per thing that happened with
    // its rolls behind "dice", newest first, by turn and phase; the engine's own steps, with the bot's notes, under "Every
    // step".
    void draw_logs();
    float log_drawer_width() const;
    void draw_log_story(StoryFilter filter);
    void draw_log_line(const StoryLine& line, std::size_t index, bool open_dice);
    // The whole game's lines, made again only when the log moves on (it stops before a roll whose dice still show).
    const std::vector<StoryLine>& battle_log_now();
    // The army list's word for what a unit did this turn, with the units that stayed still from the log.
    std::string activity_word(core::UnitId unit);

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
    std::optional<GameSession> session_;
    Timeline timeline_;
    std::size_t frame_ = 0;
    bool replay_playing_ = false;     // D-190 part 39: the replay steps on by itself (Space)
    double replay_step_at_ = 0.0;     // when it takes its next step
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
    std::optional<std::size_t> menu_focus_;          // D-190 layout pass 2: the weapon choice previewed ("Fire" fires it: fire_entry)
    std::optional<std::size_t> menu_hovered_;  // D-190: the entry under the mouse last frame, drawn on the board
    std::optional<FiringPanel> firing_;  // D-190 part 29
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
    std::optional<core::UnitId> open_sheet_;  // D-034: the unit whose datasheet is open
    bool esc_used_ = false;  // this frame's Esc closed the datasheet or the battle log: it answers nothing else
    std::optional<std::tuple<std::uint32_t, std::uint64_t, std::size_t, bool>> sheet_worth_key_;  // the bool: showing_held_state
    int sheet_worth_ = 0;  // the VP destroying it now is worth
    std::vector<std::string> reasons_;  // the last rejection, rule-cited
    DicePopup dice_;                    // D-033: the rolls waiting to be shown
    Summaries summaries_ = Summaries::load(kRepoRoot);  // D-181 section 10
    bool hover_set_ = false;
    AttackViewHold attack_hold_;        // D-159: the attack drawn on the board, kept while its dice show
    std::optional<std::pair<PositionOverrides, FacingOverrides>> dragged_to_;  // what the dragged move's card was made for
    struct KeptAim {
        core::action::Shoot shooter;
        core::UnitId target;
        std::uint64_t generation = 0;  // the board's when it was kept: another game or an undo drops it
        core::Stage stage{};           // and the step: kept through the stratagem's own selections (15.05), not past it
    };
    std::optional<KeptAim> keep_aim_;  // the shooter and target to pick again
    double dragged_at_ = 0.0;                                                  // and when
    SightLines preview_sight_;          // D-190 part 27: the hovered choice's shots, kept while nothing moves
    // D-181 (item 5): the (battle round, turn, phase) last seen, and the notice showing.
    std::tuple<int, int, int> phase_seen_{-1, -1, -1};
    std::optional<PhaseNotice> phase_notice_;
    // D-190 part 25: the turn told in lines, made again when the shown log grows; the Command phase's own start.
    std::optional<std::pair<std::uint64_t, std::size_t>> story_key_;
    std::vector<StoryLine> story_;
    std::optional<std::pair<std::uint64_t, std::size_t>> battle_log_key_;
    std::vector<StoryLine> battle_log_;
    std::vector<core::UnitId> stationary_;  // the units that remained stationary this turn, by the same key
    std::optional<StoryFilter> log_filter_ = StoryFilter::All;  // nullopt: "Every step"
    std::map<std::size_t, bool> log_dice_open_;  // the lines whose dice a click opened (true) or closed
    CommandStart command_start_;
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
    bool settings_open_ = false;  // look A (D-190): the Settings window
    bool menu_open_ = false;         // D-281: the Menu was open last frame (its Esc isn't the board's)
    bool settings_focused_ = false;  // D-281: Settings had the focus last frame (its Esc isn't the board's)
    struct ForecastKey {
        std::uint64_t generation = 0;
        bool play = false;
        std::size_t step = 0;
        bool held = false;  // state() is the snapshot held while dice cards show (D-033), not the session's
        friend bool operator==(const ForecastKey&, const ForecastKey&) = default;
    };
    std::optional<ForecastKey> forecast_key_;
    struct HeadToHeadKey {
        std::uint32_t yours = 0;
        std::uint32_t theirs = 0;
        std::uint64_t generation = 0;
        std::size_t step = 0;
        bool held = false;  // as ForecastKey's
        friend bool operator==(const HeadToHeadKey&, const HeadToHeadKey&) = default;
    };
    std::optional<HeadToHeadKey> head_to_head_key_;
    std::optional<std::pair<HeadToHeadKey, int>> hover_vp_;
    float hover_card_width_ = 0.0f;   // D-190 part 26: the hover card as it was drawn last, to keep it off the panels
    float hover_card_height_ = 0.0f;
    std::optional<HeadToHead> head_to_head_;
    std::map<std::uint32_t, std::pair<core::Unit, std::optional<UnitScores>>> scores_;  // D-190 part 5, by unit id
    std::vector<CardForecast> forecasts_;
    std::optional<ForecastKey> plan_key_;
    std::optional<CommandPlan> plan_;
    std::optional<ForecastKey> mission_view_key_;
    std::optional<MissionPanelView> mission_view_;
    float bar_height_ = 0.0f;     // the top bar's height, measured each frame
    std::string status_seen_;     // look A (D-190): the status message the log's foot last saw, and since when
    double status_since_ = 0.0;
    float auto_scale_ = 1.0f;     // the screen's scale (D-028)
    float applied_scale_ = 0.0f;  // the scale the ImGui style was last built for
    ImGuiStyle base_style_;
    std::vector<Circle> ring_circles_;  // this frame's rings, for the board tooltip
    // D-282: the step auras_ and decision_cards_ are for (a game), and whether the held state was shown then.
    std::optional<std::tuple<std::size_t, std::uint64_t, bool>> auras_key_;
    // D-190 part 38: where the unit arriving from reserves may stand (arrival_area), kept for the step it was read at.
    std::vector<core::Rect> arrival_area_;
    std::optional<std::tuple<std::size_t, std::uint64_t, std::uint32_t>> arrival_key_;
    std::optional<std::tuple<std::size_t, std::uint64_t, bool>> decision_cards_key_;
    std::vector<DecisionCard> decision_cards_;
    std::vector<WarheadView> warheads_;  // M211b (D-244): this frame's, the one being placed first
    std::vector<AuraView> auras_;       // M153 (D-155): this frame's auras, for the board's marks and tooltip
    bool stratagems_open_ = false;      // D-190 part 28: the drawer; M153 (D-155): --open-stratagems
    bool core_stratagems_shown_ = false;  // the drawer's folded core stratagems
    // The drawer's view and its uses' gains, made again only when the game has moved on (or the choice in focus has).
    std::optional<std::tuple<core::Side, std::uint64_t, std::size_t, bool>> drawer_key_;
    StratagemDrawer drawer_;
    std::optional<core::GameAction> gains_for_;  // the weapon choice the gains are of
    std::vector<std::pair<core::GameAction, std::string>> use_gains_;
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
    bool log_window_ = false;                      // D-185 (item 3): the log in a window of its own
    bool controls_open_ = false;                   // D-185 (item 9): the Controls window
    // D-185 (item 1): the factions, read the first time a scenario game is started with army rules.
    std::optional<std::vector<core::Faction>> scenario_factions_;
    ArmyBuilderScreen builder_screen_;
    std::optional<CustomBattleSetup> custom_setup_;  // M75: this game's custom battle ("New game" rebuilds it)
    std::optional<core::Unit> preview_;             // M75: the builder's datasheet window
    bool menu_requested_ = false;  // "Main menu" was clicked; the start screen opens next frame
    bool quit_ = false;            // the start screen's Quit
    std::vector<std::size_t> cli_dice_picks_;  // --pick-dice (M61), applied once
    mutable std::optional<std::pair<std::size_t, std::uint64_t>> window_now_key_;  // D-282: the step window_now_ is for
    mutable std::optional<core::WindowInfo> window_now_;
    std::optional<std::pair<std::size_t, std::uint64_t>> window_card_key_;  // D-096: the step window_card_ is for
    std::optional<DiceCard> window_card_;  // D-096: the window's pop-up card
    std::vector<unsigned> cli_model_picks_;    // --pick-models (M62), applied once
    std::vector<unsigned> cli_unit_clicks_;    // --click-units (M63), applied once
    std::optional<core::Position> cli_marker_at_;  // --marker-at (M211b), while no mouse is over the board
    bool cli_menu_at_anchor_ = false;          // --click-units opened the menu: draw it at its anchor
    int cli_menu_frames_ = 0;                  // --click-units: frames until its menu opens
    std::optional<CliTurn> cli_turn_;          // --turn (M66), applied once
    std::optional<CliDeployUnit> cli_deploy_;  // --deploy-unit (M76), applied once
    // M76 (D-082 part 2): placing a unit by hand (D-081). Client state only: nothing is in GameState until "Place".
    std::optional<DeployPlan> deploy_plan_;     // the unit being placed, where it would be set up
    std::optional<DeployDrag> deploy_drag_;     // a drag of it in progress
    std::optional<DeployCheck> deploy_check_;   // core's verdict on the placement last shown
    std::optional<core::action::DeployUnit> resume_deploy_;  // a set-up Undo took back, to place again
    // D-282: each "Not again this phase", with the step it was asked at (an Undo before it takes it back; cleared by a
    // new game).
    std::vector<std::pair<QuietWindows, std::size_t>> quiet_windows_;
    std::array<bool, 2> auto_deploy_{};         // "Auto-place the rest", per side (cleared by Undo and a new game)
    // D-074 part 3: the shaded area's spans, kept while what they show is unchanged (shapes are found by bisection).
    struct ReachCache {
        std::size_t generation = 0;
        std::size_t step = 0;
        core::UnitId unit;
        std::optional<core::ModelId> model;
        bool whole_unit = false;
        core::Position grab;
        float facing = 0.0f;
        float step_mm = 0.0f;
        std::vector<ReachSpan> spans;
        std::vector<ReachSpan> engaged;
        [[nodiscard]] bool same_area(const ReachCache& other) const {
            return generation == other.generation && step == other.step && unit == other.unit && model == other.model &&
                   whole_unit == other.whole_unit && grab == other.grab && facing == other.facing &&
                   step_mm == other.step_mm;
        }
    };
    std::optional<ReachCache> reach_cache_;
};

}  // namespace wh40k::client::app
