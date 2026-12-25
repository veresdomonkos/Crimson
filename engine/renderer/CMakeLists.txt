# What is drawn and how: the Renderer and GpuResourceManager interfaces, the graphics types, frames, and the shader compiler.
# It needs no GPU or window.
set(RENDERER_HEADERS
    include/crimson/renderer/buffer_layout.hpp
    include/crimson/renderer/buffers.hpp
    include/crimson/renderer/camera_data.hpp
    include/crimson/renderer/core.hpp
    include/crimson/renderer/desktop.hpp
    include/crimson/renderer/draw_material.hpp
    include/crimson/renderer/draw_sort.hpp
    include/crimson/renderer/draw_state.hpp
    include/crimson/renderer/frame_gpu_data.hpp
    include/crimson/renderer/frame_recorder.hpp
    include/crimson/renderer/frame_table.hpp
    include/crimson/renderer/frame_validation.hpp
    include/crimson/renderer/gpu_cache.hpp
    include/crimson/renderer/gpu_mesh.hpp
    include/crimson/renderer/graphics_api.hpp
    include/crimson/renderer/graphics_backend.hpp
    include/crimson/renderer/graphics_device.hpp
    include/crimson/renderer/handle_registry.hpp
    include/crimson/renderer/light.hpp
    include/crimson/renderer/material_properties.hpp
    include/crimson/renderer/material_settings.hpp
    include/crimson/renderer/mesh.hpp
    include/crimson/renderer/property_id.hpp
    include/crimson/renderer/property_warnings.hpp
    include/crimson/renderer/render_stats.hpp
    include/crimson/renderer/renderer.hpp
    include/crimson/renderer/resource_handles.hpp
    include/crimson/renderer/resource_manager.hpp
    include/crimson/renderer/resource_manager_base.hpp
    include/crimson/renderer/resource_tags.hpp
    include/crimson/renderer/shader_compiler.hpp
    include/crimson/renderer/shader_interface.hpp
    include/crimson/renderer/shader_property_info.hpp
    include/crimson/renderer/shader_reflection.hpp
    include/crimson/renderer/shader_variant.hpp
    include/crimson/renderer/shadow_atlas.hpp
    include/crimson/renderer/surface.hpp
    include/crimson/renderer/texture.hpp
    include/crimson/renderer/update_validation.hpp
)

set(RENDERER_SOURCES
    src/hlsl_compiler.cpp
    src/shader_annotations.cpp
    src/shader_reflection.cpp
)

add_library(crimson_renderer STATIC ${RENDERER_HEADERS} ${RENDERER_SOURCES})
add_library(crimson::renderer ALIAS crimson_renderer)

target_include_directories(crimson_renderer PUBLIC include PRIVATE src)

crimson_precompile_headers(crimson_renderer ${CRIMSON_PRECOMPILED_CORE_DEPS})

target_link_libraries(crimson_renderer
    PUBLIC
        crimson::core
    PRIVATE
        glslang::glslang
        glslang::SPIRV
        glslang::glslang-default-resource-limits
        spirv-reflect-static
)
