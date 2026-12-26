#pragma once
#include <optional>
#include <string_view>

#include "crimson/editor/ui/commands.hpp"

// The one look of every menu. ImGui's own items are under the lines, so the mouse and the keys work as in its menus.
namespace crimson::editor::ui
{
    struct MenuLine
    {
        std::string_view Label;
        std::string_view Shortcut;
        std::optional<MenuIcon> Icon;
        bool Enabled = true;

        // In a menu whose lines can be ticked, whether this one is
        std::optional<bool> Ticked;
    };

    // An item of the menu being drawn. Returns true when it was picked.
    bool DrawMenuLine(const MenuLine& line);

    // The line of a submenu. While it returns true the submenu's lines are drawn, ended by ImGui::EndMenu.
    [[nodiscard]] bool BeginSubmenuLine(std::string_view label, const std::optional<MenuIcon>& icon);

    // Before and after what begins a menu's window: a context menu, a submenu or a menu of the bar
    void PushMenuWindowStyle();
    void PopMenuWindowStyle();
}
