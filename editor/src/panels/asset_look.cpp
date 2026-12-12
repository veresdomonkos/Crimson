#include "crimson_editor/panels/asset_look.hpp"

#include <algorithm>

namespace crimson::editor
{
    void DrawAssetPicture(ui::Painter& painter, const ui::Rect& box, const char* icon, ui::Color color, TextureHandle picture)
    {
        if (!picture)
        {
            painter.Icon(box, icon, color);
            return;
        }

        const glm::vec2 size = box.Size();
        const float side = std::min(size.x, size.y);
        const glm::vec2 center = box.Center();

        painter.Image(picture, ui::Rect{ center - glm::vec2(side * 0.5f), center + glm::vec2(side * 0.5f) });
    }
}
