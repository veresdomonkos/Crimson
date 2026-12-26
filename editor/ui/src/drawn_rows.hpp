#pragma once
#include <span>

#include <imgui.h>
#include <imgui_internal.h>

// Where the rows of ui::props are, which what tests them clicks by, as ImGui keeps nothing about them
namespace crimson::editor::ui::props
{
    struct DrawnRow
    {
        ImGuiID Rows = 0; // the BeginRows it is in
        ImRect Value;     // from the label column to the right end, as tall as the row
    };

    // Those of the last frame that had any, from the first drawn to the last
    [[nodiscard]] std::span<const DrawnRow> DrawnRows();
}
