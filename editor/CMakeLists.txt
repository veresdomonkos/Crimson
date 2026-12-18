add_subdirectory(ui)

set(EDITOR_HEADERS
    core/include/crimson/editor/app_mode.hpp
    core/include/crimson/editor/asset_edits.hpp
    core/include/crimson/editor/asset_thumbnails.hpp
    core/include/crimson/editor/edit_history.hpp
    core/include/crimson/editor/editor_application.hpp
    core/include/crimson/editor/editor_context.hpp
    core/include/crimson/editor/editor_icons.hpp
    core/include/crimson/editor/editor_paths.hpp
    core/include/crimson/editor/editor_resources.hpp
    core/include/crimson/editor/editor_settings.hpp
    core/include/crimson/editor/entity_commands.hpp
    core/include/crimson/editor/file_dialog.hpp
    core/include/crimson/editor/frame_stats.hpp
    core/include/crimson/editor/platform.hpp
    core/include/crimson/editor/project_manager_mode.hpp
    core/include/crimson/editor/project_session.hpp
    core/include/crimson/editor/project_session_mode.hpp
    core/include/crimson/editor/recent_projects.hpp
    core/include/crimson/editor/recovery_files.hpp
    core/include/crimson/editor/scene_edits.hpp
    core/include/crimson/editor/scene_view.hpp
    core/include/crimson/editor/scene_camera_controller.hpp
    core/include/crimson/editor/script_editor.hpp
    core/include/crimson/editor/system_shell.hpp

    core/include/crimson/editor/inspector/inspector_view.hpp
    core/include/crimson/editor/inspector/type_plugin.hpp

    core/include/crimson/editor/panels/asset_look.hpp

    core/include/crimson/editor/panels/asset_browser_panel.hpp
    core/include/crimson/editor/panels/asset_drag.hpp
    core/include/crimson/editor/panels/asset_field.hpp
    core/include/crimson/editor/panels/asset_inspector.hpp
    core/include/crimson/editor/panels/asset_picker.hpp
    core/include/crimson/editor/panels/asset_tiles.hpp
    core/include/crimson/editor/panels/component_fields.hpp
    core/include/crimson/editor/panels/console_panel.hpp
    core/include/crimson/editor/panels/hierarchy_panel.hpp
    core/include/crimson/editor/panels/inspector_panel.hpp
    core/include/crimson/editor/panels/notifications.hpp
    core/include/crimson/editor/panels/preferences_panel.hpp
    core/include/crimson/editor/panels/project_settings_panel.hpp
    core/include/crimson/editor/panels/scene_settings_panel.hpp
    core/include/crimson/editor/panels/scene_viewport_panel.hpp
    core/include/crimson/editor/panels/stats_panel.hpp
    core/include/crimson/editor/panels/viewport_panel.hpp
)

set(EDITOR_SOURCES
    core/src/asset_edits.cpp
    core/src/asset_thumbnails.cpp
    core/src/edit_history.cpp
    core/src/editor_application.cpp
    core/src/editor_icons.cpp
    core/src/editor_paths.cpp
    core/src/editor_settings.cpp
    core/src/entity_commands.cpp
    core/src/file_dialog.cpp
    core/src/project_manager_mode.cpp
    core/src/project_session.cpp
    core/src/project_session_mode.cpp
    core/src/recent_projects.cpp
    core/src/recovery_files.cpp
    core/src/scene_edits.cpp
    core/src/scene_view.cpp
    core/src/scene_camera_controller.cpp
    core/src/script_editor.cpp
    core/src/system_shell.cpp

    core/src/inspector/inspector_view.cpp
    core/src/inspector/material_plugin.cpp
    core/src/inspector/mesh_plugin.cpp
    core/src/inspector/scene_plugin.cpp
    core/src/inspector/shader_plugin.cpp
    core/src/inspector/texture_plugin.cpp
    core/src/inspector/type_plugins.cpp
    core/src/inspector/plugins.hpp

    core/src/panels/asset_look.cpp

    core/src/panels/asset_browser_panel.cpp
    core/src/panels/asset_field.cpp
    core/src/panels/asset_inspector.cpp
    core/src/panels/asset_picker.cpp
    core/src/panels/asset_tiles.cpp
    core/src/panels/component_fields.cpp
    core/src/panels/console_panel.cpp
    core/src/panels/hierarchy_panel.cpp
    core/src/panels/inspector_panel.cpp
    core/src/panels/notifications.cpp
    core/src/panels/preferences_panel.cpp
    core/src/panels/project_settings_panel.cpp
    core/src/panels/scene_settings_panel.cpp
    core/src/panels/scene_viewport_panel.cpp
    core/src/panels/stats_panel.cpp
    core/src/panels/viewport_panel.cpp
)

# Everything but main, so the tests can link and drive the editor
add_library(EditorCore STATIC ${EDITOR_HEADERS} ${EDITOR_SOURCES})

target_include_directories(EditorCore PUBLIC core/include)

crimson_embed_resources(EditorCore DIRECTORY core/resources NAMESPACE crimson::editor FUNCTION GetEditorResources)

target_link_libraries(EditorCore
    PUBLIC
        Engine
        EditorUI
    PRIVATE
        nfd
)

# What differs between the operating systems, one file for each (platform.hpp, system_shell.hpp)
if(WIN32)
    target_sources(EditorCore PRIVATE
        core/src/platform/windows/windows_platform.cpp
        core/src/platform/windows/windows_system_shell.cpp
    )
    # The command line, and opening files in other programs and showing them in Explorer
    target_link_libraries(EditorCore PRIVATE shell32 ole32)
else()
    target_sources(EditorCore PRIVATE
        core/src/platform/posix/posix_platform.cpp
        core/src/platform/posix/posix_system_shell.cpp
    )
endif()

crimson_precompile_headers(EditorCore ${CRIMSON_PRECOMPILED_ENGINE_DEPS})

add_executable(Editor main.cpp)

target_link_libraries(Editor PRIVATE EditorCore)

# In the executable and not in EditorCore, so the test programs that link it carry their own table and not two
crimson_embed_resources(Editor DIRECTORY ${CRIMSON_ENGINE_RESOURCES} NAMESPACE crimson::editor FUNCTION GetEngineResources)

crimson_link_statically(Editor)
