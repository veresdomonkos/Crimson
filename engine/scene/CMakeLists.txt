# Scenes, entities and projects, and the scene and glTF assets.. It depends on the assets.
set(SCENE_HEADERS
    include/crimson/scene/behaviour_builder.hpp
    include/crimson/scene/component_builder.hpp
    include/crimson/scene/component_id.hpp
    include/crimson/scene/component_types.hpp
    include/crimson/scene/components.hpp
    include/crimson/scene/derived_component_updater.hpp
    include/crimson/scene/derived_components.hpp
    include/crimson/scene/entity.hpp
    include/crimson/scene/entity_copy.hpp
    include/crimson/scene/entity_fields.hpp
    include/crimson/scene/entity_object.hpp

    include/crimson/scene/native_types.hpp

    include/crimson/scene/project/input_actions.hpp
    include/crimson/scene/project/physics_settings.hpp
    include/crimson/scene/project/project.hpp
    include/crimson/scene/project/project_runtime.hpp
    include/crimson/scene/project/project_settings.hpp
    include/crimson/scene/project/shader_includes.hpp

    include/crimson/scene/scene.hpp
    include/crimson/scene/scene_asset.hpp
    include/crimson/scene/scene_camera.hpp
    include/crimson/scene/scene_entities.hpp
    include/crimson/scene/scene_file.hpp
    include/crimson/scene/scene_fragment.hpp
    include/crimson/scene/scene_instances.hpp
    include/crimson/scene/scene_renderer.hpp
    include/crimson/scene/scene_targets.hpp
    include/crimson/scene/tone_mapper.hpp
)

set(SCENE_SOURCES
    src/component_types.cpp
    src/derived_component_updater.cpp
    src/entity_copy.cpp
    src/entity_fields.cpp
    src/entity_object.cpp
    src/gltf_importer.cpp
    src/gltf_materials.cpp
    src/gltf_materials.hpp
    src/native_components.cpp
    src/native_types.cpp

    src/project/input_actions.cpp
    src/project/physics_settings.cpp
    src/project/project.cpp
    src/project/project_runtime.cpp
    src/project/project_settings.cpp
    src/project/shader_includes.cpp

    src/scene.cpp
    src/scene_asset.cpp
    src/scene_camera.cpp
    src/scene_entities.cpp
    src/scene_file.cpp
    src/scene_fragment.cpp
    src/scene_instances.cpp
    src/scene_internal.hpp
    src/scene_renderer.cpp
    src/scene_targets.cpp
    src/scene_upgrades.cpp
    src/scene_upgrades.hpp
)

add_library(crimson_scene STATIC ${SCENE_HEADERS} ${SCENE_SOURCES})
add_library(crimson::scene ALIAS crimson_scene)

target_include_directories(crimson_scene PUBLIC include PRIVATE src)

target_link_libraries(crimson_scene
    PUBLIC
        crimson::assets
    PRIVATE
        cgltf
)

crimson_precompile_headers(crimson_scene ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
