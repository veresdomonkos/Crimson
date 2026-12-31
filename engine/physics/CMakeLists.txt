# Physics as a game has it: its components and materials, and the interface that moves and asks them. What simulates it is in
# physics_jolt.
set(PHYSICS_HEADERS
    include/crimson/physics/physics.hpp
    include/crimson/physics/physics_components.hpp
    include/crimson/physics/physics_material.hpp
    include/crimson/physics/physics_types.hpp
)

set(PHYSICS_SOURCES
    src/physics_components.cpp
    src/physics_material.cpp
    src/physics_types.cpp
)

add_library(crimson_physics STATIC ${PHYSICS_HEADERS} ${PHYSICS_SOURCES})
add_library(crimson::physics ALIAS crimson_physics)

target_include_directories(crimson_physics PUBLIC include)

target_link_libraries(crimson_physics PUBLIC crimson::game)

crimson_precompile_headers(crimson_physics ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
