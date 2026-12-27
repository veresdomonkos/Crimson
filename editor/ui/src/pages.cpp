#include "crimson/editor/ui/pages.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include <glm/geometric.hpp>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "controls.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "placement.hpp"
#include "surface.hpp"
#include "text_line.hpp"

namespace crimson::editor::ui::page
{
    static float Px(float size)
    {
        return std::round(theme::Scaled(size));
    }

    static float WidthOf(std::string_view text)
    {
        return ImGui::CalcTextSize(text.data(), text.data() + text.size()).x;
    }

    static void Draw(ImVec2 at, std::string_view text, Color color)
    {
        ImGui::GetWindowDrawList()->AddText(ImVec2(std::round(at.x), std::round(at.y)), ToImU32(color), text.data(), text.data() + text.size());
    }

    // An item of the height in the middle of a row from `top`
    static float Middle(float top, float row, float height)
    {
        return std::round(top + (row - height) * 0.5f);
    }

    static void HorizontalRule(float x, float y, float width)
    {
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x, y), ImVec2(x + width, y + Px(theme::BorderSize)), ToImU32(theme::Border));
    }

    std::optional<size_t> Navigation(std::span<const std::string_view> names, size_t selected)
    {
        std::optional<size_t> clicked;
        const float width = Px(look::PageNavWidth);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        ImGui::BeginChild("##Pages", ImVec2(width, 0.0f));
        ImGui::Dummy(ImVec2(0.0f, Px(look::PageNavTop)));

        const float height = Px(look::PageNavRow);
        for (size_t index = 0; index < names.size(); ++index)
        {
            const std::string name(names[index]);
            const ImVec2 at = ImGui::GetCursorScreenPos();

            if (ImGui::InvisibleButton(name.c_str(), ImVec2(width, height)))
                clicked = index;

            DrawSurface({ FromImVec2(at), FromImVec2(ImVec2(at.x + width, at.y + height)) }, Surface::Row, LastItemState(index == selected));
            Draw(ImVec2(at.x + Px(look::PageNavStart), Middle(at.y, height, ImGui::GetFontSize())), name,
                 index == selected ? theme::TextOnAccent : theme::Text);
        }

        const ImRect window = ImGui::GetCurrentWindow()->Rect();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(window.Max.x - Px(theme::BorderSize), window.Min.y), window.Max, ToImU32(theme::Border));

        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::SameLine(0.0f, 0.0f);

        return clicked;
    }

    Body::Body(std::string_view id, std::string_view title, std::string_view intro)
    {
        const std::string name(id);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(look::PagePaddingX), Px(look::PagePaddingY)));
        m_visible = ImGui::BeginChild(name.c_str(), ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::PopStyleVar();

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(theme::SpaceS), 0.0f));

        ImGui::Dummy(ImVec2(0.0f, Px(3.0f)));

        {
            const FontScope heading(Font::Bold, theme::FontHeading);
            ui::Text(title);
        }

        ImGui::Dummy(ImVec2(0.0f, Px(look::PageTitleBelow)));
        ui::Text(intro, TextStyle::Muted);
        ImGui::Dummy(ImVec2(0.0f, Px(look::PageIntroBelow)));
    }

    Body::~Body()
    {
        // The room under the last part, which the window's padding alone doesn't leave when the page scrolls
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopStyleVar();
        ImGui::EndChild();
    }

    Setting::Setting(std::string_view label, std::string_view hint)
        : m_hint(hint), m_start(FromImVec2(ImGui::GetCursorScreenPos())), m_right(ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
    {
        const float height = Px(look::SettingHeight);

        Draw(ImVec2(m_start.x, Middle(m_start.y, height, ImGui::GetFontSize())), label, theme::TextMuted);
        ImGui::SetCursorScreenPos(ImVec2(m_start.x + Px(look::SettingLabelWidth + look::SettingGap), Middle(m_start.y, height, ImGui::GetFrameHeight())));
        ImGui::SetNextItemWidth(Px(look::SettingFieldWidth));
    }

    Setting::~Setting()
    {
        float height = Px(look::SettingHeight);

        {
            const FontScope small(theme::FontSmall);
            const float beside = m_start.x + Px(look::SettingLabelWidth + look::SettingFieldWidth + look::SettingGap * 2.0f);

            if (beside + WidthOf(m_hint) <= m_right)
            {
                Draw(ImVec2(beside, Middle(m_start.y, height, ImGui::GetFontSize())), m_hint, theme::TextMuted);
            }
            else
            {
                Draw(ImVec2(m_start.x + Px(look::SettingLabelWidth + look::SettingGap), m_start.y + height), m_hint, theme::TextMuted);
                height += ImGui::GetFontSize() + Px(theme::SpaceS);
            }
        }

        ImGui::SetCursorScreenPos(ImVec2(m_start.x, m_start.y + height));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }

    Box::Box()
        : m_start(FromImVec2(ImGui::GetCursorScreenPos())), m_width(ImGui::GetContentRegionAvail().x)
    {
    }

    Box::~Box()
    {
        const float bottom = ImGui::GetCursorScreenPos().y;

        ImGui::GetWindowDrawList()->AddRect(ToImVec2(m_start), ImVec2(m_start.x + m_width, bottom), ToImU32(theme::Border),
            Px(look::BoxRadius), ImDrawFlags_None, Px(theme::BorderSize));
        ImGui::Dummy(ImVec2(0.0f, Px(look::BoxBelow)));
    }

    Line::Line(std::string_view id, LineOptions options)
        : m_min(FromImVec2(ImGui::GetCursorScreenPos())), m_size(ImGui::GetContentRegionAvail().x, Px(options.Height))
    {
        const ImVec2 min = ToImVec2(m_min);
        const ImVec2 max(min.x + m_size.x, min.y + m_size.y);

        const bool hovered = options.Lights && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(min, max) && !ImGui::IsAnyItemActive();

        if (options.Open)
            ImGui::GetWindowDrawList()->AddRectFilled(min, max, ToImU32(look::BoxLineOpen));
        else if (hovered)
            ImGui::GetWindowDrawList()->AddRectFilled(min, max, ToImU32(look::Hover));

        if (options.Rule)
            HorizontalRule(min.x, min.y, m_size.x);

        // What is on the line is above it, and takes its own clicks
        ImGui::PushID(id.data(), id.data() + id.size());
        ImGui::SetNextItemAllowOverlap();
        m_clicked = ImGui::InvisibleButton("##Line", ImVec2(m_size.x, m_size.y));
    }

    Line::~Line()
    {
        ImGui::PopID();
        ImGui::SetCursorScreenPos(ImVec2(m_min.x, m_min.y + m_size.y));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }

    float Line::Width() const
    {
        return m_size.x / theme::Scaled(1.0f);
    }

    void Line::At(float x, float itemHeight) const
    {
        ImGui::SetCursorScreenPos(ImVec2(m_min.x + Px(x), Middle(m_min.y, m_size.y, Px(itemHeight))));
    }

    void Line::AtName(float x, float fieldHeight) const
    {
        const float nameSize = ImGui::GetFontSize();
        float detailSize = 0.0f;
        {
            const FontScope small(theme::FontSmall);
            detailSize = ImGui::GetFontSize();
        }

        const float top = Middle(m_min.y, m_size.y, nameSize + Px(theme::SpaceXS) + detailSize);
        ImGui::SetCursorScreenPos(ImVec2(m_min.x + Px(x), Middle(top, nameSize, Px(fieldHeight))));
    }

    void Line::AtRight(float fromRight, float width, float itemHeight) const
    {
        ImGui::SetCursorScreenPos(ImVec2(m_min.x + m_size.x - Px(fromRight) - Px(width), Middle(m_min.y, m_size.y, Px(itemHeight))));
    }

    void Line::Text(float x, std::string_view text, TextStyle style, bool bold, bool small) const
    {
        const FontScope font(bold ? Font::Bold : Font::Regular, small ? theme::FontSmall : theme::FontBody);
        Draw(ImVec2(m_min.x + Px(x), Middle(m_min.y, m_size.y, ImGui::GetFontSize())), text,
             style == TextStyle::Muted ? theme::TextMuted : theme::Text);
    }

    void Line::TextRight(float fromRight, std::string_view text, TextStyle style) const
    {
        Draw(ImVec2(m_min.x + m_size.x - Px(fromRight) - WidthOf(text), Middle(m_min.y, m_size.y, ImGui::GetFontSize())), text,
             style == TextStyle::Muted ? theme::TextMuted : theme::Text);
    }

    void Line::Named(float x, std::string_view name, std::string_view detail) const
    {
        const float nameSize = ImGui::GetFontSize();
        float detailSize = 0.0f;
        {
            const FontScope small(theme::FontSmall);
            detailSize = ImGui::GetFontSize();
        }

        const float gap = Px(theme::SpaceXS);
        const float top = Middle(m_min.y, m_size.y, nameSize + gap + detailSize);

        if (!name.empty())
            Draw(ImVec2(m_min.x + Px(x), top), name, theme::Text);

        const FontScope small(theme::FontSmall);
        Draw(ImVec2(m_min.x + Px(x), top + nameSize + gap), detail, theme::TextMuted);
    }

    static bool IconSquare(std::string_view id, float side, std::string_view icon, Color rest, Color lit, Color fill)
    {
        const std::string name(id);
        const bool clicked = ImGui::InvisibleButton(name.c_str(), ImVec2(Px(side), Px(side)));
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const bool hovered = ImGui::IsItemHovered();

        if (hovered)
            ImGui::GetWindowDrawList()->AddRectFilled(min, max, ToImU32(fill), Px(look::Radius));

        const ImVec2 size = ImGui::CalcTextSize(icon.data(), icon.data() + icon.size());
        Draw(ImVec2((min.x + max.x - size.x) * 0.5f, (min.y + max.y - size.y) * 0.5f), icon, hovered ? lit : rest);

        return clicked;
    }

    bool Fold(std::string_view id, bool open)
    {
        return IconSquare(id, look::FoldSize, open ? icons::kChevronDown : icons::kChevronRight, look::Icon, theme::Text, look::KeyCap);
    }

    bool Remove(std::string_view id, std::string_view tooltip)
    {
        const bool clicked = IconSquare(id, look::RemoveSize, icons::kRemove, theme::TextMuted, theme::TextOnAccent, look::Pressed);
        ui::Tooltip(tooltip);
        return clicked;
    }

    bool NameField(std::string_view id, std::string& name, float width, NameStyle style)
    {
        const std::string label(id);
        const bool bare = style != NameStyle::Field;
        const float height = Px(style == NameStyle::Title ? 20.0f : look::FieldHeight);
        const FontScope font(style == NameStyle::Heading ? Font::Bold : Font::Regular, theme::FontBody);
        const float padding = Px(bare ? 6.0f : theme::SpaceS);

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padding, (height - ImGui::GetFontSize()) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, Px(look::Radius));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ToImVec4(bare ? Color{ 0.0f, 0.0f, 0.0f, 0.0f } : look::FrameBackground));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ToImVec4(bare ? look::Hover : look::FieldHover));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ToImVec4(look::FrameBackground));
        ImGui::SetNextItemWidth(Px(width));

        const bool changed = StringField(label.c_str(), "", name);

        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(2);

        if (ImGui::IsItemActive())
        {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ToImU32(look::Focus), Px(look::Radius),
                ImDrawFlags_None, Px(theme::BorderSize));
        }

        return changed;
    }

    bool AddLine(std::string_view label)
    {
        const Line line(label, { .Lights = true });
        const std::string text = "+  " + std::string(label);
        line.Text(12.0f, text, TextStyle::Muted);
        return line.Clicked();
    }

    float KeyCapWidth(std::string_view label)
    {
        const FontScope small(theme::FontSmall);
        return std::max(Px(look::KeyCapLeast), WidthOf(label) + Px(look::KeyCapPadding) * 2.0f);
    }

    CapResult KeyCap(std::string_view id, std::string_view label, CapOptions options)
    {
        const ImVec2 size(KeyCapWidth(label) + (options.Choice ? Px(3.0f) * 2.0f : 0.0f), Px(options.Choice ? 24.0f : look::KeyCapHeight));
        const std::string name(id);
        PlaceItem();

        CapResult result;

        // An item without an id is never pointed at, so what is under it is
        if (options.Inert)
        {
            ImGui::Dummy(size);
        }
        else
        {
            result.Clicked = ImGui::InvisibleButton(name.c_str(), size);
            result.RightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
        }

        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const ItemState state = options.Inert ? ItemState{ .Selected = options.Selected } : LastItemState(options.Selected);
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const float radius = Px(look::Radius);

        Color fill = *SurfaceFill(Surface::KeyCap, state);
        Color text = options.Gamepad ? look::KeyCapGamepad : theme::Text;

        if (options.Listening)
        {
            fill = look::KeyCapListening;
            text = look::Tick;
        }
        else if (options.Down)
        {
            fill = look::MainButton;
            text = theme::TextOnAccent;
        }
        else if (options.Selected)
        {
            text = theme::TextOnAccent;
        }

        // The shade under it, as of a key that stands out
        const float shade = Px(2.0f);
        drawList->AddRectFilled(min, max, ToImU32(look::KeyCapShade), radius);
        drawList->AddRectFilled(min, ImVec2(max.x, max.y - shade), ToImU32(fill), radius);

        const bool removes = options.Removable && state.Hovered;
        if (removes)
        {
            drawList->AddRectFilled(min, max, ToImU32(state.Held ? look::KeyCapRemoveHover : look::KeyCapRemove), radius);
        }

        const std::string_view shown = removes ? std::string_view(icons::kRemove) : label;
        const FontScope small(theme::FontSmall);
        const ImVec2 textSize = ImGui::CalcTextSize(shown.data(), shown.data() + shown.size());
        Draw(ImVec2((min.x + max.x - textSize.x) * 0.5f, (min.y + max.y - shade * (removes ? 0.0f : 0.5f) - textSize.y) * 0.5f), shown,
             removes ? theme::TextOnAccent : text);

        return result;
    }

    CapResult Plus(std::string_view id)
    {
        const std::string name(id);
        const ImVec2 size(Px(24.0f), Px(look::KeyCapHeight));
        PlaceItem();

        CapResult result{ .Clicked = ImGui::InvisibleButton(name.c_str(), size) };
        result.RightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);

        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const bool hovered = ImGui::IsItemHovered();

        if (hovered)
            ImGui::GetWindowDrawList()->AddRectFilled(min, max, ToImU32(look::KeyCap), Px(look::Radius));

        const ImVec2 textSize = ImGui::CalcTextSize("+");
        Draw(ImVec2((min.x + max.x - textSize.x) * 0.5f, (min.y + max.y - textSize.y) * 0.5f), "+", hovered ? theme::TextOnAccent : theme::TextMuted);

        return result;
    }

    float WarningWidth(std::string_view text)
    {
        const FontScope small(theme::FontSmall);
        return WidthOf(icons::kWarning) + Px(6.0f) + WidthOf(text);
    }

    void Warning(std::string_view text)
    {
        const float width = WarningWidth(text);
        const float height = Px(look::KeyCapHeight);

        PlaceItem();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const FontScope small(theme::FontSmall);
        const float y = Middle(at.y, height, ImGui::GetFontSize());
        Draw(ImVec2(at.x, y), icons::kWarning, theme::Warning);
        Draw(ImVec2(at.x + WidthOf(icons::kWarning) + Px(6.0f), y), text, theme::Warning);
        ImGui::Dummy(ImVec2(width, height));
    }

    static constexpr float kDetailPaddingX = 18.0f;
    static constexpr float kDetailPaddingTop = 16.0f;
    static constexpr float kDetailPaddingBottom = 18.0f;
    static constexpr float kDetailGap = 26.0f;
    static constexpr float kLiveWidth = 118.0f;
    static constexpr float kPartLabel = 62.0f;
    static constexpr float kPartHeight = 33.0f;

    Detail::Detail()
        : m_start(FromImVec2(ImGui::GetCursorScreenPos())), m_width(ImGui::GetContentRegionAvail().x)
    {
        // The background goes behind what the columns draw, which only they know the height of
        ImGui::GetWindowDrawList()->ChannelsSplit(2);
        ImGui::GetWindowDrawList()->ChannelsSetCurrent(1);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(look::KeyCapGap), 0.0f));
    }

    Detail::~Detail()
    {
        EndColumn();
        ImGui::PopStyleVar();

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const float bottom = m_bottom + Px(kDetailPaddingBottom);

        drawList->ChannelsSetCurrent(0);
        drawList->AddRectFilled(ToImVec2(m_start), ImVec2(m_start.x + m_width, bottom), ToImU32(look::BoxDetail));
        HorizontalRule(m_start.x, m_start.y, m_width);
        drawList->ChannelsMerge();

        ImGui::SetCursorScreenPos(ImVec2(m_start.x, bottom));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }

    void Detail::EndColumn()
    {
        if (!m_inColumn)
            return;

        EndParts();
        ImGui::EndGroup();
        m_bottom = std::max(m_bottom, ImGui::GetItemRectMax().y);
        m_inColumn = false;
    }

    void Detail::EndParts()
    {
        if (!m_partTop)
            return;

        // A part's row ends as far under what is in it as it starts above, and is at least as tall as a row
        const float under = ImGui::GetCursorScreenPos().y + (Px(kPartHeight) - Px(look::KeyCapHeight)) * 0.5f;
        ImGui::SetCursorScreenPos(ImVec2(m_left, std::max(under, *m_partTop + Px(kPartHeight))));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        m_partTop.reset();
    }

    void Detail::Column(int column)
    {
        EndColumn();

        const float inner = m_width - Px(kDetailPaddingX) * 2.0f;
        const float equal = std::max((inner - Px(kLiveWidth) - Px(kDetailGap) * 2.0f) * 0.5f, 0.0f);

        m_left = m_start.x + Px(kDetailPaddingX) + static_cast<float>(column) * (equal + Px(kDetailGap));
        m_right = m_left + (column == kColumns - 1 ? Px(kLiveWidth) : equal);
        m_inColumn = true;
        m_partTop.reset();

        ImGui::SetCursorScreenPos(ImVec2(m_left, m_start.y + Px(kDetailPaddingTop + 2.0f)));
        ImGui::BeginGroup();
    }

    void Detail::Heading(std::string_view text, bool gamepad)
    {
        const FontScope bold(Font::Bold, theme::FontBody);
        ui::Text(text, gamepad ? look::KeyCapGamepad : theme::Text);
        ImGui::Dummy(ImVec2(0.0f, Px(9.0f)));
    }

    void Detail::Part(std::string_view label, bool field)
    {
        EndParts();

        const ImVec2 at(m_left, ImGui::GetCursorScreenPos().y);
        const float height = Px(kPartHeight);

        Draw(ImVec2(at.x, Middle(at.y, height, ImGui::GetFontSize())), label, theme::TextMuted);

        ImGui::Dummy(ImVec2(0.0f, height));
        m_partTop = at.y;
        m_partStart = at.x + Px(kPartLabel);
        ImGui::SetCursorScreenPos(ImVec2(m_partStart, Middle(at.y, height, Px(field ? look::MinClickSize : look::KeyCapHeight))));
    }

    void Detail::Wrap(float width)
    {
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const float after = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x;

        // The first of a part stands where Part put the cursor
        if (cursor.x == m_partStart)
            return;

        ImGui::SameLine();
        if (after + width <= m_right)
            return;

        ImGui::SetCursorScreenPos(ImVec2(m_partStart, cursor.y + Px(theme::SpaceXS)));
    }

    void Detail::Caption(std::string_view caption)
    {
        const FontScope small(theme::FontSmall);
        const float width = m_right - m_left;

        ForWrappedLines(caption, width, [&](const char* begin, const char* end)
        {
            const float lineWidth = ImGui::CalcTextSize(begin, end).x;
            const ImVec2 at(m_left + (width - lineWidth) * 0.5f, ImGui::GetCursorScreenPos().y);
            Draw(at, std::string_view(begin, end), theme::TextMuted);
            ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() + Px(3.0f)));
        });
    }

    void Detail::Stick(glm::vec2 value, std::string_view caption)
    {
        const float size = Px(look::StickSize);
        const ImVec2 min(std::round((m_left + m_right - size) * 0.5f), ImGui::GetCursorScreenPos().y);
        const ImVec2 center(min.x + size * 0.5f, min.y + size * 0.5f);
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        drawList->AddLine(ImVec2(center.x, min.y), ImVec2(center.x, min.y + size), ToImU32(theme::Border), Px(theme::BorderSize));
        drawList->AddLine(ImVec2(min.x, center.y), ImVec2(min.x + size, center.y), ToImU32(theme::Border), Px(theme::BorderSize));
        drawList->AddCircle(center, size * 0.5f, ToImU32(look::CircleLine), 0, Px(theme::BorderSize));

        const float length = glm::length(value);
        const glm::vec2 shown = length > 1.0f ? value / length : value;
        const float reach = Px(39.0f);
        drawList->AddCircleFilled(ImVec2(center.x + shown.x * reach, center.y - shown.y * reach), Px(look::StickDot) * 0.5f, ToImU32(look::Tick));

        ImGui::Dummy(ImVec2(0.0f, size + Px(7.0f)));
        Caption(caption);
    }

    void Detail::Lamp(bool on, std::string_view caption)
    {
        const float size = Px(look::LampSize);
        const ImVec2 center((m_left + m_right) * 0.5f, ImGui::GetCursorScreenPos().y + Px(22.0f) + size * 0.5f);
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        drawList->AddCircleFilled(center, size * 0.5f, ToImU32(on ? look::Tick : look::FrameBackground));
        drawList->AddCircle(center, size * 0.5f, ToImU32(look::CircleLine), 0, Px(theme::BorderSize));

        ImGui::Dummy(ImVec2(0.0f, size + Px(22.0f + 24.0f)));
        Caption(caption);
    }

    Padded::Padded()
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        HorizontalRule(at.x, at.y, ImGui::GetContentRegionAvail().x);

        ImGui::Dummy(ImVec2(0.0f, Px(14.0f)));
        ImGui::Indent(Px(16.0f));
    }

    Padded::~Padded()
    {
        ImGui::Unindent(Px(16.0f));
        ImGui::Dummy(ImVec2(0.0f, Px(16.0f)));
    }

    void Drop(float fallen, bool rises, std::string_view caption)
    {
        const ImVec2 min = ImGui::GetCursorScreenPos();
        const float width = Px(150.0f);
        const float height = Px(look::DropHeight);
        const ImVec2 max(min.x + width, min.y + height);
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        drawList->AddRectFilled(min, max, ToImU32(theme::AppBackground), Px(look::BoxRadius));
        drawList->AddRectFilled(ImVec2(min.x, max.y - Px(2.0f)), max, ToImU32(look::CircleLine), Px(look::BoxRadius), ImDrawFlags_RoundCornersBottom);

        const float ball = Px(look::DropBall);
        const float travel = height - ball - Px(2.0f);
        const float down = travel * std::clamp(fallen, 0.0f, 1.0f);
        const float top = rises ? min.y + travel - down : min.y + down;

        drawList->AddCircleFilled(ImVec2(min.x + width * 0.5f, top + ball * 0.5f), ball * 0.5f, ToImU32(look::DropBallColor));

        ImGui::Dummy(ImVec2(width, height + Px(9.0f)));

        const FontScope small(theme::FontSmall);
        Draw(ImVec2(min.x + (width - WidthOf(caption)) * 0.5f, ImGui::GetCursorScreenPos().y), caption, theme::TextMuted);
        ImGui::Dummy(ImVec2(width, ImGui::GetFontSize() + Px(3.0f)));
    }

    PairsResult PairTable(std::span<const std::string> names, const std::function<bool(Cell)>& checked, std::optional<Cell> lit)
    {
        PairsResult result;

        const size_t count = names.size();
        const float cell = Px(look::MatrixCell);
        const float step = cell + Px(look::MatrixGap);
        const float nameWidth = Px(look::MatrixNameWidth);
        const float headHeight = Px(look::MatrixHeadHeight);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        const float cellsLeft = origin.x + nameWidth + Px(look::MatrixGap);

        {
            const FontScope small(theme::FontSmall);
            const float angle = std::numbers::pi_v<float> * 0.25f;

            for (size_t shown = 0; shown < count; ++shown)
            {
                const size_t column = count - 1 - shown;
                const bool isLit = lit && (lit->Column == column);
                const ImVec2 pivot(cellsLeft + static_cast<float>(shown) * step + Px(11.0f), origin.y + headHeight - Px(8.0f));

                const int first = drawList->VtxBuffer.Size;
                Draw(ImVec2(pivot.x, pivot.y - ImGui::GetFontSize()), names[column], isLit ? theme::TextOnAccent : theme::TextMuted);
                ImGui::ShadeVertsTransformPos(drawList, first, drawList->VtxBuffer.Size, pivot, std::cos(angle), -std::sin(angle), pivot);
            }
        }

        for (size_t row = 0; row < count; ++row)
        {
            const float y = origin.y + headHeight + static_cast<float>(row) * step;
            const bool isLit = lit && lit->Row == row;

            Draw(ImVec2(origin.x + Px(2.0f), Middle(y, cell, ImGui::GetFontSize())), names[row], isLit ? theme::TextOnAccent : theme::TextMuted);

            ImGui::PushID(static_cast<int>(row));

            for (size_t shown = 0; shown < count - row; ++shown)
            {
                const size_t column = count - 1 - shown;
                const Cell here{ row, column };
                const ImVec2 min(cellsLeft + static_cast<float>(shown) * step, y);

                ImGui::SetCursorScreenPos(min);
                ImGui::PushID(static_cast<int>(column));

                if (ImGui::InvisibleButton("##Collide", ImVec2(cell, cell)))
                    result.Clicked = here;

                const ItemState state = LastItemState();
                if (state.Hovered)
                    result.Hovered = here;

                DrawSurface({ FromImVec2(min), FromImVec2(ImVec2(min.x + cell, min.y + cell)) }, Surface::Cell, state);

                const float box = Px(look::CheckboxSize);
                const ImVec2 boxMin(std::round(min.x + (cell - box) * 0.5f), std::round(min.y + (cell - box) * 0.5f));
                const Rect boxRect{ FromImVec2(boxMin), FromImVec2(ImVec2(boxMin.x + box, boxMin.y + box)) };
                DrawSurface(boxRect, Surface::Check, {});

                if (checked(here))
                    DrawTick(boxRect);

                ImGui::PopID();
            }

            ImGui::PopID();
        }

        // The last name reaches past the last column
        float longest = 0.0f;
        for (const std::string& name : names)
            longest = std::max(longest, WidthOf(name));

        const float width = nameWidth + Px(look::MatrixGap) + static_cast<float>(count) * step + longest * 0.7f;
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(width, headHeight + static_cast<float>(count) * step));

        return result;
    }

    void Sentence(std::initializer_list<std::string_view> mutedAndBold)
    {
        bool bold = false;

        for (const std::string_view part : mutedAndBold)
        {
            const FontScope font(bold ? Font::Bold : Font::Regular, theme::FontBody);
            ui::Text(part, bold ? theme::Text : theme::TextMuted);
            ImGui::SameLine(0.0f, 0.0f);
            bold = !bold;
        }

        ImGui::NewLine();
    }
}
