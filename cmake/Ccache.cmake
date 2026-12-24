# Compiler cache (2026-12-24). With ccache on PATH, every C and C++ compile goes through it: a file compiled before with
# the same compiler, flags and preprocessed input is copied from the cache instead of compiled again. A fresh build still
# compiles everything, but a rebuild after switching branches, a second build directory (a Release build beside a Debug
# one, a comparison build of main for the arena) or a reconfigured tree reuses what any of them compiled.
#
# Only for the Ninja and Makefile generators (the Linux and cloud builds): the Visual Studio generator ignores compiler
# launchers, so the Windows builds are unchanged. WH40K_CCACHE=OFF builds without it; a launcher given on the command
# line (CMAKE_CXX_COMPILER_LAUNCHER) is kept. docs/dev/compiler_cache.md has the setup and the measurements.

option(WH40K_CCACHE "Compile through ccache when it is found (Ninja and Makefile generators)" ON)

if(WH40K_CCACHE AND NOT CMAKE_GENERATOR MATCHES "Visual Studio" AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    find_program(WH40K_CCACHE_PROGRAM ccache)
    if(WH40K_CCACHE_PROGRAM)
        # The test targets' precompiled headers (cmake/TestPch.cmake): ccache caches a GCC precompiled header and the
        # files that read it only with pch_defines and time_macros, and include_file_mtime / include_file_ctime because
        # the .gch is written moments before the files that include it are compiled.
        # base_dir: paths under the checkout's parent folder are hashed relative to the build directory, so a second
        # checkout (a worktree of main beside the branch) shares the cache with the first.
        get_filename_component(_wh40k_ccache_base "${PROJECT_SOURCE_DIR}" DIRECTORY)
        set(_wh40k_ccache_launcher
            "${CMAKE_COMMAND}" -E env
            "CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime"
            "CCACHE_BASEDIR=${_wh40k_ccache_base}"
            "${WH40K_CCACHE_PROGRAM}")
        set(CMAKE_C_COMPILER_LAUNCHER   ${_wh40k_ccache_launcher})
        set(CMAKE_CXX_COMPILER_LAUNCHER ${_wh40k_ccache_launcher})
        message(STATUS "Compiling through ccache: ${WH40K_CCACHE_PROGRAM}")
    endif()
endif()
