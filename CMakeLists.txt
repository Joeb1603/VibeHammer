cmake_minimum_required(VERSION 3.28)

project(VibeHammer
    VERSION 0.3.0
    DESCRIPTION "Warhammer 40,000 11th Edition rules engine"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# /MP compiles a project's files in parallel (MSBuild alone compiles them one at a time; the Windows CI build outgrew
# its 2-hour limit at v0.3.0 without it). The workflows build one project at a time (no --parallel): projects in
# parallel on top of /MP starved the 4-core runner until it stopped answering. Ninja and GCC already compile per file.
if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/MP>)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(Ccache)
include(FastLinker)
include(Dependencies)
include(TestPch)

enable_testing()

add_subdirectory(src/core)
add_subdirectory(src/tools)
add_subdirectory(src/client_2d/logic)
add_subdirectory(src/ai)
add_subdirectory(src/client_2d)
add_subdirectory(tests)
add_subdirectory(tests/client)
add_subdirectory(tests/ai)
