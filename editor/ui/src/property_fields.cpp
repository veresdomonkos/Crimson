#include "crimson_editor/ui/property_fields.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/linear_color.hpp"
#include "crimson_editor/ui/widgets.hpp"
#include "imgui_convert.hpp"

namespace crimson::editor::ui::props
{
    constexpr const char* kResetPopup = "##Reset";

    // Rows don't nest, so the one being drawn can keep its state here
    static bool s_resetClicked = false;
    static bool s_rowDisabled = false;

    // Where the row being drawn ends so far, as the table only knows once the next row starts
    static float RowBottom(const ImGuiTable* table)
    {
        return std::max(table->RowPosY2, ImGui::GetCurrentWindow()->DC.CursorMaxPos.y + table->RowCellPaddingY);
    }

    // How far bands and tints reach left of the label column: the gutter a list's fold arrow sits in
    static float BandInset()
    {
        return ImGui::GetStyle().ItemInnerSpacing.x + ImGui::GetFontSize();
    }

    // Row bands and list tints both take this rect, so their edges line up at every depth
    static ImRect RowBand(const ImGuiTable* table, float labelX, float top, float bottom)
    {
        const float left = labelX - BandInset();
        const float right = ImGui::TableGetCellBgRect(table, 1).Max.x - ImGui::GetStyle().CellPadding.x;
        return ImRect(ImVec2(left, top), ImVec2(right, bottom));
    }

    // Drawn on the table's background, under both cells' contents
    static void FillBand(const ImRect& band, float alpha)
    {
        ImGui::TablePushBackgroundChannel();
        ImGui::GetWindowDrawList()->AddRectFilled(band.Min, band.Max, ToImU32(WithAlpha(theme::Text, alpha)), theme::Scaled(theme::Radius));
        ImGui::TablePopBackgroundChannel();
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

    bool BeginTable(const char* id)
    {
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_PadOuterX;

        if (!ImGui::BeginTable(id, 2, flags))
            return false;

        // A share of the width keeps a wide panel balanced, clamped so neither column gets squeezed or overly wide
        const float fontSize = ImGui::GetFontSize();
        const float labelWidth = std::clamp(ImGui::GetContentRegionAvail().x * 0.4f, fontSize * 5.0f, fontSize * 16.0f);

        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, labelWidth);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
        return true;
    }

    void EndTable()
    {
        ImGui::EndTable();
    }

    void BeginRow(const char* label)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();

