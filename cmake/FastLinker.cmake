# lld for GCC and Clang builds (2026-12-24). GNU ld runs out of memory linking the Debug test programs in a 15 GB cloud
# container (wh40k_ai_tests alone reads about 13 GB of objects: the engine's templates with full debug info); lld links
# the same program in under half a minute. Used only when the compiler accepts -fuse-ld=lld; WH40K_LLD=OFF keeps the
# default linker. MSVC is unaffected.

option(WH40K_LLD "Link with lld when the compiler supports it (GCC and Clang)" ON)

if(WH40K_LLD AND NOT MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    include(CheckLinkerFlag)
    check_linker_flag(CXX "-fuse-ld=lld" WH40K_HAS_LLD)
    if(WH40K_HAS_LLD)
        add_link_options(-fuse-ld=lld)
        message(STATUS "Linking with lld")
    endif()
endif()
