add_executable(CrimsonTests
    support/fake_gpu.hpp
    support/fake_window.hpp
    support/gltf_files.hpp
    support/imgui_context.hpp
    support/log_counter.hpp
    support/temp_folder.hpp

    assets/test_asset_database.cpp
    assets/test_asset_editing.cpp
    assets/test_asset_documents.cpp
    assets/test_asset_id.cpp
    assets/test_asset_manager.cpp
    assets/test_asset_store.cpp
    assets/test_asset_types.cpp
    types/test_type_registry.cpp
    types/test_types.cpp
    scene/test_entity_copy.cpp
    types/test_field_traits.cpp
    scene/test_gltf_import.cpp
    assets/test_gpu_assets.cpp
    renderer/test_frame.cpp
    renderer/test_handle_registry.cpp
    assets/test_import_cache.cpp
    core/test_input.cpp
    core/test_log.cpp
    assets/test_material_prune.cpp
    assets/test_mesh_tangents.cpp
    scene/test_project.cpp
    scene/test_scene.cpp
    scene/test_scene_camera.cpp
    scene/test_scene_files.cpp
    scene/test_scene_fragment.cpp
    scene/test_scene_instances.cpp
    assets/test_sub_assets.cpp
    scene/test_scene_renderer.cpp
    core/test_sha1.cpp
    assets/test_shader_cache.cpp
    backends/test_shaders.cpp
    renderer/test_shadow_atlas.cpp

    editor/test_asset_browser.cpp
    editor/test_asset_edits.cpp
    editor/test_asset_picker.cpp
    editor/test_asset_thumbnails.cpp
    editor_ui/test_command_menu.cpp
    editor/test_component_fields.cpp
    editor_ui/test_drag_drop.cpp
    editor/test_edit_history.cpp
    editor/test_entity_commands.cpp
    editor_ui/test_editor_theme.cpp
    editor_ui/test_imgui_platform.cpp
    editor_ui/test_linear_color.cpp
    editor/test_platform.cpp
    editor/test_project_session.cpp
    editor_ui/test_property_fields.cpp
    editor/test_inspector_view.cpp
    editor/test_type_plugins.cpp
    editor/test_recent_projects.cpp
    editor/test_recovery_files.cpp
    editor/test_scene_edits.cpp
    editor/test_scene_view.cpp
    editor/test_script_editor.cpp
    editor/test_system_shell.cpp
    editor_ui/test_workspace.cpp
)

# The engine's src folders are for the parts of the backends that run without a GPU, such as GLSL translation, and the UI
# layer's for its private headers, which the tests of what is inside it include
target_include_directories(CrimsonTests PRIVATE . ${PROJECT_SOURCE_DIR}/engine/assets/src ${PROJECT_SOURCE_DIR}/engine/backends/src ${PROJECT_SOURCE_DIR}/editor/ui/src)

# For the tests that read the sample projects
target_compile_definitions(CrimsonTests PRIVATE CRIMSON_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

target_link_libraries(CrimsonTests
    PRIVATE
        Engine
        EditorCore
        imgui
        Catch2::Catch2WithMain
)

crimson_embed_resources(CrimsonTests DIRECTORY ${CRIMSON_ENGINE_RESOURCES} NAMESPACE crimson::tests FUNCTION GetEngineResources)

crimson_precompile_headers(CrimsonTests ${CRIMSON_PRECOMPILED_ENGINE_DEPS} <imgui.h> <catch2/catch_test_macros.hpp>)

crimson_link_statically(CrimsonTests)

add_test(NAME CrimsonTests COMMAND CrimsonTests)

# The real backends. They need Vulkan 1.3 and OpenGL 4.5, from a GPU or a software renderer, and they open a window.
add_executable(CrimsonGpuTests
    gpu/gpu_test.cpp
    gpu/gpu_test.hpp
    gpu/main.cpp
    gpu/test_asset_editing.cpp
    gpu/test_editor.cpp
    gpu/test_imgui.cpp
    gpu/test_input.cpp
    gpu/test_lighting.cpp
    gpu/test_rendering.cpp
)

# The UI layer's private headers, for the tests of its glue
target_include_directories(CrimsonGpuTests PRIVATE . ${PROJECT_SOURCE_DIR}/editor/ui/src)

target_link_libraries(CrimsonGpuTests
    PRIVATE
        Engine
        EditorCore
        imgui
        Catch2::Catch2
)

crimson_embed_resources(CrimsonGpuTests DIRECTORY ${CRIMSON_ENGINE_RESOURCES} NAMESPACE crimson::tests FUNCTION GetEngineResources)

crimson_precompile_headers(CrimsonGpuTests ${CRIMSON_PRECOMPILED_ENGINE_DEPS} <imgui.h> <catch2/catch_test_macros.hpp>)

crimson_link_statically(CrimsonGpuTests)

foreach(backend gl vk)
    add_test(NAME CrimsonGpuTests.${backend} COMMAND CrimsonGpuTests --backend ${backend})
    set_tests_properties(CrimsonGpuTests.${backend} PROPERTIES LABELS gpu TIMEOUT 600)
endforeach()
