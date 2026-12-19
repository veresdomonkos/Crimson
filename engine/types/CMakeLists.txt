# The type system: registered types, their fields and how they are read and written. Part of crimson_scene (engine/CMakeLists.txt).
set(TYPES_HEADERS
    include/crimson/types/field_builder.hpp
    include/crimson/types/field_info.hpp
    include/crimson/types/field_traits.hpp
    include/crimson/types/type_builder.hpp
    include/crimson/types/type_registry.hpp
)

set(TYPES_SOURCES
    src/field_traits.cpp
    src/native_types.cpp
    src/native_types.hpp
    src/type_registry.cpp
)

target_sources(crimson_scene PRIVATE ${TYPES_HEADERS} ${TYPES_SOURCES})
target_include_directories(crimson_scene PUBLIC include PRIVATE src)
