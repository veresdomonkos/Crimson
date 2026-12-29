# The editor's UI layer: the theme, the widgets, the panel framework and the ImGui glue. Only this library knows ImGui.
set(EDITOR_UI_HEADERS
    include/crimson/editor/ui/axis_widget.hpp
    include/crimson/editor/ui/bars.hpp
    include/crimson/editor/ui/cards.hpp
    include/crimson/editor/ui/commands.hpp
    include/crimson/editor/ui/drag_drop.hpp
    include/crimson/editor/ui/editor_theme.hpp
    include/crimson/editor/ui/gizmo.hpp
    include/crimson/editor/ui/host.hpp
    include/crimson/editor/ui/icons.hpp
    include/crimson/editor/ui/input.hpp
    include/crimson/editor/ui/layout.hpp
    include/crimson/editor/ui/linear_color.hpp
    include/crimson/editor/ui/menus.hpp
    include/crimson/editor/ui/painter.hpp
    include/crimson/editor/ui/panel.hpp
    include/crimson/editor/ui/property_fields.hpp
    include/crimson/editor/ui/reference_field.hpp
    include/crimson/editor/ui/search_popup.hpp
    include/crimson/editor/ui/split_view.hpp
    include/crimson/editor/ui/start_page.hpp
    include/crimson/editor/ui/types.hpp
    include/crimson/editor/ui/widgets.hpp
    include/crimson/editor/ui/window.hpp
    include/crimson/editor/ui/workspace.hpp
)

set(EDITOR_UI_SOURCES
    src/axis_widget.cpp
    src/bars.cpp
    src/cards.cpp
    src/command_menu.cpp
    src/command_menu.hpp
    src/controls.hpp
    src/commands.cpp
    src/dock_limits.cpp
    src/dock_limits.hpp
    src/dock_targets.cpp
    src/dock_targets.hpp
    src/drag_drop.cpp
    src/editor_theme.cpp
    src/gizmo.cpp
    src/host.cpp
    src/imgui_convert.cpp
    src/imgui_convert.hpp
    src/imgui_platform.cpp
    src/imgui_platform.hpp
    src/imgui_renderer.cpp
    src/imgui_renderer.hpp
    src/imgui_textures.hpp
    src/input.cpp
    src/layout.cpp
    src/linear_color.cpp
    src/look.hpp
    src/menu_lines.cpp
    src/menu_lines.hpp
    src/menus.cpp
    src/motion.cpp
    src/painter.cpp
    src/panel.cpp
    src/placement.hpp
    src/property_fields.cpp
    src/reference_field.cpp
    src/search_popup.cpp
    src/dialog.cpp
    src/pages.cpp
    src/split_view.cpp
    src/start_page.cpp
    src/surface.cpp
    src/surface.hpp
    src/text_line.cpp
    src/text_line.hpp
    src/theme_style.hpp
    src/tiles.cpp
    src/top_line.cpp
    src/top_line.hpp
    src/ui_resources.hpp
    src/widgets.cpp
    src/window.cpp
    src/rescale.cpp
    src/rescale.hpp
    src/window_resize.cpp
    src/window_resize.hpp
    src/workspace.cpp
)

add_library(crimson_editor_ui STATIC ${EDITOR_UI_HEADERS} ${EDITOR_UI_SOURCES})
add_library(crimson::editor_ui ALIAS crimson_editor_ui)

target_include_directories(crimson_editor_ui PUBLIC include PRIVATE src)

crimson_embed_resources(crimson_editor_ui DIRECTORY resources NAMESPACE crimson::editor::ui FUNCTION GetUiResources)

# ImGui and ImGuizmo are private, so nothing outside this library can draw with them
target_link_libraries(crimson_editor_ui
    PUBLIC
        crimson::renderer
    PRIVATE
        imgui
        imguizmo
)

crimson_precompile_headers(crimson_editor_ui ${CRIMSON_PRECOMPILED_CORE_DEPS} <imgui.h>)
