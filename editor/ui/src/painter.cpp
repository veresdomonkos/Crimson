#include "crimson/editor/ui/painter.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <vector>

#include <imgui.h>

#include "imgui_convert.hpp"
#include "look.hpp"
#include "theme_style.hpp"

namespace crimson::editor::ui
{
    // The first character of a UTF-8 string, such as an icon
    static unsigned int FirstCodepoint(const char* text)
    {
        const auto* bytes = reinterpret_cast<const unsigned char*>(text);

        if (bytes[0] < 0x80) return bytes[0];
        if ((bytes[0] & 0xE0) == 0xC0) return ((bytes[0] & 0x1Fu) << 6) | (bytes[1] & 0x3Fu);
        if ((bytes[0] & 0xF0) == 0xE0) return ((bytes[0] & 0x0Fu) << 12) | ((bytes[1] & 0x3Fu) << 6) | (bytes[2] & 0x3Fu);
        return ((bytes[0] & 0x07u) << 18) | ((bytes[1] & 0x3Fu) << 12) | ((bytes[2] & 0x3Fu) << 6) | (bytes[3] & 0x3Fu);
    }

    static ImDrawList* List(void* list) { return static_cast<ImDrawList*>(list); }

    Painter::Painter()
        : m_list(ImGui::GetWindowDrawList())
    {
    }

    void Painter::ClippedText(glm::vec2 position, float width, std::string_view text, Color color, float size)
    {
        static constexpr const char* kEllipsis = "...";

        ImFont* font = ImGui::GetFont();
        const float fontSize = size > 0.0f ? size : ImGui::GetFontSize();
        const auto widthOf = [&](const std::string& part) { return font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, part.c_str()).x; };

        std::string shown(text);
        if (widthOf(shown) > width)
        {
            const float ellipsisWidth = widthOf(kEllipsis);

            // Whole UTF-8 characters come off the end, never half of one: continuation bytes, then the byte they follow
            while (!shown.empty() && widthOf(shown) + ellipsisWidth > width)
            {
                while (!shown.empty())
                {
                    const auto byte = static_cast<unsigned char>(shown.back());
                    shown.pop_back();

                    if ((byte & 0xC0) != 0x80)
                        break;
                }
            }

            shown += kEllipsis;
        }

        const float textWidth = widthOf(shown);
        const ImVec2 start(position.x + std::max((width - textWidth) * 0.5f, 0.0f), position.y);
        const ImVec4 clip(position.x, position.y, position.x + width, position.y + fontSize);

        List(m_list)->AddText(font, fontSize, start, ToImU32(color), shown.c_str(), nullptr, 0.0f, &clip);
    }

    void Painter::Icon(const Rect& rect, std::string_view icon, Color color)
    {
        const std::string glyphs(icon);
        const glm::vec2 extent = rect.Size();
        const float size = std::min(extent.x, extent.y);
        ImFont* font = ImGui::GetFont();
        const glm::vec2 center = rect.Center();

        glm::vec2 position;
        if (const ImFontGlyph* glyph = font->GetFontBaked(size)->FindGlyphNoFallback(static_cast<ImWchar>(FirstCodepoint(glyphs.c_str()))))
        {
            position = glm::vec2(center.x - (glyph->X0 + glyph->X1) * 0.5f, center.y - (glyph->Y0 + glyph->Y1) * 0.5f);
        }
        else
        {
            const ImVec2 textSize = font->CalcTextSizeA(size, FLT_MAX, 0.0f, glyphs.c_str());
            position = glm::vec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f);
        }

        List(m_list)->AddText(font, size, ToImVec2(position), ToImU32(color), glyphs.c_str());
    }

    void Painter::Image(TextureHandle texture, const Rect& rect)
    {
        List(m_list)->AddImage(ToImTextureID(texture), ToImVec2(rect.Min), ToImVec2(rect.Max));
    }

    void Painter::DashedFrame(const Rect& rect, Color color, float rounding)
    {
        ImDrawList* list = List(m_list);
        const float width = theme::Scaled(theme::BorderSize);
        const float dash = theme::Scaled(look::DashLength);

        // Along the middle of the pixels, so the line stays thin
        const ImVec2 half(width * 0.5f, width * 0.5f);
        list->PathRect(ImVec2(rect.Min.x + half.x, rect.Min.y + half.y), ImVec2(rect.Max.x - half.x, rect.Max.y - half.y), rounding);

        const std::vector<ImVec2> points(list->_Path.Data, list->_Path.Data + list->_Path.Size);
        list->PathClear();

        // How far along the current dash, or the gap after it, the walk is
        float along = 0.0f;
        bool drawn = true;

        for (size_t index = 0; index < points.size(); ++index)
        {
            const ImVec2 from = points[index];
            const ImVec2 to = points[(index + 1) % points.size()];
            const float length = std::hypot(to.x - from.x, to.y - from.y);
            const auto at = [&](float distance) { return ImVec2(from.x + (to.x - from.x) * distance / length, from.y + (to.y - from.y) * distance / length); };

            for (float done = 0.0f; done < length;)
            {
                const float step = std::min(dash - along, length - done);

                if (drawn)
                    list->AddLine(at(done), at(done + step), ToImU32(color), width);

                done += step;
                along += step;

                if (along >= dash)
                {
                    along = 0.0f;
                    drawn = !drawn;
                }
            }
        }
    }

    void Painter::Picture(const Rect& rect, TextureHandle picture, std::string_view icon, Color iconColor)
    {
        if (!picture)
        {
            Icon(rect, icon, iconColor);
            return;
        }

        const glm::vec2 half(std::min(rect.Size().x, rect.Size().y) * 0.5f);
        Image(picture, Rect{ rect.Center() - half, rect.Center() + half });
    }

    ClipScope::ClipScope(const Rect& rect)
    {
        ImGui::GetWindowDrawList()->PushClipRect(ToImVec2(rect.Min), ToImVec2(rect.Max), true);
    }

    ClipScope::~ClipScope()
    {
        ImGui::GetWindowDrawList()->PopClipRect();
    }
}
