#include "crimson/editor/ui/property_fields.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "controls.hpp"
#include "drawn_rows.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/linear_color.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "menu_lines.hpp"
#include "placement.hpp"
#include "surface.hpp"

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
    };

    struct OpenList
    {
        float LineX = 0.0f; // where the line left of the entries goes
        float Top = 0.0f;
    };

    static OpenRow s_row;
    static bool s_resetClicked = false;
    static std::vector<OpenList> s_openLists;
    static std::string s_tooltip;

    // At 100%, and the same in every panel
    static float s_labelWidth = look::LabelColumnWidth;
    static float s_labelDragStart = 0.0f;

    // The number that is being dragged, and what it was before it was dragged or typed
    static ImGuiID s_dragged = 0;
    static ImGuiDataTypeStorage s_before;

    static std::vector<DrawnRow> s_drawnRows;
    static int s_drawnFrame = -1;

    std::span<const DrawnRow> DrawnRows()
    {
        return s_drawnRows;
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

    // A number with up to this many decimals, without zeros at the end
    static std::string Decimals(double value, int decimals)
    {
        std::string text = std::format("{:.{}f}", value, decimals);

        if (text.contains('.'))
        {
            text.erase(text.find_last_not_of('0') + 1);
            if (text.ends_with('.'))
                text.pop_back();
        }

        return text == "-0" ? "0" : text;
    }

    std::string FitNumber(double value, float width, const std::function<float(std::string_view)>& measure)
    {
        for (int decimals = 3; decimals >= 0; --decimals)
        {
            const std::string text = Decimals(value, decimals);
            if (measure(text) <= width)
                return text;
        }

        // 1.2e+08 as 1.2e8
        std::string text = std::format("{:.1e}", value);
        const size_t e = text.find('e');

        if (e == std::string::npos)
            return text;

        const std::string_view exponent = std::string_view(text).substr(e + 1);
        int power = 0;
        std::from_chars(exponent.data() + (exponent.starts_with('+') ? 1 : 0), exponent.data() + exponent.size(), power);

        return std::format("{}e{}", std::string_view(text).substr(0, e), power);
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

    // A drag field of ImGui's in what it does, with its own look, what it shows rounded to the room, and Alt and Escape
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
        const ImRect bb(at, ImVec2(at.x + ImGui::CalcItemWidth(), at.y + ImGui::GetFrameHeight()));

        ImGui::ItemSize(bb, g.Style.FramePadding.y);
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
        const float textY = bb.Min.y + g.Style.FramePadding.y;
        float textX = bb.Min.x + padding;
        ImDrawList* drawList = window->DrawList;

        if (lettered)
        {
            const BoldScope bold;
            const float size = theme::Scaled(theme::FontSmall);
            const float width = g.Font->CalcTextSizeA(size, FLT_MAX, 0.0f, options.Letter).x;

            drawList->AddText(g.Font, size, ImVec2(textX, textY + std::round((g.FontSize - size) * 0.5f)), ImGui::GetColorU32(ToImVec4(options.LetterColor)), options.Letter);
            textX += width + theme::Scaled(look::VectorLetterGap);
        }

        // Every digit of the value, which is typed over
        const std::string full = std::format("{}", value);

        if (typing)
        {
            char buffer[64] = {};
            full.copy(buffer, sizeof(buffer) - 1);

            // After a letter the input pads by the gap to it, so that it starts where the letter ends and covers none of it
            const float inset = lettered ? theme::Scaled(look::VectorLetterGap) : g.Style.FramePadding.x;
            const ImRect input(ImVec2(textX - inset, bb.Min.y), bb.Max);
            ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, inset);
            ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            const bool edited = ImGui::TempInputText(input, id, name.c_str(), buffer, sizeof(buffer), ImGuiInputTextFlags_None);
            ImGui::PopStyleColor();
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
            const float room = bb.Max.x - padding - textX;
            const std::string shown = FitNumber(static_cast<double>(value), room, [](std::string_view text) { return ImGui::CalcTextSize(text.data(), text.data() + text.size()).x; });

            const ImVec2 textAt(textX, textY);
            ImGui::LogRenderedText(&textAt, shown.c_str());

            drawList->PushClipRect(bb.Min, bb.Max, true);
            drawList->AddText(ImVec2(textX, textY), ImGui::GetColorU32(ImGuiCol_Text), shown.c_str());
            drawList->PopClipRect();

            if (hovered || dragging)
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);

            // While dragging, only what doesn't fit needs saying. On hover also what has more decimals than a field shows.
            const std::string rounded = Decimals(static_cast<double>(value), 3);
            const bool cut = shown != rounded;

            if (dragging && cut)
                DrawBubble(bb, full);
            else if (!dragging && (cut || full.size() > rounded.size()))
                ImGui::SetItemTooltip("%s", full.c_str());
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

    // Starts a row with its label, and leaves the cursor where its value goes: right of the label, or under it
    static void StartRow(const char* label, bool under)
    {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImGuiStyle& style = ImGui::GetStyle();

        const float left = window->DC.CursorPos.x;
        const float top = window->DC.CursorPos.y;
        const float right = left + ImGui::GetContentRegionAvail().x;
        const float fontSize = ImGui::GetFontSize();
        const float rowHeight = std::round(theme::Scaled(look::PropertyRowHeight));
        const float labelX = left + theme::Scaled(look::PropertyIndent);
        const float nested = theme::Scaled(look::ListIndent) * static_cast<float>(s_openLists.size());
        const float labelWidth = ClampLabelWidth(theme::Scaled(s_labelWidth), PanelWidth());

        const float labelLine = theme::Scaled(look::StackedLabelLine);
        const float textTop = under ? top + theme::Scaled(look::StackedLabelAbove) + std::round((labelLine - fontSize) * 0.5f) : top + std::round((rowHeight - fontSize) * 0.5f);
        const float textRight = under ? right : labelX + labelWidth - theme::Scaled(theme::SpaceS);

        const float valueX = under ? labelX : labelX + labelWidth;
        const float valueY = under ? top + theme::Scaled(look::StackedLabelAbove) + labelLine + theme::Scaled(look::StackedLabelBelow) : top + std::round((rowHeight - ImGui::GetFrameHeight()) * 0.5f);
        const float below = under ? theme::Scaled(look::StackedLabelBelow) : std::round((rowHeight - ImGui::GetFrameHeight()) * 0.5f);
        s_row = { .Left = left, .Top = top, .Height = under ? valueY + ImGui::GetFrameHeight() + below - top : rowHeight, .Below = below,
                  .Indent = valueX - left };

        // As clear where the value is greyed, as the name can still be read
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g.DisabledStackSize > 0 ? g.DisabledAlphaBackup : style.Alpha);
        const ImRect text(ImVec2(labelX + nested, textTop), ImVec2(std::max(labelX + nested, textRight), textTop + fontSize));
        const ImVec2 size = ImGui::CalcTextSize(label);
        ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(theme::TextMuted));
        ImGui::RenderTextEllipsis(window->DrawList, text.Min, text.Max, text.Max.x, label, nullptr, &size);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();

        s_resetClicked = false;

        if (ImGui::ItemAdd(text, 0))
        {
            std::string tooltip = size.x > text.GetWidth() ? label : "";
            if (!s_tooltip.empty())
                tooltip += (tooltip.empty() ? "" : "\n") + s_tooltip;

            if (!tooltip.empty())
                ImGui::SetItemTooltip("%s", tooltip.c_str());

            s_resetClicked = RightClickedLastItem();
        }

        s_tooltip.clear();

        // The edge of the column, which drags it for every row
        if (!under)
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

    // Moves on to under the row
    static void FinishRow()
    {
        ImGui::Unindent(s_row.Indent);

        const float spacing = ImGui::GetStyle().ItemSpacing.y;
        const float bottom = ImGui::GetCursorScreenPos().y - spacing;
        const float height = std::max(s_row.Height, bottom - s_row.Top + s_row.Below);

        if (std::exchange(s_drawnFrame, ImGui::GetFrameCount()) != ImGui::GetFrameCount())
            s_drawnRows.clear();

        const float right = s_row.Left + ImGui::GetContentRegionAvail().x;
        s_drawnRows.push_back({ .Rows = ImGui::GetCurrentWindow()->IDStack[ImGui::GetCurrentWindow()->IDStack.Size - 2],
                                .Value = ImRect(ImVec2(s_row.Left + s_row.Indent, s_row.Top), ImVec2(right, s_row.Top + height)) });

        // By its size alone, so the value stays the last item
        ImGui::SetCursorScreenPos(ImVec2(s_row.Left, s_row.Top));
        ImGui::ItemSize(ImVec2(0.0f, height));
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
        ImGui::PopStyleVar();
        ImGui::PopID();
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
        ImGui::PushItemWidth(-FLT_MIN);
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

    bool BeginList(const char* label, std::optional<size_t> count)
    {
        // Its fold is kept by an id of the rows, so it survives frames, and a list inside another has its own
        const ImGuiID id = ImGui::GetID(label);
        ImGuiStorage* storage = ImGui::GetStateStorage();
        bool open = storage->GetBool(id, true);

        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float height = std::round(theme::Scaled(look::PropertyRowHeight));
        const float nested = theme::Scaled(look::ListIndent) * static_cast<float>(s_openLists.size());
        const ImRect header(start, ImVec2(start.x + ImGui::GetContentRegionAvail().x, start.y + height));

        BeginValue(label, false);

        const float fontSize = ImGui::GetFontSize();
        const float arrowCenter = start.x + theme::Scaled(look::PropertyIndent) + nested - theme::Scaled(look::ListArrowFromName);
        const float textTop = start.y + std::round((height - fontSize) * 0.5f);

        ImGui::GetWindowDrawList()->AddText(ImVec2(arrowCenter - fontSize * 0.5f, textTop), ToImU32(theme::TextMuted), open ? icons::kChevronDown : icons::kChevronRight);

        if (count)
        {
            const std::string text = std::format("{} {}", *count, *count == 1 ? "entry" : "entries");
            const ImVec2 at(ImGui::GetCursorScreenPos().x, textTop);
            ImGui::LogRenderedText(&at, text.c_str());
            ImGui::GetWindowDrawList()->AddText(at, ImGui::GetColorU32(ImGuiCol_Text), text.c_str());
        }

        static_cast<void>(EndRow(false));

        if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(header.Min, header.Max) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
            && ImGui::GetActiveID() == 0)
        {
            open = !open;
            storage->SetBool(id, open);
        }

        if (open)
            s_openLists.push_back({ std::round(arrowCenter), ImGui::GetCursorScreenPos().y });

        return open;
    }

    void EndList()
    {
        if (s_openLists.empty())
            return;

        const OpenList list = s_openLists.back();
        s_openLists.pop_back();

        const float bottom = ImGui::GetCursorScreenPos().y;
        if (bottom > list.Top)
            ImGui::GetWindowDrawList()->AddLine(ImVec2(list.LineX, list.Top), ImVec2(list.LineX, bottom), ToImU32(theme::Border), theme::Scaled(theme::BorderSize));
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
        static constexpr std::array kAxes = { "X", "Y", "Z", "W" };
        static constexpr std::array kColors = { theme::AxisX, theme::AxisY, theme::AxisZ, theme::AxisW };

        assert(!values.empty() && values.size() <= kAxes.size());
        const int count = static_cast<int>(values.size());

        BeginValue(label, PanelWidth() < theme::Scaled(look::StackedPanelWidth));

        const float gap = theme::Scaled(theme::SpaceXS);
        const float fieldWidth = std::max(1.0f, std::floor((ImGui::GetContentRegionAvail().x - gap * static_cast<float>(count - 1)) / static_cast<float>(count)));

        bool changed = false;

        for (int i = 0; i < count; ++i)
        {
            if (i > 0)
                ImGui::SameLine(0.0f, gap);

            ImGui::PushID(i);

            // The last one takes what rounding left, so the right edge is that of every other field
            ImGui::SetNextItemWidth(i + 1 < count ? fieldWidth : std::max(1.0f, ImGui::GetContentRegionAvail().x));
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

        if (ImGui::ItemAdd(text, id, nullptr, ImGuiItemFlags_NoNav))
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
