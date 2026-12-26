#pragma once
#include <span>

#include <imgui.h>

#include "crimson/editor/ui/panel.hpp"

// ImGui has one smallest size for every docked window, and takes what a smaller editor window lacks from the middle only.
// The dock space gets its least sizes here instead, by the panels that are in each node.
namespace crimson::editor::ui
{
    // ImGui::DockSpace, in which no splitter can be dragged past what a panel needs, and in which the sides give up room
    // when the middle would get too small. A side that gave room up gets it back when the window has it again.
    void DockSpaceWithLimits(ImGuiID id, const ImVec2& size, ImGuiDockNodeFlags flags, std::span<Panel* const> panels);

    // Lights up the splitter that is pointed at or dragged, wider than its line. Call after the dock space.
    void DrawSplitterHighlight(ImGuiID dockSpace);
}
