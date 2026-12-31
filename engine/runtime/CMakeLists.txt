# What runs a scene: the scopes in it, and the objects they have, which are given what they need and called. An edited scene has
# nothing of it.
set(RUNTIME_HEADERS
    include/crimson/runtime/all.hpp
    include/crimson/runtime/behaviour.hpp
    include/crimson/runtime/callbacks.hpp
    include/crimson/runtime/container.hpp
    include/crimson/runtime/device_input.hpp
    include/crimson/runtime/event.hpp
    include/crimson/runtime/frame_part.hpp
    include/crimson/runtime/game.hpp
    include/crimson/runtime/game_scene.hpp
    include/crimson/runtime/input.hpp
    include/crimson/runtime/message.hpp
    include/crimson/runtime/query.hpp
    include/crimson/runtime/reactive.hpp
    include/crimson/runtime/scope.hpp
    include/crimson/runtime/spawner.hpp
    include/crimson/runtime/time.hpp
)

set(RUNTIME_SOURCES
    src/callbacks.cpp
    src/container.cpp
    src/device_input.cpp
    src/game.cpp
    src/game_scene.cpp
    src/live_objects.cpp
    src/live_objects.hpp
    src/scene_spawner.hpp
    src/scope_tree.cpp
    src/scope_tree.hpp
)

add_library(crimson_runtime STATIC ${RUNTIME_HEADERS} ${RUNTIME_SOURCES})
add_library(crimson::runtime ALIAS crimson_runtime)

target_include_directories(crimson_runtime PUBLIC include PRIVATE src)

target_link_libraries(crimson_runtime PUBLIC crimson::scene)

crimson_precompile_headers(crimson_runtime ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
