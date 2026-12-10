# M135 (D-137): wh40k_datasheet_check, the engine's verdict on datasheet files for tools/fetch_bsdata.py --all's
# coverage report (docs/dev/coverage/datasheets.md).
add_executable(wh40k_datasheet_check datasheet_check.cpp)
target_link_libraries(wh40k_datasheet_check PRIVATE wh40k_core)
if(MSVC)
    target_compile_options(wh40k_datasheet_check PRIVATE /W4 /WX /permissive- /utf-8 /bigobj)
else()
    target_compile_options(wh40k_datasheet_check PRIVATE -Wall -Wextra -Wpedantic -Wshadow=local -Werror)
endif()
