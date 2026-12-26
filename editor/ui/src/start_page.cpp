#include "crimson/editor/ui/start_page.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "controls.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "surface.hpp"
#include "text_line.hpp"
#include "top_line.hpp"

namespace crimson::editor::ui::start
{
    constexpr float kSidebarWidth = 390.0f;
    constexpr float kSide = 20.0f;
    constexpr float kLogoTop = 22.0f;
    constexpr float kLogoSize = 36.0f;
    constexpr float kTitleSize = 20.0f;
    constexpr float kSearchTop = 76.0f;
    constexpr float kListTop = 116.0f;
    constexpr float kFooterHeight = 69.0f; // with the line over it
    constexpr float kFooterButton = 36.0f;
    constexpr float kLineHeight = 64.0f;
    constexpr ImVec2 kThumbnail(64.0f, 42.0f);
    constexpr float kHeroHeight = 352.0f;
    constexpr float kHeroFade = 0.38f;
    constexpr float kInfoSide = 28.0f;
    constexpr float kOverlap = 34.0f; // of the name over the picture
    constexpr float kNameSize = 28.0f;
    constexpr float kFactLabel = 104.0f;
    constexpr float kButtonHeight = 38.0f;

    static float Px(float size)
    {
        return std::round(theme::Scaled(size));
    }

    static void Text(ImDrawList& drawList, const ImVec2& at, float right, std::string_view text, Color color)
    {
        DrawShortenedText(&drawList, at, right, text, ToImU32(color));
    }

    // The part of the picture that fills the area without stretching it
    static void DrawCovering(ImDrawList& drawList, const Picture& picture, const ImRect& area, float rounding)
    {
        const float wanted = area.GetWidth() / area.GetHeight();
        const float has = picture.Size.x / std::max(picture.Size.y, 1.0f);

        ImVec2 cut(0.0f, 0.0f);
        if (has > wanted)
            cut.x = (1.0f - wanted / has) * 0.5f;
        else
            cut.y = (1.0f - has / wanted) * 0.5f;

        drawList.AddImageRounded(ToImTextureID(picture.Texture), area.Min, area.Max, cut, ImVec2(1.0f - cut.x, 1.0f - cut.y), IM_COL32_WHITE, rounding);
    }

    Sidebar::Sidebar()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImVec2 min = viewport->Pos;

