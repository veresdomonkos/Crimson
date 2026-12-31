# What runs a scene: the scopes in it, and the objects they have, which are given what they need and called. An edited scene has
# nothing of it.
set(GAME_HEADERS
    include/crimson/game/all.hpp
    include/crimson/game/behaviour.hpp
    include/crimson/game/callbacks.hpp
    include/crimson/game/running_scope.hpp
    include/crimson/game/device_input.hpp
    include/crimson/game/event.hpp
    include/crimson/game/frame_part.hpp
    include/crimson/game/game.hpp
    include/crimson/game/game_scene.hpp
    include/crimson/game/input.hpp
    include/crimson/game/message.hpp
    include/crimson/game/query.hpp
    include/crimson/game/reactive.hpp
    include/crimson/game/scope.hpp
    include/crimson/game/spawner.hpp
    include/crimson/game/time.hpp
)

set(GAME_SOURCES
    src/callbacks.cpp
    src/running_scope.cpp
    src/device_input.cpp
    src/game.cpp
    src/game_scene.cpp
    src/running_objects.cpp
    src/running_objects.hpp
    src/scene_spawner.hpp
    src/scope_tree.cpp
    src/scope_tree.hpp
)

add_library(crimson_game STATIC ${GAME_HEADERS} ${GAME_SOURCES})
add_library(crimson::game ALIAS crimson_game)

target_include_directories(crimson_game PUBLIC include PRIVATE src)

target_link_libraries(crimson_game PUBLIC crimson::scene)

crimson_precompile_headers(crimson_game ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
