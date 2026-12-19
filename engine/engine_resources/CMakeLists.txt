# The engine libraries' resource folders, embedded once into one table that the programs pass down to what reads it
add_library(crimson_engine_resources STATIC include/crimson/engine_resources/engine_resources.hpp)
add_library(crimson::engine_resources ALIAS crimson_engine_resources)

target_include_directories(crimson_engine_resources PUBLIC include)

crimson_embed_resources(crimson_engine_resources
    DIRECTORY
        ${PROJECT_SOURCE_DIR}/engine/renderer/resources
        ${PROJECT_SOURCE_DIR}/engine/assets/resources
        ${PROJECT_SOURCE_DIR}/engine/scene/resources
    NAMESPACE crimson
    FUNCTION GetEngineResources
)

target_link_libraries(crimson_engine_resources PUBLIC crimson::core)
