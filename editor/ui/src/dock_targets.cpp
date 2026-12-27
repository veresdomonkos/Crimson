#include "dock_targets.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"

namespace crimson::editor::ui
{
    namespace
    {
        struct Target
        {
            ImGuiDir Dir; // ImGuiDir_None is into the tabs
            bool Outer;   // at the edges of the whole dock space, rather than around the middle of one panel
            ImVec2 Center;
        };

        // The leaf under the point, or the split whose splitter it is on
        const ImGuiDockNode* NodeAt(const ImGuiDockNode& node, const ImVec2& at)
        {
            if (!node.IsVisible || !ImRect(node.Pos, ImVec2(node.Pos.x + node.Size.x, node.Pos.y + node.Size.y)).Contains(at))
                return nullptr;

            if (node.IsLeafNode())
                return &node;

            for (const ImGuiDockNode* child : node.ChildNodes)
            {
                if (const ImGuiDockNode* found = NodeAt(*child, at))
                    return found;
            }

            return &node;
        }

        // How big ImGui makes what it reacts to, by the room there is
        float HalfSize(const ImRect& parent)
        {
            const float font = ImGui::GetFontSize();
            return ImMin(font * 1.5f, ImMax(font * 0.5f, ImMin(parent.GetWidth(), parent.GetHeight()) / 8.0f));
        }

        // Whether ImGui takes the pointer to be on the target (DockNodeCalcDropRectsAndTestMousePos)
        bool Reacts(const Target& target, const ImRect& parent, const ImVec2& mouse)
        {
            const float half = HalfSize(parent);
            const bool upDown = target.Dir == ImGuiDir_Up || target.Dir == ImGuiDir_Down;
            const float longer = ImTrunc(target.Outer ? half * 1.5f : half);
            const float shorter = ImTrunc(half * (target.Outer ? 0.8f : 0.9f));

            ImVec2 size(upDown ? longer : shorter, upDown ? shorter : longer);
            if (target.Dir == ImGuiDir_None)
                size = ImVec2(longer, longer);

            ImRect hit(ImVec2(target.Center.x - size.x, target.Center.y - size.y), ImVec2(target.Center.x + size.x, target.Center.y + size.y));

            if (!target.Outer)
            {
                // Around the middle, the direction from it says which
                hit.Expand(ImTrunc(longer * 0.3f));

                const ImVec2 middle = ImTrunc(parent.GetCenter());
                const ImVec2 delta(mouse.x - middle.x, mouse.y - middle.y);
                const float distance = ImLengthSqr(delta);

                if (distance < (longer * 1.4f) * (longer * 1.4f))
                    return target.Dir == ImGuiDir_None;
                if (distance < (longer * 2.6f) * (longer * 2.6f))
                    {
                    const ImGuiDir toward = ImFabs(delta.x) > ImFabs(delta.y) ? (delta.x > 0.0f ? ImGuiDir_Right : ImGuiDir_Left)
                                                                               : (delta.y > 0.0f ? ImGuiDir_Down : ImGuiDir_Up);
                    return target.Dir == toward;
                }
            }

            return hit.Contains(mouse);
        }

        // Where the panel would go: a part of the node on that side (DockNodeCalcSplitRects)
        ImRect SplitOff(const ImRect& whole, ImGuiDir dir, const ImVec2& wanted)
        {
            const int axis = dir == ImGuiDir_Left || dir == ImGuiDir_Right ? 0 : 1;
            const float spacing = theme::Scaled(look::TabSpacing);
            const float available = whole.Max[axis] - whole.Min[axis] - spacing;
            const float size = wanted[axis] > 0.0f && wanted[axis] <= available * 0.5f ? wanted[axis] : ImTrunc(available * 0.5f);

            ImRect part = whole;
            if (dir == ImGuiDir_Right || dir == ImGuiDir_Down)
                part.Min[axis] = whole.Max[axis] - size;
            else
                part.Max[axis] = whole.Min[axis] + size;

            return part;
        }

        void DrawButton(ImDrawList& drawList, const Target& target, float side, bool pointed)
        {
            const ImVec2 min(std::round(target.Center.x - side * 0.5f), std::round(target.Center.y - side * 0.5f));
            const ImVec2 max(min.x + side, min.y + side);
            const float radius = theme::Scaled(look::Radius);
            const float line = std::round(theme::Scaled(theme::BorderSize));

            const float spread = theme::Scaled(look::DockShadowSpread) * 0.5f;
            const float down = theme::Scaled(look::DockShadowOffset);

            for (int layer = 0; layer < look::DockShadowLayers; ++layer)
            {
                const float grow = spread - 2.0f * spread * static_cast<float>(layer) / static_cast<float>(look::DockShadowLayers - 1);
                drawList.AddRectFilled(ImVec2(min.x - grow, min.y + down - grow), ImVec2(max.x + grow, max.y + down + grow),
                    ToImU32(look::DockShadowLayer), std::max(0.0f, radius + grow));
            }

            drawList.AddRectFilled(min, max, ToImU32(pointed ? look::Selection : look::DockButton), radius);
            if (!pointed)
                drawList.AddRect(min, max, ToImU32(look::DockButtonBorder), radius, ImDrawFlags_None, line);

            // A picture of a panel, with the half that the dragged one would get
            const float unit = side / look::DockButtonSize;
            const ImVec2 size(std::round(look::DockPictureWidth * unit), std::round(look::DockPictureHeight * unit));
            const ImVec2 from(std::round(min.x + (side - size.x) * 0.5f), std::round(min.y + (side - size.y) * 0.5f));
            const ImVec2 to(from.x + size.x, from.y + size.y);
            const ImU32 ink = ToImU32(pointed ? theme::TextOnAccent : theme::TextMuted);

            ImRect half(from, to);
            if (target.Dir == ImGuiDir_Left) half.Max.x = std::round(from.x + size.x * 0.5f);
            if (target.Dir == ImGuiDir_Right) half.Min.x = std::round(from.x + size.x * 0.5f);
            if (target.Dir == ImGuiDir_Up) half.Max.y = std::round(from.y + size.y * 0.5f);
            if (target.Dir == ImGuiDir_Down) half.Min.y = std::round(from.y + size.y * 0.5f);

            drawList.AddRectFilled(half.Min, half.Max, ink);
            drawList.AddRect(from, to, ink, 0.0f, ImDrawFlags_None, line);
        }
    }

