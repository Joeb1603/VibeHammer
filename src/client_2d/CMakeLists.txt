# logic/ (wh40k_client_logic) is added from the root CMakeLists, before src/ai which links it.

add_executable(wh40k_client_2d
    main.cpp
    app_board.cpp
    app_builder.cpp
    app_datasheets.cpp
    app_deploy.cpp
    app_firing_plan.cpp
    app_frame.cpp
    app_input.cpp
    app_layout.cpp
    app_panels.cpp
    app_session.cpp
    app_stratagems.cpp
    app_tooltips.cpp
    army_builder_screen.cpp
    board_font.cpp
    board_view.cpp
    camera.cpp
    decision_panel.cpp
    panel_cards.cpp
    dice_popup.cpp
    help_widgets.cpp
    layout_editor_screen.cpp
    mission_panel.cpp
    overlays.cpp
    reroll_popup.cpp
    start_screen.cpp
    theme.cpp)

target_link_libraries(wh40k_client_2d PRIVATE wh40k_ai wh40k_client_logic imgui_rlimgui raylib)
# The viewer loads data/scenarios and tests/replays from the source tree.
target_compile_definitions(wh40k_client_2d PRIVATE WH40K_REPO_ROOT="${PROJECT_SOURCE_DIR}")

if(MSVC)
    target_compile_options(wh40k_client_2d PRIVATE /W4 /permissive- /utf-8 /bigobj)
endif()

set_property(DIRECTORY ${PROJECT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT wh40k_client_2d)
