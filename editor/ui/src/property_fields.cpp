#include "crimson/editor/ui/property_fields.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "controls.hpp"
#include "drag_label.hpp"
#include "drawn_rows.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/linear_color.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "menu_lines.hpp"
#include "placement.hpp"
#include "surface.hpp"
#include "text_line.hpp"

namespace crimson::editor::ui::props
{
    constexpr const char* kResetPopup = "##Reset";

    // The row being drawn. Rows don't nest, so it can be kept here.
    struct OpenRow
    {
        float Left = 0.0f;
        float Top = 0.0f;
        float Height = 0.0f; // the least, which a taller value makes more
        float Below = 0.0f;  // under the value
        float Indent = 0.0f; // of its value
        std::optional<size_t> Entry; // of a list, which has an x after its value
        bool Faded = false;          // it is the entry that is being dragged
    };

    struct OpenList
    {
        ImGuiID Id = 0;
        ListKind Kind = ListKind::Fixed;
        size_t Count = 0;
        std::string Label;
        float NameX = 0.0f; // where its name starts
        float Top = 0.0f;   // of the line left of the entries
        std::vector<float> EntryTops;
        std::optional<ListEdit> Edit;
    };

    static OpenRow s_row;
    static bool s_resetClicked = false;
    static std::vector<OpenList> s_openLists;
    static std::string s_tooltip;
    static std::optional<size_t> s_nextEntry;

    // The entry that is dragged by its grip
    static ImGuiID s_grip = 0;
    static ImGuiID s_draggedList = 0;
    static size_t s_draggedEntry = 0;

    // What the label at the pointer says of it: its list and number, or what its field names
    static struct
    {
        std::string Text;
        std::string Icon;
        ui::Color IconColor;
    } s_entryLabel;

    // At 100%, and the same in every panel
    static float s_labelWidth = look::LabelColumnWidth;
    static float s_labelDragStart = 0.0f;

    // The number that is being dragged, and what it was before it was dragged or typed
    static ImGuiID s_dragged = 0;
    static ImGuiDataTypeStorage s_before;

    static std::vector<DrawnRow> s_drawnRows;
    static int s_drawnFrame = -1;

    float LabelWidth()
    {
        return s_labelWidth;
    }

    void SetLabelWidth(float width)
    {
        s_labelWidth = width > 0.0f ? width : look::LabelColumnWidth;
    }

    std::span<const DrawnRow> DrawnRows()
    {
        return s_drawnRows;
    }

    void NameDraggedEntry(std::string_view text, std::string_view icon, ui::Color iconColor)
    {
        if (s_row.Faded)
            s_entryLabel = { std::string(text), std::string(icon), iconColor };
    }

    static bool RightClickedLastItem()
    {
        return ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && ImGui::IsMouseReleased(ImGuiMouseButton_Right);
    }

    // Picking the reset only does something if the value isn't at its default already
    template <typename T>
    static bool ApplyReset(bool picked, T& value, const T* reset)
    {
        if (!picked || !reset || value == *reset)
            return false;

        value = *reset;
        return true;
    }

    float ClampLabelWidth(float width, float panelWidth)
    {
        const float least = theme::Scaled(look::LeastLabelWidth);
        return std::clamp(width, least, std::max(least, panelWidth - theme::Scaled(look::LeastValueRoom)));
    }

    std::string NumberText(float value)
    {
        // The longest floats, the least and the largest, are under 50 characters written out
        std::array<char, 64> buffer{};
        const auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::fixed);
        const std::string_view text(buffer.data(), end);

