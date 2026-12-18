#include "crimson/editor/panels/asset_look.hpp"

#include <algorithm>

#include <crimson/types/type_registry.hpp>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"

namespace crimson::editor
{
    ui::Color AssetColor(const TypeRegistry& types, AssetType type)
    {
        const TypeRegistration* registration = types.Find(type);

        if (registration && registration->Color)
            return { registration->Color->x, registration->Color->y, registration->Color->z, 1.0f };

        return ui::theme::AssetOther;
    }

    const char* AssetIcon(const TypeRegistry& types, AssetType type)
    {
        const TypeRegistration* registration = types.Find(type);
        const char* icon = registration && registration->Icon ? ui::icons::Named(registration->Icon(nullptr)) : nullptr;

        return icon ? icon : ui::icons::kFile;
    }

    void DrawAssetPicture(ui::Painter& painter, const ui::Rect& icon, const TypeRegistry& types, AssetType type, TextureHandle picture)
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
