# wh40k_ai (M39, D-054): the bot opponent. Headless: it links wh40k_client_logic (ai -> logic -> core) and,
# like core and logic, must not include raylib, ImGui or OS headers (checked on every build).
add_library(wh40k_ai STATIC
    analysis/charge_odds.cpp
    analysis/odds.cpp
    analysis/terrain_sight.cpp
    analysis/threat.cpp
    arena.cpp
    attack_forecast_ai.cpp
    head_to_head_ai.cpp
    reaction_forecast_ai.cpp
    attach_plan.cpp
    bot.cpp
    bot_driver.cpp
    bot_log.cpp
    deploy_policy.cpp
    fallback.cpp
    normal/army_plan.cpp
    normal/charge.cpp
    normal/defaults.cpp
    normal/stratagems.cpp
    normal/target_marker.cpp
    normal/flying.cpp
    normal/formation_shape.cpp
    normal/defense.cpp
    normal/fight.cpp
    normal/move_score.cpp
    normal/movement.cpp
    normal/normal_bot.cpp
    normal/card_picks.cpp
    normal/mission_actions.cpp
    normal/mission_values.cpp
    normal/objectives.cpp
    normal/reserves.cpp
    normal/rule_chooser.cpp
    normal/orders.cpp
    normal/rule_answers.cpp
    normal/doctrines.cpp
    normal/rule_positions.cpp
    normal/transports.cpp
    normal/shooting.cpp
    normal/value.cpp
    scenario_suite.cpp
    scripted_player.cpp
    simulator.cpp
    soak.cpp
    state_hash.cpp
    weights.cpp)

target_include_directories(wh40k_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wh40k_ai PUBLIC wh40k_client_logic)

find_package(Threads REQUIRED)
target_link_libraries(wh40k_ai PUBLIC Threads::Threads)

if(MSVC)
    target_compile_options(wh40k_ai PRIVATE /W4 /WX /permissive- /utf-8 /bigobj)
else()
    target_compile_options(wh40k_ai PRIVATE -Wall -Wextra -Wpedantic -Wshadow=local -Werror)
endif()

add_custom_target(wh40k_ai_include_check
    COMMAND ${CMAKE_COMMAND} -DCORE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -DLABEL=src/ai
            -P ${PROJECT_SOURCE_DIR}/cmake/CheckCoreIncludes.cmake
    COMMENT "Checking src/ai for forbidden includes"
    VERBATIM)
add_dependencies(wh40k_ai wh40k_ai_include_check)

# wh40k_bot_arena: bot vs bot games, headless (run it in Release for the strength numbers, D-054).
add_executable(wh40k_bot_arena arena_main.cpp)
target_link_libraries(wh40k_bot_arena PRIVATE wh40k_ai)
target_compile_definitions(wh40k_bot_arena PRIVATE WH40K_REPO_ROOT="${PROJECT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(wh40k_bot_arena PRIVATE /W4 /WX /permissive- /utf-8 /bigobj)
endif()

# wh40k_bot_scenarios (D-294): the bot in set positions against a hard-coded opponent, scored on VP.
add_executable(wh40k_bot_scenarios scenarios_main.cpp)
target_link_libraries(wh40k_bot_scenarios PRIVATE wh40k_ai)
target_compile_definitions(wh40k_bot_scenarios PRIVATE WH40K_REPO_ROOT="${PROJECT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(wh40k_bot_scenarios PRIVATE /W4 /WX /permissive- /utf-8 /bigobj)
endif()
