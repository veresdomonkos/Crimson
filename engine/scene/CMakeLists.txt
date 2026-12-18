# Scenes, entities and projects, and the scene and glTF assets. Part of crimson_scene (engine/CMakeLists.txt).
set(SCENE_HEADERS
    include/crimson/scene/component_types.hpp
    include/crimson/scene/components.hpp
    include/crimson/scene/entity.hpp
    include/crimson/scene/entity_copy.hpp
    include/crimson/scene/entity_id.hpp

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
    include/crimson/scene/tone_mapper.hpp
)

set(SCENE_SOURCES
    src/component_types.cpp
    src/entity_copy.cpp
    src/gltf_importer.cpp
    src/gltf_materials.cpp
    src/gltf_materials.hpp
    src/native_components.cpp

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
    src/scene_renderer.cpp
)

target_sources(crimson_scene PRIVATE ${SCENE_HEADERS} ${SCENE_SOURCES})
target_include_directories(crimson_scene PUBLIC include PRIVATE src)
