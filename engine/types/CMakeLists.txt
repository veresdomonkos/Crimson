# The type system: what a type is described as, its fields and how they are read and written, and the checked pointers to
# what is of a type. It depends on core only: the libraries above it attach what they need to a type as facets.
set(TYPES_HEADERS
    include/crimson/types/any_ptr.hpp
    include/crimson/types/any_value.hpp
    include/crimson/types/asset_id.hpp
    include/crimson/types/editor_hints.hpp
    include/crimson/types/entity_id.hpp
    include/crimson/types/facet_table.hpp
    include/crimson/types/type_builder.hpp
    include/crimson/types/type_info.hpp
    include/crimson/types/type_registry.hpp
    include/crimson/types/value_types.hpp
)

set(TYPES_SOURCES
    src/asset_id.cpp
    src/type_info.cpp
    src/type_registry.cpp
    src/value_types.cpp
)

add_library(crimson_types STATIC ${TYPES_HEADERS} ${TYPES_SOURCES})
add_library(crimson::types ALIAS crimson_types)

target_include_directories(crimson_types PUBLIC include PRIVATE src)

target_link_libraries(crimson_types
    PUBLIC
        crimson::core
        nlohmann_json::nlohmann_json
        EnTT::EnTT
)

crimson_precompile_headers(crimson_types ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
