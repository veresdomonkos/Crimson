# The type system: what a type is described as, its fields and the kinds of their values, and the checked pointers to what is
# of a type. It depends on core only: the libraries above it say what a component and an asset are, and read and write files.
set(REFLECTION_HEADERS
    include/crimson/reflection/action_id.hpp
    include/crimson/reflection/any_ptr.hpp
    include/crimson/reflection/any_value.hpp
    include/crimson/reflection/asset_id.hpp
    include/crimson/reflection/class_builder.hpp
    include/crimson/reflection/collision_layer_id.hpp
    include/crimson/reflection/entity_id.hpp
    include/crimson/reflection/erased_access.hpp
    include/crimson/reflection/hints.hpp
    include/crimson/reflection/persistent_id.hpp
    include/crimson/reflection/type_builder.hpp
    include/crimson/reflection/type_info.hpp
    include/crimson/reflection/type_registry.hpp
    include/crimson/reflection/value_types.hpp
)

set(REFLECTION_SOURCES
    src/any_value.cpp
    src/asset_id.cpp
    src/type_builder.cpp
    src/type_info.cpp
    src/type_registry.cpp
)

add_library(crimson_reflection STATIC ${REFLECTION_HEADERS} ${REFLECTION_SOURCES})
add_library(crimson::reflection ALIAS crimson_reflection)

target_include_directories(crimson_reflection PUBLIC include PRIVATE src)

target_link_libraries(crimson_reflection
    PUBLIC
        crimson::core
)

# What the editor shows of types and fields, which a game built without it doesn't carry. Public, as it is in the headers.
if (CRIMSON_BUILD_EDITOR)
    target_compile_definitions(crimson_reflection PUBLIC CRIMSON_EDITOR)
endif()

crimson_precompile_headers(crimson_reflection ${CRIMSON_PRECOMPILED_CORE_DEPS})
