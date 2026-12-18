# The editor: the UI layer (ui) knows ImGui and only the core and renderer, the rest (core) is the editor itself
add_subdirectory(ui)
add_subdirectory(core)

add_executable(crimson_editor main.cpp)

target_link_libraries(crimson_editor PRIVATE crimson::editor_core)

# The file is called CrimsonEditor, which is the one name users see
set_target_properties(crimson_editor PROPERTIES OUTPUT_NAME CrimsonEditor)

# In the executable and not in the editor's library, so the test programs that link it carry their own table and not two
crimson_embed_resources(crimson_editor DIRECTORY ${CRIMSON_ENGINE_RESOURCES} NAMESPACE crimson::editor FUNCTION GetEngineResources)

crimson_link_statically(crimson_editor)
