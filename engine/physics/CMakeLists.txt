# Rigid bodies and colliders, simulated by Jolt. Only the sources here see Jolt's headers, which nothing in include/ has.
set(PHYSICS_HEADERS
    include/crimson/physics/hull_edges.hpp
    include/crimson/physics/jolt_physics.hpp
    include/crimson/physics/physics.hpp
    include/crimson/physics/physics_types.hpp
)

set(PHYSICS_SOURCES
    src/body.cpp
    src/body.hpp
    src/body_pose.cpp
    src/body_pose.hpp
    src/change_reader.hpp
    src/collider_shapes.cpp
    src/collider_shapes.hpp
    src/contacts.cpp
    src/contacts.hpp
    src/entity_name.hpp
    src/jolt_convert.hpp
    src/jolt_physics.cpp
    src/jolt_runtime.cpp
    src/jolt_runtime.hpp
    src/physics_layers.cpp
    src/physics_layers.hpp
    src/physics_types.cpp
    src/physics_world.cpp
    src/physics_world.hpp
    src/queries.cpp
)

add_library(crimson_physics STATIC ${PHYSICS_HEADERS} ${PHYSICS_SOURCES})
add_library(crimson::physics ALIAS crimson_physics)

target_include_directories(crimson_physics PUBLIC include PRIVATE src)

target_link_libraries(crimson_physics
    PUBLIC
        crimson::runtime
    PRIVATE
        Jolt
)

crimson_precompile_headers(crimson_physics ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
