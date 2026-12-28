add_executable(wh40k_tests
    version_test.cpp
    dice_expr_test.cpp
    geometry_basics_test.cpp
    coherency_test.cpp
    engagement_test.cpp
    path_test.cpp
    closest_test.cpp
    dice_test.cpp
    leadership_test.cpp
    attacks_test.cpp
    attack_sequence_test.cpp
    mortal_wounds_test.cpp
    weapon_ability_test.cpp
    datasheet_test.cpp
    roster_datasheet_test.cpp
    list_data_test.cpp
    army_list_test.cpp
    scenario_test.cpp
    serialization_test.cpp
    engine_flow_test.cpp
    engine_validation_test.cpp
    attack_flow_test.cpp
    engine_property_test.cpp
    replay_test.cpp
    engine_serialization_test.cpp
    movement_test.cpp
    visibility_test.cpp
    shooting_test.cpp
    charge_test.cpp
    fight_test.cpp
    command_test.cpp
    m54_test.cpp
    m60_abilities_test.cpp
    m61_twin_linked_test.cpp
    m62_random_characteristics_test.cpp
    m63_monsters_test.cpp
    m64_oval_distance_test.cpp
    m64_oval_sweep_test.cpp
    m64_oval_visibility_test.cpp
    m65_oval_engine_test.cpp
    m67_points_tiebreak_test.cpp
    m74_deployment_test.cpp
    m76_set_up_problems_test.cpp
    m86_objectives_test.cpp
    m88_terrain_test.cpp
    m90_objective_consolidation_test.cpp
    m92_test.cpp
    m93_objective_markers_test.cpp
    d095_paced_rolls_test.cpp
    d096_windows_test.cpp
    d097_reactions_test.cpp
    d099_stratagem_effects_test.cpp
    m99_critical_wounds_test.cpp
    m100_weapon_abilities_test.cpp
    m101_indirect_precision_test.cpp
    m102_weapon_leftovers_test.cpp
    d100_forecast_test.cpp
    d183_review_fixes_test.cpp
    m103_unit_abilities_test.cpp
    m104_feel_no_pain_deadly_demise_test.cpp
    d272_bug_hunt_engine_test.cpp
    m105_stealth_lone_operative_fights_first_test.cpp
    m106_scouts_infiltrators_test.cpp
    m107_attached_units_test.cpp
    m108_actions_test.cpp
    m109_secured_objectives_test.cpp
    m110_strategic_reserves_test.cpp
    m111_transports_test.cpp
    m112_epic_challenge_smokescreen_test.cpp
    m113_flying_surging_test.cpp
    m114_aircraft_test.cpp
    m115_frame_super_heavy_test.cpp
    m116_strike_force_test.cpp
    m117_coverage_test.cpp
    m145_modifier_pipeline_test.cpp
    m118_battlefield_roles_test.cpp
    m119_mission_state_test.cpp
    m120_mission_actions_test.cpp
    m121_scoring_test.cpp
    m122_card_rules_test.cpp
    m123_primaries_test.cpp
    m124_primaries_test.cpp
    m125_primaries_test.cpp
    m126_mission_sequence_test.cpp
    m127_secondaries_test.cpp
    m128_secondary_cards_test.cpp
    m129_polygon_objectives_test.cpp
    m130_layouts_test.cpp
    m133_mission_pack_battle_test.cpp
    m134_scoring_forecast_test.cpp
    m135_datasheets_test.cpp
    m145_inventory_test.cpp
    m146_records_test.cpp
    m146_stock_records_test.cpp
    m147_rerolls_test.cpp
    m148_triggered_test.cpp
    m149_stratagems_test.cpp
    m150_moves_test.cpp
    m151_long_tail_test.cpp
    m158_conditions_test.cpp
    m159_triggers_test.cpp
    m160_moves_test.cpp
    m161_grants_test.cpp
    m162_records_test.cpp
    m163_records_test.cpp
    m164_records_test.cpp
    m165_records_test.cpp
    m166_records_test.cpp
    m167_records_test.cpp
    m168_records_test.cpp
    m168_engine_test.cpp
    m168b_records_test.cpp
    m168b_engine_test.cpp
    m169_engine_test.cpp
    m136_datasheet_gaps_test.cpp
    m137_roster_data_test.cpp
    m138_roster_core_test.cpp
    m139_muster_test.cpp
    m141_roster_import_test.cpp
    m142_random_roster_test.cpp
    m142_feel_no_pain_condition_test.cpp
    m143_frozen_test.cpp
    m144_phase3_fixup_test.cpp
    m152_muster_rules_test.cpp
    m153_client_queries_test.cpp
    m157_batch42_test.cpp
    m171_batch43_test.cpp
    m172_datasheets_test.cpp
    m173_doctrines_test.cpp
    m174_conditions_test.cpp
    m174b_moves_weapons_test.cpp
    m175_records_test.cpp
    m176_records_test.cpp
    m177_records_test.cpp
    m178_records_test.cpp
    m179_records_test.cpp
    m180_records_test.cpp
    m181_records_test.cpp
    m181b_records_test.cpp
    m203_records_test.cpp
    m226_records_test.cpp
    m181c_datasheets_test.cpp
    m184_batch44_test.cpp
    m185_necrons_data_test.cpp
    m187_necrons_survey_test.cpp
    m187_necrons_abilities_1_test.cpp
    m187_necrons_abilities_2_test.cpp
    m187_necrons_abilities_3_test.cpp
    m187_necrons_abilities_4_test.cpp
    m187_necrons_abilities_5_test.cpp
    m200_batch45_test.cpp
    m201_profile_types_test.cpp
    m202_orders_test.cpp
    m204_death_transports_test.cpp
    m205_records_test.cpp
    m206_records_test.cpp
    m207_records_test.cpp
    m208_records_test.cpp
    m213_transport_capacity_test.cpp
    m220_batch46_test.cpp
    m221_knights_data_test.cpp
    m225_records_test.cpp
    m181d_list_building_test.cpp
    m181d_records_test.cpp
    m181d_wargear_records_test.cpp
    m186_necrons_a_test.cpp
    m186_necrons_b_test.cpp
    m186_necrons_c_test.cpp
    m186_necrons_d_test.cpp
    m188_necrons_reanimation_test.cpp)

