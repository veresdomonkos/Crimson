# The engine is a few libraries, each in a folder of its own that says what it may depend on (docs/architecture/overview.md):
# core < renderer < backends, core < types, and types and renderer < assets < scene < runtime < physics < native.

# Some files have more sections than an object file can hold
if(MINGW)
    add_compile_options(-Wa,-mbig-obj)
endif()

add_subdirectory(core)
add_subdirectory(renderer)
add_subdirectory(backends)

add_subdirectory(types)
add_subdirectory(assets)
add_subdirectory(scene)
add_subdirectory(runtime)
add_subdirectory(physics)
add_subdirectory(native)

# Each library's resources, in one table. A library with resources adds its folder there.
add_subdirectory(engine_resources)