    bool IsDraggingWindow()
    {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        return g.DragDropActive && g.DragDropPayload.IsDataType(IMGUI_PAYLOAD_TYPE_WINDOW);
    }

    void DrawDockTargets()
    {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        if (!IsDraggingWindow() || !g.MovingWindow || !g.HoveredWindowUnderMovingWindow || ImGui::GetTopMostPopupModal())
            return;

        ImGuiWindow* payload = *static_cast<ImGuiWindow**>(g.DragDropPayload.Data);
        ImGuiWindow* hovered = g.HoveredWindowUnderMovingWindow;
        const ImVec2 mouse = g.IO.MousePos;

        if ((hovered->RootWindowDockTree->Flags & ImGuiWindowFlags_NoDocking) || hovered->RootWindowDockTree == g.MovingWindow->RootWindowDockTree)
            return;

        // The node under the pointer and the window it is in, which ImGui takes the drop in: what is pointed at is the node's
        // host, where its tabs are, or a window docked in it
        const ImGuiDockNode* node = hovered->DockNodeAsHost ? NodeAt(*hovered->DockNodeAsHost, mouse) : hovered->RootWindow->DockNode;
        if (hovered->DockNodeAsHost && !node)
            return;

        ImGuiWindow* host = node && node->HostWindow ? node->HostWindow : hovered->RootWindowDockTree;

        ImGuiDockNode* at = const_cast<ImGuiDockNode*>(node);
        ImGuiDockNode* root = at ? ImGui::DockNodeGetRootNode(at) : nullptr;
        const bool outer = at && (at->ParentNode || at->IsCentralNode() || !at->IsLeafNode());
        const bool inner = !at || at->IsLeafNode();
        const bool alone = at && !at->ParentNode && at->IsCentralNode(); // whose sides are the outer ones

        std::vector<Target> targets;
        const auto add = [&](ImGuiDockNode* in, bool atEdge, int dir)
        {
            ImVec2 center;
            if (ImGui::DockContextCalcDropPosForDocking(host, in, payload, nullptr, static_cast<ImGuiDir>(dir), atEdge, &center))
                targets.push_back({ static_cast<ImGuiDir>(dir), atEdge, center });
        };

        for (int dir = ImGuiDir_None; dir < ImGuiDir_COUNT; ++dir)
        {
            if (inner && !(alone && dir != ImGuiDir_None))
                add(at, false, dir);
            if (outer && dir != ImGuiDir_None)
                add(root, true, dir);
        }

        const auto rectOf = [&](const Target& target)
        {
            const ImGuiDockNode* whole = target.Outer ? root : at && !at->IsVisible ? root : at;
            return whole ? ImRect(whole->Pos, ImVec2(whole->Pos.x + whole->Size.x, whole->Pos.y + whole->Size.y)) : host->Rect();
        };

        // The ones at the edges go before those of a panel
        const Target* pointed = nullptr;
        for (const bool atEdge : { true, false })
        {
            for (const Target& target : targets)
            {
                if (!pointed && target.Outer == atEdge && Reacts(target, rectOf(target), mouse))
                    pointed = &target;
            }
        }

        ImDrawList& drawList = *ImGui::GetForegroundDrawList(host->Viewport);
        const float head = std::round(theme::Scaled(look::TabHeadHeight));

        // The preview: the side that is pointed at, or all of the panel but its head, which a drop on the tabs also fills
        std::optional<ImRect> preview;
        if (pointed)
        {
            preview = rectOf(*pointed);
            if (pointed->Dir == ImGuiDir_None)
                preview->Min.y += head;
            else
                preview = SplitOff(*preview, pointed->Dir, payload->Size);
        }
        else if (inner)
        {
            const bool center = std::ranges::any_of(targets, [](const Target& target) { return target.Dir == ImGuiDir_None; });
            const ImRect whole = at ? ImRect(at->Pos, ImVec2(at->Pos.x + at->Size.x, at->Pos.y + at->Size.y)) : host->Rect();

            if (center && ImRect(whole.Min, ImVec2(whole.Max.x, whole.Min.y + head)).Contains(mouse))
                preview = ImRect(ImVec2(whole.Min.x, whole.Min.y + head), whole.Max);
        }

        if (preview)
        {
            Color fill = look::Accent;
            fill.A = look::DockPreviewAlpha;
            drawList.AddRectFilled(preview->Min, preview->Max, ToImU32(fill));
            drawList.AddRect(preview->Min, preview->Max, ToImU32(look::Accent), 0.0f, ImDrawFlags_None, std::round(theme::Scaled(theme::BorderSize)));
        }

        for (const Target& target : targets)
        {
            // Smaller where ImGui's place for it is
            const float side = std::round(std::min(theme::Scaled(look::DockButtonSize), HalfSize(rectOf(target)) * 1.8f));
            DrawButton(drawList, target, side, &target == pointed);
        }
    }
}