        return std::string(text == "-0" ? "0" : text);
    }

    static std::string NumberText(int value) { return std::to_string(value); }

    // The text cut off before a place, fading out towards it, so that it shows that it goes on
    static void DrawFadedText(ImDrawList& drawList, const ImRect& field, ImVec2 at, float right, const std::string& text)
    {
        drawList.PushClipRect(field.Min, ImVec2(right, field.Max.y), true);

        const int first = drawList.VtxBuffer.Size;
        drawList.AddText(at, ImGui::GetColorU32(ImGuiCol_Text), text.c_str());

        const float fade = std::min(theme::Scaled(look::NumberFade), (right - at.x) * 0.5f);

        for (int i = first; i < drawList.VtxBuffer.Size; ++i)
        {
            ImDrawVert& vertex = drawList.VtxBuffer[i];
            const float left = std::clamp((right - vertex.pos.x) / std::max(fade, 1.0f), 0.0f, 1.0f);
            const auto alpha = static_cast<ImU32>(static_cast<float>(vertex.col >> IM_COL32_A_SHIFT) * left);
            vertex.col = (vertex.col & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
        }

        drawList.PopClipRect();
    }

    // A comma counts as a point. Nothing when the text isn't a number.
    static std::optional<double> ReadNumber(std::string_view text)
    {
        std::string number(text);
        std::erase(number, ' ');
        std::ranges::replace(number, ',', '.');

        if (number.starts_with('+'))
            number.erase(0, 1);

        double value = 0.0;
        const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), value);

        if (error != std::errc() || end != number.data() + number.size() || !std::isfinite(value))
            return std::nullopt;

        return value;
    }

    // The exact value over the field, where the pointer doesn't cover it
    static void DrawBubble(const ImRect& field, const std::string& text)
    {
        const ImVec2 padding(theme::Scaled(9.0f), theme::Scaled(4.0f));
        const ImVec2 textSize = ImGui::CalcTextSize(text.c_str());
        const ImVec2 size(textSize.x + padding.x * 2.0f, textSize.y + padding.y * 2.0f);

        ImVec2 min(std::round(field.GetCenter().x - size.x * 0.5f), field.Min.y - theme::Scaled(5.0f) - size.y);
        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        min.x = std::clamp(min.x, 0.0f, std::max(0.0f, screen.x - size.x));

        ImDrawList* drawList = ImGui::GetForegroundDrawList();
        const float radius = theme::Scaled(look::Radius);
        const ImVec2 max(min.x + size.x, min.y + size.y);
        drawList->AddRectFilled(min, max, ToImU32(look::Pressed), radius);
        drawList->AddRect(min, max, ToImU32(look::BubbleBorder), radius);
        drawList->AddText(ImVec2(min.x + padding.x, min.y + padding.y), ToImU32(theme::TextOnAccent), text.c_str());
    }

    // Of a vector's fields, in their order
    static constexpr std::array kAxes = { "X", "Y", "Z", "W" };

    // A drag field of ImGui's in what it does, with its own look, the value's own digits, and Alt and Escape
    template <typename T>
    static bool DrawNumber(std::string_view label, ImGuiDataType type, T& value, const NumberOptions& options)
    {
        PlaceItem();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return false;

        ImGuiContext& g = *ImGui::GetCurrentContext();
        const std::string name(label);
        const ImGuiID id = window->GetID(name.c_str());
        const ImVec2 at = window->DC.CursorPos;
        const float paddingY = options.Compact ? std::round((theme::Scaled(look::MinClickSize) - g.FontSize) * 0.5f) : g.Style.FramePadding.y;
        const ImRect bb(at, ImVec2(at.x + ImGui::CalcItemWidth(), at.y + g.FontSize + paddingY * 2.0f));

        ImGui::ItemSize(bb, paddingY);
        if (!ImGui::ItemAdd(bb, id, &bb, ImGuiItemFlags_Inputable))
            return false;

        const T start = value;
        const T min = options.Range ? static_cast<T>(options.Range->first) : T{};
        const T max = options.Range ? static_cast<T>(options.Range->second) : T{};
        const bool hovered = ImGui::ItemHoverable(bb, id, g.LastItemData.ItemFlags);
        bool typing = ImGui::TempInputIsActive(id);

        const auto remember = [&] { std::memcpy(&s_before, &value, sizeof(value)); };
        const auto restore = [&] { std::memcpy(&value, &s_before, sizeof(value)); };

        if (!typing)
        {
            const bool clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left, ImGuiInputFlags_None, id);

            if (clicked || g.NavActivateId == id)
            {
                remember();

                if (clicked)
                    ImGui::SetKeyOwner(ImGuiKey_MouseLeft, id);

                // Enter and Tab type, and so does a click with Ctrl
                typing = !clicked || g.IO.KeyCtrl;

                if (!typing)
                {
                    ImGui::SetActiveID(id, window);
                    ImGui::SetFocusID(id, window);
                    ImGui::FocusWindow(window);
                    g.ActiveIdUsingNavDirMask = (1 << ImGuiDir_Left) | (1 << ImGuiDir_Right);
                    s_dragged = id;
                }
            }
        }

        const float threshold = g.IO.MouseDragThreshold * 0.5f;
        bool dragging = false;

        if (s_dragged == id)
        {
            // ImGui lets go of the active item on Escape before the field is drawn, so this goes by what was held
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            {
                restore();
                s_dragged = 0;

                if (g.ActiveId == id)
                    ImGui::ClearActiveID();
            }
            else if (g.ActiveId == id && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left, threshold))
            {
                // A click without a drag types
                s_dragged = 0;
                typing = true;
            }
            else
            {
                // ImGui's Alt is a hundredth, so ours is on top of it
                const float speed = options.Speed * (g.IO.KeyAlt ? 10.0f : 1.0f);
                ImGui::DragBehavior(id, type, &value, speed, options.Range ? &min : nullptr, options.Range ? &max : nullptr,
                    type == ImGuiDataType_Float ? "%.3f" : "%d", ImGuiSliderFlags_None);

                dragging = g.ActiveId == id && ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left, threshold);

                if (g.ActiveId != id)
                    s_dragged = 0;
            }
        }

        ItemState state = LastItemState();
        state.Hovered = hovered;
        state.Focused = typing || dragging;
        DrawSurface({ FromImVec2(bb.Min), FromImVec2(bb.Max) }, Surface::Field, state);

        const bool lettered = options.Letter != nullptr;
        const float padding = lettered ? theme::Scaled(look::VectorPadding) : g.Style.FramePadding.x;
        const float textY = bb.Min.y + paddingY;
        float textX = bb.Min.x + padding;
        ImDrawList* drawList = window->DrawList;

        if (lettered)
        {
            const BoldScope bold;
            const float size = theme::Scaled(theme::FontSmall);
            const auto widthOf = [&](const char* letter) { return g.Font->CalcTextSizeA(size, FLT_MAX, 0.0f, letter).x; };

            // One column for the letter of any axis, so that the fields of a vector have the same room for their numbers
            float column = widthOf(options.Letter);
            for (const char* axis : kAxes)
                column = std::max(column, widthOf(axis));

            drawList->AddText(g.Font, size, ImVec2(textX, textY + std::round((g.FontSize - size) * 0.5f)), ImGui::GetColorU32(ToImVec4(options.LetterColor)), options.Letter);
            textX += std::ceil(column) + theme::Scaled(look::VectorLetterGap);
        }

        // Every digit of the value, which is shown and typed over
        const std::string full = NumberText(value);

        if (typing)
        {
            char buffer[64] = {};
            full.copy(buffer, sizeof(buffer) - 1);

            // The input stops short of the letter and of the field's edges, so that text which scrolls is cut off before them
            const float edge = theme::Scaled(look::VectorTypedInset);
            const float inset = lettered ? edge : g.Style.FramePadding.x - edge;
            const ImRect input(ImVec2(textX - inset, bb.Min.y), ImVec2(bb.Max.x - edge, bb.Max.y));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(inset, paddingY));
            ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

            // The field's surface is its one background, which also is the lit one under the pointer
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

            // The field has taken its place already. The input takes one of its own, which is smaller, and what follows
            // would go by that, so the layout is put back.
            const ImGuiWindowTempData layout = window->DC;
            const bool edited = ImGui::TempInputText(input, id, name.c_str(), buffer, sizeof(buffer), ImGuiInputTextFlags_None);
            window->DC = layout;

            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar();

            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            {
                restore();
            }
            else if (const std::optional<double> typed = edited ? ReadNumber(buffer) : std::nullopt)
            {
                double number = *typed;
                if (options.ClampTyped && options.Range)
                    number = std::clamp(number, static_cast<double>(options.Range->first), static_cast<double>(options.Range->second));

                // As far as the type goes
                number = std::clamp(number, static_cast<double>(std::numeric_limits<T>::lowest()), static_cast<double>(std::numeric_limits<T>::max()));
                value = static_cast<T>(number);
            }

            drawList->AddRect(bb.Min, bb.Max, ToImU32(look::Focus), theme::Scaled(look::Radius));
        }
        else
        {
            const float right = bb.Max.x - std::round(theme::Scaled(look::NumberEdge));
            const bool cut = ImGui::CalcTextSize(full.c_str()).x > right - textX;

            const ImVec2 textAt(textX, textY);
            ImGui::LogRenderedText(&textAt, full.c_str());

            if (cut)
                DrawFadedText(*drawList, bb, textAt, right, full);
            else
                drawList->AddText(textAt, ImGui::GetColorU32(ImGuiCol_Text), full.c_str());

            if (hovered || dragging)
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);

            // Once a drag has needed the bubble it stays for the rest of it, rather than blinking as the digits change
            const ImGuiID bubbleId = ImHashStr("##Bubble", 0, id);
            const bool bubble = dragging && (cut || window->StateStorage.GetBool(bubbleId));
            window->StateStorage.SetBool(bubbleId, bubble);

            if (bubble)
                DrawBubble(bb, full);
            else if (!dragging && cut)
                Tooltip(full);
        }

        if (value == start)
            return false;

        ImGui::MarkItemEdited(id);
        return true;
    }

    bool NumberField(std::string_view id, float& value, const NumberOptions& options)
    {
        return DrawNumber(id, ImGuiDataType_Float, value, options);
    }

    bool NumberField(std::string_view id, int& value, const NumberOptions& options)
    {
        return DrawNumber(id, ImGuiDataType_S32, value, options);
    }

    static float PanelWidth()
    {
        return ImGui::GetWindowWidth();
    }

    // An icon button inside a row, which doesn't move the cursor
    static bool RowButton(ImGuiID id, const ImVec2& center, const char* icon, bool whitens, float alpha = 1.0f, bool* held = nullptr)
    {
        const float half = std::round(theme::Scaled(look::MinClickSize) * 0.5f);
        const ImRect box(ImVec2(center.x - half, center.y - half), ImVec2(center.x + half, center.y + half));

        bool hovered = false;
        bool pressing = false;
        bool pressed = false;

        if (ImGui::ItemAdd(box, id))
            pressed = ImGui::ButtonBehavior(box, id, &hovered, &pressing);

        const ItemState state = LastItemState();
        DrawSurface({ FromImVec2(box.Min), FromImVec2(box.Max) }, Surface::RowButton, state);
        ImGui::RenderNavCursor(box, id);

        const float size = ImGui::GetFontSize();
        const ui::Color color = whitens && state.Hovered ? theme::TextOnAccent : theme::TextMuted;
        const float shown = state.Hovered ? 1.0f : alpha;
        ImGui::GetWindowDrawList()->AddText(ImVec2(std::round(center.x - ImGui::CalcTextSize(icon).x * 0.5f), std::round(center.y - size * 0.5f)),
            ImGui::GetColorU32(ToImVec4(WithAlpha(color, shown))), icon);

        if (held)
            *held = pressing;

        return pressed;
    }

    static ImGuiID EntryId(const OpenList& list, size_t index, const char* part)
    {
        return ImHashStr(part, 0, ImHashData(&index, sizeof(index), list.Id));
    }

    // Where the name of a list, and of its entries' grips, starts in a row with that many lists around it
    static float NameStart(float left, size_t depth)
    {
        return left + theme::Scaled(look::PropertyIndent) + theme::Scaled(look::ListIndent) * static_cast<float>(depth);
    }

    static void DrawMuted(float x, float right, float y, const char* text)
    {
        DrawShortenedText(ImGui::GetWindowDrawList(), ImVec2(x, y), right, text, ImGui::GetColorU32(ToImVec4(theme::TextMuted)));
    }

    // The grip and the number of an entry, in the place of a row's label
    static void DrawEntryStart(OpenList& list, size_t index, float nameX, float top, float valueX)
    {
        const float rowHeight = std::round(theme::Scaled(look::PropertyRowHeight));
        const bool pointed = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
            && ImGui::IsMouseHoveringRect(ImVec2(nameX, top), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), top + rowHeight));

        const ImGuiID grip = EntryId(list, index, "##Grip");
        bool held = false;
        RowButton(grip, ImVec2(nameX + theme::Scaled(look::ListGripCenter), top + rowHeight * 0.5f), icons::kGrip, false, pointed ? 1.0f : look::ListGripAlpha, &held);

        if (ImGui::IsItemHovered() || held)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        if (ImGui::IsItemActivated())
        {
            s_grip = grip;
            s_draggedList = list.Id;
            s_draggedEntry = index;
        }

        const FontScope small(theme::FontSmall);
        const std::string number = std::to_string(index);
        DrawMuted(nameX + theme::Scaled(look::ListNumberStart), valueX, std::round(top + (rowHeight - ImGui::GetFontSize()) * 0.5f), number.c_str());
    }

    // Starts a row with its label, and leaves the cursor where its value goes: right of the label, or under it. An entry of
    // a list has its grip and number there instead, and keeps its value beside them.
    static void StartRow(const char* label, bool under)
    {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImGuiStyle& style = ImGui::GetStyle();

        const std::optional<size_t> entry = std::exchange(s_nextEntry, std::nullopt);
        assert((!entry || !s_openLists.empty()) && "Only an open list has entries");
        under = under && !entry;

        const float left = window->DC.CursorPos.x;
        const float top = window->DC.CursorPos.y;
        const float right = left + ImGui::GetContentRegionAvail().x;
        const float fontSize = ImGui::GetFontSize();
        const float rowHeight = std::round(theme::Scaled(look::PropertyRowHeight));
        const float labelX = left + theme::Scaled(look::PropertyIndent);
        const float nameX = NameStart(left, s_openLists.size());
        const float labelWidth = ClampLabelWidth(theme::Scaled(s_labelWidth), PanelWidth());

        const float labelLine = theme::Scaled(look::StackedLabelLine);
        const float textTop = under ? top + theme::Scaled(look::StackedLabelAbove) + std::round((labelLine - fontSize) * 0.5f) : top + std::round((rowHeight - fontSize) * 0.5f);
        const float textRight = under ? right : labelX + labelWidth - theme::Scaled(theme::SpaceS);

        // The grip is where the list's own name starts, and the values stay in their column
        const float entryX = NameStart(left, s_openLists.empty() ? 0 : s_openLists.size() - 1);
        const bool narrow = PanelWidth() < theme::Scaled(look::StackedPanelWidth);
        const float entryValueX = narrow ? entryX + theme::Scaled(look::ListNumberStart + look::ListNarrowNumber) : labelX + labelWidth;

        const float valueX = entry ? entryValueX : under ? labelX : labelX + labelWidth;
        const float valueY = under ? top + theme::Scaled(look::StackedLabelAbove) + labelLine + theme::Scaled(look::StackedLabelBelow) : top + std::round((rowHeight - ImGui::GetFrameHeight()) * 0.5f);
        const float below = under ? theme::Scaled(look::StackedLabelBelow) : std::round((rowHeight - ImGui::GetFrameHeight()) * 0.5f);
        s_row = { .Left = left, .Top = top, .Height = under ? valueY + ImGui::GetFrameHeight() + below - top : rowHeight, .Below = below,
                  .Indent = valueX - left, .Entry = entry };

        s_resetClicked = false;

        if (entry)
        {
            OpenList& list = s_openLists.back();
            list.EntryTops.push_back(top);

            s_row.Faded = s_draggedList == list.Id && s_draggedEntry == *entry && ImGui::GetActiveID() == s_grip && s_grip != 0;
            if (s_row.Faded)
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * look::DraggedAlpha);

            // Before the value is drawn, which may name it better
            if (s_row.Faded)
                s_entryLabel = { list.Label + " " + std::to_string(*entry), {}, theme::Text };

            DrawEntryStart(list, *entry, entryX, top, valueX);
        }
        else
        {
            // As clear where the value is greyed, as the name can still be read
            const ImGuiContext& g = *ImGui::GetCurrentContext();
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g.DisabledStackSize > 0 ? g.DisabledAlphaBackup : style.Alpha);
            const ImRect text(ImVec2(nameX, textTop), ImVec2(std::max(nameX, textRight), textTop + fontSize));
            DrawMuted(text.Min.x, text.Max.x, text.Min.y, label);
            ImGui::PopStyleVar();

            if (ImGui::ItemAdd(text, 0))
            {
                std::string tooltip = ImGui::CalcTextSize(label).x > text.GetWidth() ? label : "";
                if (!s_tooltip.empty())
                    tooltip += (tooltip.empty() ? "" : "\n") + s_tooltip;

                if (!tooltip.empty())
                    Tooltip(tooltip);

                s_resetClicked = RightClickedLastItem();
            }
        }

        s_tooltip.clear();

        // The edge of the column, which drags it for every row
        if (!under && !entry)
        {
            const ImRect edge(ImVec2(valueX - theme::Scaled(8.0f), top), ImVec2(valueX - theme::Scaled(1.0f), top + rowHeight));
            const ImGuiID id = window->GetID(label) ^ ImHashStr("##Edge");

            if (ImGui::ItemAdd(edge, id, nullptr, ImGuiItemFlags_NoNav))
            {
                bool hovered = false;
                bool held = false;
                ImGui::ButtonBehavior(edge, id, &hovered, &held);

                if (ImGui::IsItemActivated())
                    s_labelDragStart = labelWidth;

                if (held)
                    s_labelWidth = ClampLabelWidth(s_labelDragStart + ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).x, PanelWidth()) / theme::Scaled(1.0f);

                if (hovered || held)
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            }
        }

        ImGui::SetCursorScreenPos(ImVec2(left, valueY));

        // By an indent, so that what takes a line of its own in the value starts in its column too
        ImGui::Indent(s_row.Indent);

        // Plain text in a value sits where the text of a field does
        ImGui::AlignTextToFramePadding();
    }

    static void RecordRow(float valueX, float top, float height)
    {
        if (std::exchange(s_drawnFrame, ImGui::GetFrameCount()) != ImGui::GetFrameCount())
            s_drawnRows.clear();

        const float right = s_row.Left + ImGui::GetContentRegionAvail().x;
        s_drawnRows.push_back({ .Rows = ImGui::GetCurrentWindow()->IDStack[ImGui::GetCurrentWindow()->IDStack.Size - 2],
                                .Value = ImRect(ImVec2(valueX, top), ImVec2(right, top + height)) });
    }

    // Moves on to under the row
    static void FinishRow()
    {
        ImGui::Unindent(s_row.Indent);

        const float spacing = ImGui::GetStyle().ItemSpacing.y;
        const float bottom = ImGui::GetCursorScreenPos().y - spacing;
        const float height = std::max(s_row.Height, bottom - s_row.Top + s_row.Below);

        RecordRow(s_row.Left + s_row.Indent, s_row.Top, height);

        if (s_row.Entry && !s_openLists.empty())
        {
            OpenList& list = s_openLists.back();
            const float right = s_row.Left + ImGui::GetContentRegionAvail().x;
            const ImVec2 center(right - std::round(theme::Scaled(look::MinClickSize) * 0.5f), s_row.Top + theme::Scaled(look::PropertyRowHeight) * 0.5f);

            if (RowButton(EntryId(list, *s_row.Entry, "##Remove"), center, icons::kRemove, true))
                list.Edit = ListEdit{ .What = ListEdit::Change::Remove, .Index = *s_row.Entry };

            Tooltip("Remove");

            if (std::exchange(s_row.Faded, false))
                ImGui::PopStyleVar();
        }

        // By its size alone, so the value stays the last item
        const ImGuiLastItemData last = ImGui::GetCurrentContext()->LastItemData;
        ImGui::SetCursorScreenPos(ImVec2(s_row.Left, s_row.Top));
        ImGui::ItemSize(ImVec2(0.0f, height));
        ImGui::GetCurrentContext()->LastItemData = last;
    }

    // What an entry's value leaves for its x
    static float ValueWidth()
    {
        return s_row.Entry ? -theme::Scaled(look::ListRemoveColumn) : -FLT_MIN;
    }

    bool BeginRows(const char* id)
    {
        if (ImGui::GetCurrentWindow()->SkipItems)
            return false;

        ImGui::PushID(id);

        // The rows' own heights space them
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
        return true;
    }

    void EndRows()
    {
        s_openLists.clear();
        s_nextEntry.reset();
        ImGui::PopStyleVar();
        ImGui::PopID();
    }

    void NextEntry(size_t index)
    {
        s_nextEntry = index;
    }

    void NextTooltip(std::string_view tooltip)
    {
        s_tooltip = tooltip;
    }

    void Note(std::string_view text)
    {
        const float indent = theme::Scaled(look::PropertyIndent);
        const FontScope small(theme::FontSmall);

        ImGui::Indent(indent);
        ui::WrappedText(text, theme::TextMuted);
        ImGui::Unindent(indent);
    }

    static void BeginValue(const char* label, bool under)
    {
        StartRow(label, under);
        ImGui::PushID(label);
        ImGui::PushItemWidth(ValueWidth());
    }

    void BeginRow(const char* label)
    {
        BeginValue(label, false);
    }

    void ResetTarget()
    {
        s_resetClicked = s_resetClicked || RightClickedLastItem();
    }

    bool EndRow(bool resettable)
    {
        bool picked = false;

        ImGui::PopItemWidth();
        FinishRow();

        if (resettable)
        {
            if (s_resetClicked)
                ImGui::OpenPopup(kResetPopup);

            PushMenuWindowStyle();
            const bool open = ImGui::BeginPopup(kResetPopup);
            PopMenuWindowStyle();

            if (open)
            {
                picked = DrawMenuLine({ .Label = "Reset to default" });
                ImGui::EndPopup();
            }
        }

        s_resetClicked = false;
        ImGui::PopID();
        return picked;
    }

    bool BeginList(const char* label, std::optional<size_t> count, ListKind kind)
    {
        ImGuiWindow* window = ImGui::GetCurrentWindow();

        // Its fold is kept by an id of the rows, so it survives frames, and a list inside another has its own
        const ImGuiID id = ImGui::GetID(label);
        ImGuiStorage* storage = ImGui::GetStateStorage();
        bool open = storage->GetBool(id, true);

        // A pixel apart from what is above and under it
        const float border = theme::Scaled(theme::BorderSize);
        ImGui::ItemSize(ImVec2(0.0f, border));

        const bool isEntry = s_nextEntry.has_value();
        const float left = window->DC.CursorPos.x;
        const float top = window->DC.CursorPos.y;
        const float right = left + ImGui::GetContentRegionAvail().x;
        const float height = std::round(theme::Scaled(look::PropertyRowHeight));
        const float fontSize = ImGui::GetFontSize();
        const float textTop = top + std::round((height - fontSize) * 0.5f);
        const float gap = theme::Scaled(look::RowIconGap);
        const float button = std::round(theme::Scaled(look::MinClickSize));
        const bool editable = kind == ListKind::Editable;
        const std::string number = count ? std::to_string(*count) : std::string();

        float nameX = NameStart(left, s_openLists.size());
        float arrowCenter = nameX - theme::Scaled(look::ListArrowFromName);
        ImRect toggle;

        // An entry that is a list or a group has its grip and number where its name would be, and folds by its value
        if (isEntry)
        {
            StartRow(label, false);
            nameX = left + s_row.Indent;
            arrowCenter = nameX + fontSize * 0.5f;
        }

        const float room = right - (editable ? button + gap : 0.0f) - (isEntry ? theme::Scaled(look::ListRemoveColumn) : 0.0f);
        const float countWidth = number.empty() ? 0.0f : ImGui::CalcTextSize(number.c_str()).x + gap;
        const float nameWidth = isEntry ? fontSize : std::min(ImGui::CalcTextSize(label).x, std::max(0.0f, room - countWidth - nameX));
        toggle = ImRect(ImVec2(isEntry ? nameX : nameX - theme::Scaled(look::ListToggleBefore), top),
                        ImVec2(nameX + nameWidth + theme::Scaled(look::ListToggleAfter), top + height));

        const ImGuiID toggleId = ImHashStr("##Fold", 0, id);
        bool hovered = false;

        // Folding changes nothing, so also a greyed list folds
        ImGui::PushItemFlag(ImGuiItemFlags_Disabled, false);
        if (ImGui::ItemAdd(toggle, toggleId))
        {
            ImGui::GetCurrentContext()->LastItemData.ItemFlags &= ~ImGuiItemFlags_Disabled;

            bool held = false;
            if (ImGui::ButtonBehavior(toggle, toggleId, &hovered, &held))
            {
                open = !open;
                storage->SetBool(id, open);
            }

            ImGui::RenderNavCursor(toggle, toggleId);
        }
        ImGui::PopItemFlag();

        if (!isEntry)
        {
            std::string tooltip = ImGui::CalcTextSize(label).x > nameWidth ? label : "";
            if (!s_tooltip.empty())
                tooltip += (tooltip.empty() ? "" : "\n") + s_tooltip;

            if (!tooltip.empty())
                Tooltip(tooltip);

            s_tooltip.clear();
        }

        // The + opens the list, to show what it added
        std::optional<ListEdit> add;
        if (editable)
        {
            const float addRight = right - (isEntry ? theme::Scaled(look::ListRemoveColumn) : 0.0f);
            if (RowButton(ImHashStr("##Add", 0, id), ImVec2(addRight - button * 0.5f, top + height * 0.5f), icons::kAdd, false))
            {
                add = ListEdit{ .What = ListEdit::Change::Add };
                open = true;
                storage->SetBool(id, true);
            }

            Tooltip("Add an entry");
        }

        ImDrawList* drawList = window->DrawList;
        const char* arrow = open ? icons::kChevronDown : icons::kChevronRight;
        const ImU32 muted = ImGui::GetColorU32(ToImVec4(theme::TextMuted));
        drawList->AddText(ImVec2(std::round(arrowCenter - ImGui::CalcTextSize(arrow).x * 0.5f), textTop), muted, arrow);

        float countX = nameX + nameWidth + gap;

        if (!isEntry)
        {
            DrawShortenedText(drawList, ImVec2(nameX, textTop), nameX + nameWidth, label,
                ImGui::GetColorU32(ToImVec4(hovered ? theme::Text : theme::TextMuted)));
        }

        if (!number.empty())
        {
            const ImVec2 at(countX, textTop);
            ImGui::LogRenderedText(&at, number.c_str());
            drawList->AddText(at, muted, number.c_str());
        }

        if (isEntry)
        {
            FinishRow();
        }
        else
        {
            s_row = { .Left = left, .Indent = nameX - left };
            RecordRow(nameX, top, height);
            ImGui::ItemSize(ImVec2(0.0f, height));
        }

        if (open)
        {
            s_openLists.push_back({ .Id = id, .Kind = kind, .Count = count.value_or(0), .Label = label, .NameX = NameStart(left, s_openLists.size()),
                                    .Top = ImGui::GetCursorScreenPos().y - border, .Edit = add });
        }
        else
        {
            ImGui::ItemSize(ImVec2(0.0f, border));
        }

        return open;
    }

    // While an entry is dragged, the line where it would go, and the move once it is let go there
    static void DragEntry(OpenList& list, float bottom)
    {
        ImGuiContext& g = *ImGui::GetCurrentContext();

        // By the grip being held, or let go just now, so that a drag that was cut short moves nothing later
        if (s_draggedList != list.Id || s_grip == 0 || (g.ActiveId != s_grip && g.ActiveIdPreviousFrame != s_grip))
            return;

        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            s_grip = 0;
            ImGui::ClearActiveID();
            return;
        }

        const std::vector<float>& tops = list.EntryTops;
        const float mouse = ImGui::GetMousePos().y;
        size_t target = 0;

        while (target < tops.size() && mouse >= (tops[target] + (target + 1 < tops.size() ? tops[target + 1] : bottom)) * 0.5f)
            ++target;

        if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            const float y = target < tops.size() ? tops[target] : bottom;
            const float half = theme::Scaled(look::AccentLineSize) * 0.5f;
            const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x + theme::Scaled(look::ListInsertPast);
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(list.NameX + theme::Scaled(look::ListInsertStart), y - half), ImVec2(right, y + half), ToImU32(look::Focus));

            drag_drop::Label(s_entryLabel.Text, s_entryLabel.Icon, s_entryLabel.IconColor);
            drag_drop::ScrollAtWindowEdges();
            return;
        }

        s_grip = 0;

        // Counted without the entry itself
        const size_t to = target > s_draggedEntry ? target - 1 : target;
        if (to != s_draggedEntry)
            list.Edit = ListEdit{ .What = ListEdit::Change::Move, .Index = s_draggedEntry, .To = to };
    }

    std::optional<ListEdit> EndList()
    {
        if (s_openLists.empty())
            return std::nullopt;

        OpenList list = std::move(s_openLists.back());
        s_openLists.pop_back();

        const float border = theme::Scaled(theme::BorderSize);

        if (list.Kind == ListKind::Editable)
        {
            if (list.Count == 0)
            {
                const FontScope small(theme::FontSmall);
                const ImVec2 start = ImGui::GetCursorScreenPos();
                const float x = list.NameX + theme::Scaled(look::ListIndent);
                const float y = std::round(start.y + (theme::Scaled(look::ListEmptyHeight) - ImGui::GetFontSize()) * 0.5f);

                DrawMuted(x, start.x + ImGui::GetContentRegionAvail().x, y, "Empty. Press + to add an entry.");
                ImGui::ItemSize(ImVec2(0.0f, theme::Scaled(look::ListEmptyHeight)));
            }

            DragEntry(list, ImGui::GetCursorScreenPos().y);
        }

        const float bottom = ImGui::GetCursorScreenPos().y;
        const float lineX = std::round(list.NameX - theme::Scaled(look::ListArrowFromName));

        if (bottom - theme::Scaled(look::ListLineEnd) > list.Top)
        {
            ImGui::GetWindowDrawList()->AddLine(ImVec2(lineX, list.Top), ImVec2(lineX, bottom - theme::Scaled(look::ListLineEnd)),
                ToImU32(look::ListLine), border);
        }

        ImGui::ItemSize(ImVec2(0.0f, border));
        return list.Edit;
    }

    bool Float(const char* label, float& value, float speed, std::optional<NumberRange> range, const float* reset)
    {
        BeginRow(label);
        bool changed = NumberField("##Value", value, { .Speed = speed, .Range = range });
        ResetTarget();

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    bool Int(const char* label, int& value, float speed, std::optional<NumberRange> range, const int* reset)
    {
        BeginRow(label);
        bool changed = NumberField("##Value", value, { .Speed = speed, .Range = range });
        ResetTarget();

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    bool String(const char* label, std::string& value, const std::string* reset)
    {
        BeginRow(label);

        bool changed = ui::InputText("##Value", value);
        ResetTarget();

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    bool SliderField(float& value, float min, float max, SliderScale scale)
    {
        const float width = ImGui::CalcItemWidth();
        const bool slim = PanelWidth() < theme::Scaled(look::SlimPanelWidth);
        const float fieldWidth = theme::Scaled(look::SliderFieldWidth);
        const float gap = theme::Scaled(look::SliderGap);

        bool changed = false;

        if (!slim)
        {
            ImGui::SetNextItemWidth(std::max(1.0f, width - fieldWidth - gap));
            changed = ui::SliderTrack("##Slider", value, min, max, scale);
            ResetTarget();
            ImGui::SameLine(0.0f, gap);
        }

        ImGui::SetNextItemWidth(slim ? width : fieldWidth);
        const float speed = (max - min) / 200.0f;
        changed |= NumberField("##Field", value, { .Speed = speed, .Range = NumberRange(min, max), .ClampTyped = true });
        ResetTarget();

        return changed;
    }

    bool Slider(const char* label, float& value, NumberRange range, const float* reset)
    {
        BeginRow(label);
        bool changed = SliderField(value, range.first, range.second);

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    bool Floats(const char* label, std::span<float> values, float speed, std::optional<NumberRange> range, const float* reset)
    {
        static constexpr std::array kColors = { theme::AxisX, theme::AxisY, theme::AxisZ, theme::AxisW };

        assert(!values.empty() && values.size() <= kAxes.size());
        const int count = static_cast<int>(values.size());

        BeginValue(label, PanelWidth() < theme::Scaled(look::StackedPanelWidth));

        const float gap = theme::Scaled(theme::SpaceXS);
        const float width = ImGui::CalcItemWidth();
        const float fieldWidth = std::max(1.0f, std::floor((width - gap * static_cast<float>(count - 1)) / static_cast<float>(count)));

        // The fields are equal, and what doesn't divide goes into the gaps, so the right edge is that of every other field
        const float spare = width - fieldWidth * static_cast<float>(count) - gap * static_cast<float>(count - 1);
        bool changed = false;

        for (int i = 0; i < count; ++i)
        {
            if (i > 0)
                ImGui::SameLine(0.0f, gap + (static_cast<float>(i) <= spare ? 1.0f : 0.0f));

            ImGui::PushID(i);
            ImGui::SetNextItemWidth(fieldWidth);
            changed |= NumberField("##Value", values[i],
                { .Speed = speed, .Range = range, .ClampTyped = true, .Letter = kAxes[i], .LetterColor = kColors[i] });
            ResetTarget();

            ImGui::PopID();
        }

        if (EndRow(reset != nullptr))
        {
            for (int i = 0; i < count; ++i)
            {
                changed = changed || values[i] != reset[i];
                values[i] = reset[i];
            }
        }

        return changed;
    }

    bool Vec3(const char* label, glm::vec3& value, float speed, const glm::vec3* reset)
    {
        return Floats(label, std::span(&value.x, 3), speed, {}, reset ? &reset->x : nullptr);
    }

    bool Color(const char* label, float* linearColor, int channels, const float* reset)
    {
        // The swatch has a menu of its own on right-click, so the reset is on the label alone
        BeginRow(label);
        bool changed = linear_color::Edit("##Value", linearColor, channels);

        if (EndRow(reset != nullptr))
        {
            for (int i = 0; i < channels; ++i)
            {
                changed = changed || linearColor[i] != reset[i];
                linearColor[i] = reset[i];
            }
        }

        return changed;
    }

    bool Checkbox(const char* label, bool& value, const bool* reset)
    {
        const ImVec2 start = ImGui::GetCursorScreenPos();
        BeginRow(label);

        // The label clicks the box too, and lights it while the pointer is on it. The keyboard has the box itself.
        const ImRect text(ImVec2(start.x + theme::Scaled(look::PropertyIndent), start.y),
            ImVec2(ImGui::GetCursorScreenPos().x - theme::Scaled(8.0f), start.y + theme::Scaled(look::PropertyRowHeight)));
        const ImGuiID id = ImGui::GetID("##Label");
        const ImVec2 valueAt = ImGui::GetCursorScreenPos();
        bool labelHovered = false;
        bool labelClicked = false;

        if (!s_row.Entry && ImGui::ItemAdd(text, id, nullptr, ImGuiItemFlags_NoNav))
        {
            bool held = false;
            labelClicked = ImGui::ButtonBehavior(text, id, &labelHovered, &held);
            ResetTarget();
        }

        ImGui::SetCursorScreenPos(valueAt);
        bool changed = CheckboxControl("##Value", value, labelHovered);
        if (labelClicked)
        {
            value = !value;
            changed = true;
        }
        ResetTarget();

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    bool Combo(const char* label, int& value, const char* const* items, int count, const int* reset)
    {
        BeginRow(label);
        bool changed = false;

        if (const ui::Combo combo("##Value", value >= 0 && value < count ? items[value] : ""); combo)
        {
            for (int item = 0; item < count; ++item)
            {
                if (ui::ListRow(items[item], { .Text = items[item], .Selected = item == value }).Clicked)
                {
                    changed = value != item;
                    value = item;
                }
            }
        }
        ResetTarget();

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    void Text(const char* label, const char* value)
    {
        BeginRow(label);

        // It can't be written, which is greyed like what is disabled, but it can still be selected and copied
        std::string text(value);
        const ImGuiStyle& style = ImGui::GetStyle();

        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, style.Alpha * style.DisabledAlpha);
        ui::InputText("##Value", text, { .ReadOnly = true });
        ImGui::PopStyleVar();

        EndRow(false);
    }
}
