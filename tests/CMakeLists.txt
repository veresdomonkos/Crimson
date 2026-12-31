add_executable(crimson_tests
    support/fake_gpu.hpp
    support/fake_window.hpp
    support/gltf_files.hpp
    support/imgui_context.hpp
    support/log_counter.hpp
    support/temp_folder.hpp

    core/test_window_input.cpp
    core/test_log.cpp
    core/test_sha1.cpp

    renderer/test_buffer_layout.cpp
    renderer/test_frame.cpp
    renderer/test_gpu_cache.cpp
    renderer/test_handle_registry.cpp
    renderer/test_retire_queue.cpp
    renderer/test_shadow_atlas.cpp

    backends/test_sdl_input.cpp
    backends/test_sdl_window.cpp
    backends/test_shaders.cpp

    reflection/test_any_ptr.cpp
    reflection/test_any_value.cpp
    reflection/test_asset_id.cpp
    reflection/test_script_types.cpp
    reflection/test_value_types.cpp
    reflection/test_type_registry.cpp
    reflection/test_types.cpp
    reflection/test_values.cpp

    assets/test_asset_database.cpp
    assets/test_asset_documents.cpp
    assets/test_asset_editing.cpp
    assets/test_asset_manager.cpp
    assets/test_asset_store.cpp
    assets/test_asset_types.cpp
    assets/test_file_upgrades.cpp
    assets/test_gpu_assets.cpp
    assets/test_import_cache.cpp
    assets/test_material_prune.cpp
    assets/test_mesh_tangents.cpp
    assets/test_shader_cache.cpp
    assets/test_sub_assets.cpp

    scene/test_component_id.cpp
    scene/test_entity_copy.cpp
    scene/test_code_components.cpp
    scene/test_gltf_import.cpp
    scene/test_project.cpp
    scene/test_scene.cpp
    scene/test_scene_camera.cpp
    scene/test_scene_files.cpp
    scene/test_scene_fragment.cpp
    scene/test_scene_instances.cpp
    scene/test_scene_renderer.cpp
    scene/test_scene_upgrades.cpp

    game/test_device_input.cpp
    game/test_game_scene.cpp
    game/test_injection.cpp
    game/test_lifecycle.cpp
    game/test_query.cpp
    game/test_query_benchmark.cpp
    game/test_random_lifetimes.cpp
    game/test_spawner.cpp
    game/test_subscriptions.cpp

    physics/test_arena.cpp
    physics/test_body_poses.cpp
    physics/test_contacts.cpp
    physics/test_physics.cpp
    physics/test_queries.cpp
    physics/test_smooth_movement.cpp
    physics/test_triggers.cpp

    editor_ui/test_command_menu.cpp
    editor_ui/test_dialog.cpp
    editor_ui/test_wrap_name.cpp
    editor_ui/test_drag_drop.cpp
    editor_ui/test_editor_theme.cpp
    editor_ui/test_imgui_platform.cpp
    editor_ui/test_item_click.cpp
    editor_ui/test_linear_color.cpp
    editor_ui/test_property_fields.cpp
    editor_ui/test_surface.cpp
    editor_ui/test_section.cpp
    editor_ui/test_tree_row.cpp
    editor_ui/test_docking.cpp
    editor_ui/test_workspace.cpp

    editor/test_asset_browser.cpp
    editor/test_asset_editor.cpp
    editor/test_asset_thumbnails.cpp
    editor/test_component_edits.cpp
    editor/test_component_fields.cpp
    editor/test_edit_history.cpp
    editor/test_entity_commands.cpp
    editor/test_entity_field.cpp
    editor/test_gizmos.cpp
    editor/test_hierarchy_drop.cpp
    editor/test_kind_look.cpp
    editor/test_input_page.cpp
    editor/test_inspector_view.cpp
    editor/test_picker_window.cpp
    editor/test_platform.cpp
    editor/test_project_session.cpp
    editor/test_editor_settings.cpp
    editor/test_project_state.cpp
    editor/test_recent_projects.cpp
    editor/test_recovery_files.cpp
    editor/test_rotation_angles.cpp
    editor/test_scene_editor.cpp
    editor/test_scene_view.cpp
    editor/test_script_editor.cpp
    editor/test_shader_error.cpp
    editor/test_system_shell.cpp
    editor/test_type_plugins.cpp

    pictures/picture.hpp
    pictures/test_picture.cpp
)

# "." is for support/, the tests' own helpers
target_include_directories(crimson_tests PRIVATE .)

