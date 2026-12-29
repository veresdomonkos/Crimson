#include "crimson/editor/ui/axis_widget.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <ranges>
#include <vector>

#include <glm/mat3x3.hpp>
#include <imgui.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "placement.hpp"

namespace crimson::editor::ui
{
    namespace
    {
        struct AxisEnd
        {
            const char* Label;
            glm::vec3 Direction;
            Color Tint;
            bool Positive;

            glm::vec2 Start{ 0.0f }; // of its line, on the cube
            glm::vec2 Center{ 0.0f };
            float Nearness = 0.0f;
            bool Hot = false;
        };

        // From the middle of the axes to the farthest edge of an end
        float Reach()
        {
            return theme::Scaled(look::AxisLength) + theme::Scaled(look::AxisEndRadius);
        }

        glm::vec2 CenterIn(const Rect& picture)
        {
            const float inset = theme::Scaled(look::FloatingBarInset) + Reach();
            return { picture.Max.x - inset, picture.Min.y + inset };
        }

        Color Darkened(Color color, float amount)
        {
            return { color.R * amount, color.G * amount, color.B * amount, color.A };
        }

        // Where a point of the cube is on the screen, from its middle and as the view turns it
        glm::vec2 OnCube(glm::vec2 center, const glm::vec3& seen, bool orthographic)
        {
            // How far the eye is from the cube, in its sizes. Near, for so small a cube to show the perspective.
            constexpr float kEyeDistance = 2.5f;

            const float eye = theme::Scaled(look::AxisCubeSize) * kEyeDistance;
            const float scale = orthographic ? 1.0f : eye / (eye - seen.z);
            return center + glm::vec2(seen.x, -seen.y) * scale;
        }

        // As its outline, for it to be one shape without edges in it
        void DrawCube(glm::vec2 center, const glm::mat3& turn, bool orthographic, bool hot)
        {
            const float half = theme::Scaled(look::AxisCubeSize) * 0.5f;
            std::array<glm::vec2, 8> corners;

            for (size_t index = 0; index < corners.size(); ++index)
            {
                const glm::vec3 corner(index & 1 ? half : -half, index & 2 ? half : -half, index & 4 ? half : -half);
                corners[index] = OnCube(center, turn * corner, orthographic);
            }

            std::ranges::sort(corners, [](glm::vec2 a, glm::vec2 b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });

            // Around the corners, first along one side and then back along the other, leaving out those that lie inside
            std::vector<ImVec2> outline;
            const auto walk = [&](const auto& points)
            {
                const size_t start = outline.size();

                for (const glm::vec2 point : points)
                {
                    while (outline.size() >= start + 2)
                    {
                        const glm::vec2 last = FromImVec2(outline.back());
                        const glm::vec2 way = last - FromImVec2(outline[outline.size() - 2]);
                        const glm::vec2 next = point - last;
                        if (way.x * next.y - way.y * next.x > 0.01f)
                            break;

                        outline.pop_back();
                    }

                    outline.push_back(ToImVec2(point));
                }

                outline.pop_back(); // the other side starts with it
            };

            walk(corners);
            walk(corners | std::views::reverse);

            ImGui::GetWindowDrawList()->AddConvexPolyFilled(outline.data(), static_cast<int>(outline.size()),
                                                           ToImU32(hot ? theme::TextOnAccent : look::AxisCube));
        }

        void DrawEnd(const AxisEnd& end)
        {
            ImDrawList* list = ImGui::GetWindowDrawList();
            const float radius = theme::Scaled(look::AxisEndRadius);
            const float line = theme::Scaled(look::AxisLineSize);

            list->AddLine(ToImVec2(end.Start), ToImVec2(end.Center), ToImU32(end.Tint), line);

            const Color fill = end.Positive ? end.Tint : Darkened(end.Tint, look::AxisNegativeShade);
            list->AddCircleFilled(ToImVec2(end.Center), radius, ToImU32(fill));

            // Inside the circle, so both ends are as big
            if (end.Hot || !end.Positive)
                list->AddCircle(ToImVec2(end.Center), radius - line * 0.5f, ToImU32(end.Hot ? theme::TextOnAccent : end.Tint), 0, line);

            const FontScope font(Font::Bold, theme::FontSmall);
            const ImVec2 size = ImGui::CalcTextSize(end.Label);
            const Color text = end.Positive ? theme::AppBackground : end.Hot ? theme::TextOnAccent : look::MutedOnLit;
            list->AddText(ImVec2(std::round(end.Center.x - size.x * 0.5f), std::round(end.Center.y - size.y * 0.5f)), ToImU32(text), end.Label);
        }
    }

