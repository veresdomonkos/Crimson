#include "crimson/editor/ui/split_view.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"

namespace crimson::editor::ui
{
    SplitPanes Split(std::string_view id, const Rect& area, float& firstWidth, float leastFirst, float leastSecond, float stackedShare)
    {
        const float line = std::round(theme::Scaled(theme::BorderSize));
        const glm::vec2 size = area.Size();

        if (size.x < theme::Scaled(leastFirst + leastSecond))
        {
            const float height = std::round(size.y * stackedShare);
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(area.Min.x, area.Min.y + height), ImVec2(area.Max.x, area.Min.y + height + line),
                ToImU32(theme::Border));

            return { { area.Min, { area.Max.x, area.Min.y + height } }, { { area.Min.x, area.Min.y + height + line }, area.Max } };
        }

        // Kept as it was asked for, so a narrow window doesn't shrink it for good
        float first = std::round(std::clamp(theme::Scaled(firstWidth), theme::Scaled(leastFirst), size.x - theme::Scaled(leastSecond)));
        float second = size.x - first - line;

        const ImRect handle(ImVec2(area.Min.x + first, area.Min.y), ImVec2(area.Min.x + first + line, area.Max.y));
        const float grab = std::round((theme::Scaled(look::SplitterGrab) - line) * 0.5f);

        if (ImGui::SplitterBehavior(handle, ImGui::GetID(std::string(id).c_str()), ImGuiAxis_X, &first, &second,
                theme::Scaled(leastFirst), theme::Scaled(leastSecond), grab))
            firstWidth = first / theme::Scaled(1.0f);

        return { { area.Min, { area.Min.x + first, area.Max.y } }, { { area.Min.x + first + line, area.Min.y }, area.Max } };
    }
}
