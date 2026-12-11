# Precompiled headers for the three test targets (2026-12-11). Every test file includes GoogleTest, nlohmann/json and
# the engine's headers (about 143,000 lines once expanded), and the tests are three quarters of the Windows build's time.
# A target's precompiled header is compiled once and read by each of its files, instead of each file parsing it again.
#
# Only the test targets: the libraries (wh40k_core, wh40k_client_logic, wh40k_ai) compile without one, so a header
# missing an include still fails there instead of being hidden. WH40K_TEST_PCH=OFF builds the tests without it too.

option(WH40K_TEST_PCH "Precompile the test targets' common headers" ON)

# The headers every test target's files share: the standard library's, GoogleTest, nlohmann/json and the engine's.
set(WH40K_TEST_PCH_COMMON
    <algorithm>
    <filesystem>
    <optional>
    <string>
    <variant>
    <vector>
    <gtest/gtest.h>
    <nlohmann/json.hpp>
    "${PROJECT_SOURCE_DIR}/src/core/engine/engine.hpp"
    "${PROJECT_SOURCE_DIR}/src/core/serialization/json.hpp"
    "${PROJECT_SOURCE_DIR}/src/core/data/scenario_loader.hpp")

# wh40k_test_pch(<target> [<header> ...]): the target's precompiled header, the common headers and the extra ones given
# (absolute paths).
function(wh40k_test_pch target)
    if(WH40K_TEST_PCH)
        target_precompile_headers(${target} PRIVATE ${WH40K_TEST_PCH_COMMON} ${ARGN})
    endif()
endfunction()
