# The editor: the UI layer (ui) knows ImGui and only the core and renderer, the rest (core) is the editor itself
add_subdirectory(ui)
add_subdirectory(core)

add_executable(crimson_editor main.cpp)

# Only the executable links the backends: it opens the window and passes it to the editor
target_link_libraries(crimson_editor PRIVATE crimson::editor_core crimson::backends crimson::engine_resources)

# The file is called CrimsonEditor, which is the one name users see
set_target_properties(crimson_editor PROPERTIES OUTPUT_NAME CrimsonEditor)

crimson_link_statically(crimson_editor)

# The icon of the file itself, which only Windows has
if (WIN32)
    enable_language(RC)
    target_sources(crimson_editor PRIVATE windows/crimson.rc)
endif ()
