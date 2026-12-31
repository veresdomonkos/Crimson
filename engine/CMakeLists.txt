# The engine is a few libraries, each in a folder of its own that says what it may depend on (docs/architecture/overview.md):
# core < renderer < backends, core < reflection, and reflection and renderer < assets < scene < game < physics <
# physics_jolt < bootstrap.

# Some files have more sections than an object file can hold
if(MINGW)
    add_compile_options(-Wa,-mbig-obj)
endif()

add_subdirectory(core)
add_subdirectory(renderer)
add_subdirectory(backends)

add_subdirectory(reflection)
add_subdirectory(assets)
add_subdirectory(scene)
add_subdirectory(game)
add_subdirectory(physics)
add_subdirectory(physics_jolt)
add_subdirectory(bootstrap)

# Each library's resources, in one table. A library with resources adds its folder there.
add_subdirectory(engine_resources)
