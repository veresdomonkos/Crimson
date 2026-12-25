# The windows and the graphics APIs behind the renderer's interfaces: SDL, OpenGL and Vulkan. Only what opens a window
# links it, through backends::SDLDesktop.
find_package(Vulkan REQUIRED)

set(BACKENDS_HEADERS
    include/crimson/backends/sdl_desktop.hpp
)

set(BACKENDS_SOURCES
    src/hash_combine.hpp

    src/opengl/framebuffer_cache.hpp
    src/opengl/opengl_context.hpp
    src/opengl/opengl_device.cpp
    src/opengl/opengl_device.hpp
    src/opengl/opengl_renderer.cpp
    src/opengl/opengl_renderer.hpp
    src/opengl/opengl_resource_manager.cpp
    src/opengl/opengl_resource_manager.hpp
    src/opengl/opengl_resources.hpp
    src/opengl/opengl_state_cache.hpp
    src/opengl/spirv_to_glsl.cpp
    src/opengl/spirv_to_glsl.hpp
    src/opengl/utils.hpp
    src/opengl/vertex_array_cache.hpp

    src/sdl/sdl_desktop.cpp
    src/sdl/sdl_input.cpp
    src/sdl/sdl_input.hpp
    src/sdl/sdl_opengl_context.cpp
    src/sdl/sdl_opengl_context.hpp
    src/sdl/sdl_runtime.cpp
    src/sdl/sdl_runtime.hpp
    src/sdl/sdl_utils.hpp
    src/sdl/sdl_window.cpp
    src/sdl/sdl_window.hpp

    src/vulkan/utils.hpp
    src/vulkan/vulkan_allocator.cpp
    src/vulkan/vulkan_allocator.hpp
    src/vulkan/vulkan_device.cpp
    src/vulkan/vulkan_device.hpp
    src/vulkan/vulkan_include.hpp
    src/vulkan/vulkan_pipeline_cache.hpp
    src/vulkan/vulkan_renderer.cpp
    src/vulkan/vulkan_renderer.hpp
    src/vulkan/vulkan_resource_manager.cpp
    src/vulkan/vulkan_resource_manager.hpp
    src/vulkan/vulkan_resources.hpp
)

add_library(crimson_backends STATIC ${BACKENDS_HEADERS} ${BACKENDS_SOURCES})
add_library(crimson::backends ALIAS crimson_backends)

target_include_directories(crimson_backends PUBLIC include PRIVATE src)

# Every file gets the Vulkan headers too. That was measured at about 5% more compile time than a separate
# precompiled header for the Vulkan files, which isn't worth a second target.
crimson_precompile_headers(crimson_backends ${CRIMSON_PRECOMPILED_CORE_DEPS} src/vulkan/vulkan_include.hpp)

target_link_libraries(crimson_backends
    PUBLIC
        crimson::renderer
    PRIVATE
        SDL3::SDL3-static
        glad
        Vulkan::Vulkan
        spirv-cross-glsl
        GPUOpen::VulkanMemoryAllocator
)
