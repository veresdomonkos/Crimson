find_package(Vulkan REQUIRED)

set(ENGINE_PUBLIC_HEADERS
    core/include/crimson/core/color.hpp
    core/include/crimson/core/core.hpp
    core/include/crimson/core/embedded_resource.hpp
    core/include/crimson/core/enum_names.hpp
    core/include/crimson/core/events.hpp
    core/include/crimson/core/file_read.hpp
    core/include/crimson/core/file_write.hpp
    core/include/crimson/core/hash.hpp
    core/include/crimson/core/input.hpp
    core/include/crimson/core/keys.hpp
    core/include/crimson/core/log.hpp
    core/include/crimson/core/profiler.hpp
    core/include/crimson/core/window.hpp

    backends/include/crimson/backends/display.hpp

    renderer/include/crimson/renderer/graphics_api.hpp
    renderer/include/crimson/renderer/graphics_backend.hpp
    renderer/include/crimson/renderer/graphics_device.hpp

    renderer/include/crimson/renderer/buffer_layout.hpp
    renderer/include/crimson/renderer/buffers.hpp
    renderer/include/crimson/renderer/camera_data.hpp
    renderer/include/crimson/renderer/core.hpp
    renderer/include/crimson/renderer/draw_state.hpp
    renderer/include/crimson/renderer/draw_sort.hpp
    renderer/include/crimson/renderer/frame_gpu_data.hpp
    renderer/include/crimson/renderer/frame_recorder.hpp
    renderer/include/crimson/renderer/frame_table.hpp
    renderer/include/crimson/renderer/frame_validation.hpp
    renderer/include/crimson/renderer/gpu_mesh.hpp
    renderer/include/crimson/renderer/handle_registry.hpp
    renderer/include/crimson/renderer/light.hpp
    renderer/include/crimson/renderer/material_properties.hpp
    renderer/include/crimson/renderer/material_settings.hpp
    renderer/include/crimson/renderer/mesh.hpp
    renderer/include/crimson/renderer/property_id.hpp
    renderer/include/crimson/renderer/render_stats.hpp
    renderer/include/crimson/renderer/renderer.hpp
    renderer/include/crimson/renderer/resource_handles.hpp
    renderer/include/crimson/renderer/resource_manager.hpp
    renderer/include/crimson/renderer/resource_manager_base.hpp
    renderer/include/crimson/renderer/resource_tags.hpp
    renderer/include/crimson/renderer/shader_compiler.hpp
    renderer/include/crimson/renderer/shader_interface.hpp
    renderer/include/crimson/renderer/shader_property_info.hpp
    renderer/include/crimson/renderer/shader_variant.hpp
    renderer/include/crimson/renderer/shadow_atlas.hpp
    renderer/include/crimson/renderer/texture.hpp

    assets/include/crimson/assets/asset_database.hpp
    assets/include/crimson/assets/asset_id.hpp
    assets/include/crimson/assets/asset_manager.hpp
    assets/include/crimson/assets/asset_references.hpp
    assets/include/crimson/assets/asset_store.hpp
    assets/include/crimson/assets/asset_types.hpp
    assets/include/crimson/assets/material.hpp
    assets/include/crimson/assets/mesh.hpp
    scene/include/crimson/scene/scene_asset.hpp
    assets/include/crimson/assets/shader.hpp
    assets/include/crimson/assets/texture.hpp
    types/include/crimson/types/field_builder.hpp
    types/include/crimson/types/field_info.hpp
    types/include/crimson/types/field_traits.hpp
    assets/include/crimson/assets/import_cache.hpp
    assets/include/crimson/assets/import_source.hpp
    assets/include/crimson/assets/meta_file.hpp

    assets/include/crimson/assets/gpu/gpu_assets.hpp
    assets/include/crimson/assets/gpu/texture_upload.hpp

    scene/include/crimson/scene/component_types.hpp
    scene/include/crimson/scene/components.hpp
    scene/include/crimson/scene/entity.hpp
    scene/include/crimson/scene/entity_copy.hpp
    scene/include/crimson/scene/entity_id.hpp
    scene/include/crimson/scene/scene.hpp
    scene/include/crimson/scene/scene_camera.hpp
    scene/include/crimson/scene/scene_entities.hpp
    scene/include/crimson/scene/scene_file.hpp
    scene/include/crimson/scene/scene_fragment.hpp
    scene/include/crimson/scene/scene_instances.hpp
    scene/include/crimson/scene/scene_renderer.hpp
    scene/include/crimson/scene/tone_mapper.hpp

    scene/include/crimson/scene/project/project.hpp
    scene/include/crimson/scene/project/project_runtime.hpp
    scene/include/crimson/scene/project/project_settings.hpp
    scene/include/crimson/scene/project/shader_includes.hpp

    types/include/crimson/types/type_builder.hpp
    types/include/crimson/types/type_registry.hpp
)

