#include <algorithm>
#include <string_view>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    namespace
    {
        // The smallest distance the far clip keeps beyond the near one
        constexpr float kMinClipGap = 0.01f;

        // The engine's built-in meshes, in engine/assets/resources/meshes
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

    void TypeDescription<NameComponent>::Describe(TypeBuilder<NameComponent>& type)
    {
        type.Facet<ComponentBuilder<NameComponent>>()
            .InlineInFile()
            .NotAddable()
            .InHeader(HeaderSlot::Title)
            .Field("name", "Name", &NameComponent::Name);
    }

    void TypeDescription<InactiveComponent>::Describe(TypeBuilder<InactiveComponent>& type)
    {
        type.Facet<ComponentBuilder<InactiveComponent>>()
            .InlineFlag("active", false)
            .NotAddable()
            .InHeader(HeaderSlot::Toggle);
    }

    void TypeDescription<TransformComponent>::Describe(TypeBuilder<TransformComponent>& type)
    {
        type.Facet<ComponentBuilder<TransformComponent>>()
            .PartOfNode()
            .Icon("move-3d")
            .Field("position", "Position", &TransformComponent::Position, { .Speed = 0.05f })
            .Field("rotation", "Rotation", &TransformComponent::RotationDegrees, { .Speed = 0.5f })
            .Field("scale", "Scale", &TransformComponent::Scale, { .Uniform = true });
    }

    void TypeDescription<LightComponent>::Describe(TypeBuilder<LightComponent>& type)
    {
        const auto hasRange = [](const LightComponent& light) { return light.Type != LightType::Directional; };
        const auto isSpot = [](const LightComponent& light) { return light.Type == LightType::Spot; };

        type.Facet<ComponentBuilder<LightComponent>>()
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
            .Field("type", "Type", &LightComponent::Type)
            .Field("color", "Color", &LightComponent::Color)
            .Field("intensity", "Intensity", &LightComponent::Intensity, { .Range = std::pair(0.0f, 1000.0f) })
            .Field("range", "Range", &LightComponent::Range, { .Range = std::pair(0.01f, 10000.0f), .Speed = 0.05f }).VisibleIf(hasRange)
            .Field("outerCone", "Outer Cone", &LightComponent::OuterConeDegrees, { .Range = std::pair(1.0f, 89.0f), .Speed = 0.25f }).VisibleIf(isSpot)
            .Field("innerCone", "Inner Cone", &LightComponent::InnerConeDegrees, { .Range = std::pair(0.0f, 89.0f), .Speed = 0.25f }).VisibleIf(isSpot)
            .Field("castsShadow", "Casts Shadow", &LightComponent::CastsShadow)
            .Constrain([](LightComponent& light) { light.InnerConeDegrees = std::min(light.InnerConeDegrees, light.OuterConeDegrees); })
            .Preset("Light", "Directional", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Directional; })
            .Preset("Light", "Point", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Point; })
            .Preset("Light", "Spot", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Spot; });
    }

    void TypeDescription<CameraComponent>::Describe(TypeBuilder<CameraComponent>& type)
    {
        const auto isPerspective = [](const CameraComponent& camera) { return camera.Projection == CameraProjection::Perspective; };
        const auto isOrthographic = [](const CameraComponent& camera) { return camera.Projection == CameraProjection::Orthographic; };

        type.Facet<ComponentBuilder<CameraComponent>>()
            .Icon("video")
            .Field("projection", "Projection", &CameraComponent::Projection)
            .Field("fov", "Field of View", &CameraComponent::FieldOfViewDegrees, { .Range = std::pair(1.0f, 179.0f), .Speed = 0.25f }).VisibleIf(isPerspective)
            .Field("orthographicSize", "Size", &CameraComponent::OrthographicSize, { .Range = std::pair(0.001f, 100000.0f), .Speed = 0.05f }).VisibleIf(isOrthographic)
            .Field("near", "Near Clip", &CameraComponent::NearClip, { .Range = std::pair(0.001f, 10000.0f), .Speed = 0.01f })
            .Field("far", "Far Clip", &CameraComponent::FarClip, { .Range = std::pair(0.01f, 100000.0f), .Speed = 1.0f })
            .Constrain([](CameraComponent& camera) { camera.FarClip = std::max(camera.FarClip, camera.NearClip + kMinClipGap); })
            .Preset("Camera", "Camera", [](CameraComponent&, const AssetDatabase&) {});
    }

    void TypeDescription<MeshRendererComponent>::Describe(TypeBuilder<MeshRendererComponent>& type)
    {
        auto meshRenderer = type.Facet<ComponentBuilder<MeshRendererComponent>>();
        meshRenderer.Icon("box")
            .Field("mesh", "Mesh", &MeshRendererComponent::MeshAsset).SpawnsFrom()
            .Field("materials", "Materials", &MeshRendererComponent::MaterialAssets).DropTarget()
            .Field("castsShadows", "Casts Shadows", &MeshRendererComponent::CastsShadows);

        for (const BuiltInMesh& mesh : kBuiltInMeshes)
        {
            meshRenderer.Preset("3D Object", mesh.Name, [path = mesh.Path](MeshRendererComponent& renderer, const AssetDatabase& assets)
            {
                renderer.MeshAsset = assets.Find<Mesh>(path);
            });
        }
    }
}
