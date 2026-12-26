#include "crimson/editor/ui/linear_color.hpp"

#include <algorithm>
#include <array>

#include <imgui.h>

namespace crimson::editor::ui::linear_color
{
    bool Edit(const char* label, float* linearColor, int channels)
    {
        std::array<float, 4> shown{};

        for (int i = 0; i < 3; ++i)
            shown[i] = ToSrgb(std::max(linearColor[i], 0.0f));

        if (channels == 4)
            shown[3] = linearColor[3];

        // Only a bar of the color, with the numbers in its popup, as four fields don't fit a narrow panel
        const ImVec4 color(shown[0], shown[1], shown[2], channels == 4 ? shown[3] : 1.0f);
        const ImGuiColorEditFlags flags = channels == 4 ? ImGuiColorEditFlags_AlphaPreviewHalf : ImGuiColorEditFlags_NoAlpha;

        ImGui::PushID(label);

        if (ImGui::ColorButton("##Bar", color, flags | ImGuiColorEditFlags_NoTooltip, ImVec2(ImGui::CalcItemWidth(), ImGui::GetFrameHeight())))
            ImGui::OpenPopup("##Picker");

        // A faint edge, so a color as dark as the panel is still seen
        const float radius = ImGui::GetStyle().FrameRounding;
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 255, 255, 28), radius);

        bool edited = false;

        if (ImGui::BeginPopup("##Picker"))
        {
            edited = channels == 4
                ? ImGui::ColorPicker4("##Value", shown.data(), ImGuiColorEditFlags_AlphaBar)
                : ImGui::ColorPicker3("##Value", shown.data());

            ImGui::EndPopup();
        }

        ImGui::PopID();

        if (!edited)
            return false;

        for (int i = 0; i < 3; ++i)
            linearColor[i] = FromSrgb(shown[i]);

        if (channels == 4)
            linearColor[3] = shown[3];

        return true;
    }
}
