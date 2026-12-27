#include "crimson/editor/ui/widgets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "controls.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "placement.hpp"
#include "surface.hpp"
#include "text_line.hpp"

namespace crimson::editor::ui
{
    // What a string view is to ImGui's functions that take a format
    #define VIEW(text) static_cast<int>((text).size()), (text).data()

    // Not while something is dragged, as it would be in the way of the label at the pointer and of the drop
    static void ShowTooltip(std::string_view text)
    {
        const bool dragging = ImGui::GetDragDropPayload() || ImGui::IsMouseDragging(ImGuiMouseButton_Left)
            || ImGui::IsMouseDragging(ImGuiMouseButton_Right) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle);

        if (!dragging)
            ImGui::SetTooltip("%.*s", VIEW(text));
    }

    // Text that runs past the edge ends in "..." and tells the rest on hover. It takes the room of the whole of it, so what
    // is as wide as what is in it can still grow to it.
    static void DrawLine(std::string_view text)
    {
        PlaceItem();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return;

        // In a toolbar it sits in the middle of the line as the labels of its buttons do
        if (const float line = ToolbarLineHeight(); line > 0.0f)
            window->DC.CurrLineTextBaseOffset = std::max(window->DC.CurrLineTextBaseOffset, (line - ImGui::GetFontSize()) * 0.5f);

        const char* end = text.data() + text.size();
        const ImVec2 size = ImGui::CalcTextSize(text.data(), end);
        const ImVec2 position(window->DC.CursorPos.x, window->DC.CursorPos.y + window->DC.CurrLineTextBaseOffset);
        const float right = window->WorkRect.Max.x;

        if (position.x + size.x <= right + 0.5f || window->DC.TextWrapPos >= 0.0f || text.find('\n') != std::string_view::npos)
        {
            ImGui::TextUnformatted(text.data(), end);
            return;
        }

        const ImRect bb(position, ImVec2(position.x + size.x, position.y + size.y));
        ImGui::ItemSize(size, 0.0f);
        if (!ImGui::ItemAdd(bb, 0))
            return;

        DrawShortenedText(window->DrawList, position, right, text, ImGui::GetColorU32(ImGuiCol_Text));
        Tooltip(text);
    }

    void Text(std::string_view text, TextStyle style)
    {
        if (style == TextStyle::Muted)
            ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(theme::TextMuted));

        DrawLine(text);

        if (style == TextStyle::Muted)
            ImGui::PopStyleColor();
    }

    void Text(std::string_view text, Color color)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(color));
        DrawLine(text);
        ImGui::PopStyleColor();
    }

    void WrappedText(std::string_view text, Color color, float wrapWidth)
    {
        PlaceItem();

        ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(color));
        ImGui::PushTextWrapPos(wrapWidth > 0.0f ? ImGui::GetCursorPosX() + wrapWidth : 0.0f);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    void Paragraph(std::string_view text, Color color)
    {
        PlaceItem();

        const float line = std::round(theme::Scaled(look::ParagraphLine));
        const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const ImVec2 start = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        float y = start.y + std::round((line - ImGui::GetFontSize()) * 0.5f);
        const int lines = ForWrappedLines(text, width, [&](const char* begin, const char* end)
        {
            drawList->AddText(ImVec2(start.x, y), ToImU32(color), begin, end);
            y += line;
        });

        ImGui::Dummy(ImVec2(width, line * static_cast<float>(lines)));
    }

    void Bullet(std::string_view text)
    {
        PlaceItem();
        ImGui::BulletText("%.*s", VIEW(text));
    }

    void EmptyHint(std::string_view text)
    {
        const std::string line(text);
        const FontScope small(theme::FontSmall);

        const ImVec2 available = ImGui::GetContentRegionAvail();
        const float width = std::min(ImGui::CalcTextSize(line.c_str()).x, available.x);
        const ImVec2 cursor = ImGui::GetCursorPos();

        ImGui::SetCursorPos(ImVec2(cursor.x + std::max(0.0f, (available.x - width) * 0.5f), cursor.y + ImGui::GetStyle().ItemSpacing.y * 2.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(theme::TextMuted));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        ImGui::TextUnformatted(line.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    void ViewMessage(const char* icon, std::string_view text, std::string_view hint)
    {
        const ImVec2 min = ImGui::GetCursorScreenPos();
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const ImVec2 max(min.x + available.x, min.y + available.y);
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        drawList->AddRectFilled(min, max, ToImU32(theme::AppBackground));

        const float iconSize = theme::Scaled(look::ViewIconSize);
        const float gap = theme::Scaled(look::ViewMessageGap);
        const float textSize = theme::Scaled(theme::FontHeading);
        const float hintSize = ImGui::GetFontSize();

        float y = std::round((min.y + max.y - iconSize - gap - textSize - gap - hintSize) * 0.5f);

        const auto line = [&](const char* begin, const char* end, float size, Color color)
        {
            const float width = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, begin, end).x;

            // A view narrower than the line cuts its end rather than both
            drawList->AddText(ImGui::GetFont(), size, ImVec2(std::round(std::max(min.x, (min.x + max.x - width) * 0.5f)), y),
                ToImU32(color), begin, end);
            y += size + gap;
        };

        drawList->PushClipRect(min, max, true);
        line(icon, nullptr, iconSize, theme::TextMuted);
        line(text.data(), text.data() + text.size(), textSize, theme::Text);
        line(hint.data(), hint.data() + hint.size(), hintSize, theme::TextMuted);
        drawList->PopClipRect();

        ImGui::Dummy(available);
    }

    namespace
    {
        // An icon in the middle of its column
        void DrawRowIcon(float x, float y, const char* icon, Color color)
        {
            const float column = theme::Scaled(look::RowPartWidth);
            const float left = std::round(x + (column - ImGui::CalcTextSize(icon).x) * 0.5f);
            ImGui::GetWindowDrawList()->AddText(ImVec2(left, y), ToImU32(color), icon);
        }

        struct ButtonStyle
        {
            Surface Kind = Surface::Button;
            bool Selected = false;
            float Height = look::ButtonHeight;
            float Padding = look::ButtonPadding;
            std::optional<Color> Text; // in place of the surface's
            ImVec2 Size; // 0 to fit, below 0 to end that far from the right edge
        };

        bool PressButton(std::string_view text, const ButtonStyle& button)
        {
            PlaceItem();

            ImGuiWindow* window = ImGui::GetCurrentWindow();
            if (window->SkipItems)
                return false;

            const std::string label(text);
            const ImGuiID id = window->GetID(label.c_str());
            const ImVec2 labelSize = ImGui::CalcTextSize(label.c_str(), nullptr, true);
            const float height = std::round(theme::Scaled(button.Height));
            const ImVec2 size = ImGui::CalcItemSize(button.Size, labelSize.x + theme::Scaled(button.Padding) * 2.0f, height);

            const ImVec2 position = window->DC.CursorPos;
            const ImRect bb(position, ImVec2(position.x + size.x, position.y + size.y));

            ImGui::ItemSize(size, (size.y - ImGui::GetFontSize()) * 0.5f);
            if (!ImGui::ItemAdd(bb, id))
                return false;

            bool hovered = false;
            bool held = false;
            const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);

            const SurfaceText ink = DrawSurface(Rect{ FromImVec2(bb.Min), FromImVec2(bb.Max) }, button.Kind, LastItemState(button.Selected));
            ImGui::RenderNavCursor(bb, id);

            ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(button.Text.value_or(ink.Text)));
            // Marks it as a button in what ImGui logs, as its own buttons are
            ImGui::LogSetNextTextDecoration("[", "]");
            ImGui::RenderTextClipped(bb.Min, bb.Max, label.c_str(), nullptr, &labelSize, ImVec2(0.5f, 0.5f), &bb);
            ImGui::PopStyleColor();

            return pressed;
        }
    }

    bool Button(std::string_view label, ButtonSize size)
    {
        return PressButton(label, { .Size = ImVec2(size == ButtonSize::Fill ? -1.0f : 0.0f, 0.0f) });
    }

    bool PrimaryButton(std::string_view label)
    {
        return PressButton(label, { .Kind = Surface::MainButton });
    }

    bool DialogButtonControl(std::string_view label, bool main, std::optional<Color> text)
    {
        return PressButton(label, { .Kind = main ? Surface::MainButton : Surface::DialogButton, .Text = text });
    }

    bool TallButton(std::string_view label, bool main, float height, float width)
    {
        return PressButton(label, { .Kind = main ? Surface::MainButton : Surface::Button, .Height = height, .Padding = 18.0f,
                                    .Size = ImVec2(width, 0.0f) });
    }

    bool SmallButton(std::string_view label)
    {
        return PressButton(label, { .Height = look::MinClickSize, .Padding = look::SmallButtonPadding });
    }

    bool ToggleButton(std::string_view label, bool on, glm::vec2 size)
    {
        return PressButton(label, { .Selected = on, .Size = ToImVec2(size) });
    }

    bool TintedToggle(std::string_view label, bool on, Color tint)
    {
        return PressButton(label, { .Height = look::FieldHeight, .Padding = look::TogglePadding, .Text = on ? tint : theme::TextMuted });
    }

    float TintedToggleWidth(std::string_view label)
    {
        const char* shown = ImGui::FindRenderedTextEnd(label.data(), label.data() + label.size());
        return ImGui::CalcTextSize(label.data(), shown).x + theme::Scaled(look::TogglePadding) * 2.0f;
    }

    bool ToolButton(std::string_view icon, bool on, std::optional<Color> color)
    {
        return PressButton(icon, { .Kind = Surface::Tool, .Selected = on, .Height = look::ToolHeight, .Padding = 0.0f,
                                   .Text = on ? theme::TextOnAccent : color.value_or(look::Icon), .Size = ImVec2(theme::Scaled(look::ToolWidth), 0.0f) });
    }

    bool ToolTextButton(std::string_view label, bool on)
    {
        return PressButton(label, { .Kind = Surface::Tool, .Selected = on, .Height = look::ToolHeight, .Padding = look::ToolTextPadding,
                                    .Text = on ? theme::TextOnAccent : theme::Text });
    }

    float ToolTextWidth(std::string_view label)
    {
        return ImGui::CalcTextSize(label.data(), label.data() + label.size()).x + theme::Scaled(look::ToolTextPadding) * 2.0f;
    }

    constexpr float kSegmentPadding = 7.0f;
    constexpr float kSegmentInset = 2.0f; // of the field around its buttons, and between them

    static float SegmentedWidth(std::span<const std::string_view> options)
    {
        float width = theme::Scaled(kSegmentInset);

        for (const std::string_view option : options)
            width += ImGui::CalcTextSize(option.data(), option.data() + option.size()).x + theme::Scaled(kSegmentPadding * 2.0f + kSegmentInset);

        return std::round(width);
    }

    bool SegmentedControl(std::string_view id, std::span<const std::string_view> options, int& chosen)
    {
        const IdScope scope(id);
        const float inset = std::round(theme::Scaled(kSegmentInset));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float height = std::round(theme::Scaled(look::MinClickSize)) + inset * 2.0f;

        DrawSurface(Rect{ FromImVec2(at), FromImVec2(at) + glm::vec2(SegmentedWidth(options), height) }, Surface::Field, {});

        bool changed = false;
        float x = at.x + inset;

        for (int index = 0; index < static_cast<int>(options.size()); ++index)
        {
            const std::string_view option = options[index];
            const float width = ImGui::CalcTextSize(option.data(), option.data() + option.size()).x + theme::Scaled(kSegmentPadding * 2.0f);

            ImGui::SetCursorScreenPos(ImVec2(x, at.y + inset));

            if (PressButton(option, { .Kind = Surface::Tool, .Selected = index == chosen, .Height = look::MinClickSize, .Padding = 0.0f,
                                      .Text = index == chosen ? theme::TextOnAccent : theme::TextMuted, .Size = ImVec2(width, 0.0f) }) && index != chosen)
            {
                chosen = index;
                changed = true;
            }

            x += width + inset;
        }

        // The whole field is the item, so what follows is placed after it
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(ImVec2(SegmentedWidth(options), height));

        return changed;
    }

    void ToolDivider()
    {
        PlaceItem();

        const float space = theme::Scaled(look::ToolDividerSpace);
        const float line = std::round(theme::Scaled(theme::BorderSize));
        const float height = std::round(theme::Scaled(look::ToolDividerHeight));
        const float tool = std::round(theme::Scaled(look::ToolHeight));

        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 min(at.x + space, at.y + std::round((tool - height) * 0.5f));

        ImGui::GetWindowDrawList()->AddRectFilled(min, ImVec2(min.x + line, min.y + height), ToImU32(theme::Border));
        ImGui::Dummy(ImVec2(space * 2.0f + line, tool));
    }

    bool IconButton(std::string_view icon)
    {
        return PressButton(icon, { .Height = look::FieldHeight, .Padding = 0.0f, .Size = ImVec2(theme::Scaled(look::FieldHeight), 0.0f) });
    }

    void DrawTick(const Rect& box)
    {
        // The tick's points in the mockup's box of 12, which sits in the middle of the box
        const float unit = box.Size().x / look::CheckboxSize;
        const auto at = [&](float x, float y) { return ImVec2(box.Min.x + (x + 2.0f) * unit, box.Min.y + (y + 2.0f) * unit); };
        const std::array tick = { at(2.4f, 6.3f), at(4.9f, 8.8f), at(9.6f, 3.4f) };
        ImGui::GetWindowDrawList()->AddPolyline(tick.data(), static_cast<int>(tick.size()), ToImU32(look::Tick), ImDrawFlags_None, 2.2f * unit);
    }

    bool CheckboxControl(std::string_view text, bool& value, bool lit)
    {
        PlaceItem();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return false;

        const std::string labelText(text);
        const char* label = labelText.c_str();

        const ImGuiID id = window->GetID(label);
        const ImVec2 labelSize = ImGui::CalcTextSize(label, nullptr, true);

        const float rowHeight = ImGui::GetFrameHeight();
        const float box = std::round(theme::Scaled(look::CheckboxSize));
        const float gap = std::round(theme::Scaled(theme::SpaceS));
        const float width = box + (labelSize.x > 0.0f ? gap + labelSize.x : 0.0f);

        const ImVec2 pos = window->DC.CursorPos;
        const ImRect bb(pos, ImVec2(pos.x + width, pos.y + rowHeight));

        // A box without a label is smaller than what can be clicked
        ImRect hit = bb;
        hit.Max.x = std::max(hit.Max.x, pos.x + std::round(theme::Scaled(look::MinClickSize)));

        ImGui::ItemSize(bb, ImGui::GetStyle().FramePadding.y);
        if (!ImGui::ItemAdd(hit, id))
            return false;

        bool hovered = false;
        bool held = false;
        const bool pressed = ImGui::ButtonBehavior(hit, id, &hovered, &held);

        if (pressed)
        {
            value = !value;
            ImGui::MarkItemEdited(id);
        }

        const ImVec2 boxMin(pos.x, std::round(pos.y + (rowHeight - box) * 0.5f));
        const ImVec2 boxMax(boxMin.x + box, boxMin.y + box);

        ItemState state = LastItemState();
        state.Hovered = state.Hovered || (lit && state.Enabled);
        const SurfaceText ink = DrawSurface(Rect{ FromImVec2(boxMin), FromImVec2(boxMax) }, Surface::Check, state);
        ImGui::RenderNavCursor(ImRect(boxMin, boxMax), id);

        if (value)
            DrawTick(Rect{ FromImVec2(boxMin), FromImVec2(boxMax) });

        if (labelSize.x > 0.0f)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(ink.Text));
            ImGui::RenderText(ImVec2(boxMax.x + gap, pos.y + ImGui::GetStyle().FramePadding.y), label);
            ImGui::PopStyleColor();
        }

        return pressed;
    }

    // Moves as ImGui's slider does: dragging, clicking to jump, the arrow keys and logarithmic ranges
    bool SliderTrack(std::string_view label, float& value, float min, float max, SliderScale scale)
    {
        PlaceItem();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return false;

        ImGuiContext& g = *ImGui::GetCurrentContext();
        const std::string name(label);
        const ImGuiID id = window->GetID(name.c_str());
        const ImVec2 pos = window->DC.CursorPos;
        const ImRect bb(pos, ImVec2(pos.x + ImGui::CalcItemWidth(), pos.y + ImGui::GetFrameHeight()));

        ImGui::ItemSize(bb, g.Style.FramePadding.y);
        if (!ImGui::ItemAdd(bb, id))
            return false;

        // The whole height can be grabbed, not only the thin line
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

        // SliderBehavior keeps its grab this far inside the box, and the knob goes to the very ends of the line
        constexpr float kGrabPadding = 2.0f;
        const float knob = std::round(theme::Scaled(look::SliderKnobSize));
        const ImRect moved(ImVec2(bb.Min.x - kGrabPadding, bb.Min.y), ImVec2(bb.Max.x + kGrabPadding, bb.Max.y));

        ImRect grab;
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, knob);
        const int flags = (scale == SliderScale::Logarithmic ? ImGuiSliderFlags_Logarithmic : 0) | ImGuiSliderFlags_NoInput;
        const bool changed = ImGui::SliderBehavior(moved, id, ImGuiDataType_Float, &value, &min, &max, "%.3f", flags, &grab);
        ImGui::PopStyleVar();

        if (changed)
            ImGui::MarkItemEdited(id);

        const float centerY = std::round(bb.GetCenter().y);
        const float half = theme::Scaled(look::SliderTrackSize) * 0.5f;
        const float knobX = grab.Max.x > grab.Min.x ? grab.GetCenter().x : bb.Min.x + knob * 0.5f;
        const bool dragged = g.ActiveId == id;

        ImDrawList* drawList = window->DrawList;
        ImGui::RenderNavCursor(bb, id);
        drawList->AddRectFilled(ImVec2(bb.Min.x, centerY - half), ImVec2(bb.Max.x, centerY + half), ImGui::GetColorU32(ToImVec4(look::SliderRest)), half);
        drawList->AddRectFilled(ImVec2(bb.Min.x, centerY - half), ImVec2(knobX, centerY + half),
            ImGui::GetColorU32(ToImVec4(dragged ? look::Accent : look::SliderFill)), half);
        drawList->AddCircleFilled(ImVec2(knobX, centerY), knob * 0.5f, ImGui::GetColorU32(ToImVec4(dragged ? look::Tick : look::SliderKnob)));

        return changed;
    }

    bool Checkbox(std::string_view label, bool& value)
    {
        return CheckboxControl(label, value, false);
    }

    // Draws the background of a field that ImGui is about to add, which then draws none of its own
    static SurfaceText DrawFieldUnder(ImGuiID id, bool changeable)
    {
        const ImVec2 position = ImGui::GetCursorScreenPos();
        const Rect frame{ FromImVec2(position), FromImVec2(position) + glm::vec2(ImGui::CalcItemWidth(), ImGui::GetFrameHeight()) };

        ItemState state = NextItemState(id);
        state.Hovered = state.Hovered && changeable;
        return DrawSurface(frame, Surface::Field, state);
    }

    // A search field is taller, and its text starts after the magnifier
    static void PushSearchPadding()
    {
        const float textStart = theme::Scaled(look::RowPadding) * 2.0f + theme::Scaled(look::RowPartWidth);
        const float padding = (theme::Scaled(look::SearchHeight) - ImGui::GetFontSize()) * 0.5f;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(textStart, padding));
    }

    static void DrawMagnifier(const ImVec2& field, const SurfaceText& ink)
    {
        const float padding = (theme::Scaled(look::SearchHeight) - ImGui::GetFontSize()) * 0.5f;
        DrawRowIcon(field.x + theme::Scaled(look::RowPadding), field.y + padding, icons::kSearch, ink.Muted);
    }

    // ImGui's keyboard outline goes too while the field is edited, as it would circle the field's own frame
    static void PushFieldColors(ImGuiID id)
    {
        for (const ImGuiCol color : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive })
            ImGui::PushStyleColor(color, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

        ImVec4 outline = ImGui::GetStyleColorVec4(ImGuiCol_NavCursor);
        if (ImGui::GetActiveID() == id)
            outline.w = 0.0f;
        ImGui::PushStyleColor(ImGuiCol_NavCursor, outline);
    }

    // Lets the field grow with its text, as ImGui asks the callback for room
    static int ResizeText(ImGuiInputTextCallbackData* data)
    {
        if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
        {
            auto* text = static_cast<std::string*>(data->UserData);
            text->resize(static_cast<size_t>(data->BufTextLen));
            data->Buf = text->data();
        }

        return 0;
    }

    bool StringField(const char* label, const char* hint, std::string& text)
    {
        return ImGui::InputTextWithHint(label, hint, text.data(), text.capacity() + 1, ImGuiInputTextFlags_CallbackResize, ResizeText, &text);
    }

    bool InputText(std::string_view id, std::string& text, InputOptions options)
    {
        PlaceItem();

        if (options.Focus)
            ImGui::SetKeyboardFocusHere();

        ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackResize;
        if (options.AutoSelectAll)
            flags |= ImGuiInputTextFlags_AutoSelectAll;
        if (options.EnterConfirms)
            flags |= ImGuiInputTextFlags_EnterReturnsTrue;
        if (options.ReadOnly)
            flags |= ImGuiInputTextFlags_ReadOnly;

        const std::string label(id);

        if (options.Search)
            PushSearchPadding();

        const ImVec2 position = ImGui::GetCursorScreenPos();
        const SurfaceText ink = DrawFieldUnder(ImGui::GetID(label.c_str()), !options.ReadOnly);

        PushFieldColors(ImGui::GetID(label.c_str()));
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, ToImVec4(ink.Muted));

        const bool changed = options.Hint.empty()
            ? ImGui::InputText(label.c_str(), text.data(), text.capacity() + 1, flags, ResizeText, &text)
            : ImGui::InputTextWithHint(label.c_str(), std::string(options.Hint).c_str(), text.data(), text.capacity() + 1, flags, ResizeText, &text);

        ImGui::PopStyleColor(5);

        if (options.Search)
        {
            ImGui::PopStyleVar();
            DrawMagnifier(position, ink);
        }

        return changed;
    }

    struct SearchFilter::Impl
    {
        ImGuiTextFilter Filter;
    };

    SearchFilter::SearchFilter() : m_impl(std::make_unique<Impl>()) {}
    SearchFilter::~SearchFilter() = default;

    bool SearchFilter::Matches(std::string_view text) const
    {
        return m_impl->Filter.PassFilter(std::string(text).c_str());
    }

    bool SearchFilter::IsActive() const
    {
        return m_impl->Filter.IsActive();
    }

    void SearchFilter::Clear()
    {
        m_impl->Filter.Clear();
    }

    bool SearchBox(std::string_view id, SearchFilter& filter, std::string_view hint)
    {
        PlaceItem();

        ImGuiTextFilter& search = filter.m_impl->Filter;
        const std::string label(id);

        PushSearchPadding();
        const ImVec2 position = ImGui::GetCursorScreenPos();
        const SurfaceText ink = DrawFieldUnder(ImGui::GetID(label.c_str()), true);

        PushFieldColors(ImGui::GetID(label.c_str()));
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, ToImVec4(ink.Muted));
        const bool changed = ImGui::InputTextWithHint(label.c_str(), std::string(hint).c_str(), search.InputBuf, IM_ARRAYSIZE(search.InputBuf));
        ImGui::PopStyleColor(5);
        ImGui::PopStyleVar();

        DrawMagnifier(position, ink);

        if (changed)
            search.Build();

        // Escape leaves the box, and clears it too, as it does in most search boxes
        if (ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            search.Clear();
            return true;
        }

        return changed;
    }

    Combo::Combo(std::string_view label, std::string_view preview)
    {
        PlaceItem();
        m_open = false;

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return;

        const std::string text(label);
        const ImVec2 position = window->DC.CursorPos;
        const ImVec2 size(ImGui::CalcItemWidth(), ImGui::GetFrameHeight());
        const ImVec2 padding = ImGui::GetStyle().FramePadding;
        ImDrawList* drawList = window->DrawList;

        DrawFieldUnder(window->GetID(text.c_str()), true);

        // For the list, which has its lines one after the other
        const float popupPadding = theme::Scaled(look::PopupPadding + theme::BorderSize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(popupPadding, popupPadding));
        ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0.0f);

        // ImGui counts its height in lines of text, which these are taller than
        const float mostLines = theme::Scaled(look::MenuLineHeight) * static_cast<float>(look::ComboLines);
        ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, mostLines + popupPadding * 2.0f));

        PushFieldColors(ImGui::GetID(text.c_str()));
        m_open = ImGui::BeginCombo(text.c_str(), "", ImGuiComboFlags_NoArrowButton);
        ImGui::PopStyleColor(4);

        if (!m_open)
            ImGui::PopStyleVar(2);

        // What is chosen and the chevron, over the field, which is in the window the list is opened from
        const float chevron = ImGui::CalcTextSize(icons::kChevronDown).x;
        const float right = position.x + size.x - padding.x;
        const float y = position.y + padding.y;

        drawList->AddText(ImVec2(right - chevron, y), ToImU32(theme::TextMuted), icons::kChevronDown);

        DrawShortenedText(drawList, ImVec2(position.x + padding.x, y), right - chevron - padding.x * 0.5f, preview,
            ImGui::GetColorU32(ToImVec4(theme::Text)));
    }

    Combo::~Combo()
    {
        if (m_open)
        {
            ImGui::EndCombo();
            ImGui::PopStyleVar(2);
        }
    }

    namespace
    {
        // A row's item over the width of the window, or of the lines of a popup, as tall as given and contiguous with the next
        struct RowBox
        {
            ImGuiID Id = 0;
            ImRect Box;
            bool Menu = false;
            bool Visible = false;
            bool Pressed = false;
        };

        bool IsInPopup()
        {
            return (ImGui::GetCurrentWindow()->RootWindow->Flags & ImGuiWindowFlags_Popup) != 0;
        }

        RowBox AddRow(ImGuiID id, float height, float contentWidth, ImGuiButtonFlags flags)
        {
            ImGuiWindow* window = ImGui::GetCurrentWindow();

            RowBox row{ .Id = id, .Menu = IsInPopup() };

            const float inset = row.Menu ? theme::Scaled(look::PopupPadding + theme::BorderSize) : 0.0f;
            const float top = window->DC.CursorPos.y;
            row.Box = ImRect(window->InnerRect.Min.x + inset, top, window->InnerRect.Max.x - inset, top + height);

            // A popup is as wide as its widest line
            // Whole pixels and one to spare, as ImGui cuts a popup's size down to whole ones
            const float wanted = contentWidth > 0.0f ? std::ceil(contentWidth + (inset - window->WindowPadding.x) * 2.0f) + 1.0f : 0.0f;

            ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0.0f);
            ImGui::ItemSize(ImVec2(std::max(wanted, 0.0f), height));
            ImGui::PopStyleVar();

            row.Visible = ImGui::ItemAdd(row.Box, id);
            if (row.Visible)
            {
                bool hovered = false;
                bool held = false;
                row.Pressed = ImGui::ButtonBehavior(row.Box, id, &hovered, &held, flags);
            }

            return row;
        }

        // The background of a row, and the mark of what was pointed at over it
        SurfaceText DrawRow(const RowBox& row, bool selected, float ping)
        {
            const Rect box{ FromImVec2(row.Box.Min), FromImVec2(row.Box.Max) };

            const SurfaceText ink = DrawSurface(box, row.Menu ? Surface::MenuLine : Surface::Row, LastItemState(selected));

            if (ping > 0.0f)
            {
                ImGui::GetWindowDrawList()->AddRectFilled(row.Box.Min, row.Box.Max,
                    ToImU32(WithAlpha(look::Accent, look::PingAlpha * std::min(ping, 1.0f))));
            }

            ImGui::RenderNavCursor(row.Box, row.Id, ImGuiNavRenderCursorFlags_Compact);
            return ink;
        }

        // One line of text in a color, ending in "..." at the right edge. Returns whether it did.
        bool DrawRowText(float x, float right, float y, std::string_view text, Color color)
        {
            if (text.empty())
                return false;

            DrawShortenedText(ImGui::GetWindowDrawList(), ImVec2(x, y), right, text, ImGui::GetColorU32(ToImVec4(color)));
            return x + ImGui::CalcTextSize(text.data(), text.data() + text.size()).x > std::max(right, x) + 0.5f;
        }
    }

    ListRowResult ListRow(std::string_view id, const ListRowOptions& options)
    {
        PlaceItem();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return {};

        const bool menu = IsInPopup();
        const bool detail = !options.Detail.empty();
        const float usual = detail ? look::DetailRowHeight : menu ? look::MenuLineHeight : options.Roomy ? look::LogRowHeight : look::TreeRowHeight;
        const float height = std::round(options.Height > 0.0f ? options.Height : theme::Scaled(usual));

        const float padding = theme::Scaled(menu ? look::MenuIconGap : options.Roomy ? look::LogRowPadding : look::RowPadding);
        const float gap = theme::Scaled(menu ? look::MenuIconGap : options.Roomy ? look::LogRowGap : look::RowIconGap);
        const float iconColumn = theme::Scaled(look::RowPartWidth);
        const float pictureSize = std::round(theme::Scaled(look::RowPictureSize));

        const auto widthOf = [](std::string_view text) { return text.empty() ? 0.0f : ImGui::CalcTextSize(text.data(), text.data() + text.size()).x; };
        const auto partOf = [gap](float width) { return width > 0.0f ? width + gap : 0.0f; };

        const std::string count = options.Count > 1 ? std::to_string(options.Count) : std::string();

        float afterWidth = 0.0f;
        if (!options.After.empty())
        {
            const FontScope small(theme::FontSmall);
            afterWidth = widthOf(options.After);
        }

        const float leading = (options.Icon ? iconColumn + gap : 0.0f) + (options.Picture ? pictureSize + gap : 0.0f) + partOf(widthOf(options.Before));
        const float content = padding * 2.0f + leading + std::max(widthOf(options.Text), widthOf(options.Detail)) + partOf(afterWidth) + partOf(widthOf(count));

        const Disabled disabled(!options.Enabled);
        const RowBox row = AddRow(window->GetID(id.data(), id.data() + id.size()), height, content, ImGuiButtonFlags_None);
        if (!row.Visible)
            return {};

        ListRowResult result{ .Clicked = row.Pressed, .DoubleClicked = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) };

        const SurfaceText ink = DrawRow(row, options.Selected, options.Ping);

        const float centerY = (row.Box.Min.y + row.Box.Max.y) * 0.5f;
        const float fontSize = ImGui::GetFontSize();
        const float lineGap = theme::Scaled(theme::SpaceXS);
        const float y = std::round(centerY - (detail ? fontSize * 2.0f + lineGap : fontSize) * 0.5f);
        const Color textColor = options.TextColor.value_or(options.Muted && !options.Selected ? ink.Muted : ink.Text);

        float x = row.Box.Min.x + padding;
        float right = row.Box.Max.x - padding;
        bool cut = false;

        ImGui::GetWindowDrawList()->PushClipRect(row.Box.Min, row.Box.Max, true);

        if (options.Icon)
        {
            // A selected row is all white, unless its color says something of its own
            const bool white = options.Selected && !row.Menu && !options.TextColor;
            DrawRowIcon(x, y, options.Icon, white ? theme::TextOnAccent : options.IconColor.value_or(look::Icon));
            x += iconColumn + gap;
        }

        if (options.Picture)
        {
            const ImVec2 min(x, std::round(centerY - pictureSize * 0.5f));
            ImGui::GetWindowDrawList()->AddImage(ToImTextureID(options.Picture), min, ImVec2(min.x + pictureSize, min.y + pictureSize));
            x += pictureSize + gap;
        }

        if (!options.Before.empty())
        {
            cut |= DrawRowText(x, right, y, options.Before, ink.Muted);
            x += widthOf(options.Before) + gap;
        }

        if (!count.empty())
        {
            right -= widthOf(count);
            DrawRowText(right, row.Box.Max.x, y, count, ink.Muted);
            right -= gap;
        }

        if (afterWidth > 0.0f)
        {
            const FontScope small(theme::FontSmall);
            right -= afterWidth;
            DrawRowText(right, row.Box.Max.x, std::round(centerY - ImGui::GetFontSize() * 0.5f), options.After, ink.Muted);
            right -= gap;
        }

        cut |= DrawRowText(x, right, y, options.Text, textColor);

        if (detail)
            cut |= DrawRowText(x, right, y + fontSize + lineGap, options.Detail, options.DetailColor.value_or(ink.Muted));

        ImGui::GetWindowDrawList()->PopClipRect();

        if (!options.Tooltip.empty())
            Tooltip(options.Tooltip);
        else if (cut)
            Tooltip(detail ? std::string(options.Text) + "\n" + std::string(options.Detail) : std::string(options.Text));

        if (row.Menu)
        {
            // What a list opens with is what is chosen in it
            if (options.Selected && ImGui::IsWindowAppearing())
                ImGui::SetItemDefaultFocus();

            // A popup of its own, rather than a list inside a popup, is done with what was picked
            if (result.Clicked && (window->Flags & ImGuiWindowFlags_Popup))
                ImGui::CloseCurrentPopup();
        }

        return result;
    }

    namespace tree
    {
        float Indent() { return ImGui::GetStyle().IndentSpacing; }

        float IconStart(int depth)
        {
            return theme::Scaled(look::RowPadding) + static_cast<float>(depth) * Indent()
                + theme::Scaled(look::RowPartWidth) + theme::Scaled(look::RowIconGap);
        }
    }

    TreeRow::TreeRow(std::string_view id, const TreeRowOptions& options)
    {
        PlaceItem();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return;

        ImGuiContext& context = *ImGui::GetCurrentContext();
        const ImGuiID nodeId = window->GetID(id.data(), id.data() + id.size());
        const float indent = window->DC.CursorPos.x - window->DC.CursorStartPos.x;

        m_open = options.Open && !options.Leaf;

        // A rename field is drawn over it
        ImGui::SetNextItemAllowOverlap();
        ImGuiButtonFlags flags = ImGuiButtonFlags_PressedOnClickRelease;
        if (options.OpensWhenHeld)
            flags |= ImGuiButtonFlags_PressedOnDragDropHold;

        const RowBox row = AddRow(nodeId, std::round(theme::Scaled(look::TreeRowHeight)), 0.0f, flags);

        const float column = theme::Scaled(look::RowPartWidth);
        const float gap = theme::Scaled(look::RowIconGap);
        const float arrowLeft = row.Box.Min.x + theme::Scaled(look::RowPadding) + indent;
        const float arrowRight = arrowLeft + column;

        if (row.Visible)
        {
            const ImGuiIO& io = ImGui::GetIO();

            // A row that something else took the focus from while it was pressed, like a rename field, isn't deactivated by this
            const bool released = ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::IsItemDeactivated() && ImGui::IsItemHovered();
            const bool dragged = io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= io.MouseDragThreshold * io.MouseDragThreshold;

            // The arrow works when it is pressed, so by the release only where that was tells
            const bool onArrow = !options.Leaf && io.MouseClickedPos[ImGuiMouseButton_Left].x < arrowRight;
            m_clicked = released && !dragged && !onArrow;
        }

        if (!options.Leaf)
        {
            // Only the arrow opens and closes it, so the row itself can be clicked and double-clicked. The keyboard's left and
            // right do too, and so does holding something that is dragged over it.
            const bool pressedArrow = row.Visible && ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
                && ImGui::GetIO().MousePos.x < arrowRight;
            const bool held = options.OpensWhenHeld && context.DragDropHoldJustPressedId == nodeId && !m_open;
            const bool key = context.NavId == nodeId && ((context.NavMoveDir == ImGuiDir_Left && m_open) || (context.NavMoveDir == ImGuiDir_Right && !m_open));

            if (key)
                ImGui::NavMoveRequestCancel();

            m_toggled = pressedArrow || held || key;
            if (m_toggled)
                context.LastItemData.StatusFlags |= ImGuiItemStatusFlags_ToggledOpen;
        }

        if (row.Visible)
        {
            const ImGuiStyle& style = ImGui::GetStyle();
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, options.Dragged ? style.Alpha * look::DraggedAlpha : style.Alpha);

            const SurfaceText ink = DrawRow(row, options.Selected, options.Ping);
            if (options.DropInto)
                ImGui::GetWindowDrawList()->AddRectFilled(row.Box.Min, row.Box.Max, ToImU32(look::DropInto));

            const bool white = options.Selected || options.DropInto;
            const float y = std::round((row.Box.Min.y + row.Box.Max.y - ImGui::GetFontSize()) * 0.5f);
            float x = arrowRight + gap;

            ImGui::GetWindowDrawList()->PushClipRect(row.Box.Min, row.Box.Max, true);

            if (!options.Leaf)
                DrawRowIcon(arrowLeft, y, m_open ? icons::kChevronDown : icons::kChevronRight, white ? theme::TextOnAccent : look::Icon);

            const float iconLeft = x;
            if (options.Icon && *options.Icon)
            {
                DrawRowIcon(x, y, options.Icon, white ? theme::TextOnAccent : options.IconColor.value_or(look::Icon));
                x += column + gap;
            }

            const float right = row.Box.Max.x - theme::Scaled(look::RowPadding);
            m_name = Rect{ glm::vec2(x, row.Box.Min.y), glm::vec2(right, row.Box.Max.y) };

            const Color text = white ? theme::TextOnAccent : options.Muted ? ink.Muted : ink.Text;
            const bool cut = !options.Renaming && DrawRowText(x, right, y, options.Label, text);

            ImGui::GetWindowDrawList()->PopClipRect();
            ImGui::PopStyleVar();

            if (!options.Renaming)
            {
                const float mouse = ImGui::GetIO().MousePos.x;
                if (!options.IconTooltip.empty() && mouse >= iconLeft && mouse < iconLeft + column)
                    Tooltip(options.IconTooltip);
                else if (cut)
                    Tooltip(options.Label);
            }
        }

        if (m_open)
        {
            ImGui::TreePushOverrideID(nodeId);
        }
    }

    TreeRow::~TreeRow()
    {
        if (m_open)
            ImGui::TreePop();
    }

    bool TreeRow::Rename(std::string& name, bool focus) const
    {
        const ImVec2 cursor = ImGui::GetCursorScreenPos();

        // As tall as the row, and starting where the name does
        ImGui::PushStyleVarY(ImGuiStyleVar_FramePadding, (m_name.Size().y - ImGui::GetFontSize()) * 0.5f);
        ImGui::SetCursorScreenPos(ImVec2(m_name.Min.x - ImGui::GetStyle().FramePadding.x, m_name.Min.y));
        ImGui::SetNextItemWidth(std::max(1.0f, m_name.Size().x + ImGui::GetStyle().FramePadding.x));

        const bool entered = ui::InputText("##Rename", name, { .AutoSelectAll = true, .EnterConfirms = true, .Focus = focus });

        ImGui::PopStyleVar();
        ImGui::SetCursorScreenPos(cursor);
        return entered;
    }

    void Heading(TextureHandle picture, std::string_view icon, Color iconColor, std::string_view name, std::string_view detail)
    {
        PlaceItem();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return;

        const float side = std::round(theme::Scaled(look::HeadingPicture));
        const float margin = theme::Scaled(theme::SpaceXS);
        const ImVec2 min(window->DC.CursorPos.x + margin, window->DC.CursorPos.y + theme::Scaled(look::HeadingAbove));
        const float right = window->DC.CursorPos.x + ImGui::GetContentRegionAvail().x;
        const float textX = min.x + side + theme::Scaled(look::HeadingGap);
        ImDrawList* drawList = window->DrawList;

        if (picture)
        {
            drawList->AddImage(ToImTextureID(picture), min, ImVec2(min.x + side, min.y + side), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f)));
        }
        else
        {
            const float size = theme::Scaled(look::HeadingIcon);
            const std::string glyph(icon);
            const float width = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, glyph.c_str()).x;

            drawList->AddText(ImGui::GetFont(), size, ImVec2(std::round(min.x + (side - width) * 0.5f), std::round(min.y + (side - size) * 0.5f)),
                ImGui::GetColorU32(ToImVec4(iconColor)), glyph.c_str());
        }

        const float nameSize = ImGui::GetFontSize();
        const float detailSize = theme::Scaled(theme::FontSmall);
        const float gap = theme::Scaled(look::HeadingDetail);
        const float nameY = std::round(min.y + (side - nameSize - gap - detailSize) * 0.5f);

        // Each cut off with "..." at the edge, and whole on hover
        const auto line = [&](float y, float size, std::string_view text, ImU32 color)
        {
            const std::string whole(text);
            const ImVec2 full = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, whole.c_str());

            ImGui::PushFont(nullptr, size / ImGui::GetStyle().FontScaleDpi);
            const ImVec2 at(textX, y);
            ImGui::LogRenderedText(&at, whole.c_str());
            DrawShortenedText(drawList, at, right, whole, color);
            ImGui::PopFont();

            if (full.x > right - textX && ImGui::IsMouseHoveringRect(at, ImVec2(right, y + size)) && ImGui::IsWindowHovered())
                ShowTooltip(whole);
        };

        {
            const BoldScope bold;
            line(nameY, nameSize, name, ImGui::GetColorU32(ImGuiCol_Text));
        }

        line(nameY + nameSize + gap, detailSize, detail, ImGui::GetColorU32(ToImVec4(theme::TextMuted)));

        ImGui::ItemSize(ImVec2(0.0f, theme::Scaled(look::HeadingAbove) + side + theme::Scaled(look::HeadingBelow) - ImGui::GetStyle().ItemSpacing.y));
    }

    // Across the whole window, whatever its padding
    static void DrawPanelLine(ImGuiWindow* window, float y)
    {
        window->DrawList->PushClipRectFullScreen();
        window->DrawList->PushClipRect(window->InnerClipRect.Min, window->InnerClipRect.Max);
        window->DrawList->AddLine(ImVec2(window->Pos.x, y), ImVec2(window->Pos.x + window->Size.x, y), ToImU32(theme::Border), theme::Scaled(theme::BorderSize));
        window->DrawList->PopClipRect();
        window->DrawList->PopClipRect();
    }

    bool AddButton(std::string_view label, bool open)
    {
        PlaceItem();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return false;

        const std::string text(label);
        const float margin = std::round(theme::Scaled(look::AddButtonMargin));
        const float line = std::round(theme::Scaled(theme::BorderSize));
        const float height = std::round(theme::Scaled(look::AddButtonHeight));
        const float lineY = window->DC.CursorPos.y;
        DrawPanelLine(window, lineY);

        const ImVec2 min(window->DC.CursorPos.x, lineY + line + margin);
        const ImRect box(min, ImVec2(min.x + ImGui::GetContentRegionAvail().x, min.y + height));

        ImGui::SetCursorScreenPos(min);
        const bool pressed = ImGui::InvisibleButton(text.c_str(), ImVec2(std::max(1.0f, box.GetWidth()), height));
        ImGui::RenderNavCursor(box, ImGui::GetItemID());

        const bool lit = open || ImGui::IsItemHovered();
        Painter().DashedFrame({ FromImVec2(box.Min), FromImVec2(box.Max) }, lit ? look::AddButtonBorderActive : look::AddButtonBorder,
            theme::Scaled(look::AddButtonRadius));

        const float gap = std::round(theme::Scaled(look::RowIconGap));
        const float iconWidth = std::round(theme::Scaled(look::RowPartWidth));
        const float width = iconWidth + gap + ImGui::CalcTextSize(text.c_str()).x;
        const float x = std::round(box.GetCenter().x - width * 0.5f);
        const float y = std::round(box.GetCenter().y - ImGui::GetFontSize() * 0.5f);

        ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(lit ? theme::Text : theme::TextMuted));
        ImGui::RenderText(ImVec2(x + std::round((iconWidth - ImGui::CalcTextSize(icons::kAdd).x) * 0.5f), y), icons::kAdd);
        ImGui::RenderText(ImVec2(x + iconWidth + gap, y), text.c_str());
        ImGui::PopStyleColor();

        return pressed;
    }

    static std::set<std::string> s_folded;

    const std::set<std::string>& FoldedSections()
    {
        return s_folded;
    }

    void SetFoldedSections(std::set<std::string> labels)
    {
        s_folded = std::move(labels);
    }

    Section::Section(std::string_view label, const char* icon, std::optional<Color> iconColor)
    {
        PlaceItem();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return;

        const std::string text(label);
        const ImGuiID id = window->GetID(text.c_str());
        m_open = !s_folded.contains(text);

        const float lineY = window->DC.CursorPos.y;
        DrawPanelLine(window, lineY);

        const float spacing = ImGui::GetStyle().ItemSpacing.y;
        const ImVec2 min(window->DC.CursorPos.x, lineY + std::round(theme::Scaled(look::SectionAbove)));
        const ImRect bb(min, ImVec2(min.x + ImGui::GetContentRegionAvail().x, min.y + std::round(theme::Scaled(look::SectionHeaderHeight))));

        ImGui::SetCursorScreenPos(min);
        ImGui::ItemSize(ImVec2(bb.GetWidth(), bb.GetHeight() - spacing));

        if (!ImGui::ItemAdd(bb, id))
        {
            if (m_open)
                ImGui::PushID(text.c_str());

            return;
        }

        bool hovered = false;
        bool held = false;

        // Folding changes nothing, so also a greyed section folds
        ImGui::PushItemFlag(ImGuiItemFlags_Disabled, false);
        ImGui::GetCurrentContext()->LastItemData.ItemFlags &= ~ImGuiItemFlags_Disabled;

        if (ImGui::ButtonBehavior(bb, id, &hovered, &held, ImGuiButtonFlags_AllowOverlap))
        {
            m_open = !m_open;
            if (m_open)
                s_folded.erase(text);
            else
                s_folded.insert(text);
        }

        ImGui::PopItemFlag();
        ImGui::RenderNavCursor(bb, id);

        const float gap = theme::Scaled(look::SectionGap);
        const float y = std::round((bb.Min.y + bb.Max.y - ImGui::GetFontSize()) * 0.5f);
        float x = bb.Min.x;
        ImDrawList* drawList = window->DrawList;
        drawList->PushClipRect(bb.Min, bb.Max, true);

        const char* chevron = m_open ? icons::kChevronDown : icons::kChevronRight;
        drawList->AddText(ImVec2(x, y), ImGui::GetColorU32(ToImVec4(theme::TextMuted)), chevron);
        x += ImGui::CalcTextSize(chevron).x + gap;

        if (icon && *icon)
        {
            drawList->AddText(ImVec2(x, y), ImGui::GetColorU32(ToImVec4(iconColor.value_or(theme::TextMuted))), icon);
            x += ImGui::CalcTextSize(icon).x + gap;
        }

        {
            const BoldScope bold;
            const ImVec2 at(x, y);
            drawList->AddText(at, ImGui::GetColorU32(ImGuiCol_Text), text.c_str(), ImGui::FindRenderedTextEnd(text.c_str()));
        }

        drawList->PopClipRect();

        // A section is marked in the logged text, as a framed tree node of ImGui's is
        ImGui::LogText("######");

        // Its rows' ids are under its own
        if (m_open)
            ImGui::PushID(text.c_str());
    }

    Section::~Section()
    {
        if (!m_open)
            return;

        ImGui::PopID();
        SectionEnd();
    }

    void SectionEnd()
    {
        // By its size alone, so what was drawn last stays the last item
        ImGui::ItemSize(ImVec2(0.0f, std::max(0.0f, theme::Scaled(look::SectionBelow) - ImGui::GetStyle().ItemSpacing.y)));
    }

    void RestArea(std::string_view id)
    {
        PlaceItem();

        const ImVec2 available = ImGui::GetContentRegionAvail();
        ImGui::InvisibleButton(std::string(id).c_str(), ImVec2(std::max(available.x, 1.0f), std::max(available.y, 1.0f)));
    }

    bool CoverLastItem(std::string_view id)
    {
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 size = ImGui::GetItemRectSize();

        ImGui::SetCursorScreenPos(min);
        return ImGui::InvisibleButton(std::string(id).c_str(), size);
    }

    void PictureArea(const Rect& area, TextureHandle texture, const Rect& picture)
    {
        ImGui::GetWindowDrawList()->AddRectFilled(ToImVec2(area.Min), ToImVec2(area.Max), ToImU32(theme::Backdrop));
        ImGui::SetCursorScreenPos(ToImVec2(picture.Min));
        Image(texture, picture.Size(), true);
    }

    void Image(TextureHandle texture, glm::vec2 size, bool flipY)
    {
        PlaceItem();

        if (flipY)
            ImGui::Image(ToImTextureID(texture), ToImVec2(size), ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
        else
            ImGui::Image(ToImTextureID(texture), ToImVec2(size));
    }

    void Tooltip(std::string_view text)
    {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
            ShowTooltip(text);
    }

    bool BackgroundClicked()
    {
        return ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    }
}
