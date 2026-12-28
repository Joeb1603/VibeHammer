add_library(wh40k_core STATIC
    version.cpp
    data/army_list.cpp
    data/attachment.cpp
    data/catalogue.cpp
    data/army_rules.cpp
    data/datasheet_check.cpp
    data/faction_index.cpp
    data/formation.cpp
    data/muster.cpp
    data/primary_cards.cpp
    data/random_roster.cpp
    data/roster_export.cpp
    data/roster_import.cpp
    data/record_attachments.cpp
    data/rule_records.cpp
    data/rules_inventory.cpp
    data/scenario_loader.cpp
    data/secondary_cards.cpp
    data/text_file.cpp
    data/unit_files.cpp
    data/unit_loader.cpp
    data/xml_reader.cpp
    data/zip_reader.cpp
    data/zone_layout.cpp
    dice/dice.cpp
    engine/actions.cpp
    engine/advance.cpp
    engine/attack_flow.cpp
    engine/casualties.cpp
    engine/card_rules.cpp
    engine/charge.cpp
    engine/command.cpp
    engine/deployment.cpp
    engine/effects.cpp
    engine/engine.cpp
    engine/events.cpp
    engine/fight.cpp
    engine/mission_sequence.cpp
    engine/mission_state.cpp
    engine/movement.cpp
    engine/pre_battle.cpp
    engine/reserves.cpp
    engine/objectives.cpp
    engine/scoring.cpp
    engine/secondaries.cpp
    engine/replay.cpp
    engine/rolls.cpp
    engine/shooting.cpp
    engine/stratagems.cpp
    engine/surging.cpp
    engine/transports.cpp
    engine/triggered_rules.cpp
    engine/orders.cpp
    engine/healing.cpp
    engine/long_tail.cpp
    engine/redeploy.cpp
    engine/turn_phases.cpp
    engine/unit_abilities.cpp
    engine/unit_actions.cpp
    geometry/closest.cpp
    geometry/coherency.cpp
    geometry/distance.cpp
    geometry/engagement.cpp
    geometry/oval.cpp
    geometry/path.cpp
    geometry/region.cpp
    geometry/terrain_shape.cpp
    geometry/visibility.cpp
    geometry/visibility_oval.cpp
    model/dice_expr.cpp
    model/attached.cpp
    model/keywords.cpp
    model/unit_ability.cpp
    model/unit_join.cpp
    model/transport_rules.cpp
    model/weapon.cpp
    rules/attack_sequence.cpp
    rules/card_rules.cpp
    rules/attacks.cpp
    rules/characteristics.cpp
    rules/modifier_pipeline.cpp
    rules/core_abilities.cpp
    rules/random_characteristics.cpp
    rules/record_effects.cpp
    rules/orders.cpp
    rules/record_stratagems.cpp
    rules/scoring.cpp
    rules/scoring_forecast.cpp
    rules/secondaries.cpp
    rules/securing.cpp
    rules/charge.cpp
    rules/fight.cpp
    rules/leadership.cpp
    rules/mortal_wounds.cpp
    rules/move_types.cpp
    rules/shooting.cpp
    rules/stratagem_effects.cpp
    rules/stratagem_targets.cpp
    rules/aircraft.cpp
    rules/flying.cpp
    rules/super_heavy_walker.cpp
    rules/surging.cpp
    rules/terrain.cpp
    rules/unit_actions.cpp
    rules/unit_strength.cpp
    rules/weapon_abilities.cpp
    serialization/engine_json.cpp
    serialization/flow_json.cpp
    serialization/json.cpp
    serialization/scoring_json.cpp
    state/battlefield_roles.cpp
    state/decision.cpp
    state/deployment.cpp
    state/deployment_map.cpp
    state/force_disposition.cpp
    state/mission_pack.cpp
    state/flow.cpp
    state/record_index.cpp
    state/rule_record.cpp
    state/sight_memo.cpp
    state/spot_memo.cpp
    state/rule_uses.cpp
    state/game_state.cpp
    state/mission_queries.cpp
    state/objectives.cpp
    state/points_destroyed.cpp
    state/pre_battle.cpp
    state/queries.cpp
    state/scoring.cpp
    state/secondary.cpp
    state/securing.cpp
    state/stratagems.cpp
    state/surging.cpp
    state/terrain.cpp
    state/transports.cpp
    state/unit_actions.cpp)

# Consumers include core headers as "core/....hpp".
target_include_directories(wh40k_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(wh40k_core PUBLIC cxx_std_20)
target_link_libraries(wh40k_core PUBLIC nlohmann_json::nlohmann_json)

if(MSVC)
    # /bigobj: replay.cpp exceeds the default section limit since batch 4.1 (C1128); the test targets already use it.
    target_compile_options(wh40k_core PRIVATE /W4 /WX /permissive- /utf-8 /bigobj)
else()
    target_compile_options(wh40k_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow=local -Werror)
endif()

# Architecture guard: fail the build if any core file includes raylib/ImGui/Windows headers.
# Runs on every build, before wh40k_core compiles.
add_custom_target(wh40k_core_include_check
    COMMAND ${CMAKE_COMMAND} -DCORE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${PROJECT_SOURCE_DIR}/cmake/CheckCoreIncludes.cmake
    COMMENT "Checking src/core for forbidden includes"
    VERBATIM)
add_dependencies(wh40k_core wh40k_core_include_check)
