#pragma once
#include <string_view>

#include <glm/vec2.hpp>

#include <crimson/renderer/resource_handles.hpp>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    // Draws shapes and text on the window being drawn, in screen space, over what the items drew before
    class Painter
    {
    public:
        Painter();

        // A name centered in the width, shortened with "..." if it is wider. The tooltip has the whole name. A size of 0 is
        // the current one.
        void ClippedText(glm::vec2 position, float width, std::string_view text, Color color, float size = 0.0f);

        // An icon as big as fits in the rect, centered by what it draws rather than by its place in the font, which leaves
        // room around icons that isn't the same on every side
        void Icon(const Rect& rect, std::string_view icon, Color color);

        void Image(TextureHandle texture, const Rect& rect);

        // A thin dashed line around the rect, along corners of that radius: a circle where the radius is half a square's side
        void DashedFrame(const Rect& rect, Color color, float rounding);

        // A picture as a square centered in the rect, or the icon in its color where there is none
        void Picture(const Rect& rect, TextureHandle picture, std::string_view icon, Color iconColor);
    private:
        void* m_list;
    };

    // What is drawn by the painter while it lives is cut off at the rect
    class ClipScope
    {
    public:
        explicit ClipScope(const Rect& rect);
        ~ClipScope();

        ClipScope(const ClipScope&) = delete;
        ClipScope& operator=(const ClipScope&) = delete;
    };
}
