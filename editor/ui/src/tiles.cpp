#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include <imgui.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "placement.hpp"
#include "surface.hpp"
#include "text_line.hpp"

namespace crimson::editor::ui
{
    namespace
    {
        // A grid being drawn: where its lines start and end, and where its next tile goes
        struct Grid
        {
            float Picture;
            ImVec2 Start;
            float Right;
            ImVec2 Next;
            bool Empty = true;
            bool AfterSource = false; // the last tile was one, so the band of the next part starts at its edge
        };

        std::vector<Grid> s_grids;

        float Pixels(float size) { return std::round(theme::Scaled(size)); }
        float TileSide(const Grid& grid) { return std::round(theme::Scaled(grid.Picture)) + Pixels(look::TileExtra); }

        // The band behind parts, which the parts of a source draw one after the other. It is closed only at the last one.
        void DrawBand(ImDrawList* drawList, const ImVec2& min, const ImVec2& max, bool last)
        {
            const float radius = theme::Scaled(look::PartBandRadius);
            const float past = radius * 2.0f; // of an open end, which the clip takes off with its corners and its side
            const ImVec2 outerMax(max.x + (last ? 0.0f : past), max.y);
            const ImDrawFlags corners = last ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone;

            drawList->PushClipRect(min, max, true);
            drawList->AddRectFilled(ImVec2(min.x - past, min.y), outerMax, ToImU32(look::PartBand), radius, corners);
            drawList->AddRect(ImVec2(min.x - past, min.y), outerMax, ToImU32(look::PartOutline), radius, corners, theme::Scaled(theme::BorderSize));
            drawList->PopClipRect();
        }
    }

    TileGrid::TileGrid(float pictureSize)
    {
        PlaceItem();

        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const float paddingX = Pixels(look::TileGridPaddingX);
        const ImVec2 start(cursor.x + paddingX, cursor.y + Pixels(look::TileGridPaddingY));

        s_grids.push_back({ .Picture = pictureSize, .Start = start, .Right = cursor.x + ImGui::GetContentRegionAvail().x - paddingX, .Next = start });
    }

    TileGrid::~TileGrid()
    {
        const Grid grid = s_grids.back();
        s_grids.pop_back();

        if (grid.Empty)
            return;

        // So what is under the last line can be scrolled to
        ImGui::SetCursorScreenPos(ImVec2(grid.Start.x, grid.Next.y + TileSide(grid)));
        ImGui::Dummy(ImVec2(1.0f, Pixels(look::TileGridPaddingY)));
    }

