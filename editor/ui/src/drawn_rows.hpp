#pragma once
#include <span>
#include <string_view>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/types.hpp"

// Where the rows of ui::props are, which what tests them clicks by, as ImGui keeps nothing about them
namespace crimson::editor::ui::props
{
    struct DrawnRow
    {
        ImGuiID Rows = 0; // the BeginRows it is in
        ImRect Value;     // from the label column to the right end, as tall as the row
    };

    // While the row of a dragged entry of a list is drawn, what names its value says so, for the label at the pointer
    void NameDraggedEntry(std::string_view text, std::string_view icon, ui::Color iconColor);

    // Those of the last frame that had any, from the first drawn to the last
    [[nodiscard]] std::span<const DrawnRow> DrawnRows();
}
