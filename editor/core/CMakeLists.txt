# The editor without its main, so the tests can link and drive it
set(EDITOR_CORE_HEADERS
    include/crimson/editor/app_mode.hpp
    include/crimson/editor/asset_editor.hpp
    include/crimson/editor/asset_thumbnails.hpp
    include/crimson/editor/component_edits.hpp
    include/crimson/editor/edit_history.hpp
    include/crimson/editor/editor_application.hpp
    include/crimson/editor/editor_camera.hpp
    include/crimson/editor/editor_context.hpp
    include/crimson/editor/editor_icons.hpp
    include/crimson/editor/editor_paths.hpp
    include/crimson/editor/editor_resources.hpp
    include/crimson/editor/editor_scene.hpp
    include/crimson/editor/editor_settings.hpp
    include/crimson/editor/entity_commands.hpp
    include/crimson/editor/file_dialog.hpp
    include/crimson/editor/frame_stats.hpp

    include/crimson/editor/list_edits.hpp

    include/crimson/editor/gizmos/gizmo_renderer.hpp
    include/crimson/editor/gizmos/gizmos.hpp
    include/crimson/editor/gizmos/handles.hpp
    include/crimson/editor/gizmos/scene_gizmos.hpp

    include/crimson/editor/inspector/inspector_view.hpp
    include/crimson/editor/inspector/type_plugin.hpp

    include/crimson/editor/panels/asset_browser_panel.hpp
    include/crimson/editor/panels/asset_drag.hpp
    include/crimson/editor/panels/add_component_menu.hpp
    include/crimson/editor/panels/asset_field.hpp
    include/crimson/editor/panels/asset_inspector.hpp
    include/crimson/editor/panels/asset_look.hpp
    include/crimson/editor/panels/asset_picker.hpp
    include/crimson/editor/panels/asset_tiles.hpp
    include/crimson/editor/panels/component_fields.hpp
    include/crimson/editor/panels/console_panel.hpp
    include/crimson/editor/panels/camera_view_panel.hpp
    include/crimson/editor/panels/entity_drag.hpp
    include/crimson/editor/panels/entity_field.hpp
    include/crimson/editor/panels/entity_look.hpp
    include/crimson/editor/panels/game_panel.hpp
    include/crimson/editor/panels/hierarchy_panel.hpp
    include/crimson/editor/panels/input_page.hpp
    include/crimson/editor/panels/inspector_panel.hpp
    include/crimson/editor/panels/notifications.hpp
    include/crimson/editor/panels/physics_page.hpp
    include/crimson/editor/panels/picker_window.hpp
    include/crimson/editor/panels/preferences_panel.hpp
    include/crimson/editor/panels/project_settings_panel.hpp
    include/crimson/editor/panels/scene_settings_panel.hpp
    include/crimson/editor/panels/scene_viewport_panel.hpp
    include/crimson/editor/panels/viewport_panel.hpp

    include/crimson/editor/platform.hpp
    include/crimson/editor/play_mode.hpp
    include/crimson/editor/project_manager_mode.hpp
    include/crimson/editor/project_preview.hpp
    include/crimson/editor/project_session.hpp
    include/crimson/editor/project_session_mode.hpp
    include/crimson/editor/project_state.hpp
    include/crimson/editor/recent_projects.hpp
    include/crimson/editor/recovery_files.hpp
    include/crimson/editor/rotation_angles.hpp
    include/crimson/editor/scene_camera_controller.hpp
    include/crimson/editor/scene_editor.hpp
    include/crimson/editor/scene_of_entity.hpp
    include/crimson/editor/scene_view.hpp
    include/crimson/editor/shader_error.hpp
    include/crimson/editor/script_editor.hpp
    include/crimson/editor/selection.hpp
    include/crimson/editor/system_shell.hpp
    include/crimson/editor/view_target.hpp
)

