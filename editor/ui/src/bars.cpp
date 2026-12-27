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

    Toolbar::Toolbar()
    {
        PlaceItem();

        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float padding = Pixels(look::ToolbarPadding);

        m_below = start.y + padding * 2.0f + Pixels(look::SearchHeight);
        s_toolbarWindow = ImGui::GetCurrentWindowRead();
        s_toolbarLine = Pixels(look::SearchHeight);
        ImGui::SetCursorScreenPos(ImVec2(start.x + padding, start.y + padding));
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
        ImGui::SameLine(0.0f, Pixels(look::ToolbarGap));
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

    float Toolbar::Padding() const { return Pixels(look::ToolbarPadding); }

    void AlignInHead(const Rect& room, float width)
    {
        const float x = std::max(room.Min.x, room.Max.x - width);
        ImGui::SetCursorScreenPos(ImVec2(std::round(x), room.Min.y + std::round((room.Size().y - Pixels(look::ToolHeight)) * 0.5f)));
    }

    float KeyHintWidth(std::initializer_list<std::string_view> keys, std::string_view text)
    {
        float width = 0.0f;
        for (const std::string_view key : keys)
            width += page::KeyCapWidth(key) + Pixels(look::KeyCapGap);

        return text.empty() ? width - Pixels(look::KeyCapGap) : width + ImGui::CalcTextSize(text.data(), text.data() + text.size()).x;
    }

    void KeyHint(std::initializer_list<std::string_view> keys, std::string_view text)
    {
        PlaceItem();

        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float height = Pixels(look::ToolHeight);
        const float capTop = start.y + std::round((height - Pixels(look::KeyCapHeight)) * 0.5f);
        float x = start.x;

        ImGui::BeginGroup();

        for (const std::string_view key : keys)
        {
            ImGui::SetCursorScreenPos(ImVec2(x, capTop));
            page::KeyCap(key, key);
            x += page::KeyCapWidth(key) + Pixels(look::KeyCapGap);
        }

        if (!text.empty())
        {
            ImGui::GetWindowDrawList()->AddText(ImVec2(x, start.y + std::round((height - ImGui::GetFontSize()) * 0.5f)),
                ToImU32(theme::TextMuted), text.data(), text.data() + text.size());
        }

        // As high as the buttons beside it, so what follows stays on their line
        ImGui::SetCursorScreenPos(start);
        ImGui::Dummy(ImVec2(KeyHintWidth(keys, text), height));
        ImGui::EndGroup();
    }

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
