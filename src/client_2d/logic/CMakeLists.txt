# wh40k_client_logic: the client's non-graphics code (D-024). It links wh40k_core only: no raylib, ImGui
# or other rendering/device headers (checked on every build), so wh40k_client_tests can test it.
add_library(wh40k_client_logic STATIC
    action_text.cpp
    army_builder.cpp
    attack_forecast.cpp
    head_to_head.cpp
    attack_view.cpp
    auto_actions.cpp
    auto_charge_move.cpp
    auto_fight_move.cpp
    base_shape.cpp
    board_interaction.cpp
    choice_groups.cpp
    card_text.cpp
    casualty_order.cpp
    casualty_picks.cpp
    casualty_plan.cpp
    battlefield_view.cpp
    builder_view.cpp
    decision_view.cpp
    deploy_card.cpp
    deploy_plan.cpp
    dice_cards.cpp
    drop_fix.cpp
    event_text.cpp
    fight_move_skip.cpp
    launch_options.cpp
    layout_editor.cpp
    melee_plan.cpp
    mission_picks.cpp
    mission_view.cpp
    unit_status.cpp
    wound_table.cpp
    pregame_notice.cpp
    move_card.cpp
    new_battle.cpp
    charge_card.cpp
    fight_order.cpp
    firing_plan.cpp
    reaction_card.cpp
    stratagem_drawer.cpp
    roll_chips.cpp
    order_choice.cpp
    secondary_choice.cpp
    turn_story.cpp
    word_case.cpp
    move_plan.cpp
    ring_outline.cpp
    overlay_plan.cpp
    phase_track.cpp
    reach_area.cpp
    reroll_picks.cpp
    stratagem_picks.cpp
    army_rules_view.cpp
    warhead_view.cpp
    retarget_picks.cpp
    roster_file.cpp
    scenario_army_rules.cpp
    datasheet_view.cpp
    measure.cpp
    rules_help.cpp
    summaries.cpp
    saved_game.cpp
    session.cpp
    undo_groups.cpp
    unit_style.cpp
    watch_controls.cpp
    shot_plan.cpp
    settings.cpp
    timeline.cpp
    terrain_view.cpp)

target_include_directories(wh40k_client_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wh40k_client_logic PUBLIC wh40k_core)

if(MSVC)
    target_compile_options(wh40k_client_logic PRIVATE /W4 /WX /permissive- /utf-8 /bigobj)
else()
    target_compile_options(wh40k_client_logic PRIVATE -Wall -Wextra -Wpedantic -Wshadow=local -Werror)
endif()

add_custom_target(wh40k_client_logic_include_check
    COMMAND ${CMAKE_COMMAND} -DCORE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -DLABEL=src/client_2d/logic
            -P ${PROJECT_SOURCE_DIR}/cmake/CheckCoreIncludes.cmake
    COMMENT "Checking src/client_2d/logic for forbidden includes"
    VERBATIM)
add_dependencies(wh40k_client_logic wh40k_client_logic_include_check)
