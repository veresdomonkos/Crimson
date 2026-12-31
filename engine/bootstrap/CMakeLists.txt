# The whole engine put together: all of its types, and a game with everything that the engine gives one
set(BOOTSTRAP_HEADERS
    include/crimson/bootstrap/engine.hpp
)

set(BOOTSTRAP_SOURCES
    src/engine.cpp
)

add_library(crimson_bootstrap STATIC ${BOOTSTRAP_HEADERS} ${BOOTSTRAP_SOURCES})
add_library(crimson::bootstrap ALIAS crimson_bootstrap)

target_include_directories(crimson_bootstrap PUBLIC include)

target_link_libraries(crimson_bootstrap
    PUBLIC
        crimson::physics
    PRIVATE
        crimson::physics_jolt
)

crimson_precompile_headers(crimson_bootstrap ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
