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
        # The test targets' .gch files themselves are compiled without the cache (cmake/ccache_launch.sh): GCC reads a
        # cached one wrongly once the headers' modification times differ from where it was written.
        # base_dir: paths under the checkout's parent folder are hashed relative to the build directory, so a second
        # checkout (a worktree of main beside the branch) shares the cache with the first.
        get_filename_component(_wh40k_ccache_base "${PROJECT_SOURCE_DIR}" DIRECTORY)
        # The shell launcher runs only on a Unix host: the Windows build workflow (Ninja and MSVC, .github/windows/)
        # also compiles through ccache, where a .sh can't be started and no .gch is built (MSVC, WH40K_TEST_PCH=OFF).
        set(_wh40k_ccache_wrapper)
        if(CMAKE_HOST_UNIX)
            set(_wh40k_ccache_wrapper "${CMAKE_CURRENT_LIST_DIR}/ccache_launch.sh")
        endif()
        set(_wh40k_ccache_launcher
            "${CMAKE_COMMAND}" -E env
            "CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime"
            "CCACHE_BASEDIR=${_wh40k_ccache_base}"
            ${_wh40k_ccache_wrapper} "${WH40K_CCACHE_PROGRAM}")
        # Debug info records the build directory, so ccache hashes it in a -g build: mapping it to "." lets two build
        # directories (two checkouts) of a Debug build share entries. The debugger then reads source paths relative to
        # where it runs (base_dir makes them relative to the build directory). Targets whose flags hold an absolute path
        # (WH40K_REPO_ROOT: the test programs, the client, the arena) still differ between checkouts and don't share.
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" OR CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            add_compile_options("-fdebug-prefix-map=${CMAKE_BINARY_DIR}=.")
        endif()
        set(CMAKE_C_COMPILER_LAUNCHER   ${_wh40k_ccache_launcher})
        set(CMAKE_CXX_COMPILER_LAUNCHER ${_wh40k_ccache_launcher})
        message(STATUS "Compiling through ccache: ${WH40K_CCACHE_PROGRAM}")
    endif()
endif()
