# Assets: ids, the database, import and its cache, loading, and the assets on the GPU. Part of crimson_scene (engine/CMakeLists.txt).
set(ASSETS_HEADERS
    include/crimson/assets/asset_database.hpp
    include/crimson/assets/asset_id.hpp
    include/crimson/assets/asset_manager.hpp
    include/crimson/assets/asset_references.hpp
    include/crimson/assets/asset_store.hpp
    include/crimson/assets/asset_types.hpp

    include/crimson/assets/gpu/gpu_assets.hpp
    include/crimson/assets/gpu/texture_upload.hpp

    include/crimson/assets/import_cache.hpp
    include/crimson/assets/import_source.hpp
    include/crimson/assets/material.hpp
    include/crimson/assets/mesh.hpp
    include/crimson/assets/meta_file.hpp
    include/crimson/assets/shader.hpp
    include/crimson/assets/texture.hpp
)

set(ASSETS_SOURCES
    src/asset_database.cpp
    src/asset_id.cpp
    src/asset_manager.cpp
    src/asset_references.cpp
    src/binary_io.hpp
    src/engine_renames.hpp

    src/gpu/gpu_assets.cpp
    src/gpu/texture_upload.cpp

    src/import_cache.cpp
    src/import_source.cpp
    src/imported_materials.cpp
    src/imported_materials.hpp
    src/material.cpp
    src/mesh.cpp
    src/mesh_building.cpp
    src/mesh_building.hpp
    src/mesh_tangents.cpp
    src/mesh_tangents.hpp
    src/meta_file.cpp
    src/mtl_materials.cpp
    src/mtl_materials.hpp
    src/shader.cpp
    src/shader_cache_format.cpp
    src/shader_cache_format.hpp
    src/texture.cpp
    src/texture_decoding.cpp
    src/texture_decoding.hpp
)

target_sources(crimson_scene PRIVATE ${ASSETS_HEADERS} ${ASSETS_SOURCES})
target_include_directories(crimson_scene PUBLIC include PRIVATE src)

target_link_libraries(crimson_scene
    PUBLIC
        crimson::renderer
        nlohmann_json::nlohmann_json
        EnTT::EnTT
    PRIVATE
        stb_image
        tinyobjloader
        mikktspace
        cgltf
)
