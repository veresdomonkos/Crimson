#include "rescale.hpp"

#include <imgui_internal.h>

namespace crimson::editor::ui
{
    void RescaleLayout(float ratio)
    {
        ImGuiContext& g = *ImGui::GetCurrentContext();

        for (const ImGuiStoragePair& entry : g.DockContext.Nodes.Data)
        {
            if (auto* node = static_cast<ImGuiDockNode*>(entry.val_p))
                node->SizeRef = ImVec2(ImTrunc(node->SizeRef.x * ratio), ImTrunc(node->SizeRef.y * ratio));
        }

        // The windows of settings don't dock and keep no saved size
        constexpr ImGuiWindowFlags kSettings = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar;

        for (ImGuiWindow* window : g.Windows)
        {
            if (window->Active && (window->Flags & kSettings) == kSettings && !(window->Flags & (ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Popup | ImGuiWindowFlags_NoResize)))
                ImGui::SetWindowSize(window, ImVec2(ImTrunc(window->SizeFull.x * ratio), ImTrunc(window->SizeFull.y * ratio)));
        }
    }
}
