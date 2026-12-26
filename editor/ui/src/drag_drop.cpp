#include "crimson/editor/ui/drag_drop.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "drag_label.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"

namespace crimson::editor::ui::drag_drop
{
    // What the label at the pointer says, as the last source gave it
    static struct
    {
        std::string Type; // of the payload it is for
        std::string Text;
        std::string Icon;
        Color IconColor;
    } s_label;

    static bool s_ownDrag = false; // the layer drags something itself this frame

    void Label(std::string_view label, std::string_view icon, Color iconColor)
    {
        s_label = { {}, std::string(label), std::string(icon), iconColor };
        s_ownDrag = true;
    }

    void CancelOnEscape()
    {
        if (ImGui::GetDragDropPayload() && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            ImGui::ClearDragDrop();
            ImGui::ClearActiveID();
        }
    }

    void DrawLabel()
    {
        const bool ownDrag = std::exchange(s_ownDrag, false);
        // ImGui drags things of its own, such as a panel by its tab, which have no label
        const ImGuiPayload* payload = ImGui::GetDragDropPayload();
        if (!ownDrag && !(payload && payload->IsDataType(s_label.Type.c_str())))
            return;

        const ImGuiContext& context = *ImGui::GetCurrentContext();
        const float alpha = ownDrag || context.DragDropAcceptIdCurr != 0 ? 1.0f : look::RefusedAlpha;

        const FontScope small(theme::FontSmall);
        const char* text = s_label.Text.c_str();
        const ImVec2 textSize = ImGui::CalcTextSize(text);
        const float iconWidth = s_label.Icon.empty() ? 0.0f : theme::Scaled(look::RowPartWidth + look::DragLabelGap);
        const float padding = theme::Scaled(look::DragLabelPaddingX);
        const float height = std::round(theme::Scaled(look::DragLabelHeight));

        const ImVec2 mouse = ImGui::GetMousePos();
        const ImVec2 min(mouse.x + theme::Scaled(look::DragLabelRight), mouse.y + theme::Scaled(look::DragLabelDown));
        const ImVec2 max(min.x + padding * 2.0f + iconWidth + textSize.x, min.y + height);
        const float y = std::round((min.y + max.y - ImGui::GetFontSize()) * 0.5f);

        ImDrawList* drawList = ImGui::GetForegroundDrawList();
        drawList->AddRectFilled(min, max, ToImU32(WithAlpha(look::DragLabelBackground, look::DragLabelBackground.A * alpha)), theme::Scaled(look::Radius));

        if (!s_label.Icon.empty())
            drawList->AddText(ImVec2(min.x + padding, y), ToImU32(WithAlpha(s_label.IconColor, alpha)), s_label.Icon.c_str());

        drawList->AddText(ImVec2(min.x + padding + iconWidth, y), ToImU32(WithAlpha(look::DragLabelText, alpha)), text);
    }

    // ImGui lets a disabled item take a drop, which would change what can't be changed
    static bool IsLastItemDisabled() { return (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0; }

    static void DrawHighlight(const Rect& rect, float rounding)
    {
        if (IsLastItemDisabled() || !ImGui::IsMouseHoveringRect(ToImVec2(rect.Min), ToImVec2(rect.Max)))
            return;

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(ToImVec2(rect.Min), ToImVec2(rect.Max), ImGui::GetColorU32(ImGuiCol_DragDropTargetBg), rounding);
        drawList->AddRect(ToImVec2(rect.Min), ToImVec2(rect.Max), ImGui::GetColorU32(ImGuiCol_DragDropTarget), rounding, 0, ImGui::GetStyle().DragDropTargetBorderSize);
    }

    namespace detail
    {
        void Source(std::string_view type, const void* data, std::size_t size, std::string_view label, std::string_view icon, Color iconColor)
        {
            if (!ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip))
                return;

            ImGui::SetDragDropPayload(std::string(type).c_str(), data, size);
            s_label = { std::string(type), std::string(label), std::string(icon), iconColor };
            ImGui::EndDragDropSource();
        }

        bool Accept(std::string_view type, void* out, std::size_t size, DropLook look, const std::function<bool(const void*)>& accepts)
        {
            if (IsLastItemDisabled() || !ImGui::BeginDragDropTarget())
                return false;

            const std::string name(type);
            bool dropped = false;

            if (const ImGuiPayload* payload = ImGui::GetDragDropPayload(); payload && payload->IsDataType(name.c_str()) && payload->DataSize == static_cast<int>(size))
            {
                const ImGuiDragDropFlags flags = look == DropLook::None ? ImGuiDragDropFlags_AcceptNoDrawDefaultRect : ImGuiDragDropFlags_None;

                if (accepts(payload->Data) && ImGui::AcceptDragDropPayload(name.c_str(), flags))
                {
                    std::memcpy(out, payload->Data, size);
                    dropped = true;
                }
            }

            ImGui::EndDragDropTarget();
            return dropped;
        }

        bool AcceptArea(std::string_view type, void* out, std::size_t size, const Rect& area, const std::function<bool(const void*)>& takes)
        {
            ImGuiWindow* window = ImGui::GetCurrentWindow();
            const ImRect bb(ToImVec2(area.Min), ToImVec2(area.Max));

            if (IsLastItemDisabled() || !ImGui::BeginDragDropTargetCustom(bb, window->GetID("##DropArea")))
                return false;

            const std::string name(type);
            bool dropped = false;

            if (const ImGuiPayload* payload = ImGui::GetDragDropPayload(); payload && payload->IsDataType(name.c_str()) && payload->DataSize == static_cast<int>(size))
            {
                if (takes(payload->Data) && ImGui::AcceptDragDropPayload(name.c_str(), ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
                {
                    std::memcpy(out, payload->Data, size);
                    dropped = true;
                }
            }

            ImGui::EndDragDropTarget();
            return dropped;
        }

        const void* Peek(std::string_view type, std::size_t size)
        {
            const ImGuiPayload* payload = ImGui::GetDragDropPayload();
            if (!payload || !payload->IsDataType(std::string(type).c_str()) || payload->DataSize != static_cast<int>(size))
                return nullptr;

            return payload->Data;
        }
    }

    glm::vec2 GrabbedAt()
    {
        return FromImVec2(ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left]);
    }

    void ScrollAtEdges()
    {
        if (ImGui::GetDragDropPayload())
            ScrollAtWindowEdges();
    }

    void ScrollAtWindowEdges()
    {
        const ImRect area = ImGui::GetCurrentWindow()->InnerRect;
        const ImVec2 mouse = ImGui::GetMousePos();
        if (mouse.x < area.Min.x || mouse.x > area.Max.x || mouse.y < area.Min.y || mouse.y > area.Max.y)
            return;

        const float edge = theme::Scaled(look::ScrollEdge);
        const float step = theme::Scaled(look::ScrollSpeed) * ImGui::GetIO().DeltaTime;

        if (mouse.y < area.Min.y + edge)
            ImGui::SetScrollY(std::max(0.0f, ImGui::GetScrollY() - step));
        else if (mouse.y > area.Max.y - edge)
            ImGui::SetScrollY(std::min(ImGui::GetScrollMaxY(), ImGui::GetScrollY() + step));
    }

    void InsertionLine(float x, float y)
    {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const float half = theme::Scaled(look::AccentLineSize) * 0.5f;
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x, y - half), ImVec2(window->InnerRect.Max.x, y + half), ToImU32(look::Focus));
    }

    void Highlight(const Rect& rect)
    {
        DrawHighlight(rect, theme::Scaled(look::Radius));
    }
}
