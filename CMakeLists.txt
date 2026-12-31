cmake_minimum_required(VERSION 3.22)
project(Crimson LANGUAGES CXX C)

option(CRIMSON_USE_CCACHE "Use ccache when it is installed" ON)
option(CRIMSON_USE_LLD "Link with lld when it is installed" ON)
option(CRIMSON_ENABLE_PROFILER "Enable Tracy profiling instrumentation" ON)
option(CRIMSON_BUILD_EDITOR "Build the editor, and the tests, which need it" ON)
option(CRIMSON_BUILD_TESTS "Build the tests" ON)

# Turns on the git hooks that check the conventions in CONTRIBUTING.md, unless the checkout already has other hooks set
find_package(Git QUIET)
if (PROJECT_IS_TOP_LEVEL AND GIT_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" config core.hooksPath
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE CRIMSON_HOOKS_PATH
        OUTPUT_STRIP_TRAILING_WHITESPACE)

    if (CRIMSON_HOOKS_PATH STREQUAL "")
        execute_process(COMMAND "${GIT_EXECUTABLE}" config core.hooksPath .githooks WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
        message(STATUS "Git hooks: turned on the ones in .githooks")
    endif()
endif()

# Caches compiler output with ccache when it is installed, so files that were built before come from the cache
if (PROJECT_IS_TOP_LEVEL AND CRIMSON_USE_CCACHE AND NOT CMAKE_C_COMPILER_LAUNCHER AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    find_program(CRIMSON_CCACHE ccache)
    if (CRIMSON_CCACHE)
        # Precompiled headers only come from the cache with this sloppiness
        set(CMAKE_C_COMPILER_LAUNCHER "${CRIMSON_CCACHE}" sloppiness=pch_defines,time_macros)
        set(CMAKE_CXX_COMPILER_LAUNCHER "${CRIMSON_CCACHE}" sloppiness=pch_defines,time_macros)
        message(STATUS "ccache: ${CRIMSON_CCACHE}")
    endif()
endif()

# Links with lld when the compiler can use it, which is several times faster than GNU ld on the large Debug builds
if (PROJECT_IS_TOP_LEVEL AND CRIMSON_USE_LLD)
    include(CheckLinkerFlag)
    check_linker_flag(CXX -fuse-ld=lld CRIMSON_HAS_LLD)
    if (CRIMSON_HAS_LLD)
        add_link_options(-fuse-ld=lld)
        message(STATUS "Linker: lld")
    endif()
endif()

# Adds a library from external/ with only line tables as debug info. Nobody steps through them, and full debug info
# makes their archives and every executable they link into hundreds of megabytes bigger.
function(crimson_add_external dir)
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        foreach (lang C CXX)
            foreach (config DEBUG RELWITHDEBINFO)
                set(CMAKE_${lang}_FLAGS_${config} "${CMAKE_${lang}_FLAGS_${config}} -g1")
            endforeach()
        endforeach()
    endif()
    add_subdirectory(${dir} ${ARGN})
endfunction()

# SDL, for windows, the keyboard, the mouse and gamepads only. On Linux with X11 only: the editor runs on Wayland desktops
# through XWayland. The virtual joystick is for the tests.
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_VIRTUAL_JOYSTICK ON CACHE BOOL "" FORCE)
foreach(part
        SHARED TEST_LIBRARY AUDIO GPU RENDER CAMERA HAPTIC POWER SENSOR DIALOG TRAY OPENGLES DUMMYVIDEO OFFSCREEN
        WAYLAND KMSDRM PIPEWIRE DBUS IBUS LIBURING FRIBIDI LIBTHAI X11_XSCRNSAVER X11_XTEST)
    set(SDL_${part} OFF CACHE BOOL "" FORCE)
endforeach()
crimson_add_external(external/SDL)

# imgui, without its backends: the editor draws it and feeds it through the engine's own API
set(IMGUI_BACKENDS OFF CACHE BOOL "" FORCE)
crimson_add_external(external/imgui)

# glad
crimson_add_external(external/glad)

# glm
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
crimson_add_external(external/glm)

# fmt
crimson_add_external(external/fmt)

# spirv-reflect
set(SPIRV_REFLECT_STATIC_LIB ON CACHE BOOL "Build static library" FORCE)
set(SPIRV_REFLECT_EXECUTABLE OFF CACHE BOOL "" FORCE)
crimson_add_external(external/spirv-reflect)

# spirv-cross
set(SPIRV_CROSS_CLI OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_SHARED OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_SKIP_INSTALL ON CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_MSL OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_CPP OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_REFLECT OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_C_API OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_UTIL OFF CACHE BOOL "" FORCE)
crimson_add_external(external/SPIRV-Cross)

# SPIRV-Tools, which glslang uses to legalize the SPIR-V it makes from HLSL. The pins follow glslang's known_good.json
set(SPIRV_SKIP_EXECUTABLES ON CACHE BOOL "" FORCE)
set(SPIRV_SKIP_TESTS ON CACHE BOOL "" FORCE)
set(SPIRV_WERROR OFF CACHE BOOL "" FORCE)
set(SPIRV-Headers_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/SPIRV-Headers CACHE PATH "" FORCE)
crimson_add_external(external/SPIRV-Headers EXCLUDE_FROM_ALL)
crimson_add_external(external/SPIRV-Tools EXCLUDE_FROM_ALL)

# glslang, the HLSL compiler built into the engine
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL ON CACHE BOOL "" FORCE)
set(ENABLE_OPT ON CACHE BOOL "" FORCE)
set(ENABLE_PCH OFF CACHE BOOL "" FORCE)
set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
crimson_add_external(external/glslang)

