# The Physics that Jolt simulates. Only the sources here see Jolt's headers, which nothing in include/ has.
set(PHYSICS_JOLT_HEADERS
    include/crimson/physics_jolt/hull_edges.hpp
    include/crimson/physics_jolt/jolt_physics.hpp
)

set(PHYSICS_JOLT_SOURCES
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
    src/physics_world.cpp
    src/physics_world.hpp
    src/queries.cpp
)

add_library(crimson_physics_jolt STATIC ${PHYSICS_JOLT_HEADERS} ${PHYSICS_JOLT_SOURCES})
add_library(crimson::physics_jolt ALIAS crimson_physics_jolt)

target_include_directories(crimson_physics_jolt PUBLIC include PRIVATE src)

target_link_libraries(crimson_physics_jolt
    PUBLIC
        crimson::physics
    PRIVATE
        Jolt
)

crimson_precompile_headers(crimson_physics_jolt ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
