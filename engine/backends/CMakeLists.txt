# The windows and the graphics APIs behind the renderer's interfaces: GLFW, OpenGL and Vulkan. Only what opens a window
# links it, through backends::OpenDisplay.
find_package(Vulkan REQUIRED)

set(BACKENDS_HEADERS
    include/crimson/backends/display.hpp
)

set(BACKENDS_SOURCES
    src/display.cpp

    src/glfw/glfw_input.cpp
    src/glfw/glfw_input.hpp
    src/glfw/glfw_window.cpp
    src/glfw/glfw_window.hpp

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

    src/window_graphics.hpp
)

add_library(crimson_backends STATIC ${BACKENDS_HEADERS} ${BACKENDS_SOURCES})
add_library(crimson::backends ALIAS crimson_backends)

target_include_directories(crimson_backends PUBLIC include PRIVATE src)

# The OS handle of the GLFW window, from the one file for the platform
if(WIN32)
    target_sources(crimson_backends PRIVATE src/glfw/glfw_os_handle_win32.cpp)
elseif(APPLE)
    target_sources(crimson_backends PRIVATE src/glfw/glfw_os_handle_cocoa.cpp)
else()
    target_sources(crimson_backends PRIVATE src/glfw/glfw_os_handle_x11.cpp)
endif()

# Every file gets the Vulkan headers too. That was measured at about 5% more compile time than a separate
# precompiled header for the Vulkan files, which isn't worth a second target.
crimson_precompile_headers(crimson_backends ${CRIMSON_PRECOMPILED_CORE_DEPS} src/vulkan/vulkan_include.hpp)

target_link_libraries(crimson_backends
    PUBLIC
        crimson::renderer
    PRIVATE
        glfw
        glad
        Vulkan::Vulkan
        spirv-cross-glsl
        GPUOpen::VulkanMemoryAllocator
)
