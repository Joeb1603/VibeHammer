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
//   M211b (D-244): --marker-at <x>,<y>: at a rule's marker decision, draw the marker at that spot (inches), as if the
//   mouse were there (the Deathstrike's 6" circle and the units in it); it submits nothing.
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

#include "app.hpp"
#include "board_font.hpp"


int main(int argc, char** argv) {
    using namespace wh40k::client;
    using namespace wh40k::client::app;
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
            custom.builder.emplace(kRepoRoot, true);  // D-185 (item 1)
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
    // Look A (D-190): the theme and its fonts (data/fonts/; ImGui's own font where they are missing).
    theme::apply_style(ImGui::GetStyle());
    theme::load_fonts(kRepoRoot, kFontSize);
    load_board_font(kRepoRoot);  // Look A (D-190): the board's text in Barlow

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
        unload_board_font();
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
    app.marker_at(options.marker_at);      // M211b
    app.cli_turn(options.turn);            // M66
    app.cli_deploy_unit(options.deploy_unit);  // M76
    app.open_slot(options.open_slot);      // M75
    app.open_builder_lists(options.open_add, options.open_detachments);  // M140
    app.open_notice(options.open_notice);  // M145
    app.open_stratagems(options.open_stratagems);  // M153
    if (options.open_sheet) app.cli_open_sheet(wh40k::core::UnitId{*options.open_sheet});  // D-190 part 5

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
    unload_board_font();
    rlImGuiShutdown();
    CloseWindow();
    return 0;
}
