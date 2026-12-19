# The engine is a few libraries, each in a folder of its own that says what it may depend on (docs/architecture.md):
# core < renderer < backends, and renderer < types < assets < scene.

# Some files have more sections than an object file can hold
if(MINGW)
    add_compile_options(-Wa,-mbig-obj)
endif()

add_subdirectory(core)
add_subdirectory(renderer)
add_subdirectory(backends)

# One library until #262 splits it, as the type system's cycle with assets and scene is that issue's to break. The
# aliases are what the rest links, so the split changes nothing outside this folder.
add_library(crimson_scene STATIC)
add_library(crimson::types ALIAS crimson_scene)
add_library(crimson::assets ALIAS crimson_scene)
add_library(crimson::scene ALIAS crimson_scene)

add_subdirectory(types)
add_subdirectory(assets)
add_subdirectory(scene)

crimson_precompile_headers(crimson_scene ${CRIMSON_PRECOMPILED_ENGINE_DEPS})

# Each library's resources, in one table. A library with resources adds its folder there.
add_subdirectory(engine_resources)