# The private headers of the library a test belongs to, which it includes by their path in src/
# - the assets': engine_renames.hpp and shader_cache_format.hpp, for test_asset_manager.cpp and test_shader_cache.cpp
target_include_directories(crimson_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/assets/src)
# - the backends': opengl/spirv_to_glsl.hpp, for test_shaders.cpp, as GLSL translation runs without a GPU, and
#   sdl/sdl_input.hpp, for test_sdl_input.cpp
target_include_directories(crimson_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/backends/src)
# - the scene's: scene_internal.hpp, for the scene library's own tests (tests/scene)
target_include_directories(crimson_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/scene/src)
# - the editor's: panels/setting_names.hpp, for test_input_page.cpp
target_include_directories(crimson_tests PRIVATE ${PROJECT_SOURCE_DIR}/editor/core/src)
# - the UI layer's: the glue and theme headers, for the tests in editor_ui/ and the editor tests of the inspector
target_include_directories(crimson_tests PRIVATE ${PROJECT_SOURCE_DIR}/editor/ui/src)

# For the tests that read the sample projects
target_compile_definitions(crimson_tests PRIVATE CRIMSON_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

target_link_libraries(crimson_tests
    PRIVATE
        crimson::bootstrap
        crimson::physics_jolt
        crimson::backends
        crimson::editor_core
        crimson::engine_resources
        SDL3::SDL3-static # only for the tests of the backends' own SDL code
        imgui
        Catch2::Catch2WithMain
)

crimson_precompile_headers(crimson_tests ${CRIMSON_PRECOMPILED_ENGINE_DEPS} <imgui.h> <catch2/catch_test_macros.hpp>)

crimson_link_statically(crimson_tests)

add_test(NAME crimson_tests COMMAND crimson_tests)

# The real backends. They need Vulkan 1.3 and OpenGL 4.5, from a GPU or a software renderer, and a desktop, though they show
# nothing on it.
add_executable(crimson_gpu_tests
    gpu/gpu_test.cpp
    gpu/gpu_test.hpp
    gpu/main.cpp
    gpu/test_asset_editing.cpp
    gpu/test_desktop.cpp
    gpu/test_editor.cpp
    gpu/test_imgui.cpp
    gpu/test_input.cpp
    gpu/test_lighting.cpp
    gpu/test_rendering.cpp
    gpu/test_windows.cpp
)

# "." is for gpu/gpu_test.hpp and support/, and the UI layer's private headers are for the tests of its glue
target_include_directories(crimson_gpu_tests PRIVATE . ${PROJECT_SOURCE_DIR}/editor/ui/src)

target_link_libraries(crimson_gpu_tests
    PRIVATE
        crimson::bootstrap
        crimson::backends
        crimson::editor_core
        crimson::engine_resources
        SDL3::SDL3-static # only for the tests of what SDL does
        imgui
        Catch2::Catch2
)

crimson_precompile_headers(crimson_gpu_tests ${CRIMSON_PRECOMPILED_ENGINE_DEPS} <imgui.h> <catch2/catch_test_macros.hpp>)

crimson_link_statically(crimson_gpu_tests)

foreach(backend gl vk)
    add_test(NAME crimson_gpu_tests.${backend} COMMAND crimson_gpu_tests --backend ${backend})
    set_tests_properties(crimson_gpu_tests.${backend} PROPERTIES LABELS gpu TIMEOUT 600)
endforeach()

# Writes pictures of the editor from named scenarios, for looking at a change to the UI and for the documentation
add_executable(crimson_editor_pictures
    pictures/gallery.cpp
    pictures/gallery.hpp
    pictures/main.cpp
    pictures/picture.cpp
    pictures/picture.hpp
    pictures/sample_projects.cpp
    pictures/sample_projects.hpp
    pictures/scenarios.cpp
    pictures/scenarios.hpp
    pictures/stage.cpp
    pictures/stage.hpp
    support/gltf_files.hpp
    support/imgui_items.hpp
    support/redirect_folders.hpp
    support/temp_folder.hpp
)

target_include_directories(crimson_editor_pictures PRIVATE .)

target_compile_definitions(crimson_editor_pictures
    PRIVATE
        CRIMSON_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
        CRIMSON_PICTURES_DIR="${PROJECT_BINARY_DIR}/editor_pictures"
)

target_link_libraries(crimson_editor_pictures
    PRIVATE
        crimson::backends
        crimson::editor_core
        crimson::engine_resources
        SDL3::SDL3-static # to write the PNGs
        imgui
)

crimson_precompile_headers(crimson_editor_pictures ${CRIMSON_PRECOMPILED_ENGINE_DEPS} <imgui.h>)

crimson_link_statically(crimson_editor_pictures)

# On both backends, so that no scenario stops working unnoticed. The documentation's screenshots are made by hand.
foreach(backend gl vk)
    add_test(NAME crimson_editor_pictures.${backend} COMMAND crimson_editor_pictures --backend ${backend})
    set_tests_properties(crimson_editor_pictures.${backend} PROPERTIES LABELS gpu TIMEOUT 600)
endforeach()