# imguizmo, without the rest of its project's widgets
add_library(imguizmo STATIC external/ImGuizmo/src/ImGuizmo.cpp)
target_include_directories(imguizmo PUBLIC external/ImGuizmo/src)
target_link_libraries(imguizmo PUBLIC imgui)

# entt
crimson_add_external(external/entt)

# json
crimson_add_external(external/json)

# stb-image
crimson_add_external(external/stb_image)

# tinyobjloader
crimson_add_external(external/tinyobjloader)

# mikktspace, the tangents normal maps are baked against
add_library(mikktspace STATIC external/MikkTSpace/mikktspace.c)
target_include_directories(mikktspace PUBLIC external/MikkTSpace)

# cgltf, the glTF reader. Its implementation unit is written at configure time, so there is no generated code in the
# repo, and the engine's warning flags never see cgltf's source.
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/cgltf/cgltf.c CONTENT "#define CGLTF_IMPLEMENTATION\n#include <cgltf.h>\n")
add_library(cgltf STATIC ${CMAKE_BINARY_DIR}/cgltf/cgltf.c)
target_include_directories(cgltf PUBLIC external/cgltf)

# tracy
set(TRACY_ENABLE ${CRIMSON_ENABLE_PROFILER} CACHE BOOL "" FORCE)
set(TRACY_ON_DEMAND ON CACHE BOOL "" FORCE)
set(TRACY_ONLY_LOCALHOST ON CACHE BOOL "" FORCE)
# The profiler starts in main, through crimson::ProfilerSession, instead of during static initialization. Its threads
# would otherwise run before the C runtime sets up the stack protector, and MinGW's thread library, which has it,
# aborts when they return.
set(TRACY_MANUAL_LIFETIME ON CACHE BOOL "" FORCE)
crimson_add_external(external/tracy)
target_compile_definitions(TracyClient PUBLIC TRACY_DELAYED_INIT)

# vulkan memory allocator
crimson_add_external(external/VulkanMemoryAllocator)

# Jolt Physics. Its options for the processor and for definitions reach whoever includes its headers, which only our
# physics_jolt library does. An inline function of theirs can still end up as the program's copy, so nothing newer than SSE4.2 is on.
foreach(part
        INTERPROCEDURAL_OPTIMIZATION ENABLE_ALL_WARNINGS ENABLE_OBJECT_STREAM ENABLE_INSTALL FLOATING_POINT_EXCEPTIONS_ENABLED
        DEBUG_RENDERER_IN_DEBUG_AND_RELEASE PROFILER_IN_DEBUG_AND_RELEASE USE_STATIC_MSVC_RUNTIME_LIBRARY
        JPH_USE_DX12 JPH_USE_VK JPH_USE_MTL JPH_USE_CPU_COMPUTE
        USE_AVX USE_AVX2 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD)
    set(${part} OFF CACHE BOOL "" FORCE)
endforeach()
# Its own -g would undo the smaller debug info of crimson_add_external
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
# Our filters derive from its classes, which needs their type information to link
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
# The set of a body's collision layers, one bit for each
set(OBJECT_LAYER_BITS 32 CACHE STRING "" FORCE)
crimson_add_external(external/JoltPhysics/Build)

# native file dialogs. On Linux through the desktop's portal, as GTK would have to come with the editor, which is X11 only
set(NFD_PORTAL ON CACHE BOOL "" FORCE)
set(NFD_WAYLAND OFF CACHE BOOL "" FORCE)
crimson_add_external(external/nativefiledialog-extended)

# Catch2
if (CRIMSON_BUILD_TESTS)
    crimson_add_external(external/Catch2)
endif()

# Our own code is standard C++23, without GNU extensions
set(CMAKE_CXX_EXTENSIONS OFF)

# A switch over an enum that leaves a value out fails the build, unless it has a default
if (MSVC)
    add_compile_options(/we4062)
else()
    add_compile_options(-Werror=switch)
endif()

include(cmake/EmbedResources.cmake)
include(cmake/LinkStatically.cmake)
include(cmake/PrecompileHeaders.cmake)

add_subdirectory(engine)

if (CRIMSON_BUILD_EDITOR)
    add_subdirectory(editor)
endif()

if (CRIMSON_BUILD_EDITOR AND CRIMSON_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
