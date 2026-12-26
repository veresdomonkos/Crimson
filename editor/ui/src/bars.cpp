#include "crimson/editor/ui/bars.hpp"

#include <algorithm>
#include <cmath>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/pages.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "placement.hpp"
#include "text_line.hpp"

namespace crimson::editor::ui
{
    static float Pixels(float size) { return std::round(theme::Scaled(size)); }

    static void DrawAcross(float y)
    {
        const ImVec2 window = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(window.x, y), ImVec2(window.x + ImGui::GetWindowWidth(), y + Pixels(theme::BorderSize)),
            ToImU32(theme::Border));
    }

    // Of the one toolbar that is being drawn, as they don't nest
    static const ImGuiWindow* s_toolbarWindow = nullptr;
    static float s_toolbarLine = 0.0f;

    float ToolbarLineHeight() { return ImGui::GetCurrentWindowRead() == s_toolbarWindow ? s_toolbarLine : 0.0f; }

    Toolbar::Toolbar(ToolbarKind kind) : m_kind(kind)
    {
        PlaceItem();

        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float padding = Pixels(look::ToolbarPadding);
        const bool tools = kind == ToolbarKind::Tools;

        // The height over a view has the line in it
        const float height = tools ? Pixels(look::ToolbarHeight) - Pixels(theme::BorderSize) : padding * 2.0f + Pixels(look::SearchHeight);
        const float top = tools ? std::round((height - Pixels(look::ToolHeight)) * 0.5f) : padding;

        m_below = start.y + height;
        s_toolbarWindow = ImGui::GetCurrentWindowRead();
        s_toolbarLine = Pixels(tools ? look::ToolHeight : look::SearchHeight);
        ImGui::SetCursorScreenPos(ImVec2(start.x + padding, start.y + top));
    }

    Toolbar::~Toolbar()
    {
        s_toolbarWindow = nullptr;
        DrawAcross(m_below);
        m_below += Pixels(theme::BorderSize);

        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x, m_below));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x, m_below));
    }

    float Toolbar::SearchWidth() const
    {
        return std::max(1.0f, std::min(Pixels(look::SearchWidth), ImGui::GetWindowWidth() - Padding() * 2.0f));
    }

    void Toolbar::Gap() const
    {
        ImGui::SameLine(0.0f, Pixels(m_kind == ToolbarKind::Tools ? look::ViewToolGap : look::ToolbarGap));
    }

    void Toolbar::Right(float width) const
    {
        ImGui::SameLine(ImGui::GetWindowWidth() - Padding() - width);
    }

    void Toolbar::Wrap()
    {
        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x + Padding(), m_below));
        m_below += Padding() + Pixels(look::SearchHeight);
    }

    void Toolbar::KeyHint(std::initializer_list<std::string_view> keys, std::string_view text) const
    {
        PlaceItem();

        const float x = ImGui::GetWindowPos().x + Pixels(look::TabBarStart + look::TabPadding);
        const float top = ImGui::GetCursorScreenPos().y;
        ImGui::SetCursorScreenPos(ImVec2(x, top));

        // As one item, so what follows stays on the line of the toolbar and not on that of the lower badges
        ImGui::BeginGroup();
        ImGui::SetCursorScreenPos(ImVec2(x, top + std::round((s_toolbarLine - Pixels(look::KeyCapHeight)) * 0.5f)));

        for (const std::string_view key : keys)
        {
            page::KeyCap(key, key);
            ImGui::SameLine(0.0f, Pixels(look::KeyCapGap));
        }

        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, top));
        ui::Text(text, TextStyle::Muted);
        ImGui::EndGroup();
    }

    float Toolbar::Padding() const { return Pixels(look::ToolbarPadding); }

    float Footer::Height() { return Pixels(look::FooterHeight) + Pixels(theme::BorderSize); }

    Footer::Footer()
    {
        PlaceItem();

        const float line = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - Height();
        DrawAcross(line);
        m_top = line + Pixels(theme::BorderSize);
    }

    void Footer::Note(std::string_view text, std::optional<Color> color) const
    {
        const FontScope small(theme::FontSmall);
        const float padding = Pixels(look::FooterPadding);
        const ImVec2 at(ImGui::GetWindowPos().x + padding, m_top + std::round((Pixels(look::FooterHeight) - ImGui::GetFontSize()) * 0.5f));
        const float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - padding * 2.0f - Pixels(look::FooterSliderWidth);
        const ImVec2 size(std::max(1.0f, right - at.x), ImGui::GetFontSize());

        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(size);
        DrawShortenedText(ImGui::GetWindowDrawList(), at, right, text, ToImU32(color.value_or(theme::TextMuted)));

        if (ImGui::CalcTextSize(text.data(), text.data() + text.size()).x > size.x)
            Tooltip(text);
    }

    bool Footer::SizeSlider(std::string_view id, float& value, float min, float max, std::string_view tooltip) const
    {
        const float width = Pixels(look::FooterSliderWidth);
        const float x = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - Pixels(look::FooterPadding) - width;

        ImGui::SetCursorScreenPos(ImVec2(x, m_top + std::round((Pixels(look::FooterHeight) - ImGui::GetFrameHeight()) * 0.5f)));
        ImGui::SetNextItemWidth(width);

        const bool changed = SliderTrack(id, value, min, max);
        Tooltip(tooltip);
        return changed;
    }

    std::optional<size_t> Crumbs(std::span<const std::string> parts)
    {
        PlaceItem();

        if (parts.empty())
            return std::nullopt;

        static constexpr const char* kSeparator = "/";
        static constexpr const char* kLeftOut = "...";

        const float gap = Pixels(look::CrumbGap);
        const float height = Pixels(look::SearchHeight);
        const float separator = ImGui::CalcTextSize(kSeparator).x + gap * 2.0f;
        const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x - Pixels(look::ToolbarPadding));

        float width = 0.0f;
        for (const std::string& part : parts)
            width += ImGui::CalcTextSize(part.c_str()).x + separator;
        width -= separator;

        size_t first = 0;
        while (first + 1 < parts.size() && width > available)
        {
            width -= ImGui::CalcTextSize(parts[first].c_str()).x + separator;
            if (first == 0)
                width += ImGui::CalcTextSize(kLeftOut).x + separator;

            ++first;
        }

        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float y = std::round(start.y + (height - ImGui::GetFontSize()) * 0.5f);
        const float right = start.x + available;
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        std::optional<size_t> clicked;
        float x = start.x;

        const auto drawSeparator = [&]
        {
            drawList->AddText(ImVec2(x + gap, y), ToImU32(theme::TextMuted), kSeparator);
            x += separator;
        };

        if (first > 0)
        {
            drawList->AddText(ImVec2(x, y), ToImU32(theme::TextMuted), kLeftOut);
            x += ImGui::CalcTextSize(kLeftOut).x;
            drawSeparator();
        }

        for (size_t i = first; i < parts.size(); ++i)
        {
            const bool last = i + 1 == parts.size();
            const float partWidth = std::max(1.0f, std::min(ImGui::CalcTextSize(parts[i].c_str()).x, right - x));
            bool lit = last;

            ImGui::SetCursorScreenPos(ImVec2(x, start.y));

            if (last)
            {
                ImGui::Dummy(ImVec2(partWidth, height));
            }
            else
            {
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::InvisibleButton("##Crumb", ImVec2(partWidth, height)))
                    clicked = i;
                ImGui::PopID();

                lit = ImGui::IsItemHovered();
            }

            DrawShortenedText(drawList, ImVec2(x, y), right, parts[i], ToImU32(lit ? theme::Text : theme::TextMuted));
            x += partWidth;

            if (!last)
                drawSeparator();
        }

        return clicked;
    }
}
