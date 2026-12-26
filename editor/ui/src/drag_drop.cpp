#include "crimson/editor/ui/drag_drop.hpp"

#include <cstring>
#include <string>

#include <imgui.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"

namespace crimson::editor::ui::drag_drop
{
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
        void Source(std::string_view type, const void* data, std::size_t size, std::string_view label)
        {
            if (!ImGui::BeginDragDropSource())
                return;

            ImGui::SetDragDropPayload(std::string(type).c_str(), data, size);
            ImGui::TextUnformatted(label.data(), label.data() + label.size());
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

        bool AcceptRow(std::string_view type, void* out, std::size_t size, bool into, RowZone& zone, const std::function<bool(const void*)>& accepts)
        {
            if (IsLastItemDisabled() || !ImGui::BeginDragDropTarget())
                return false;

            const std::string name(type);
            bool dropped = false;

            if (const ImGuiPayload* payload = ImGui::GetDragDropPayload(); payload && payload->IsDataType(name.c_str()) && payload->DataSize == static_cast<int>(size) && accepts(payload->Data))
            {
                const Rect row = Rect{ FromImVec2(ImGui::GetItemRectMin()), FromImVec2(ImGui::GetItemRectMax()) };
                zone = ZoneAt(row, ImGui::GetMousePos().y, into);

                if (zone == RowZone::Into)
                {
                    DrawHighlight(row, 0.0f);
                }
                else
                {
                    const float y = zone == RowZone::Before ? row.Min.y : row.Max.y;
                    ImGui::GetWindowDrawList()->AddLine(ImVec2(row.Min.x, y), ImVec2(row.Max.x, y), ToImU32(look::Accent), look::AccentLineSize);
                }

                if (ImGui::AcceptDragDropPayload(name.c_str(), ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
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

    RowZone ZoneAt(const Rect& row, float mouseY, bool into)
    {
        const float height = row.Max.y - row.Min.y;

        if (!into)
            return mouseY < row.Min.y + height * 0.5f ? RowZone::Before : RowZone::After;

        constexpr float kEdge = 0.25f;

        if (mouseY < row.Min.y + height * kEdge)
            return RowZone::Before;

        return mouseY > row.Max.y - height * kEdge ? RowZone::After : RowZone::Into;
    }

    void Highlight(const Rect& rect)
    {
        DrawHighlight(rect, theme::Scaled(look::Radius));
    }
}