set(EDITOR_CORE_SOURCES
    src/asset_editor.cpp
    src/asset_thumbnails.cpp
    src/component_edits.cpp
    src/edit_history.cpp
    src/editor_application.cpp
    src/editor_icons.cpp
    src/editor_paths.cpp
    src/editor_settings.cpp
    src/entity_commands.cpp
    src/file_dialog.cpp
    src/list_edits.cpp

    src/gizmos/gizmo_renderer.cpp
    src/gizmos/gizmos.cpp
    src/gizmos/handles.cpp
    src/gizmos/projection.hpp
    src/gizmos/scene_gizmos.cpp

    src/inspector/camera_plugin.cpp
    src/inspector/collider_plugin.cpp
    src/inspector/inspector_view.cpp
    src/inspector/light_plugin.cpp
    src/inspector/material_plugin.cpp
    src/inspector/mesh_plugin.cpp
    src/inspector/mesh_renderer_plugin.cpp
    src/inspector/plugins.hpp
    src/inspector/scene_plugin.cpp
    src/inspector/shader_plugin.cpp
    src/inspector/texture_plugin.cpp
    src/inspector/type_plugins.cpp

    src/panels/asset_browser_panel.cpp
    src/panels/add_component_menu.cpp
    src/panels/asset_field.cpp
    src/panels/asset_inspector.cpp
    src/panels/asset_look.cpp
    src/panels/asset_picker.cpp
    src/panels/asset_tiles.cpp
    src/panels/component_fields.cpp
    src/panels/console_panel.cpp
    src/panels/camera_view_panel.cpp
    src/panels/entity_field.cpp
    src/panels/entity_look.cpp
    src/panels/asset_drop.cpp
    src/panels/hierarchy_drop.cpp
    src/panels/kind_look.cpp
    src/panels/game_panel.cpp
    src/panels/hierarchy_panel.cpp
    src/panels/input_page.cpp
    src/panels/inspector_panel.cpp
    src/panels/notifications.cpp
    src/panels/physics_page.cpp
    src/panels/picker_window.cpp
    src/panels/preferences_panel.cpp
    src/panels/project_settings_panel.cpp
    src/panels/scene_settings_panel.cpp
    src/panels/scene_viewport_panel.cpp
    src/panels/setting_names.cpp
    src/panels/setting_names.hpp
    src/panels/viewport_panel.cpp

    src/play_mode.cpp
    src/project_manager_mode.cpp
    src/project_session.cpp
    src/project_session_mode.cpp
    src/project_state.cpp
    src/recent_projects.cpp
    src/recovery_files.cpp
    src/rotation_angles.cpp
    src/scene_camera_controller.cpp
    src/scene_editor.cpp
    src/scene_of_entity.cpp
    src/scene_view.cpp
    src/shader_error.cpp
    src/script_editor.cpp
    src/system_shell.cpp
    src/view_target.cpp
)

add_library(crimson_editor_core STATIC ${EDITOR_CORE_HEADERS} ${EDITOR_CORE_SOURCES})
add_library(crimson::editor_core ALIAS crimson_editor_core)

target_include_directories(crimson_editor_core PUBLIC include PRIVATE src)

crimson_embed_resources(crimson_editor_core DIRECTORY resources NAMESPACE crimson::editor FUNCTION GetEditorResources)

# No backends: the executable opens the window and backend and passes them in as the core and renderer types
target_link_libraries(crimson_editor_core
    PUBLIC
        crimson::bootstrap
        crimson::physics_jolt # for the hull that a mesh collider is, which the gizmos draw
        crimson::editor_ui
    PRIVATE
        nfd
        stb_image
)

# What differs between the operating systems, one file for each (platform.hpp, system_shell.hpp)
if(WIN32)
    target_sources(crimson_editor_core PRIVATE
        src/platform/windows/windows_platform.cpp
        src/platform/windows/windows_system_shell.cpp
    )
    # The command line, and opening files in other programs and showing them in Explorer
    target_link_libraries(crimson_editor_core PRIVATE shell32 ole32)
else()
    target_sources(crimson_editor_core PRIVATE
        src/platform/posix/posix_platform.cpp
        src/platform/posix/posix_system_shell.cpp
    )
endif()

crimson_precompile_headers(crimson_editor_core ${CRIMSON_PRECOMPILED_ENGINE_DEPS})
