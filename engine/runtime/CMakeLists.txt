# What runs a scene: the changes of its components, for each who asks. The editor doesn't need it to edit one.
set(RUNTIME_HEADERS
    include/crimson/runtime/changes.hpp
)

set(RUNTIME_SOURCES
    src/changes.cpp
)

add_library(crimson_runtime STATIC ${RUNTIME_HEADERS} ${RUNTIME_SOURCES})
add_library(crimson::runtime ALIAS crimson_runtime)

target_include_directories(crimson_runtime PUBLIC include PRIVATE src)

target_link_libraries(crimson_runtime PUBLIC crimson::scene)

crimson_precompile_headers(crimson_runtime ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
