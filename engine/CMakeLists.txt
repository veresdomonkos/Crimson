find_package(Vulkan REQUIRED)

set(ENGINE_PUBLIC_HEADERS
    include/crimson/core/color.hpp
    include/crimson/core/core.hpp
    include/crimson/core/embedded_resource.hpp
    include/crimson/core/engine_resources.hpp
    include/crimson/core/enum_names.hpp
    include/crimson/core/events.hpp
    include/crimson/core/file_read.hpp
    include/crimson/core/file_write.hpp
    include/crimson/core/hash.hpp
    include/crimson/core/input.hpp
    include/crimson/core/keys.hpp
    include/crimson/core/log.hpp
    include/crimson/core/profiler.hpp
    include/crimson/core/window.hpp

    include/crimson/graphics/graphics_api.hpp
    include/crimson/graphics/graphics_backend.hpp
    include/crimson/graphics/graphics_device.hpp

    include/crimson/renderer/buffer_layout.hpp
    include/crimson/renderer/buffers.hpp
    include/crimson/renderer/camera_data.hpp
    include/crimson/renderer/core.hpp
    include/crimson/renderer/draw_state.hpp
    include/crimson/renderer/draw_sort.hpp
    include/crimson/renderer/frame_gpu_data.hpp
    include/crimson/renderer/frame_recorder.hpp
    include/crimson/renderer/frame_table.hpp
    include/crimson/renderer/frame_validation.hpp
    include/crimson/renderer/gpu_mesh.hpp
    include/crimson/renderer/handle_registry.hpp
    include/crimson/renderer/light.hpp
    include/crimson/renderer/material_properties.hpp
    include/crimson/renderer/material_settings.hpp
    include/crimson/renderer/mesh.hpp
    include/crimson/renderer/property_id.hpp
    include/crimson/renderer/render_stats.hpp
    include/crimson/renderer/renderer.hpp
    include/crimson/renderer/resource_handles.hpp
    include/crimson/renderer/resource_manager.hpp
    include/crimson/renderer/resource_manager_base.hpp
    include/crimson/renderer/resource_tags.hpp
    include/crimson/renderer/shader_compiler.hpp
    include/crimson/renderer/shader_interface.hpp
    include/crimson/renderer/shader_property_info.hpp
    include/crimson/renderer/shader_variant.hpp
    include/crimson/renderer/shadow_atlas.hpp
    include/crimson/renderer/texture.hpp

    include/crimson/asset_manager/asset_database.hpp
    include/crimson/asset_manager/asset_id.hpp
    include/crimson/asset_manager/asset_manager.hpp
    include/crimson/asset_manager/asset_references.hpp
    include/crimson/asset_manager/asset_store.hpp
    include/crimson/asset_manager/asset_types.hpp
    include/crimson/asset_manager/assets/material.hpp
    include/crimson/asset_manager/assets/mesh.hpp
    include/crimson/asset_manager/assets/scene.hpp
    include/crimson/asset_manager/assets/shader.hpp
    include/crimson/asset_manager/assets/texture.hpp
    include/crimson/asset_manager/field_builder.hpp
    include/crimson/asset_manager/field_info.hpp
    include/crimson/asset_manager/field_traits.hpp
    include/crimson/asset_manager/import_cache.hpp
    include/crimson/asset_manager/import_source.hpp
    include/crimson/asset_manager/meta_file.hpp

    include/crimson/gpu_assets/gpu_assets.hpp
    include/crimson/gpu_assets/texture_upload.hpp

    include/crimson/scene/component_types.hpp
    include/crimson/scene/components.hpp
    include/crimson/scene/entity.hpp
    include/crimson/scene/entity_copy.hpp
    include/crimson/scene/entity_id.hpp
    include/crimson/scene/scene.hpp
    include/crimson/scene/scene_camera.hpp
    include/crimson/scene/scene_entities.hpp
    include/crimson/scene/scene_file.hpp
    include/crimson/scene/scene_fragment.hpp
    include/crimson/scene/scene_instances.hpp
    include/crimson/scene/scene_renderer.hpp
    include/crimson/scene/tone_mapper.hpp

    include/crimson/project/project.hpp
    include/crimson/project/project_runtime.hpp
    include/crimson/project/project_settings.hpp
    include/crimson/project/shader_includes.hpp

    include/crimson/types/type_builder.hpp
    include/crimson/types/type_registry.hpp
)

