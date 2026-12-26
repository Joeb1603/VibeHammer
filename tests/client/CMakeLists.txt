# wh40k_client_tests: tests for wh40k_client_logic (D-024). wh40k_tests stays core-only (CLAUDE.md).
add_executable(wh40k_client_tests
    auto_actions_test.cpp
    qol_test.cpp
    undo_groups_test.cpp
    reach_area_test.cpp
    m28_test.cpp
    m29_test.cpp
    m30_test.cpp
    m31_test.cpp
    m34_test.cpp
    m35_test.cpp
    m36_test.cpp
    m37_test.cpp
    m38_test.cpp
    m39_test.cpp
    m42_test.cpp
    m45_test.cpp
    m46_test.cpp
    m47_test.cpp
    m48_test.cpp
    m49_test.cpp
    m50_test.cpp
    m51_test.cpp
    m53_test.cpp
    m54_test.cpp
    m55_test.cpp
    m60_test.cpp
    m61_test.cpp
    m62_test.cpp
    m63_test.cpp
    m65_test.cpp
    m66_test.cpp
    m67_test.cpp
    m86_test.cpp
    m88_test.cpp
    m90_test.cpp
    m92_test.cpp
    m93_test.cpp
    m70_test.cpp
    m74_test.cpp
    m75_test.cpp
    m76_test.cpp
    rules_help_test.cpp
    m94_test.cpp
    m95_test.cpp
    m96_test.cpp
    m97_test.cpp
    m98_test.cpp
    m99_test.cpp
    m100_test.cpp
    m101_test.cpp
    m102_test.cpp
    m103_test.cpp
    m104_test.cpp
    m105_test.cpp
    m106_test.cpp
    m107_test.cpp
    m108_test.cpp
    m109_test.cpp
    m110_test.cpp
    m129_test.cpp
    m133_test.cpp
    d158_test.cpp
    d159_test.cpp
    d160_test.cpp
    d161_test.cpp
    d181_roll_box_test.cpp
    d181_board_test.cpp
    d282_test.cpp
    d181_summaries_test.cpp
    d183_test.cpp
    d184_test.cpp
    d190_look_a_test.cpp
    m139_test.cpp
    m140_test.cpp
    m145_test.cpp
    m146_test.cpp
    m147_test.cpp
    m148_test.cpp
    m149_test.cpp
    m150_test.cpp
    m151_test.cpp
    m141_test.cpp
    m144_test.cpp
    m152_test.cpp
    m153_test.cpp
    m159_test.cpp
    m160_test.cpp
    m161_test.cpp
    m162_test.cpp
    m163_test.cpp
    m164_test.cpp
    m165_test.cpp
    m166_test.cpp
    m167_test.cpp
    m168_test.cpp
    m168b_test.cpp
    m169_test.cpp
    m173_test.cpp
    m182a_test.cpp
    m183_test.cpp
    d185_test.cpp
    m111_test.cpp
    m112_test.cpp
    m113_test.cpp
    m114_test.cpp
    m115_test.cpp
    m116_test.cpp
    m117_test.cpp
    m118_test.cpp
    m119_test.cpp
    client_logic_test.cpp)

target_link_libraries(wh40k_client_tests PRIVATE wh40k_client_logic GTest::gtest_main)
wh40k_test_pch(wh40k_client_tests "${PROJECT_SOURCE_DIR}/src/client_2d/logic/session.hpp")
# The shared test helpers (tests/test_helpers.hpp, tests/support/) use only core and gtest.
target_include_directories(wh40k_client_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(wh40k_client_tests PRIVATE
    WH40K_REPO_ROOT="${PROJECT_SOURCE_DIR}"
    WH40K_REPLAY_DIR="${PROJECT_SOURCE_DIR}/tests/replays")

if(MSVC)
    target_compile_options(wh40k_client_tests PRIVATE /W4 /permissive- /utf-8 /bigobj)
endif()

include(GoogleTest)  # needed in this directory too: it sets the discovery script path
gtest_discover_tests(wh40k_client_tests DISCOVERY_MODE PRE_TEST)