target_link_libraries(wh40k_tests PRIVATE wh40k_core GTest::gtest_main)
wh40k_test_pch(wh40k_tests)
target_include_directories(wh40k_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# Lets tests find data/ (scenario unit_file paths are relative to the repo root) and the saved replays.
target_compile_definitions(wh40k_tests PRIVATE
    WH40K_REPO_ROOT="${PROJECT_SOURCE_DIR}"
    WH40K_REPLAY_DIR="${CMAKE_CURRENT_SOURCE_DIR}/replays")

if(MSVC)
    target_compile_options(wh40k_tests PRIVATE /W4 /permissive- /utf-8 /bigobj)
endif()

include(GoogleTest)
gtest_discover_tests(wh40k_tests DISCOVERY_MODE PRE_TEST)

# M103 (D-105): tools/fetch_bsdata.py's ability name modifiers and hidden conditions (synthetic nodes; no download).
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME D105_FetchTool COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tools/test_fetch_bsdata.py)
    # M143 (D-145): --swap on a synthetic catalogue set, every scenario's state and army list's problems checked with
    # the engine's checker before and after (the replays' and the identity set's data held by the frozen copies).
    add_test(NAME D145_SwapStates
             COMMAND Python3::Interpreter -I ${CMAKE_SOURCE_DIR}/tools/test_fetch_bsdata.py D145_SwapStates)
    set_tests_properties(D145_SwapStates PROPERTIES
                         ENVIRONMENT "WH40K_DATASHEET_CHECK=$<TARGET_FILE:wh40k_datasheet_check>")
endif()
