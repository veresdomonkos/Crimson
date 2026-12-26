#include "crimson/editor/ui/search_popup.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "controls.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "surface.hpp"

namespace crimson::editor::ui
{
    static float Scaled(float value) { return std::round(theme::Scaled(value)); }

    // The search on top and the line under it
    static float TopHeight()
    {
        return Scaled(look::SearchBarPadding) * 2.0f + Scaled(look::SearchHeight) + Scaled(theme::BorderSize);
    }

    static float FooterHeight()
    {
        return Scaled(theme::BorderSize) + Scaled(look::SearchFooterPaddingY) * 2.0f + Scaled(theme::FontSmall);
    }

    static void DrawText(ImDrawList* drawList, ImVec2 min, float right, std::string_view text, Color color)
    {
        const char* end = text.data() + text.size();
        const ImVec2 size = ImGui::CalcTextSize(text.data(), end);
        const float max = std::max(min.x, right);

        ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(color));
        ImGui::RenderTextEllipsis(drawList, min, ImVec2(max, min.y + size.y), max, text.data(), end, &size);
        ImGui::PopStyleColor();
    }

    static void DrawHorizontalLine(float left, float right, float y, Color color)
    {
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(left, y), ImVec2(right, y + Scaled(theme::BorderSize)), ToImU32(color));
    }

    // Soft, from layers that each reach less far, so they add up towards the window
    static void DrawShadow(const ImRect& window)
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const float spread = theme::Scaled(look::PopupShadowSpread);
        const float down = theme::Scaled(look::PopupShadowOffset);

        drawList->PushClipRectFullScreen();

        for (int layer = 0; layer < look::PopupShadowLayers; ++layer)
        {
            const float grow = spread - 2.0f * spread * static_cast<float>(layer) / static_cast<float>(look::PopupShadowLayers - 1);
            drawList->AddRectFilled(ImVec2(window.Min.x - grow, window.Min.y + down - grow), ImVec2(window.Max.x + grow, window.Max.y + down + grow),
                ToImU32(look::PopupShadowLayer), std::max(0.0f, theme::Scaled(look::DialogRadius) + grow));
        }

        drawList->PopClipRect();
    }

    // The button for one way of showing the entries, with its picture: lines, or four squares
    static bool ViewButton(const char* id, bool pictures, bool selected)
    {
        const float size = Scaled(look::SearchHeight);
        const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
        const ImRect box(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());

        const ItemState state = LastItemState(selected);
        DrawSurface({ FromImVec2(box.Min), FromImVec2(box.Max) }, Surface::MenuLine, state);

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImU32 ink = ToImU32(selected ? theme::TextOnAccent : theme::TextMuted);
        const float unit = theme::Scaled(1.0f);
        const float thickness = 1.5f * unit;
        const ImVec2 origin(std::round(box.GetCenter().x - 8.0f * unit), std::round(box.GetCenter().y - 8.0f * unit));
        const auto at = [&](float x, float y) { return ImVec2(origin.x + x * unit, origin.y + y * unit); };

        if (pictures)
        {
            for (const float x : { 2.5f, 9.5f })
            {
                for (const float y : { 2.5f, 9.5f })
                    drawList->AddRect(at(x, y), at(x + 4.0f, y + 4.0f), ink, 0.0f, ImDrawFlags_None, thickness);
            }
        }
        else
        {
            for (const float y : { 4.0f, 8.0f, 12.0f })
                drawList->AddLine(at(2.0f, y), at(14.0f, y), ink, thickness);
        }

        return pressed;
    }

    SearchPopup::SearchPopup(std::string_view id, const SearchPopupOptions& options, std::string& search)
    {
        const std::string name(id);
        if (!ImGui::IsPopupOpen(name.c_str()))
            return;

        const float border = Scaled(theme::BorderSize);
        const float chrome = border * 2.0f + TopHeight() + (options.Footer ? FooterHeight() : 0.0f);
        const float gap = Scaled(look::SearchPopupGap);
        const float margin = Scaled(look::SearchPopupScreenMargin);

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImRect work(viewport->WorkPos, ImVec2(viewport->WorkPos.x + viewport->WorkSize.x, viewport->WorkPos.y + viewport->WorkSize.y));

        const float below = work.Max.y - margin - options.Anchor.Max.y - gap;
        const float above = options.Anchor.Min.y - gap - work.Min.y - margin;
        const bool up = Scaled(options.ListHeight) + chrome > below && above > below;

        const float listHeight = std::clamp((up ? above : below) - chrome, Scaled(look::SearchListLeast), Scaled(options.ListHeight));

        float width = std::max(options.Anchor.Size().x, Scaled(options.MinWidth));
        if (options.MaxWidth > 0.0f)
            width = std::min(width, Scaled(options.MaxWidth));

        const float right = std::max(options.Anchor.Max.x, work.Min.x + width);

        ImGui::SetNextWindowPos(ImVec2(right, up ? options.Anchor.Min.y - gap : options.Anchor.Max.y + gap), ImGuiCond_Always, ImVec2(1.0f, up ? 1.0f : 0.0f));
        ImGui::SetNextWindowSize(ImVec2(width, chrome + listHeight));

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(border, border));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, theme::Scaled(look::DialogRadius));
        m_open = ImGui::BeginPopup(name.c_str(), ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove
                                                     | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar(3);

        if (!m_open)
            return;

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        m_appearing = ImGui::IsWindowAppearing();

        const ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImRect box = window->Rect();
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        DrawShadow(box);
        drawList->PushClipRectFullScreen();
        drawList->AddRectFilled(box.Min, box.Max, ToImU32(theme::PopupBackground), theme::Scaled(look::DialogRadius));
        drawList->AddRect(box.Min, box.Max, ToImU32(look::PopupBorder), theme::Scaled(look::DialogRadius), ImDrawFlags_None, border);
        drawList->PopClipRect();

        // The search, and the buttons for the view right of it
        const float padding = Scaled(look::SearchBarPadding);
        const float height = Scaled(look::SearchHeight);
        const float buttonGap = Scaled(look::SearchButtonGap);
        const float buttons = options.Pictures ? (height + buttonGap) * 2.0f + buttonGap : 0.0f;
        const ImVec2 field(box.Min.x + border + padding, box.Min.y + border + padding);
        const float fieldWidth = box.GetWidth() - (border + padding) * 2.0f - buttons;

        drawList->AddRectFilled(field, ImVec2(field.x + fieldWidth, field.y + height), ToImU32(look::SearchBackground), theme::Scaled(look::Radius));

        const float inset = Scaled(look::RowPadding);
        const float iconWidth = Scaled(look::RowPartWidth);
        const float textY = field.y + std::round((height - ImGui::GetFontSize()) * 0.5f);
        drawList->AddText(ImVec2(field.x + inset, textY), ToImU32(theme::TextMuted), icons::kSearch);

        ImGui::SetCursorScreenPos(ImVec2(field.x + inset + iconWidth, field.y));
        ImGui::SetNextItemWidth(fieldWidth - inset * 2.0f - iconWidth);

        if (m_appearing)
            ImGui::SetKeyboardFocusHere();

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(Scaled(look::RowIconGap), textY - field.y));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        m_searchChanged = StringField("##Search", std::string(options.Hint).c_str(), search);
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);

        if (options.Pictures)
        {
            float x = field.x + fieldWidth + buttonGap * 2.0f;

            ImGui::SetCursorScreenPos(ImVec2(x, field.y));
            if (ViewButton("##Lines", false, !*options.Pictures))
                *options.Pictures = false;

            ImGui::SetItemTooltip("List");

            x += height + buttonGap;
            ImGui::SetCursorScreenPos(ImVec2(x, field.y));
            if (ViewButton("##Pictures", true, *options.Pictures))
                *options.Pictures = true;

            ImGui::SetItemTooltip("Pictures");
        }

        const float lineY = field.y + height + padding;
        DrawHorizontalLine(box.Min.x + border, box.Max.x - border, lineY, look::PopupLine);

        // Escape also from the search, which would only take back what was typed
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();

        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) m_step.y = -1;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) m_step.y = 1;
        if (search.empty() && ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) m_step.x = -1;
        if (search.empty() && ImGui::IsKeyPressed(ImGuiKey_RightArrow)) m_step.x = 1;
        m_confirmed = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);

        ImGui::SetCursorScreenPos(ImVec2(box.Min.x + border, lineY + border));
        // The popup's own background shows through
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::BeginChild("##List", ImVec2(box.GetWidth() - border * 2.0f, listHeight), ImGuiChildFlags_None, ImGuiWindowFlags_NoNavInputs);
        ImGui::PopStyleColor();
        m_inList = true;

        m_listPadding = Scaled(options.Pictures && *options.Pictures ? look::SearchGridPadding : look::SearchListPadding);
        ImGui::Dummy(ImVec2(0.0f, m_listPadding));
    }

    SearchPopup::~SearchPopup()
    {
        if (!m_open)
            return;

        EndList();
        ImGui::PopStyleVar();
        ImGui::EndPopup();
    }

    void SearchPopup::EndList()
    {
        if (!std::exchange(m_inList, false))
            return;

        ImGui::Dummy(ImVec2(0.0f, m_listPadding));
        ImGui::EndChild();
    }

    void SearchPopup::Close()
    {
        ImGui::CloseCurrentPopup();
    }

    void SearchPopup::Heading(std::string_view text)
    {
        const FontScope small(theme::FontSmall);
        const float above = Scaled(look::SearchHeadingAbove);
        const float height = above + ImGui::GetFontSize() + Scaled(look::SearchHeadingBelow);
        const ImVec2 position = ImGui::GetCursorScreenPos();

        DrawText(ImGui::GetWindowDrawList(), ImVec2(position.x + Scaled(look::SearchListPadding + look::SearchLinePadding), position.y + above),
            position.x + ImGui::GetContentRegionAvail().x, text, theme::TextMuted);
        ImGui::Dummy(ImVec2(0.0f, height));
    }

    void SearchPopup::Separator()
    {
        const float around = Scaled(look::SearchSeparatorAbove);
        const float inset = Scaled(look::SearchListPadding + look::SearchSeparatorInset);
        const ImVec2 position = ImGui::GetCursorScreenPos();

        DrawHorizontalLine(position.x + inset, position.x + ImGui::GetContentRegionAvail().x - inset, position.y + around, look::PopupLine);
        ImGui::Dummy(ImVec2(0.0f, around * 2.0f + Scaled(theme::BorderSize)));
    }

    void SearchPopup::Note(std::string_view text)
    {
        const float space = Scaled(look::SearchNoteSpace);
        const ImVec2 position = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const float textWidth = ImGui::CalcTextSize(text.data(), text.data() + text.size()).x;

        DrawText(ImGui::GetWindowDrawList(), ImVec2(position.x + std::round((width - textWidth) * 0.5f), position.y + space), position.x + width, text,
            theme::TextMuted);
        ImGui::Dummy(ImVec2(0.0f, space * 2.0f + ImGui::GetFontSize()));
    }

    // The item of an entry over the box, drawn as far as its surface
    static ListRowResult EntryItem(std::string_view id, const ImRect& box, const SearchEntry& entry)
    {
        ImGui::SetCursorScreenPos(box.Min);

        // Not for a line that can't be picked, which also lights up for nothing
        ImGui::BeginDisabled(!entry.Enabled);
        const bool clicked = ImGui::InvisibleButton(std::string(id).c_str(), box.GetSize());
        ImGui::EndDisabled();

        ItemState state = LastItemState(entry.Selected);
        state.Hovered = entry.Enabled && (state.Hovered || entry.Highlighted);
        DrawSurface({ FromImVec2(box.Min), FromImVec2(box.Max) }, Surface::MenuLine, state);

        ListRowResult result{ .Clicked = clicked, .DoubleClicked = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) };

        if (!entry.Tooltip.empty())
            ImGui::SetItemTooltip("%.*s", static_cast<int>(entry.Tooltip.size()), entry.Tooltip.data());

        return result;
    }

    // Its picture, its icon or, for what stands for nothing, a dashed circle
    static void DrawPicture(const ImRect& box, const SearchEntry& entry, float iconSize, float alpha)
    {
        Painter painter;
        const Rect rect{ FromImVec2(box.Min), FromImVec2(box.Max) };

        // The entry's item is the last one, and tells whether it is on screen
        const TextureHandle picture = entry.Picture && ImGui::IsItemVisible() ? entry.Picture() : TextureHandle{};

        if (entry.Blank)
        {
            painter.DashedFrame(rect, look::BlankPicture, box.GetWidth() * 0.5f);
        }
        else if (picture)
        {
            painter.Image(picture, rect);
        }
        else if (entry.Icon)
        {
            const glm::vec2 half(iconSize * 0.5f);
            painter.Icon({ rect.Center() - half, rect.Center() + half }, entry.Icon, WithAlpha(entry.IconColor, alpha));
        }
    }

    ListRowResult SearchPopup::Line(std::string_view id, const SearchEntry& entry)
    {
        const float padding = Scaled(look::SearchListPadding);
        const float height = Scaled(look::SearchLineHeight);
        const ImVec2 position = ImGui::GetCursorScreenPos();

        const ImRect box(ImVec2(position.x + padding, position.y), ImVec2(position.x + ImGui::GetContentRegionAvail().x - padding, position.y + height));

        const ListRowResult result = EntryItem(id, box, entry);
        const float alpha = entry.Enabled ? 1.0f : look::SearchDisabledAlpha;
        const float picture = Scaled(look::RowPictureSize);
        const float gap = Scaled(look::SearchLineGap);

        float x = box.Min.x + Scaled(look::SearchLinePadding);
        float right = box.Max.x - Scaled(look::SearchLinePadding);
        const ImVec2 pictureMin(x, std::round(box.GetCenter().y - picture * 0.5f));
        DrawPicture(ImRect(pictureMin, ImVec2(pictureMin.x + picture, pictureMin.y + picture)), entry, ImGui::GetFontSize(), alpha);
        x += picture + gap;

        ImDrawList* drawList = ImGui::GetWindowDrawList();

        if (!entry.Detail.empty())
        {
            const FontScope small(theme::FontSmall);
            const float width = ImGui::CalcTextSize(entry.Detail.data(), entry.Detail.data() + entry.Detail.size()).x;
            const float left = std::max(x, right - width);
            DrawText(drawList, ImVec2(left, std::round(box.GetCenter().y - ImGui::GetFontSize() * 0.5f)), right, entry.Detail, WithAlpha(theme::TextMuted, alpha));
            right = left - gap;
        }

        DrawText(drawList, ImVec2(x, std::round(box.GetCenter().y - ImGui::GetFontSize() * 0.5f)), right, entry.Text,
            WithAlpha(entry.Blank ? theme::TextMuted : theme::Text, alpha));

        ImGui::SetCursorScreenPos(position);
        ImGui::Dummy(ImVec2(0.0f, height));
        return result;
    }

    ListRowResult SearchPopup::Tile(std::string_view id, const SearchEntry& entry, int column)
    {
        const float padding = Scaled(look::SearchGridPadding);
        const float gap = Scaled(look::SearchButtonGap);
        const float height = Scaled(look::SearchTileHeight);
        const float width = (ImGui::GetCurrentWindow()->WorkRect.GetWidth() - padding * 2.0f - gap * (kTileColumns - 1)) / kTileColumns;

        if (column > 0)
            ImGui::SameLine(0.0f, 0.0f);

        const ImVec2 position = ImGui::GetCursorScreenPos();
        const float left = std::round(position.x + padding);
        const ImRect box(ImVec2(left, position.y), ImVec2(std::round(left + width), position.y + height));

        const ListRowResult result = EntryItem(id, box, entry);
        const float picture = Scaled(look::SearchTilePicture);
        const ImVec2 pictureMin(std::round(box.GetCenter().x - picture * 0.5f), box.Min.y + Scaled(look::SearchTileAbove));
        DrawPicture(ImRect(pictureMin, ImVec2(pictureMin.x + picture, pictureMin.y + picture)), entry, Scaled(look::SearchTileIcon), 1.0f);

        {
            const FontScope small(theme::FontSmall);
            const float inset = Scaled(look::SearchTileInset);
            const float textWidth = ImGui::CalcTextSize(entry.Text.data(), entry.Text.data() + entry.Text.size()).x;
            const float x = std::max(box.Min.x + inset, std::round(box.GetCenter().x - textWidth * 0.5f));

            DrawText(ImGui::GetWindowDrawList(), ImVec2(x, pictureMin.y + picture + Scaled(look::SearchTileGap)), box.Max.x - inset, entry.Text,
                entry.Blank ? theme::TextMuted : theme::Text);
        }

        // What it takes of the list, with the gap after it
        ImGui::SetCursorScreenPos(position);
        ImGui::Dummy(ImVec2(width + gap, height + gap));
        return result;
    }

    void SearchPopup::Footer(std::string_view name, std::string_view detail)
    {
        EndList();

        const FontScope small(theme::FontSmall);
        const float border = Scaled(theme::BorderSize);
        const ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImRect box = window->Rect();
        const float top = box.Max.y - border - FooterHeight();

        DrawHorizontalLine(box.Min.x + border, box.Max.x - border, top, look::PopupLine);

        const float left = box.Min.x + border + Scaled(look::SearchFooterPaddingX);
        const float right = box.Max.x - border - Scaled(look::SearchFooterPaddingX);
        const float y = top + border + Scaled(look::SearchFooterPaddingY);
        const float detailLeft = std::max(left, right - ImGui::CalcTextSize(detail.data(), detail.data() + detail.size()).x);
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        DrawText(drawList, ImVec2(left, y), detailLeft - Scaled(look::SearchLineGap), name, theme::Text);
        DrawText(drawList, ImVec2(detailLeft, y), right, detail, theme::TextMuted);
    }
}
