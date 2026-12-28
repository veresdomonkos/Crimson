# The type system: what a type is described as, its fields and the kinds of their values, and the checked pointers to what is
# of a type. It depends on core only: the libraries above it say what a component and an asset are, and read and write files.
set(TYPES_HEADERS
    include/crimson/types/action_id.hpp
    include/crimson/types/any_ptr.hpp
    include/crimson/types/any_value.hpp
    include/crimson/types/asset_id.hpp
    include/crimson/types/class_builder.hpp
    include/crimson/types/collision_layer_id.hpp
    include/crimson/types/entity_id.hpp
    include/crimson/types/erased_access.hpp
    include/crimson/types/hints.hpp
    include/crimson/types/persistent_id.hpp
    include/crimson/types/type_builder.hpp
    include/crimson/types/type_info.hpp
    include/crimson/types/type_registry.hpp
    include/crimson/types/value_types.hpp
)

set(TYPES_SOURCES
    src/any_value.cpp
    src/asset_id.cpp
    src/type_builder.cpp
    src/type_info.cpp
    src/type_registry.cpp
)

add_library(crimson_types STATIC ${TYPES_HEADERS} ${TYPES_SOURCES})
add_library(crimson::types ALIAS crimson_types)

target_include_directories(crimson_types PUBLIC include PRIVATE src)

target_link_libraries(crimson_types
    PUBLIC
        crimson::core
)

# What the editor shows of types and fields, which a game built without it doesn't carry. Public, as it is in the headers.
if (CRIMSON_BUILD_EDITOR)
    target_compile_definitions(crimson_types PUBLIC CRIMSON_EDITOR)
endif()

crimson_precompile_headers(crimson_types ${CRIMSON_PRECOMPILED_CORE_DEPS})
