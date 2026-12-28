# wh40k_ai_tests: tests for the bot (M39+, D-054).
add_executable(wh40k_ai_tests
    m39_test.cpp
    m40_test.cpp
    m41_test.cpp
    m42_test.cpp
    m43_test.cpp
    m44_test.cpp
    m45_test.cpp
    m46_test.cpp
    m47_test.cpp
    m48_test.cpp
    m54_test.cpp
    m56_test.cpp
    m60_test.cpp
    m61_test.cpp
    m62_test.cpp
    m63_test.cpp
    m65_test.cpp
    m66_test.cpp
    m67_test.cpp
    m68_test.cpp
    m72_test.cpp
    m73_test.cpp
    m74_test.cpp
    m75_test.cpp
    m77_test.cpp
    m78_test.cpp
    m79_test.cpp
    m80_test.cpp
    m81_test.cpp
    m83_test.cpp
    m86_test.cpp
    m87_test.cpp
    m88_test.cpp
    m89_test.cpp
    m90_test.cpp
    m91_test.cpp
    m92_test.cpp
    m94_test.cpp
    m95_test.cpp
    m96_test.cpp
    m97_test.cpp
    m98_test.cpp
    m99_test.cpp
    m100_test.cpp
    m101_test.cpp
    m102_test.cpp
    m105_test.cpp
    m106_test.cpp
    m107_test.cpp
    m108_test.cpp
    m109_test.cpp
    m110_test.cpp
    m111_test.cpp
    m112_test.cpp
    m113_test.cpp
    m114_test.cpp
    m115_test.cpp
    m116_test.cpp
    m118_test.cpp
    m119_test.cpp
    m126_test.cpp
    m134_test.cpp
    m141_test.cpp
    m142_test.cpp
    m147_test.cpp
    m148_test.cpp
    m149_test.cpp
    m150_test.cpp
    m151_test.cpp
    m154_test.cpp
    m163_test.cpp
    m166_test.cpp
    m168b_test.cpp
    m169_test.cpp
    m182b_positions_test.cpp
    m182b_attach_test.cpp
    m210_test.cpp
    m211_test.cpp
    m212_test.cpp
    m214_test.cpp
    m182b_chooser_test.cpp
    m182b_doctrines_test.cpp
    d160_test.cpp
    d182_test.cpp
    d186_test.cpp
    d188_test.cpp
    d194_test.cpp
    d293_test.cpp
    d293_actions_test.cpp
    d183_test.cpp
    m156_test.cpp
    m157_test.cpp
    d190_test.cpp
    d232_orders_bot_test.cpp
    d294_test.cpp)

target_link_libraries(wh40k_ai_tests PRIVATE wh40k_ai GTest::gtest_main)
wh40k_test_pch(wh40k_ai_tests "${PROJECT_SOURCE_DIR}/src/client_2d/logic/session.hpp"
               "${PROJECT_SOURCE_DIR}/src/ai/bot.hpp" "${PROJECT_SOURCE_DIR}/src/ai/arena.hpp")
target_include_directories(wh40k_ai_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(wh40k_ai_tests PRIVATE
    WH40K_REPO_ROOT="${PROJECT_SOURCE_DIR}"
    WH40K_REPLAY_DIR="${PROJECT_SOURCE_DIR}/tests/replays")

if(MSVC)
    target_compile_options(wh40k_ai_tests PRIVATE /W4 /permissive- /utf-8 /bigobj)
endif()

include(GoogleTest)
gtest_discover_tests(wh40k_ai_tests DISCOVERY_MODE PRE_TEST)
