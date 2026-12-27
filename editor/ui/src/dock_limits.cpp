#include "dock_limits.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"

namespace crimson::editor::ui
{
    namespace
    {
        // The least size of each leaf that has a panel in it
        using LeastSizes = std::unordered_map<ImGuiID, ImVec2>;

        // A side that was made smaller for this frame, and what it goes back to
        struct Narrowed
        {
            ImGuiDockNode* Node;
            int Axis;
            float Before;
            float Now;
        };

        ImVec2 LeastSizeIn(DockSlot slot, float panelWidth = 0.0f)
        {
            const float slotWidth = slot == DockSlot::Right ? look::MinRightWidth : slot == DockSlot::Center ? look::MinCenterWidth : look::MinPanelWidth;
            const float height = slot == DockSlot::Center ? look::MinCenterHeight : look::MinPanelHeight;
            const float width = std::max(slotWidth, panelWidth);
            return ImVec2(std::round(theme::Scaled(width)), std::round(theme::Scaled(height)));
        }

        LeastSizes LeastSizesOf(std::span<Panel* const> panels)
        {
            LeastSizes sizes;

            for (const Panel* panel : panels)
            {
                const ImGuiWindow* window = panel->IsOpen() ? ImGui::FindWindowByName(panel->Info().Title.c_str()) : nullptr;
                if (!window || !window->DockNode)
                    continue;

                ImVec2& size = sizes[window->DockNode->ID];
                const ImVec2 least = LeastSizeIn(panel->Info().Slot, panel->Info().MinWidth);
                size = ImVec2(std::max(size.x, least.x), std::max(size.y, least.y));
            }

            return sizes;
        }

        bool IsSplit(const ImGuiDockNode& node)
        {
            return node.IsSplitNode() && node.ChildNodes[0]->IsVisible && node.ChildNodes[1]->IsVisible;
        }

        // A node that splits, but has one side that is shown, stands for that side
        const ImGuiDockNode& Shown(const ImGuiDockNode& node)
        {
            if (!node.IsSplitNode() || IsSplit(node))
                return node;

            return Shown(*node.ChildNodes[node.ChildNodes[0]->IsVisible ? 0 : 1]);
        }

        float LeastOfLeaf(const ImGuiDockNode& node, int axis, const LeastSizes& sizes)
        {
            // The middle keeps its room also while nothing is in it
            ImVec2 least = LeastSizeIn(node.IsCentralNode() ? DockSlot::Center : DockSlot::Left);

            if (const auto found = sizes.find(node.ID); found != sizes.end())
                least = ImVec2(std::max(least.x, found->second.x), std::max(least.y, found->second.y));

            return least[axis];
        }

        // The least a node can be along an axis with everything in it at its least
        float Least(const ImGuiDockNode& whole, int axis, const LeastSizes& sizes)
        {
            const ImGuiDockNode& node = Shown(whole);
            if (!IsSplit(node))
                return LeastOfLeaf(node, axis, sizes);

            const float first = Least(*node.ChildNodes[0], axis, sizes);
            const float second = Least(*node.ChildNodes[1], axis, sizes);

            return node.SplitAxis == axis ? first + ImGui::GetStyle().DockingSeparatorSize + second : std::max(first, second);
        }

        static bool HasMiddle(const ImGuiDockNode& node) { return node.IsCentralNode() || node.HasCentralNodeChild; }

        // What the part with the middle is along an axis with the middle at its least and its sides as they are set
        float Kept(const ImGuiDockNode& whole, int axis, const LeastSizes& sizes)
        {
            const ImGuiDockNode& node = Shown(whole);
            if (!IsSplit(node))
                return LeastOfLeaf(node, axis, sizes);

            const bool along = node.SplitAxis == axis;
            const auto kept = [&](const ImGuiDockNode& child)
            {
                if (HasMiddle(child))
                    return Kept(child, axis, sizes);

                const float least = Least(child, axis, sizes);
                return along ? std::max(least, child.SizeRef[axis]) : least;
            };

            const float first = kept(*node.ChildNodes[0]);
            const float second = kept(*node.ChildNodes[1]);

            return along ? first + ImGui::GetStyle().DockingSeparatorSize + second : std::max(first, second);
        }

        // The least a node can be when the splitter at one of its ends is dragged. ImGui takes that only from what touches the
        // splitter, and the rest keeps the size it has. The side is 0 for the splitter at the node's start and 1 for its end.
        float LeastDragged(const ImGuiDockNode& whole, int axis, int side, const LeastSizes& sizes)
        {
            const ImGuiDockNode& node = Shown(whole);
            if (!IsSplit(node))
                return LeastOfLeaf(node, axis, sizes);

            if (node.SplitAxis != axis)
                return std::max(LeastDragged(*node.ChildNodes[0], axis, side, sizes), LeastDragged(*node.ChildNodes[1], axis, side, sizes));

            return LeastDragged(*node.ChildNodes[side], axis, side, sizes) + ImGui::GetStyle().DockingSeparatorSize + node.ChildNodes[1 - side]->Size[axis];
        }

        // The split node whose splitter has the id, or null
        ImGuiDockNode* SplitterOf(ImGuiDockNode& node, ImGuiID id, ImGuiID host)
        {
            if (!node.IsSplitNode())
                return nullptr;

            // As ImGui names it: "##Splitter" under the node's id in the host window
            if (IsSplit(node) && ImHashStr("##Splitter", 0, ImHashData(&node.ID, sizeof(node.ID), host)) == id)
                return &node;

            if (ImGuiDockNode* found = SplitterOf(*node.ChildNodes[0], id, host))
                return found;

            return SplitterOf(*node.ChildNodes[1], id, host);
        }