set(ENGINE_SOURCES
    src/asset_manager/asset_database.cpp
    src/asset_manager/asset_id.cpp
    src/asset_manager/asset_manager.cpp
    src/asset_manager/asset_references.cpp
    src/asset_manager/assets/material.cpp
    src/asset_manager/assets/mesh.cpp
    src/asset_manager/assets/scene.cpp
    src/asset_manager/assets/shader.cpp
    src/asset_manager/assets/texture.cpp
    src/asset_manager/binary_io.hpp
    src/asset_manager/engine_renames.hpp
    src/asset_manager/field_traits.cpp
    src/asset_manager/gltf_materials.cpp
    src/asset_manager/gltf_materials.hpp
    src/asset_manager/import_cache.cpp
    src/asset_manager/import_source.cpp
    src/asset_manager/imported_materials.cpp
    src/asset_manager/imported_materials.hpp
    src/asset_manager/importers/gltf_importer.cpp
    src/asset_manager/importers/mesh_building.cpp
    src/asset_manager/importers/mesh_building.hpp
    src/asset_manager/importers/mesh_tangents.cpp
    src/asset_manager/importers/mesh_tangents.hpp
    src/asset_manager/importers/shader_cache_format.cpp
    src/asset_manager/importers/shader_cache_format.hpp
    src/asset_manager/importers/texture_decoding.cpp
    src/asset_manager/importers/texture_decoding.hpp
    src/asset_manager/meta_file.cpp
    src/asset_manager/mtl_materials.cpp
    src/asset_manager/mtl_materials.hpp

    src/core/file_read.cpp
    src/core/file_write.cpp
    src/core/input.cpp
    src/core/log.cpp
    src/core/sha1.cpp
    src/core/sha1.hpp

    src/gpu_assets/gpu_assets.cpp
    src/gpu_assets/texture_upload.cpp

    src/graphics/create_graphics_backend.hpp
    src/graphics/graphics_backend.cpp

    src/platform/cursor_tracker.cpp
    src/platform/cursor_tracker.hpp
    src/platform/files.hpp
    src/platform/window_graphics.hpp

    src/platform/glfw/glfw_input.cpp
    src/platform/glfw/glfw_input.hpp
    src/platform/glfw/glfw_window.cpp
    src/platform/glfw/glfw_window.hpp

    src/platform/opengl/opengl_device.cpp
    src/platform/opengl/opengl_device.hpp
    src/platform/opengl/opengl_renderer.cpp
    src/platform/opengl/opengl_renderer.hpp
    src/platform/opengl/opengl_resource_manager.cpp
    src/platform/opengl/opengl_resource_manager.hpp
    src/platform/opengl/opengl_resources.hpp
    src/platform/opengl/opengl_state_cache.hpp
    src/platform/opengl/spirv_to_glsl.cpp
    src/platform/opengl/spirv_to_glsl.hpp
    src/platform/opengl/utils.hpp
    src/platform/opengl/vertex_array_cache.hpp

    src/platform/vulkan/utils.hpp
    src/platform/vulkan/vulkan_allocator.cpp
    src/platform/vulkan/vulkan_allocator.hpp
    src/platform/vulkan/vulkan_device.cpp
    src/platform/vulkan/vulkan_device.hpp
    src/platform/vulkan/vulkan_include.hpp
    src/platform/vulkan/vulkan_pipeline_cache.hpp
    src/platform/vulkan/vulkan_renderer.cpp
    src/platform/vulkan/vulkan_renderer.hpp
    src/platform/vulkan/vulkan_resource_manager.cpp
    src/platform/vulkan/vulkan_resource_manager.hpp
    src/platform/vulkan/vulkan_resources.hpp

    src/project/project.cpp
    src/project/project_runtime.cpp
    src/project/project_settings.cpp
    src/project/shader_includes.cpp

    src/renderer/draw_material.hpp
    src/renderer/update_validation.hpp

    src/scene/component_types.cpp
    src/scene/entity_copy.cpp
    src/scene/native_components.cpp
    src/scene/scene.cpp
    src/scene/scene_camera.cpp
    src/scene/scene_entities.cpp
    src/scene/scene_file.cpp
    src/scene/scene_fragment.cpp
    src/scene/scene_instances.cpp
    src/scene/scene_renderer.cpp

    src/shader/hlsl_compiler.cpp
    src/shader/shader_annotations.cpp
    src/shader/shader_reflection.cpp
    src/shader/shader_reflection.hpp

    src/types/native_types.cpp
    src/types/native_types.hpp
    src/types/type_registry.cpp
)

add_library(Engine STATIC ${ENGINE_PUBLIC_HEADERS} ${ENGINE_SOURCES})

target_compile_features(Engine PUBLIC cxx_std_23)
target_include_directories(Engine PUBLIC include PRIVATE src)

if(MINGW)
    target_compile_options(Engine PRIVATE -Wa,-mbig-obj)
endif()

# windows.h without the min and max macros and the rarely used APIs, for every file that includes it, here and in
# what uses the engine
if(WIN32)
    target_compile_definitions(Engine PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_sources(Engine PRIVATE src/platform/windows/windows_files.cpp)
else()
    target_sources(Engine PRIVATE src/platform/posix/posix_files.cpp)
endif()

# The OS handle of the GLFW window, from the one file for the platform
if(WIN32)
    target_sources(Engine PRIVATE src/platform/glfw/glfw_os_handle_win32.cpp)
elseif(APPLE)
    target_sources(Engine PRIVATE src/platform/glfw/glfw_os_handle_cocoa.cpp)
else()
    target_sources(Engine PRIVATE src/platform/glfw/glfw_os_handle_x11.cpp)
endif()

crimson_embed_resources(Engine DIRECTORY resources NAMESPACE crimson FUNCTION GetEngineResources)

# Every engine file gets the Vulkan headers too. That was measured at about 5% more compile time than a separate
# precompiled header for the backend, which isn't worth a second target.
crimson_precompile_headers(Engine ${CRIMSON_PRECOMPILED_ENGINE_DEPS} src/platform/vulkan/vulkan_include.hpp)

target_link_libraries(Engine
    PUBLIC
        glm::glm-header-only
        fmt::fmt
        nlohmann_json::nlohmann_json
        EnTT::EnTT
        Tracy::TracyClient
    PRIVATE
        glfw
        glad
        Vulkan::Vulkan
        spirv-reflect-static
        spirv-cross-glsl
        glslang::glslang
        glslang::SPIRV
        glslang::glslang-default-resource-limits
        stb_image
        tinyobjloader
        mikktspace
        cgltf
        GPUOpen::VulkanMemoryAllocator
)
