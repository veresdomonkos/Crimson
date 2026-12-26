#include "window_resize.hpp"

#include <cmath>

#include <imgui_internal.h>

namespace crimson::editor::ui
{
    void FollowWindowSize(ImVec2& previous)
    {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        const ImVec2 size = g.IO.DisplaySize;
        const ImVec2 before = previous;
        previous = size;

        if (before.x <= 0.0f || (before.x == size.x && before.y == size.y))
            return;

        int above = 0; // the level over the last dialog

        for (int level = 0; level < g.OpenPopupStack.Size; ++level)
        {
            ImGuiWindow* window = g.OpenPopupStack[level].Window;
            if (!window || !(window->Flags & ImGuiWindowFlags_Modal))
                continue;

            above = level + 1;
            ImVec2 dialog = window->SizeFull;

            // One sized by the screen keeps its share of it
            if (!(window->Flags & ImGuiWindowFlags_AlwaysAutoResize))
            {
                dialog.x = std::floor(dialog.x * size.x / before.x);
                ImGui::SetWindowSize(window, dialog);
            }

            ImGui::SetWindowPos(window, ImVec2(std::floor((size.x - dialog.x) * 0.5f), std::floor((size.y - dialog.y) * 0.5f)));
        }

        if (g.OpenPopupStack.Size > above)
            ImGui::ClosePopupToLevel(above, true);
    }
}
