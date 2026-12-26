#include "crimson/editor/ui/property_fields.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "controls.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/linear_color.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "menu_lines.hpp"

namespace crimson::editor::ui::props
{
    constexpr const char* kResetPopup = "##Reset";

    // ImGui's own channel for what a table draws behind its cells, which it keeps to itself
    constexpr int kTableBackgroundChannel = 0;

    // What a list that is open has drawn so far, for its tint to be drawn behind its entries when it ends
    struct OpenList
    {
        float RowX = 0.0f;   // of its header, which the tint is measured from like a row's band is
        float TopY = 0.0f;   // under its header
    };

    // Rows don't nest, so the one being drawn can keep its state here
    static bool s_resetClicked = false;
    static float s_rowX = 0.0f;         // where the arrow column of the row being drawn starts, and so its band
    static float s_lastRowBottom = 0.0f; // of the row drawn last, which a list's tint ends at
    static std::vector<OpenList> s_openLists;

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

    float LabelColumnWidth(float available)
    {
        // Wide enough for most labels, without squeezing the values in a narrow panel
        const float fontSize = ImGui::GetFontSize();
        return std::clamp(available * 0.4f, fontSize * 5.0f, fontSize * 14.0f);
    }

    // Fills a rounded box behind what the table's cells draw, as ImGui's own row backgrounds are
    static void FillBehindCells(const ImVec2& min, const ImVec2& max, ui::Color color)
    {
        ImGuiTable* table = ImGui::GetCurrentTable();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImU32 fill = ToImU32(color);
        const float radius = theme::Scaled(look::Radius);

        if (!table)
        {
            drawList->AddRectFilled(min, max, fill, radius);
            return;
        }

        // The channel is drawn first, and has its own clipping, which the cell's channel would otherwise give it
        const ImVec4 clip = drawList->_CmdHeader.ClipRect;
        const int previous = table->DrawSplitter->_Current;

        drawList->_CmdHeader.ClipRect = table->Bg0ClipRectForDrawCmd.ToVec4();
        table->DrawSplitter->SetCurrentChannel(drawList, kTableBackgroundChannel);
        drawList->AddRectFilled(min, max, fill, radius);

        drawList->_CmdHeader.ClipRect = clip;
        table->DrawSplitter->SetCurrentChannel(drawList, previous);
    }

    // Where the row being drawn ends, which is known when its cells are all drawn
    static float RowBottom()
    {
        ImGuiTable* table = ImGui::GetCurrentTable();
        return std::max(table->RowPosY2, ImGui::GetCurrentWindow()->DC.CursorMaxPos.y + table->RowCellPaddingY);
    }

    // The width of the column at the left of every row, which only a list's fold arrow is drawn in
    static float ArrowColumnWidth()
    {
        return ImGui::GetFontSize();
    }

    // The row's whole width, from the inset left of its arrow column, which is where the entries of a list start theirs
    static ImVec2 BandMin(float rowX)
    {
        return ImVec2(rowX - theme::Scaled(look::RowInset), ImGui::GetCurrentTable()->RowPosY1);
    }

    static ImVec2 BandMax(float bottom)
    {
        return ImVec2(ImGui::GetCurrentTable()->WorkRect.Max.x + theme::Scaled(look::RowInset), bottom);
    }

