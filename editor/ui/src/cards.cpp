#include "crimson/editor/ui/cards.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include <imgui.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "motion.hpp"
#include "placement.hpp"
#include "text_line.hpp"

namespace crimson::editor::ui
{
    static float Pixels(float size) { return std::round(theme::Scaled(size)); }

    static float WidthOf(std::string_view text) { return ImGui::CalcTextSize(text.data(), text.data() + text.size()).x; }

    // Takes a line of the card, and returns its left end with the text centered in it
    static ImVec2 CardLine(float height)
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, height));
        return ImVec2(at.x, at.y + std::round((height - ImGui::GetFontSize()) * 0.5f));
    }

    static void AddText(ImVec2 at, const Color& color, std::string_view text)
    {
        ImGui::GetWindowDrawList()->AddText(at, ToImU32(color), text.data(), text.data() + text.size());
    }

    FloatingBar::FloatingBar(const Rect& picture)
    {
        PlaceItem();

        const float inset = Pixels(look::FloatingBarInset);
        ImGui::SetCursorScreenPos(ImVec2(std::round(picture.Min.x) + inset, std::round(picture.Min.y) + inset));

        const float padding = Pixels(look::FloatingBarPadding + theme::BorderSize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padding, padding));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, Pixels(theme::BorderSize));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ToImVec4(look::FloatingBarBackground));
        ImGui::PushStyleColor(ImGuiCol_Border, ToImVec4(look::PopupBorder));

        ImGui::BeginChild("##FloatingBar", ImVec2(0.0f, 0.0f),
            ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar);

        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Pixels(look::ToolGap), 0.0f));
    }

    FloatingBar::~FloatingBar()
    {
        ImGui::PopStyleVar();
        ImGui::EndChild();
    }

    void FloatingBar::Gap() const
    {
        ImGui::SameLine();
    }

    PictureCard::PictureCard(const Rect& picture)
    {
        PlaceItem();

        const float width = std::max(1.0f, std::min(Pixels(look::CardWidth), std::floor(picture.Size().x)));

        ImGui::SetCursorScreenPos(ImVec2(std::round(picture.Max.x) - width, std::round(picture.Min.y)));

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Pixels(look::CardPaddingX), Pixels(look::CardPaddingY)));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ToImVec4(look::CardBackground));

        // Never past the picture, in which a card that is longer scrolls
        ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, std::max(1.0f, std::floor(picture.Size().y))));
        m_visible = ImGui::BeginChild("##PictureCard", ImVec2(width, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);

        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    }

    PictureCard::~PictureCard()
    {
        ImGui::PopStyleVar();
        ImGui::EndChild();
    }

    void PictureCard::Headline(std::string_view text)
    {
        if (!m_visible)
            return;

        const FontScope bold(Font::Bold, look::CardHeadline);
        AddText(CardLine(Pixels(look::CardHeadlineLine)), theme::Text, text);

        ImGui::Dummy(ImVec2(1.0f, Pixels(look::CardHeadlineBelow)));
    }

    void PictureCard::Line(std::string_view label, std::string_view value)
    {
        if (!m_visible)
            return;

        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 at = CardLine(Pixels(look::CardLine));

        AddText(at, look::CardMuted, label);
        AddText(ImVec2(at.x + width - WidthOf(value), at.y), theme::Text, value);
    }

    bool PictureCard::Fold(std::string_view label, bool open)
    {
        if (!m_visible)
            return false;

        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float height = Pixels(look::CardLine);
        const bool pressed = ImGui::InvisibleButton("##Fold", ImVec2(ImGui::GetContentRegionAvail().x, height));
        const Color color = ImGui::IsItemHovered() ? theme::Text : look::CardMuted;

        const float y = start.y + std::round((height - ImGui::GetFontSize()) * 0.5f);
        const char* arrow = open ? icons::kChevronDown : icons::kChevronRight;

        AddText(ImVec2(start.x, y), color, arrow);
        AddText(ImVec2(start.x + WidthOf(arrow) + Pixels(look::CardFoldGap), y), color, label);

        return pressed;
    }

    glm::vec2 NotificationCorner()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float inset = Pixels(look::NotificationInset);

        return FromImVec2(viewport->WorkPos) + FromImVec2(viewport->WorkSize) - glm::vec2(inset);
    }

    float NotificationGap() { return Pixels(look::NotificationBetween); }

    NotificationResult NotificationCard(int slot, glm::vec2 bottomRight, const NotificationOptions& options)
    {
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings
            | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove
            | ImGuiWindowFlags_NoBackground;

        const float width = Pixels(look::NotificationWidth);
        const float left = Pixels(look::NotificationPaddingLeft);
        const float right = Pixels(look::NotificationPaddingRight);
        const float top = Pixels(look::NotificationPaddingY);
        const float gap = Pixels(look::NotificationGap);
        const float line = Pixels(look::NotificationLine);
        const float close = Pixels(look::MinClickSize);
        const float iconWidth = Pixels(look::RowPartWidth);

        const std::string count = options.Count > 1 ? "\xC3\x97" + std::to_string(options.Count) : std::string();
        float badge = 0.0f;
        if (!count.empty())
        {
            ImGui::PushFont(nullptr, theme::FontSmall);
            badge = WidthOf(count) + Pixels(look::BadgePadding) * 2.0f;
            ImGui::PopFont();
        }

        const float textWidth = width - left - iconWidth - gap - (badge > 0.0f ? gap + badge : 0.0f) - gap - close - right;

        const float entered = motion::Progress(options.ShownFor, look::NotificationSlide);
        const float below = std::round((1.0f - entered) * Pixels(look::NotificationRise));

        ImGui::SetNextWindowPos(ImVec2(bottomRight.x, bottomRight.y + below), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
        ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
        // Never quite 0, at which ImGui skips the window and its height would be unknown
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, options.Alpha * std::max(entered, 0.01f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));

        NotificationResult result;

        if (ImGui::Begin(("##Notification" + std::to_string(slot)).c_str(), nullptr, flags))
        {
            const ImVec2 min = ImGui::GetWindowPos();
            const float border = Pixels(theme::BorderSize);

            // The text's height decides the box's, which is drawn under it
            const int lines = ForWrappedLines(options.Text, textWidth, [](const char*, const char*) {});
            const float textHeight = static_cast<float>(lines) * line;
            const float noteHeight = options.Note.empty() ? 0.0f : line;
            const float height = std::round((top + border) * 2.0f + textHeight + noteHeight);
            const ImVec2 max(min.x + width, min.y + height);

            result.Hovered = ImGui::IsWindowHovered();
            result.Height = height;

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            const float radius = Pixels(look::PopupRadius);

            const Color background = result.Hovered && !options.Note.empty() ? look::NotificationHover : theme::PopupBackground;
            drawList->AddRectFilled(min, max, ImGui::GetColorU32(ToImVec4(background)), radius);
            drawList->AddRect(min, max, ImGui::GetColorU32(ToImVec4(look::PopupBorder)), radius, ImDrawFlags_None, Pixels(theme::BorderSize));

            const float x = min.x + border + left;
            const float textTop = min.y + border + top;
            const float inLine = std::round((line - ImGui::GetFontSize()) * 0.5f);

            drawList->AddText(ImVec2(x, textTop + inLine), ImGui::GetColorU32(ToImVec4(options.IconColor)), options.Icon);

            const ImU32 textColor = ImGui::GetColorU32(ToImVec4(theme::Text));
            const float textX = x + iconWidth + gap;
            float lineY = textTop + inLine;

            ForWrappedLines(options.Text, textWidth, [&](const char* begin, const char* end)
            {
                drawList->AddText(ImVec2(textX, lineY), textColor, begin, end);
                lineY += line;
            });

            if (!options.Note.empty())
            {
                ImGui::PushFont(nullptr, theme::FontSmall);
                drawList->AddText(ImVec2(textX, textTop + textHeight + std::round((line - ImGui::GetFontSize()) * 0.5f)),
                    ImGui::GetColorU32(ToImVec4(theme::TextMuted)), options.Note.data(), options.Note.data() + options.Note.size());
                ImGui::PopFont();
            }

            const ImVec2 closeMin(max.x - border - right - close, textTop - std::round((close - line) * 0.5f));

            if (badge > 0.0f)
            {
                const float badgeHeight = Pixels(look::BadgeHeight);
                const ImVec2 badgeMin(closeMin.x - gap - badge, textTop + std::round((line - badgeHeight) * 0.5f));

                drawList->AddRectFilled(badgeMin, ImVec2(badgeMin.x + badge, badgeMin.y + badgeHeight), ImGui::GetColorU32(ToImVec4(look::Pressed)),
                    badgeHeight * 0.5f);

                ImGui::PushFont(nullptr, theme::FontSmall);
                drawList->AddText(ImVec2(badgeMin.x + Pixels(look::BadgePadding), badgeMin.y + std::round((badgeHeight - ImGui::GetFontSize()) * 0.5f)),
                    ImGui::GetColorU32(ToImVec4(theme::TextMuted)), count.c_str());
                ImGui::PopFont();
            }

            ImGui::SetCursorScreenPos(closeMin);
            result.Closed = ImGui::InvisibleButton("##Close", ImVec2(close, close));
            const bool onClose = ImGui::IsItemHovered();

            if (onClose)
                drawList->AddRectFilled(closeMin, ImVec2(closeMin.x + close, closeMin.y + close), ImGui::GetColorU32(ToImVec4(look::Pressed)),
                    Pixels(look::Radius));

            const float glyph = ImGui::CalcTextSize(icons::kRemove).x;
            drawList->AddText(ImVec2(closeMin.x + std::round((close - glyph) * 0.5f), closeMin.y + std::round((close - ImGui::GetFontSize()) * 0.5f)),
                ImGui::GetColorU32(ToImVec4(onClose ? theme::TextOnAccent : theme::TextMuted)), icons::kRemove);

            result.Clicked = result.Hovered && !onClose && ImGui::IsMouseClicked(ImGuiMouseButton_Left);

            ImGui::SetCursorScreenPos(min);
            ImGui::Dummy(ImVec2(width, height));
        }

        ImGui::End();
        ImGui::PopStyleVar(5);

        return result;
    }
}
