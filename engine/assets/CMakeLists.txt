# Assets: ids, the database, import and its cache, loading, and the assets on the GPU.. It depends on the types and the renderer.
set(ASSETS_HEADERS
    include/crimson/assets/asset_builder.hpp
    include/crimson/assets/asset_database.hpp
    include/crimson/assets/asset_fields.hpp
    include/crimson/assets/asset_id.hpp
    include/crimson/assets/asset_manager.hpp
    include/crimson/assets/asset_references.hpp
    include/crimson/assets/asset_store.hpp
    include/crimson/assets/asset_types.hpp

    include/crimson/assets/gpu/gpu_assets.hpp
    include/crimson/assets/gpu/gpu_traits.hpp
    include/crimson/assets/gpu/material_upload.hpp
    include/crimson/assets/gpu/texture_upload.hpp

    include/crimson/assets/import/binary_io.hpp
    include/crimson/assets/import/imported_materials.hpp
    include/crimson/assets/import/mesh_building.hpp
    include/crimson/assets/import/mesh_tangents.hpp
    include/crimson/assets/import/texture_decoding.hpp

    include/crimson/assets/import_cache.hpp
    include/crimson/assets/import_source.hpp
    include/crimson/assets/material.hpp
    include/crimson/assets/mesh.hpp
    include/crimson/assets/meta_file.hpp
    include/crimson/assets/physics_material.hpp
    include/crimson/assets/shader.hpp
    include/crimson/assets/texture.hpp
    include/crimson/assets/value_json.hpp
)

set(ASSETS_SOURCES
    src/asset_database.cpp
    src/asset_fields.cpp
    src/asset_manager.cpp
    src/asset_references.cpp
    src/engine_renames.hpp
    src/file_upgrades.cpp
    src/file_upgrades.hpp

    src/gpu/gpu_assets.cpp
    src/gpu/gpu_traits.cpp
    src/gpu/material_upload.cpp
    src/gpu/texture_upload.cpp

    src/import_cache.cpp
    src/import_source.cpp
    src/imported_materials.cpp
    src/material.cpp
    src/mesh.cpp
    src/mesh_building.cpp
    src/mesh_tangents.cpp
    src/meta_file.cpp
    src/mtl_materials.cpp
    src/mtl_materials.hpp
    src/physics_material.cpp
    src/shader.cpp
    src/shader_cache_format.cpp
    src/shader_cache_format.hpp
    src/texture.cpp
    src/texture_decoding.cpp
    src/value_json.cpp
)

add_library(crimson_assets STATIC ${ASSETS_HEADERS} ${ASSETS_SOURCES})
add_library(crimson::assets ALIAS crimson_assets)

target_include_directories(crimson_assets PUBLIC include PRIVATE src)

target_link_libraries(crimson_assets
    PUBLIC
        crimson::reflection
        crimson::renderer
        nlohmann_json::nlohmann_json
        EnTT::EnTT
    PRIVATE
        stb_image
        tinyobjloader
        mikktspace
        cgltf
)

crimson_precompile_headers(crimson_assets ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
