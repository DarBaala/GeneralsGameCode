# miniaudio 0.11.26, vendored with one change of ours (see README.md). Compiled as C on its own, without the game's forced
# includes.
add_library(deps_miniaudio STATIC)

target_sources(deps_miniaudio PRIVATE
    miniaudio.c
    miniaudio.h
)

target_include_directories(deps_miniaudio PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# Test builds can make Windows fail inside of a call of the output (-audioTestFault).
if(RTS_BUILD_OPTION_NETWORK_SIMULATION)
    target_compile_definitions(deps_miniaudio PUBLIC MA_TEST_FAULT=1)
endif()