    AxisClick AxisWidget(const Rect& picture, const glm::mat4& view, bool orthographic, bool enabled)
    {
        const float radius = theme::Scaled(look::AxisEndRadius);
        const float length = theme::Scaled(look::AxisLength);
        const float cube = theme::Scaled(look::AxisCubeSize);
        const glm::vec2 center = CenterIn(picture);
        const glm::mat3 turn(view);

        std::array<AxisEnd, 6> ends = { {
            { "X", { 1.0f, 0.0f, 0.0f }, look::AxisEndX, true },
            { "Y", { 0.0f, 1.0f, 0.0f }, look::AxisEndY, true },
            { "Z", { 0.0f, 0.0f, 1.0f }, look::AxisEndZ, true },
            { "-X", { -1.0f, 0.0f, 0.0f }, look::AxisEndX, false },
            { "-Y", { 0.0f, -1.0f, 0.0f }, look::AxisEndY, false },
            { "-Z", { 0.0f, 0.0f, -1.0f }, look::AxisEndZ, false }
        } };

        for (AxisEnd& end : ends)
        {
            const glm::vec3 seen = turn * end.Direction;
            end.Start = OnCube(center, seen * cube * 0.5f, orthographic);
            end.Center = center + glm::vec2(seen.x, -seen.y) * length;
            end.Nearness = seen.z;
        }

        std::ranges::sort(ends, std::ranges::greater{}, &AxisEnd::Nearness);

        PlaceItem();
        const IdScope scope("AxisWidget");
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        AxisClick clicked;
        bool cubeHot = false;

        const auto button = [&](const char* id, glm::vec2 middle, float half, bool& hot)
        {
            ImGui::SetCursorScreenPos(ToImVec2(middle - half));
            const bool pressed = ImGui::InvisibleButton(id, ImVec2(half * 2.0f, half * 2.0f));
            hot = enabled && ImGui::IsItemHovered();
            return pressed && enabled;
        };

        // The ends in front of the cube, and then those behind it
        const auto behind = std::ranges::find_if(ends, [](const AxisEnd& end) { return end.Nearness < 0.0f; });

        const auto endButtons = [&](auto from, auto to)
        {
            for (auto end = from; end != to; ++end)
            {
                if (button(end->Label, end->Center, radius, end->Hot))
                    clicked.End = end->Direction;
            }
        };

        // From the front, as the first of the buttons at one place is the one that gets the mouse
        endButtons(ends.begin(), behind);
        clicked.Cube = button("Cube", center, cube * 0.75f, cubeHot);
        endButtons(behind, ends.end());

        ImGui::SetCursorScreenPos(cursor);

        // And drawn from the back
        for (auto end = ends.end(); end != behind;)
            DrawEnd(*--end);

        DrawCube(center, turn, orthographic, cubeHot);

        for (auto end = behind; end != ends.begin();)
            DrawEnd(*--end);

        return clicked;
    }

    bool AxisCaption(const Rect& picture, std::string_view text, bool enabled)
    {
        const FontScope font(theme::FontSmall);
        const ImVec2 padding(theme::Scaled(theme::SpaceXS), theme::Scaled(theme::SpaceXS) * 0.5f);
        const ImVec2 size = ImGui::CalcTextSize(text.data(), text.data() + text.size());
        const glm::vec2 center = CenterIn(picture);
        const ImVec2 at(std::round(center.x - size.x * 0.5f), std::round(center.y + Reach() + theme::Scaled(look::AxisCaptionGap)));

        PlaceItem();
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(at.x - padding.x, at.y - padding.y));
        const bool clicked = ImGui::InvisibleButton("AxisCaption", ImVec2(size.x + padding.x * 2.0f, size.y + padding.y * 2.0f));
        const bool hot = enabled && ImGui::IsItemHovered();
        ImGui::SetCursorScreenPos(cursor);

        // With a shadow, for it to be read over what is light
        ImDrawList* list = ImGui::GetWindowDrawList();
        const float shadow = theme::Scaled(1.0f);
        list->AddText(ImVec2(at.x + shadow, at.y + shadow), ToImU32(theme::AppBackground), text.data(), text.data() + text.size());
        list->AddText(at, ToImU32(hot ? theme::TextOnAccent : theme::Text), text.data(), text.data() + text.size());

        return clicked && enabled;
    }
}
