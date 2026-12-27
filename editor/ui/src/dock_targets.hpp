#pragma once

// The editor's own docking targets and preview. ImGui keeps where they react and what a drop does, and draws nothing of
// them that can be seen: its colors for them are transparent.
namespace crimson::editor::ui
{
    // Whether a panel is being dragged, as of the last frame
    [[nodiscard]] bool IsDraggingWindow();

    // Draws them over everything, for where a dragged panel is now. Call after the windows of the frame.
    void DrawDockTargets();
}