        ImGui::SetCursorScreenPos(min);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ToImVec4(theme::AppBackground));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::BeginChild("##Sidebar", ImVec2(Px(kSidebarWidth), viewport->Size.y), ImGuiChildFlags_NavFlattened,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        DrawLogo(glm::vec2(min.x + Px(kSide), min.y + Px(kLogoTop)), kLogoSize, 1.0f);

        {
            const FontScope heading(Font::Bold, kTitleSize);
            drawList->AddText(ImVec2(min.x + Px(kSide + kLogoSize + 12.0f), std::round(min.y + Px(kLogoTop) + (Px(kLogoSize) - ImGui::GetFontSize()) * 0.5f)),
                ToImU32(theme::Text), "Crimson");
        }

        const float line = Px(theme::BorderSize);
        drawList->AddRectFilled(ImVec2(min.x + Px(kSidebarWidth) - line, min.y), ImVec2(min.x + Px(kSidebarWidth), min.y + viewport->Size.y), ToImU32(theme::Border));

        ImGui::SetCursorScreenPos(ImVec2(min.x + Px(kSide), min.y + Px(kSearchTop)));
        ImGui::SetNextItemWidth(Px(kSidebarWidth - kSide * 2.0f));
    }

    Sidebar::~Sidebar()
    {
        ImGui::EndChild();
    }

    List::List()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();

        ImGui::SetCursorScreenPos(ImVec2(viewport->Pos.x, viewport->Pos.y + Px(kListTop)));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ToImVec4(theme::AppBackground));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::BeginChild("##List", ImVec2(Px(kSidebarWidth - theme::BorderSize), viewport->Size.y - Px(kListTop) - Px(kFooterHeight)), ImGuiChildFlags_NavFlattened);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    }

    List::~List()
    {
        ImGui::PopStyleVar();
        ImGui::EndChild();

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float top = viewport->Pos.y + viewport->Size.y - Px(kFooterHeight);

        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(viewport->Pos.x, top), ImVec2(viewport->Pos.x + Px(kSidebarWidth), top + Px(theme::BorderSize)),
            ToImU32(theme::Border));
        ImGui::SetCursorScreenPos(ImVec2(viewport->Pos.x + Px(kSide), top + Px(16.0f)));
    }

    LineResult Line(std::string_view id, const LineOptions& options)
    {
        const std::string name(id);
        const ImVec2 size(ImGui::GetContentRegionAvail().x, Px(kLineHeight));

        LineResult result;
        result.Clicked = ImGui::InvisibleButton(name.c_str(), size);
        result.DoubleClicked = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

        const ImRect box(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        DrawSurface({ FromImVec2(box.Min), FromImVec2(box.Max) }, Surface::Row, LastItemState(options.Selected));
        ImGui::RenderNavCursor(box, ImGui::GetItemID());

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImVec2 pictureMin(box.Min.x + Px(kSide), std::round(box.GetCenter().y - Px(kThumbnail.y) * 0.5f));
        const ImRect picture(pictureMin, ImVec2(pictureMin.x + Px(kThumbnail.x), pictureMin.y + Px(kThumbnail.y)));

        if (options.Picture.Texture && !options.Bad)
        {
            DrawCovering(*drawList, options.Picture, picture, Px(look::Radius));
        }
        else
        {
            const char* icon = options.Bad ? icons::kWarning : icons::kSceneInstance;
            const FontScope large(kTitleSize);
            const ImVec2 iconSize = ImGui::CalcTextSize(icon);
            drawList->AddText(ImVec2(std::round(picture.GetCenter().x - iconSize.x * 0.5f), std::round(picture.GetCenter().y - iconSize.y * 0.5f)),
                ToImU32(options.Bad ? theme::Error : theme::TextMuted), icon);
        }

        const float x = picture.Max.x + Px(14.0f);
        const float right = box.Max.x - Px(12.0f);
        const float top = std::round(box.GetCenter().y - Px(22.0f));

        {
            const FontScope bold(Font::Bold, 15.0f);
            Text(*drawList, ImVec2(x, top + Px(3.0f)), right, options.Name, theme::Text);
        }

        const FontScope small(theme::FontSmall);
        Text(*drawList, ImVec2(x, top + Px(27.0f)), right, options.Note, options.Bad ? theme::Error : theme::TextMuted);
        return result;
    }

    bool FooterButton(std::string_view label)
    {
        const float gap = Px(10.0f);
        const float width = std::floor((Px(kSidebarWidth - kSide * 2.0f) - gap) * 0.5f);
        const ImVec2 at = ImGui::GetCursorScreenPos();

        const bool pressed = TallButton(label, false, kFooterButton, width);
        ImGui::SetCursorScreenPos(ImVec2(at.x + width + gap, at.y));
        return pressed;
    }

    Details::Details(std::string_view name, const Picture& picture)
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float left = viewport->Pos.x + Px(kSidebarWidth);
        const ImVec2 size(viewport->Size.x - Px(kSidebarWidth), viewport->Size.y);

        ImGui::SetCursorScreenPos(ImVec2(left, viewport->Pos.y));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::BeginChild("##Details", size, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleVar();

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImRect hero(ImVec2(left, viewport->Pos.y), ImVec2(left + size.x, viewport->Pos.y + Px(kHeroHeight)));

        if (name.empty())
            return;

        if (picture.Texture)
        {
            DrawCovering(*drawList, picture, hero, 0.0f);
        }
        else
        {
            const ImU32 lit = ToImU32(look::HeroLight);
            const ImU32 dark = ToImU32(theme::AppBackground);
            drawList->AddRectFilledMultiColor(hero.Min, hero.Max, lit, dark, dark, dark);
            DrawLogo(glm::vec2(left + Px(200.0f), hero.Min.y + Px(70.0f)), 210.0f, 0.55f);
        }

        const ImU32 page = ToImU32(theme::PanelBackground);
        const ImU32 clear = page & ~IM_COL32_A_MASK;
        drawList->AddRectFilledMultiColor(ImVec2(hero.Min.x, hero.Max.y - std::round(hero.GetHeight() * kHeroFade)), hero.Max, clear, clear, page, page);

        const float x = left + Px(kInfoSide);
        const float top = hero.Max.y - Px(kOverlap);
        float lineHeight = 0.0f;

        {
            const FontScope heading(Font::Bold, kNameSize);
            Text(*drawList, ImVec2(x, top), viewport->Pos.x + viewport->Size.x - Px(kInfoSide), name, theme::Text);
            lineHeight = ImGui::GetFontSize();
        }

        ImGui::SetCursorScreenPos(ImVec2(x, top + lineHeight + Px(20.0f)));
    }

    Details::~Details()
    {
        ImGui::EndChild();
    }

    void Details::Fact(std::string_view label, std::string_view value, bool bad)
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float valueX = at.x + Px(kFactLabel);
        const float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - Px(kInfoSide);
        const float height = ImGui::GetFontSize();
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        Text(*drawList, at, valueX, label, theme::TextMuted);
        Text(*drawList, ImVec2(valueX, at.y), right, value, bad ? theme::Error : theme::Text);

        ImGui::Dummy(ImVec2(right - at.x, height));
        if (ImGui::CalcTextSize(value.data(), value.data() + value.size()).x > right - valueX)
            ImGui::SetItemTooltip("%.*s", static_cast<int>(value.size()), value.data());

        ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height + Px(12.0f)));
    }

    bool Details::Button(std::string_view label, bool main)
    {
        if (m_buttons)
            ImGui::SameLine(0.0f, Px(10.0f));
        else
            ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + Px(8.0f)));

        m_buttons = true;
        return TallButton(label, main, kButtonHeight, 0.0f);
    }
}
