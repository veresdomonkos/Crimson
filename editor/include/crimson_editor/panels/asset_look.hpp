#pragma once
#include <crimson/renderer/resource_handles.hpp>

#include "crimson_editor/ui/painter.hpp"
#include "crimson_editor/ui/types.hpp"

namespace crimson::editor
{
    // An asset as its picture, a square centered in the box, or the icon of its type in its color where it has none
    void DrawAssetPicture(ui::Painter& painter, const ui::Rect& box, const char* icon, ui::Color color, TextureHandle picture);
}