        // Where the pointer may be while a splitter is dragged, so that neither of its sides gets smaller than its least.
        // A side that already is smaller stays as it is rather than jumping.
        ImVec2 HoldPointer(const ImGuiDockNode& split, const LeastSizes& sizes)
        {
            const ImGuiContext& g = *ImGui::GetCurrentContext();
            const int axis = split.SplitAxis;
            const ImGuiDockNode& first = *split.ChildNodes[0];
            const ImGuiDockNode& second = *split.ChildNodes[1];

            const float room = first.Size[axis] + second.Size[axis];
            const float lowest = std::min(LeastDragged(first, axis, 1, sizes), first.Size[axis]);
            const float highest = std::max(room - LeastDragged(second, axis, 0, sizes), first.Size[axis]);

            ImVec2 pointer = g.IO.MousePos;
            // ImGui takes the click from where the splitter can be taken hold of, which starts that much before the line
            const float start = first.Pos[axis] + g.ActiveIdClickOffset[axis] - g.WindowsBorderHoverPadding;
            pointer[axis] = start + std::clamp(pointer[axis] - start, lowest, highest);
            return pointer;
        }

        // Makes the sides give up what the middle lacks in a window of this size, down to their own least
        void FitSides(ImGuiDockNode& node, const ImVec2& size, const LeastSizes& sizes, std::vector<Narrowed>& narrowed)
        {
            if (!node.IsSplitNode())
                return;

            if (!IsSplit(node))
            {
                FitSides(*node.ChildNodes[node.ChildNodes[0]->IsVisible ? 0 : 1], size, sizes, narrowed);
                return;
            }

            const int axis = node.SplitAxis;
            const bool firstHasMiddle = HasMiddle(*node.ChildNodes[0]);

            // A split inside a side is by ratio, which ImGui sees to
            if (!firstHasMiddle && !HasMiddle(*node.ChildNodes[1]))
                return;

            ImGuiDockNode& side = *node.ChildNodes[firstHasMiddle ? 1 : 0];
            ImGuiDockNode& rest = *node.ChildNodes[firstHasMiddle ? 0 : 1];
            const float avail = size[axis] - ImGui::GetStyle().DockingSeparatorSize;

            // The right side gives way first: before the rest takes anything from its own sides. The others give way once the
            // rest is at its least.
            const bool right = axis == ImGuiAxis_X && firstHasMiddle;
            const float others = right ? Kept(rest, axis, sizes) : Least(rest, axis, sizes);

            const float wanted = side.SizeRef[axis];
            const float fitted = std::min(wanted, std::max(Least(side, axis, sizes), avail - others));

            if (fitted != wanted)
            {
                narrowed.push_back({ &side, axis, wanted, fitted });
                side.SizeRef[axis] = fitted;
            }

            ImVec2 restSize = size;
            restSize[axis] = avail - fitted;
            FitSides(rest, restSize, sizes, narrowed);
        }
    }

    void DockSpaceWithLimits(ImGuiID id, const ImVec2& size, ImGuiDockNodeFlags flags, std::span<Panel* const> panels)
    {
        ImGuiContext& g = *ImGui::GetCurrentContext();
        ImGuiDockNode* root = ImGui::DockBuilderGetNode(id);

        const ImVec2 pointer = g.IO.MousePos;
        std::vector<Narrowed> narrowed;

        // The nodes are as they were in the last frame, so a first one has nothing to limit yet
        if (root && root->HostWindow)
        {
            const LeastSizes sizes = LeastSizesOf(panels);

            FitSides(*root, size, sizes, narrowed);

            if (const ImGuiDockNode* split = g.ActiveId != 0 ? SplitterOf(*root, g.ActiveId, root->HostWindow->ID) : nullptr)
                g.IO.MousePos = HoldPointer(*split, sizes);
        }

        ImGui::DockSpace(id, size, flags);
        g.IO.MousePos = pointer;

        // The sides remember what they were set to, unless the splitter was just dragged to something else
        for (const Narrowed& side : narrowed)
        {
            if (side.Node->SizeRef[side.Axis] == side.Now)
                side.Node->SizeRef[side.Axis] = side.Before;
        }
    }

    void DrawSplitterHighlight(ImGuiID dockSpace)
    {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        ImGuiDockNode* root = ImGui::DockBuilderGetNode(dockSpace);
        if (!root || !root->HostWindow)
            return;

        const ImGuiID pointed = g.ActiveId != 0 ? g.ActiveId : g.HoveredId;
        const ImGuiDockNode* split = pointed != 0 ? SplitterOf(*root, pointed, root->HostWindow->ID) : nullptr;
        if (!split)
            return;

        const int axis = split->SplitAxis;
        const ImGuiDockNode& first = *split->ChildNodes[0];
        const float grow = std::floor((theme::Scaled(look::SplitterGrab) - g.Style.DockingSeparatorSize) * 0.5f);

        ImVec2 min = first.Pos;
        ImVec2 max(first.Pos.x + first.Size.x, first.Pos.y + first.Size.y);
        min[axis] = max[axis] - grow;
        max[axis] += g.Style.DockingSeparatorSize + grow;

        // Over the panels beside it, which are windows of their own
        ImGui::GetForegroundDrawList()->AddRectFilled(min, max, ToImU32(look::SplitterHover));
    }
}
