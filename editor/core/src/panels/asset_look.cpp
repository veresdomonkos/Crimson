#include "crimson/editor/panels/asset_look.hpp"

#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/assets/physics_material.hpp>
#include <crimson/assets/shader.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/types/type_registry.hpp>

#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/panels/kind_look.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"

namespace crimson::editor
{
    // The kind's color, and the one a type of the project registered for itself
    ui::Color AssetColor(const TypeRegistry& types, const TypeInfo* type)
    {
        if (type == &TypeOf<SceneAsset>())
            return LookOf(EntityKind::Scene).Color;
        if (type == &TypeOf<Mesh>() || type == &TypeOf<Texture>())
            return ui::theme::KindMesh;
        if (type == &TypeOf<Material>())
            return ui::theme::KindMaterial;
        if (type == &TypeOf<Shader>())
            return ui::theme::KindCamera; // violet, as the mockup draws shaders
        if (type == &TypeOf<PhysicsMaterial>())
            return LookOf(EntityKind::Physics).Color;

        const TypeInfo* registration = types.Listed(type);

        if (const auto color = registration ? registration->Hints.Color : std::nullopt)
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
        painter.Picture(icon, picture, AssetIcon(types, type), AssetColor(types, type));
    }
}
