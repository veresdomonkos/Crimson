# What runs a scene: the scopes in it, and the systems that run in them. An edited scene has nothing of it.
set(RUNTIME_HEADERS
    include/crimson/runtime/change_tracker.hpp
    include/crimson/runtime/changes.hpp
    include/crimson/runtime/events.hpp
    include/crimson/runtime/game.hpp
    include/crimson/runtime/game_scene.hpp
    include/crimson/runtime/input.hpp
    include/crimson/runtime/input_service.hpp
    include/crimson/runtime/next/all.hpp
    include/crimson/runtime/next/behaviour.hpp
    include/crimson/runtime/next/callbacks.hpp
    include/crimson/runtime/next/container.hpp
    include/crimson/runtime/next/event.hpp
    include/crimson/runtime/next/game.hpp
    include/crimson/runtime/next/message.hpp
    include/crimson/runtime/next/query.hpp
    include/crimson/runtime/next/reactive.hpp
    include/crimson/runtime/next/scope.hpp
    include/crimson/runtime/next/spawner.hpp
    include/crimson/runtime/next/stepped.hpp
    include/crimson/runtime/scene_part.hpp
    include/crimson/runtime/scope.hpp
    include/crimson/runtime/system.hpp
    include/crimson/runtime/system_registry.hpp
    include/crimson/runtime/system_run.hpp
    include/crimson/runtime/time.hpp
)

set(RUNTIME_SOURCES
    src/change_tracker.cpp
    src/game.cpp
    src/game_scene.cpp
    src/input_service.cpp
    src/next/callbacks.cpp
    src/next/container.cpp
    src/next/game.cpp
    src/next/live_objects.cpp
    src/next/live_objects.hpp
    src/next/scene_spawner.hpp
    src/next/scope_tree.cpp
    src/next/scope_tree.hpp
    src/scene_part.cpp
    src/scope.cpp
    src/scope_tree.cpp
    src/scope_tree.hpp
    src/system_registry.cpp
)

add_library(crimson_runtime STATIC ${RUNTIME_HEADERS} ${RUNTIME_SOURCES})
add_library(crimson::runtime ALIAS crimson_runtime)

target_include_directories(crimson_runtime PUBLIC include PRIVATE src)

target_link_libraries(crimson_runtime PUBLIC crimson::scene)

crimson_precompile_headers(crimson_runtime ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