    TileResult Tile(std::string_view id, const TileOptions& options)
    {
        PlaceItem();

        Grid& grid = s_grids.back();
        const bool part = options.Role == TileRole::Part || options.Role == TileRole::LastPart;
        const bool source = options.Role == TileRole::Source;

        const float full = TileSide(grid);
        const float picture = std::round(theme::Scaled(grid.Picture) * (part ? look::PartScale : 1.0f));
        // A part has the same column as any tile, and is only lower, as its picture is smaller
        const ImVec2 size(full, part ? picture + Pixels(look::TileExtra) : full);

        if (!grid.Empty && grid.Next.x + size.x > grid.Right + 0.5f)
            grid.Next = ImVec2(grid.Start.x, grid.Next.y + full + Pixels(look::TileGapY));

        const ImVec2 min(grid.Next.x, grid.Next.y + std::round((full - size.y) * 0.5f));
        const ImVec2 max(min.x + size.x, min.y + size.y);
        const bool afterSource = grid.AfterSource;

        grid.Next.x += size.x + Pixels(look::TileGapX);
        grid.Empty = false;
        grid.AfterSource = source;

        ImGui::SetCursorScreenPos(min);
        const bool pressed = ImGui::InvisibleButton(std::string(id).c_str(), size);
        const bool visible = ImGui::IsItemVisible();
        const ItemState state = LastItemState(options.Selected);
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        // The arrow is at the right edge, centered, and takes the clicks that are on it
        const float arrow = Pixels(look::TileArrowSize);
        const ImVec2 arrowMax(max.x - Pixels(look::TileArrowRight), std::round((min.y + max.y + arrow) * 0.5f));
        const ImVec2 arrowMin(arrowMax.x - arrow, arrowMax.y - arrow);
        const bool onArrow = options.Arrow && ImGui::IsMouseHoveringRect(arrowMin, arrowMax);

        TileResult result;
        result.Clicked = pressed && !onArrow;
        result.Toggled = pressed && onArrow;
        result.DoubleClicked = !onArrow && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

        if (part)
        {
            const float reach = Pixels(look::TileGapX * (afterSource ? 1.0f : 0.5f));
            DrawBand(drawList, ImVec2(min.x - reach, min.y), ImVec2(max.x + Pixels(look::TileGapX * 0.5f), max.y), options.Role == TileRole::LastPart);
        }

        const float inset = part ? Pixels(look::PartInset) : 0.0f;
        const Rect highlight{ { min.x, min.y + inset }, { max.x, max.y - inset } };
        const float radius = theme::Scaled(look::Radius);
        const Surface surface = part ? Surface::Part : source ? Surface::SourceTile : Surface::Tile;
        const SurfaceText ink = DrawSurface(highlight, surface, state);

        if (source)
        {
            drawList->AddRect(ToImVec2(highlight.Min), ToImVec2(highlight.Max), ToImU32(options.Selected ? look::DropInto : look::PartOutline),
                radius, ImDrawFlags_None, theme::Scaled(theme::BorderSize));
        }

        if (options.Ping > 0.0f)
        {
            drawList->AddRectFilled(ToImVec2(highlight.Min), ToImVec2(highlight.Max),
                ToImU32(WithAlpha(look::Accent, look::PingAlpha * std::min(options.Ping, 1.0f))), radius);
        }

        const float above = Pixels(part ? look::PartAbove : look::TileAbove);
        const ImVec2 pictureMin(std::round(min.x + (size.x - picture) * 0.5f), min.y + above);
        const ImVec2 pictureMax(pictureMin.x + picture, pictureMin.y + picture);

        if (visible)
        {
            if (const TextureHandle texture = options.Picture ? options.Picture() : TextureHandle{})
            {
                drawList->AddImageRounded(ToImTextureID(texture), pictureMin, pictureMax, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                    ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f)), theme::Scaled(look::TilePictureRadius));
            }
            else
            {
                const float side = std::round(picture * look::TileIconScale);
                const glm::vec2 center = (FromImVec2(pictureMin) + FromImVec2(pictureMax)) * 0.5f;
                Painter().Icon({ center - glm::vec2(side * 0.5f), center + glm::vec2(side * 0.5f) }, options.Icon, options.IconColor);
            }
        }

        const FontScope small(theme::FontSmall);
        const float padding = Pixels(look::TilePadding);

        DrawWrappedName(drawList, ImVec2(min.x + padding, pictureMax.y + Pixels(look::TileNameGap)), size.x - padding * 2.0f,
            Pixels(look::TileNameLine), part ? 1 : 2, options.Name, ToImU32(ink.Text));

        if (options.Arrow)
        {
            if (onArrow && ImGui::IsItemHovered())
            {
                drawList->AddCircleFilled(ImVec2(arrowMin.x + arrow * 0.5f, arrowMin.y + arrow * 0.5f), arrow * 0.5f,
                    ToImU32(options.Selected ? look::DropInto : look::TileArrowHover));
            }

            const Rect glyph{ { arrowMin.x + arrow * 0.25f, arrowMin.y + arrow * 0.25f }, { arrowMax.x - arrow * 0.25f, arrowMax.y - arrow * 0.25f } };
            Painter().Icon(glyph, *options.Arrow ? icons::kChevronLeft : icons::kChevronRight, ink.Text);
        }

        return result;
    }
}
