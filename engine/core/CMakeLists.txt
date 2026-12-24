# Everything else in the engine builds on this: logging, events, input, the window interface, files and hashing
set(CORE_HEADERS
    include/crimson/core/color.hpp
    include/crimson/core/core.hpp
    include/crimson/core/cursor_tracker.hpp
    include/crimson/core/embedded_resource.hpp
    include/crimson/core/enum_names.hpp
    include/crimson/core/events.hpp
    include/crimson/core/file_read.hpp
    include/crimson/core/file_write.hpp
    include/crimson/core/hash.hpp
    include/crimson/core/input.hpp
    include/crimson/core/input_names.hpp
    include/crimson/core/keys.hpp
    include/crimson/core/log.hpp
    include/crimson/core/lowercase.hpp

    include/crimson/core/os/files.hpp

    include/crimson/core/profiler.hpp
    include/crimson/core/sha1.hpp
    include/crimson/core/window.hpp
)

set(CORE_SOURCES
    src/cursor_tracker.cpp
    src/file_read.cpp
    src/file_write.cpp
    src/input.cpp
    src/log.cpp
    src/sha1.cpp
)

add_library(crimson_core STATIC ${CORE_HEADERS} ${CORE_SOURCES})
add_library(crimson::core ALIAS crimson_core)

target_compile_features(crimson_core PUBLIC cxx_std_23)
target_include_directories(crimson_core PUBLIC include PRIVATE src)

# A vector, matrix or quaternion that nothing was given is zeros or the identity, and never a rotation of all zeros, which
# is none. For every file that includes glm, as its types have to be the same everywhere.
target_compile_definitions(crimson_core PUBLIC GLM_FORCE_CTOR_INIT)

# windows.h without the min and max macros and the rarely used APIs, for every file that includes it, here and in
# what uses the engine
if(WIN32)
    target_compile_definitions(crimson_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_sources(crimson_core PRIVATE src/os/windows/windows_files.cpp)
else()
    target_sources(crimson_core PRIVATE src/os/posix/posix_files.cpp)
endif()

crimson_precompile_headers(crimson_core ${CRIMSON_PRECOMPILED_CORE_DEPS})

target_link_libraries(crimson_core
    PUBLIC
        glm::glm-header-only
        fmt::fmt
        Tracy::TracyClient
)
