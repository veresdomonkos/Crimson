# The type system: what a type is described as, its fields and the kinds of their values, and the checked pointers to what is
# of a type. It depends on core only: the libraries above it attach what they need to a type as facets, and read and write files.
set(TYPES_HEADERS
    include/crimson/types/any_ptr.hpp
    include/crimson/types/any_value.hpp
    include/crimson/types/asset_id.hpp
    include/crimson/types/editor_hints.hpp
    include/crimson/types/entity_id.hpp
    include/crimson/types/erased_access.hpp
    include/crimson/types/facet_table.hpp
    include/crimson/types/type_builder.hpp
    include/crimson/types/type_info.hpp
    include/crimson/types/type_registry.hpp
    include/crimson/types/value_types.hpp
)

set(TYPES_SOURCES
    src/any_value.cpp
    src/asset_id.cpp
    src/type_info.cpp
    src/type_registry.cpp
)

add_library(crimson_types STATIC ${TYPES_HEADERS} ${TYPES_SOURCES})
add_library(crimson::types ALIAS crimson_types)

target_include_directories(crimson_types PUBLIC include PRIVATE src)

target_link_libraries(crimson_types
    PUBLIC
        crimson::core
        EnTT::EnTT
)

crimson_precompile_headers(crimson_types ${CRIMSON_PRECOMPILED_CORE_DEPS} <entt/entity/registry.hpp>)
