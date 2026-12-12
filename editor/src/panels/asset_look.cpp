#include "crimson_editor/panels/asset_look.hpp"

#include <algorithm>

#include <crimson/asset_manager/assets/material.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/asset_manager/assets/shader.hpp>
#include <crimson/asset_manager/assets/texture.hpp>

#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/icons.hpp"

namespace crimson::editor
{
    ui::Color AssetColor(AssetType type)
    {
        if (type.Is<Material>()) return ui::theme::AssetMaterial;
        if (type.Is<Mesh>())     return ui::theme::AssetMesh;
        if (type.Is<Shader>())   return ui::theme::AssetShader;
        if (type.Is<Texture>())  return ui::theme::AssetTexture;
        if (type.Is<Scene>())    return ui::theme::AssetScene;

        return ui::theme::AssetOther;
    }

    const char* AssetIcon(AssetType type)
    {
        if (type.Is<Mesh>())     return ui::icons::kMesh;
        if (type.Is<Material>()) return ui::icons::kMaterial;
        if (type.Is<Shader>())   return ui::icons::kShader;
        if (type.Is<Texture>())  return ui::icons::kTexture;
        if (type.Is<Scene>())    return ui::icons::kScene;

        return ui::icons::kFile;
    }

    void DrawAssetPicture(ui::Painter& painter, const ui::Rect& icon, AssetType type, TextureHandle picture)
    {
        if (!picture)
        {
            painter.Icon(icon, AssetIcon(type), AssetColor(type));
            return;
        }

        const glm::vec2 size = icon.Size();
        const float side = std::min(size.x, size.y);
        const glm::vec2 center = icon.Center();

        painter.Image(picture, ui::Rect{ center - glm::vec2(side * 0.5f), center + glm::vec2(side * 0.5f) });
    }
}