    // The band behind the row, when the pointer is anywhere over it, the label too, and the row can be used
    static void DrawRowBand()
    {
        s_lastRowBottom = RowBottom();

        if (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled)
            return;

        const ImVec2 min = BandMin(s_rowX);
        const ImVec2 max = BandMax(s_lastRowBottom);

        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(min, max, false))
            FillBehindCells(min, max, look::RowHover);
    }

    // Starts a row with its arrow column, a step in for each list that is open, and leaves the cursor where its label goes
    static void NextRowLabel()
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + theme::Scaled(theme::SpaceL) * static_cast<float>(s_openLists.size()));
        s_rowX = ImGui::GetCursorScreenPos().x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ArrowColumnWidth());
    }

    bool BeginTable(const char* id)
    {
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_PadOuterX;

        if (!ImGui::BeginTable(id, 2, flags))
            return false;

        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, LabelColumnWidth(ImGui::GetContentRegionAvail().x));
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
        return true;
    }

    void EndTable()
    {
        s_openLists.clear();
        ImGui::EndTable();
    }

    void BeginRow(const char* label)
    {
        NextRowLabel();

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);

        // The column cuts a long label off, so the whole of it is a hover away
        if (ImGui::CalcTextSize(label).x > ImGui::GetColumnWidth())
            ImGui::SetItemTooltip("%s", label);

        s_resetClicked = RightClickedLastItem();

        ImGui::TableNextColumn();
        ImGui::PushID(label);
        ImGui::SetNextItemWidth(-FLT_MIN);
    }

    void ResetTarget()
    {
        s_resetClicked = s_resetClicked || RightClickedLastItem();
    }

    bool EndRow(bool resettable)
    {
        bool picked = false;

        DrawRowBand();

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

    bool BeginList(const char* label, std::optional<size_t> count)
    {
        NextRowLabel();

        // Its fold is kept by the table's own id for it, so it survives frames, and a list inside another has its own
        const ImGuiID id = ImGui::GetID(label);
        ImGuiStorage* storage = ImGui::GetStateStorage();
        bool open = storage->GetBool(id, true);

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        const float textCenterY = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;

        // The header is a line of text, as tall as the count beside it, so where it ends is known in the label's cell
        const float bottom = RowBottom();
        const ImVec2 min = BandMin(s_rowX);
        const ImVec2 max = BandMax(bottom);
        const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(min, max, false);

        if (hovered)
        {
            FillBehindCells(min, max, look::RowHover);

            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                open = !open;
                storage->SetBool(id, open);
            }
        }

        // The section headers' arrow, in the column every row has at its left, so the names line up whether a row has an
        // arrow or not. It is drawn while the label's cell is the current one, as the value's cell clips away what is left of it.
        constexpr float kArrowScale = 0.7f;
        const float fontSize = ImGui::GetFontSize();
        const ImVec2 arrow(s_rowX + (ArrowColumnWidth() - fontSize) * 0.5f, textCenterY - fontSize * kArrowScale * 0.5f);
        ImGui::RenderArrow(ImGui::GetWindowDrawList(), arrow, ToImU32(theme::Text), open ? ImGuiDir_Down : ImGuiDir_Right, kArrowScale);

        // The name is where a field's label is, and the count where a field's value text starts
        ImGui::TableNextColumn();

        if (count)
        {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetStyle().FramePadding.x);
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%zu %s", *count, *count == 1 ? "entry" : "entries");
        }

        s_lastRowBottom = bottom;

        if (open)
            s_openLists.push_back({ s_rowX, bottom });

        return open;
    }

    void EndList()
    {
        if (s_openLists.empty())
            return;

        const OpenList list = s_openLists.back();
        s_openLists.pop_back();

        // Behind the entries, from under the header to the last of them, and as wide as a row's band, which starts at the
        // header's arrow column
        const ImVec2 min(list.RowX - theme::Scaled(look::RowInset), list.TopY);
        const ImVec2 max = BandMax(s_lastRowBottom);

        if (max.y > min.y)
            FillBehindCells(min, max, look::ListTint);

        // The space a row has under it
        ImGui::TableNextRow(ImGuiTableRowFlags_None, ImGui::GetStyle().CellPadding.y * 2.0f);
    }

    bool Float(const char* label, float& value, float speed, std::optional<NumberRange> range, const float* reset)
    {
        // The same number twice is ImGui's for no range
        const auto [min, max] = range.value_or(NumberRange{});

        BeginRow(label);
        bool changed = ImGui::DragFloat("##Value", &value, speed, min, max);
        ResetTarget();

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    bool Int(const char* label, int& value, float speed, std::optional<NumberRange> range, const int* reset)
    {
        const auto [min, max] = range.value_or(NumberRange{});

        BeginRow(label);
        bool changed = ImGui::DragInt("##Value", &value, speed, static_cast<int>(min), static_cast<int>(max));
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

    // A thin track with the part up to the value filled and a round handle, without the value as text, as the field next
    // to it shows that. It moves as ImGui's slider does: dragging, clicking to jump, the arrow keys and logarithmic ranges.
    static bool SliderTrack(float& value, float min, float max, SliderScale scale)
    {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return false;

        ImGuiContext& g = *ImGui::GetCurrentContext();
        const ImGuiID id = window->GetID("##Value");
        const ImVec2 pos = window->DC.CursorPos;
        const ImRect bb(pos, ImVec2(pos.x + ImGui::CalcItemWidth(), pos.y + ImGui::GetFrameHeight()));

        ImGui::ItemSize(bb, g.Style.FramePadding.y);
        if (!ImGui::ItemAdd(bb, id))
            return false;

        // The whole row height can be grabbed, not only the thin track
        const bool hovered = ImGui::ItemHoverable(bb, id, g.LastItemData.ItemFlags);
        const bool clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left, ImGuiInputFlags_None, id);

        if (clicked || g.NavActivateId == id)
        {
            if (clicked)
                ImGui::SetKeyOwner(ImGuiKey_MouseLeft, id);

            ImGui::SetActiveID(id, window);
            ImGui::SetFocusID(id, window);
            ImGui::FocusWindow(window);
            g.ActiveIdUsingNavDirMask |= (1 << ImGuiDir_Left) | (1 << ImGuiDir_Right);
        }

        // The handle is the slider's grab, so its center reaches the track's ends exactly at min and max
        const float handleRadius = std::max(3.0f, std::round(ImGui::GetFontSize() * 0.3f));

        ImRect grab;
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, handleRadius * 2.0f);
        const bool changed = ImGui::SliderBehavior(bb, id, ImGuiDataType_Float, &value, &min, &max, "%.3f", (scale == SliderScale::Logarithmic ? ImGuiSliderFlags_Logarithmic : 0) | ImGuiSliderFlags_NoInput, &grab);
        ImGui::PopStyleVar();

        if (changed)
            ImGui::MarkItemEdited(id);

        // SliderBehavior keeps the grab this far inside the box
        constexpr float kGrabPadding = 2.0f;

        const float centerY = bb.GetCenter().y;
        const float trackHalf = std::max(1.0f, std::round(ImGui::GetFontSize() * 0.12f));
        const float trackLeft = bb.Min.x + kGrabPadding;
        const float handleX = grab.Max.x > grab.Min.x ? grab.GetCenter().x : trackLeft + handleRadius;
        const bool lit = hovered || g.ActiveId == id;

        ImDrawList* drawList = window->DrawList;
        ImGui::RenderNavCursor(bb, id);
        drawList->AddRectFilled(ImVec2(trackLeft, centerY - trackHalf), ImVec2(bb.Max.x - kGrabPadding, centerY + trackHalf),
            ToImU32(look::FrameBackground), trackHalf);
        drawList->AddRectFilled(ImVec2(trackLeft, centerY - trackHalf), ImVec2(handleX, centerY + trackHalf),
            ToImU32(theme::TextMuted), trackHalf);
        drawList->AddCircleFilled(ImVec2(handleX, centerY), handleRadius,
            ToImU32(lit ? theme::Text : WithAlpha(theme::Text, 0.8f)));

        return changed;
    }

    bool SliderField(float& value, float min, float max, const char* format, SliderScale scale)
    {
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float fieldWidth = ImGui::GetFontSize() * 4.5f;
        const float sliderWidth = std::max(1.0f, ImGui::CalcItemWidth() - fieldWidth - spacing);

        ImGui::SetNextItemWidth(sliderWidth);
        bool changed = SliderTrack(value, min, max, scale);
        ResetTarget();

        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldWidth);

        // A typed value can be anything, so it is held to the slider's range
        if (ImGui::InputFloat("##Field", &value, 0.0f, 0.0f, format))
        {
            value = std::clamp(value, min, max);
            changed = true;
        }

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
        static constexpr std::array kAxes = { "X", "Y", "Z", "W" };
        static constexpr std::array kColors = { theme::AxisX, theme::AxisY, theme::AxisZ, theme::AxisW };

        assert(!values.empty() && values.size() <= kAxes.size());
        const int count = static_cast<int>(values.size());
        const auto [min, max] = range.value_or(NumberRange{});

        BeginRow(label);

        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float fieldWidth = std::max(1.0f, (ImGui::GetContentRegionAvail().x - spacing * static_cast<float>(count - 1)) / static_cast<float>(count));
        const float stripeWidth = std::max(2.0f, std::round(ImGui::GetFontSize() * 0.16f));

        bool changed = false;

        for (int i = 0; i < count; ++i)
        {
            if (i > 0)
                ImGui::SameLine(0.0f, spacing);

            ImGui::PushID(i);

            // Which axis it is, as a thin stripe of the gizmo's color right before the field. It has its own space, so
            // a long number never runs under it, and it is only drawn, so it can't be clicked by accident.
            const ImVec2 stripeMin = ImGui::GetCursorScreenPos();
            const ImVec2 stripeMax(stripeMin.x + stripeWidth, stripeMin.y + ImGui::GetFrameHeight());
            ImGui::GetWindowDrawList()->AddRectFilled(stripeMin, stripeMax, ToImU32(kColors[i]),
                ImGui::GetStyle().FrameRounding, ImDrawFlags_RoundCornersLeft);

            ImGui::Dummy(ImVec2(stripeWidth, ImGui::GetFrameHeight()));
            ImGui::SameLine(0.0f, 0.0f);

            ImGui::SetNextItemWidth(std::max(1.0f, fieldWidth - stripeWidth));
            changed |= ImGui::DragFloat("##Value", &values[i], speed, min, max, "%.3f", range ? ImGuiSliderFlags_AlwaysClamp : 0);
            ResetTarget();
            ImGui::SetItemTooltip("%s", kAxes[i]);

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
        NextRowLabel();

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);

        // The label clicks the box too, and lights it while the pointer is on it. It takes no room of its own, and the
        // keyboard has the box itself.
        const ImRect text(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        const ImGuiID id = ImGui::GetID(label);
        bool labelHovered = false;
        bool labelClicked = false;

        if (ImGui::ItemAdd(text, id, nullptr, ImGuiItemFlags_NoNav))
        {
            bool held = false;
            labelClicked = ImGui::ButtonBehavior(text, id, &labelHovered, &held);
        }

        if (text.GetWidth() > ImGui::GetColumnWidth())
            ImGui::SetItemTooltip("%s", label);

        s_resetClicked = RightClickedLastItem();

        ImGui::TableNextColumn();
        ImGui::PushID(label);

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
