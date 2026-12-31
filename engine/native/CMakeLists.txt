# The whole engine put together: all of its types, and a game with everything that the engine gives one
set(NATIVE_HEADERS
    include/crimson/native/engine.hpp
)

set(NATIVE_SOURCES
    src/engine.cpp
)

add_library(crimson_native STATIC ${NATIVE_HEADERS} ${NATIVE_SOURCES})
add_library(crimson::native ALIAS crimson_native)

target_include_directories(crimson_native PUBLIC include)

target_link_libraries(crimson_native PUBLIC crimson::physics)

crimson_precompile_headers(crimson_native ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