        s_rowDisabled = ui::IsDisabled();

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);

        // The column cuts a long label off, so the whole of it is a hover away
        if (ImGui::IsItemHovered() && ImGui::CalcTextSize(label).x > ImGui::GetColumnWidth())
            ImGui::SetTooltip("%s", label);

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

        if (resettable)
        {
            if (s_resetClicked)
                ImGui::OpenPopup(kResetPopup);

            if (ImGui::BeginPopup(kResetPopup))
            {
                picked = ImGui::MenuItem("Reset to default");
                ImGui::EndPopup();
            }
        }

        // The whole row lights under the pointer, so its label and value read as one; a disabled one has nothing to point at
        ImGuiTable* table = ImGui::GetCurrentTable();
        const ImRect band = RowBand(table, table->Columns[0].WorkMinX + table->RowIndentOffsetX, table->RowPosY1, RowBottom(table));

        // Hit-tested against where the band is drawn, as the current clip rect is only the value cell's
        ImRect hit = band;
        hit.ClipWith(table->Bg2ClipRectForDrawCmd);

        if (!s_rowDisabled && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(hit.Min, hit.Max, false))
            FillBand(band, theme::RowHoverAlpha);

        s_resetClicked = false;
        ImGui::PopID();
        return picked;
    }

    bool Float(const char* label, float& value, float speed, float min, float max, const float* reset)
    {
        BeginRow(label);
        bool changed = ImGui::DragFloat("##Value", &value, speed, min, max);
        ResetTarget();

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    bool Int(const char* label, int& value, float speed, int min, int max, const int* reset)
    {
        BeginRow(label);
        bool changed = ImGui::DragInt("##Value", &value, speed, min, max);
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
            ToImU32(theme::FrameBackground), trackHalf);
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

    bool Slider(const char* label, float& value, float min, float max, const float* reset, SliderScale scale)
    {
        BeginRow(label);
        bool changed = SliderField(value, min, max, "%.3f", scale);

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    bool Floats(const char* label, float* values, int count, float speed, float min, float max, const float* reset)
    {
        static constexpr std::array kAxes = { "X", "Y", "Z", "W" };
        static constexpr std::array kColors = { theme::AxisX, theme::AxisY, theme::AxisZ, theme::AxisW };

        count = std::clamp(count, 1, 4);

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
            changed |= ImGui::DragFloat("##Value", &values[i], speed, min, max, "%.3f", min < max ? ImGuiSliderFlags_AlwaysClamp : 0);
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
        return Floats(label, &value.x, 3, speed, 0.0f, 0.0f, reset ? &reset->x : nullptr);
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
        BeginRow(label);
        bool changed = ui::Checkbox("##Value", value);
        ResetTarget();

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    bool Combo(const char* label, int& value, const char* const* items, int count, const int* reset)
    {
        BeginRow(label);
        bool changed = ImGui::Combo("##Value", &value, items, count);
        ResetTarget();

        changed |= ApplyReset(EndRow(reset != nullptr), value, reset);
        return changed;
    }

    void Text(const char* label, std::string_view value)
    {
        BeginRow(label);

        // The box shows a copy, which a read-only one never changes
        std::string text(value);
        ui::InputText("##Value", text, InputOptions{ .ReadOnly = true });

        EndRow(false);
    }

    // How big a list's fold arrow is next to the text, smaller than a tree node's as it sits in the gutter
    constexpr float kListArrowScale = 0.7f;

    List::List(std::string_view label, size_t count)
    {
        // As tall as a field row, which is its frame and the spacing below it
        ImGui::TableNextRow(0, ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y);
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        ImGuiTable* table = ImGui::GetCurrentTable();

        const std::string text(label);
        const ImGuiID id = ImGui::GetID(text.c_str());
        ImGuiStorage* storage = ImGui::GetStateStorage();
        m_open = storage->GetBool(id, true);

        // The arrow is in a box as big as the text, in the gutter left of the label, so the name lines up with the other
        // labels and the entries' labels line up under it
        const float arrowBox = ImGui::GetFontSize();
        const ImVec2 labelPosition = ImGui::GetCursorScreenPos();
        const float arrowLeft = labelPosition.x - BandInset();
        const ImRect row = RowBand(table, labelPosition.x, labelPosition.y, labelPosition.y + ImGui::GetFrameHeight());

        // The row spans both columns and the gutter, which only the table's background is drawn and hovered over
        ImGui::TablePushBackgroundChannel();

        bool hovered = false;
        bool held = false;

        if (ImGui::ItemAdd(row, id))
        {
            if (ImGui::ButtonBehavior(row, id, &hovered, &held))
            {
                m_open = !m_open;
                storage->SetBool(id, m_open);
            }
        }

        if (hovered || held)
            window->DrawList->AddRectFilled(row.Min, row.Max, ImGui::GetColorU32(held ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered), theme::Scaled(theme::Radius));

        const float middle = (row.Min.y + row.Max.y) * 0.5f;
        const ImVec2 arrowPosition(arrowLeft, middle - arrowBox * 0.5f * kListArrowScale);
        ImGui::RenderArrow(window->DrawList, arrowPosition, ImGui::GetColorU32(ImGuiCol_Text), m_open ? ImGuiDir_Down : ImGuiDir_Right, kListArrowScale);

        ImGui::TablePopBackgroundChannel();

        ImGui::TextUnformatted(text.c_str());

        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();

        // Starts where the text inside a value box does
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetStyle().FramePadding.x);
        ImGui::TextDisabled("%zu %s", count, count == 1 ? "entry" : "entries");

        // The entries' labels are set in from the name, so they read as part of the list
        if (m_open)
        {
            m_entriesTop = RowBottom(table);
            ImGui::Indent(theme::Scaled(theme::SpaceM));
        }
    }

    List::~List()
    {
        if (!m_open)
            return;

        // The entries sit on a faint tint, which a nested list's entries get once more, so they read as the list's
        ImGuiTable* table = ImGui::GetCurrentTable();
        const float entriesLabelX = table->Columns[0].WorkMinX + ImGui::GetCurrentWindow()->DC.Indent.x - table->HostIndentX;

        ImGui::Unindent(theme::Scaled(theme::SpaceM));

        const float bottom = RowBottom(table);

        if (bottom > m_entriesTop)
            FillBand(RowBand(table, entriesLabelX, m_entriesTop, bottom), theme::ListTintAlpha);

        // The same gap under the tint as between two rows
        ImGui::Dummy(ImVec2(0.0f, ImGui::GetStyle().ItemSpacing.y));
    }
}
