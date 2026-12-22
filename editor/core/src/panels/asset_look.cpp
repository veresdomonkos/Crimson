#include "crimson/editor/panels/asset_look.hpp"

#include <algorithm>

#include <crimson/types/type_registry.hpp>

#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"

namespace crimson::editor
{
    ui::Color AssetColor(const TypeRegistry& types, const TypeInfo* type)
    {
        const TypeInfo* registration = types.Listed(type);

        if (const auto color = registration ? EditorHintsOf(*registration).Color : std::nullopt)
            return { color->x, color->y, color->z, 1.0f };

        return ui::theme::AssetOther;
    }

    const char* AssetIcon(const TypeRegistry& types, const TypeInfo* type)
    {
        const TypeInfo* registration = types.Listed(type);
        const char* icon = registration ? TypeIcon(*registration) : nullptr;

        return icon ? icon : ui::icons::kFile;
    }

    void DrawAssetPicture(ui::Painter& painter, const ui::Rect& icon, const TypeRegistry& types, const TypeInfo* type, TextureHandle picture)
    {
        if (!picture)
        {
            painter.Icon(icon, AssetIcon(types, type), AssetColor(types, type));
            return;
        }

        const glm::vec2 size = icon.Size();
        const float side = std::min(size.x, size.y);
        const glm::vec2 center = icon.Center();

        painter.Image(picture, ui::Rect{ center - glm::vec2(side * 0.5f), center + glm::vec2(side * 0.5f) });
    }
}
