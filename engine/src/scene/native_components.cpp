#include <algorithm>
#include <string>

#include "crimson/asset_manager/asset_loader.hpp"
#include "crimson/asset_manager/importers/material_asset.hpp"
#include "crimson/scene/component_builder.hpp"

namespace crimson
{
    namespace
    {
        // The smallest distance the far clip keeps beyond the near one
        constexpr float kMinClipGap = 0.01f;

        // One item per slot of the renderer's mesh, named after the slot, whose empty entry draws the default material.
        // Without a mesh, one per entry it holds.
        std::vector<AssetListItem> MaterialSlots(const MeshRendererComponent& renderer, AssetLoader& assets)
        {
            std::vector<AssetListItem> items;

            if (const Mesh* mesh = assets.Get(renderer.MeshAsset))
            {
                for (const std::string& slot : mesh->MaterialSlots)
                    items.push_back({ slot, engine_materials::Default(assets.Database()) });
            }
            else
            {
                for (size_t index = 0; index < renderer.MaterialAssets.size(); ++index)
                    items.push_back({ "Material " + std::to_string(index), engine_materials::Default(assets.Database()) });
            }

            return items;
        }

        // Gives each slot of a newly assigned mesh the material its import made for it, replacing what was picked. A slot
        // whose companion is gone stays empty. With no mesh, or one that doesn't load, the list is left as it is, so a
        // mistaken clear loses nothing.
        void MeshDefaults(MeshRendererComponent& renderer, AssetLoader& assets)
        {
            const Mesh* mesh = assets.Get(renderer.MeshAsset);
            if (!mesh)
                return;

            const AssetInfo* info = assets.Database().GetInfo(renderer.MeshAsset);
            renderer.MaterialAssets.assign(mesh->MaterialSlots.size(), {});

            for (size_t slot = 0; slot < mesh->MaterialSlots.size(); ++slot)
            {
                // One that was deleted is still recorded, and still a typed id for a reference to keep, but isn't there to use
                const AssetID companion = info->Companion(mesh->MaterialSlots[slot]);
                if (assets.Database().GetInfo(companion))
                    renderer.MaterialAssets[slot] = assets.Database().As<MaterialAsset>(companion);
            }
        }

        // The engine's built-in meshes, in engine/resources/meshes
        struct BuiltInMesh
        {
            const char* Name;
            const char* Path;
        };

        constexpr BuiltInMesh kBuiltInMeshes[] = {
            { "Cube",     "engine/meshes/SM_Cube.obj" },
            { "Sphere",   "engine/meshes/SM_Sphere.obj" },
            { "Cylinder", "engine/meshes/SM_Cylinder.obj" },
            { "Capsule",  "engine/meshes/SM_Capsule.obj" },
            { "Plane",    "engine/meshes/SM_Plane.obj" },
            { "Quad",     "engine/meshes/SM_Quad.obj" },
        };
    }

    void RegisterNativeComponents(ComponentRegistry& registry)
    {
        registry.Register<TransformComponent>("transform", "Transform")
            .PartOfNode()
            .Icon("move-3d")
            .Field("position", "Position", &TransformComponent::Position, { .Speed = 0.05f })
            .Field("rotation", "Rotation", &TransformComponent::RotationDegrees, { .Speed = 0.5f })
            .Field("scale", "Scale", &TransformComponent::Scale, { .UniformToggle = true });

        const auto hasRange = [](const LightComponent& light) { return light.Type != LightType::Directional; };
        const auto isSpot = [](const LightComponent& light) { return light.Type == LightType::Spot; };

        registry.Register<LightComponent>("light", "Light")
            .Icon([](const LightComponent& light) -> std::string_view
            {
                switch (light.Type)
                {
                    case LightType::Directional: return "sun";
                    case LightType::Point:       return "lightbulb";
                    case LightType::Spot:        return "cone";
                }

                return {};
            })
            .Enum("type", "Type", &LightComponent::Type, { { "directional", "Directional" }, { "point", "Point" }, { "spot", "Spot" } })
            .Color("color", "Color", &LightComponent::Color)
            .Field("intensity", "Intensity", &LightComponent::Intensity, { .Range = std::pair(0.0f, 1000.0f) })
            .Field("range", "Range", &LightComponent::Range, { .Range = std::pair(0.01f, 10000.0f), .Speed = 0.05f, .VisibleIf = hasRange })
            .Field("outerCone", "Outer Cone", &LightComponent::OuterConeDegrees, { .Range = std::pair(1.0f, 89.0f), .Speed = 0.25f, .VisibleIf = isSpot })
            .Field("innerCone", "Inner Cone", &LightComponent::InnerConeDegrees, { .Range = std::pair(0.0f, 89.0f), .Speed = 0.25f, .VisibleIf = isSpot })
            .Field("castsShadow", "Casts Shadow", &LightComponent::CastsShadow)
            .Constrain([](LightComponent& light) { light.InnerConeDegrees = std::min(light.InnerConeDegrees, light.OuterConeDegrees); })
            .Preset("Light", "Directional", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Directional; })
            .Preset("Light", "Point", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Point; })
            .Preset("Light", "Spot", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Spot; });

        const auto isPerspective = [](const CameraComponent& camera) { return camera.Projection == CameraProjection::Perspective; };
        const auto isOrthographic = [](const CameraComponent& camera) { return camera.Projection == CameraProjection::Orthographic; };

        registry.Register<CameraComponent>("camera", "Camera")
            .Icon("video")
            .Enum("projection", "Projection", &CameraComponent::Projection, { { "perspective", "Perspective" }, { "orthographic", "Orthographic" } })
            .Field("fov", "Field of View", &CameraComponent::FieldOfViewDegrees, { .Range = std::pair(1.0f, 179.0f), .Speed = 0.25f, .VisibleIf = isPerspective })
            .Field("orthographicSize", "Size", &CameraComponent::OrthographicSize, { .Range = std::pair(0.001f, 100000.0f), .Speed = 0.05f, .VisibleIf = isOrthographic })
            .Field("near", "Near Clip", &CameraComponent::NearClip, { .Range = std::pair(0.001f, 10000.0f), .Speed = 0.01f })
            .Field("far", "Far Clip", &CameraComponent::FarClip, { .Range = std::pair(0.01f, 100000.0f), .Speed = 1.0f })
            .Constrain([](CameraComponent& camera) { camera.FarClip = std::max(camera.FarClip, camera.NearClip + kMinClipGap); })
            .Preset("Camera", "Camera", [](CameraComponent&, const AssetDatabase&) {});

        auto meshRenderer = registry.Register<MeshRendererComponent>("meshRenderer", "Mesh Renderer");
        meshRenderer.Icon("box")
            .Asset("mesh", "Mesh", &MeshRendererComponent::MeshAsset, { .SpawnsFrom = true, .Assigned = MeshDefaults })
            .AssetList("materials", "Materials", &MeshRendererComponent::MaterialAssets, { .Items = MaterialSlots, .DropTarget = true })
            .Field("castsShadows", "Casts Shadows", &MeshRendererComponent::CastsShadows);

        for (const BuiltInMesh& mesh : kBuiltInMeshes)
        {
            meshRenderer.Preset("3D Object", mesh.Name, [path = mesh.Path](MeshRendererComponent& renderer, const AssetDatabase& assets)
            {
                renderer.MeshAsset = assets.Find<MeshAsset>(path);
            });
        }
    }
}