set(ENGINE_SOURCES
    assets/src/asset_database.cpp
    assets/src/asset_id.cpp
    assets/src/asset_manager.cpp
    assets/src/asset_references.cpp
    assets/src/material.cpp
    assets/src/mesh.cpp
    scene/src/scene_asset.cpp
    assets/src/shader.cpp
    assets/src/texture.cpp
    assets/src/binary_io.hpp
    assets/src/engine_renames.hpp
    types/src/field_traits.cpp
    scene/src/gltf_materials.cpp
    scene/src/gltf_materials.hpp
    assets/src/import_cache.cpp
    assets/src/import_source.cpp
    assets/src/imported_materials.cpp
    assets/src/imported_materials.hpp
    scene/src/gltf_importer.cpp
    assets/src/mesh_building.cpp
    assets/src/mesh_building.hpp
    assets/src/mesh_tangents.cpp
    assets/src/mesh_tangents.hpp
    assets/src/shader_cache_format.cpp
    assets/src/shader_cache_format.hpp
    assets/src/texture_decoding.cpp
    assets/src/texture_decoding.hpp
    assets/src/meta_file.cpp
    assets/src/mtl_materials.cpp
    assets/src/mtl_materials.hpp

    core/src/file_read.cpp
    core/src/file_write.cpp
    core/src/input.cpp
    core/src/log.cpp
    core/src/sha1.cpp
    core/include/crimson/core/sha1.hpp

    assets/src/gpu/gpu_assets.cpp
    assets/src/gpu/texture_upload.cpp

    backends/src/display.cpp

    core/src/cursor_tracker.cpp
    core/include/crimson/core/cursor_tracker.hpp
    core/include/crimson/core/os/files.hpp
    backends/src/window_graphics.hpp

    backends/src/glfw/glfw_input.cpp
    backends/src/glfw/glfw_input.hpp
    backends/src/glfw/glfw_window.cpp
    backends/src/glfw/glfw_window.hpp

    backends/src/opengl/opengl_device.cpp
    backends/src/opengl/opengl_device.hpp
    backends/src/opengl/opengl_renderer.cpp
    backends/src/opengl/opengl_renderer.hpp
    backends/src/opengl/opengl_resource_manager.cpp
    backends/src/opengl/opengl_resource_manager.hpp
    backends/src/opengl/opengl_resources.hpp
    backends/src/opengl/opengl_state_cache.hpp
    backends/src/opengl/spirv_to_glsl.cpp
    backends/src/opengl/spirv_to_glsl.hpp
    backends/src/opengl/utils.hpp
    backends/src/opengl/vertex_array_cache.hpp

    backends/src/vulkan/utils.hpp
    backends/src/vulkan/vulkan_allocator.cpp
    backends/src/vulkan/vulkan_allocator.hpp
    backends/src/vulkan/vulkan_device.cpp
    backends/src/vulkan/vulkan_device.hpp
    backends/src/vulkan/vulkan_include.hpp
    backends/src/vulkan/vulkan_pipeline_cache.hpp
    backends/src/vulkan/vulkan_renderer.cpp
    backends/src/vulkan/vulkan_renderer.hpp
    backends/src/vulkan/vulkan_resource_manager.cpp
    backends/src/vulkan/vulkan_resource_manager.hpp
    backends/src/vulkan/vulkan_resources.hpp

    scene/src/project/project.cpp
    scene/src/project/project_runtime.cpp
    scene/src/project/project_settings.cpp
    scene/src/project/shader_includes.cpp

    renderer/include/crimson/renderer/draw_material.hpp
    renderer/include/crimson/renderer/update_validation.hpp

    scene/src/component_types.cpp
    scene/src/entity_copy.cpp
    scene/src/native_components.cpp
    scene/src/scene.cpp
    scene/src/scene_camera.cpp
    scene/src/scene_entities.cpp
    scene/src/scene_file.cpp
    scene/src/scene_fragment.cpp
    scene/src/scene_instances.cpp
    scene/src/scene_renderer.cpp

    renderer/src/hlsl_compiler.cpp
    renderer/src/shader_annotations.cpp
    renderer/src/shader_reflection.cpp
    renderer/include/crimson/renderer/shader_reflection.hpp

    types/src/native_types.cpp
    types/src/native_types.hpp
    types/src/type_registry.cpp
)

add_library(Engine STATIC ${ENGINE_PUBLIC_HEADERS} ${ENGINE_SOURCES})

target_compile_features(Engine PUBLIC cxx_std_23)
target_include_directories(Engine
    PUBLIC
        core/include
        renderer/include
        backends/include
        types/include
        assets/include
        scene/include
    PRIVATE
        core/src
        renderer/src
        backends/src
        types/src
        assets/src
        scene/src
)

if(MINGW)
    target_compile_options(Engine PRIVATE -Wa,-mbig-obj)
endif()

# windows.h without the min and max macros and the rarely used APIs, for every file that includes it, here and in
# what uses the engine
if(WIN32)
    target_compile_definitions(Engine PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_sources(Engine PRIVATE core/src/os/windows/windows_files.cpp)
else()
    target_sources(Engine PRIVATE core/src/os/posix/posix_files.cpp)
endif()

# The OS handle of the GLFW window, from the one file for the platform
if(WIN32)
    target_sources(Engine PRIVATE backends/src/glfw/glfw_os_handle_win32.cpp)
elseif(APPLE)
    target_sources(Engine PRIVATE backends/src/glfw/glfw_os_handle_cocoa.cpp)
else()
    target_sources(Engine PRIVATE backends/src/glfw/glfw_os_handle_x11.cpp)
endif()

# Each library's resources; the apps embed them into one table
set(CRIMSON_ENGINE_RESOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/resources
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/resources
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/resources
    PARENT_SCOPE)

# Every engine file gets the Vulkan headers too. That was measured at about 5% more compile time than a separate
# precompiled header for the backend, which isn't worth a second target.
crimson_precompile_headers(Engine ${CRIMSON_PRECOMPILED_ENGINE_DEPS} backends/src/vulkan/vulkan_include.hpp)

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
