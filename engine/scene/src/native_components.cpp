#include <algorithm>
#include <string_view>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/reflection/type_builder.hpp"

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

    void Describe(ComponentBuilder<NameComponent>& name)
    {
        // Not "name", which is the key of its field in a node
        name.Named("entityName", "Name")
            .InlineInFile()
            .NotAddable()
            .InHeader(HeaderSlot::Title)
            .Export("name", &NameComponent::Name);
    }

    void Describe(ComponentBuilder<InactiveComponent>& inactive)
    {
        // Not "active", which is the key of its flag in a node
        inactive.Named("entityInactive", "Inactive")
            .InlineFlag("active", false)
            .NotAddable()
            .InHeader(HeaderSlot::Toggle);
    }

    void Describe(ComponentBuilder<TransformComponent>& transform)
    {
        transform.Named("transform", "Transform")
            .InlineInFile()
            .NotAddable()
            .Icon("move-3d")
            .Export("position", &TransformComponent::Position).Speed(0.05f)
            .Export("rotation", &TransformComponent::Rotation).Speed(0.5f)
            .Export("scale", &TransformComponent::Scale).Uniform();
    }

    void Describe(ComponentBuilder<LightComponent>& light)
    {
        const auto hasRange = [](const LightComponent& light) { return light.Type != LightType::Directional; };
        const auto isSpot = [](const LightComponent& light) { return light.Type == LightType::Spot; };

        light.Named("light", "Light")
            .Description("A sun, a lamp or a spot")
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
            .Export("type", &LightComponent::Type)
            .Export("color", &LightComponent::Color)
            .Export("intensity", &LightComponent::Intensity).Range(0.0f, 1000.0f)
            .Export("range", &LightComponent::Range).Range(0.01f, 10000.0f).Speed(0.05f).VisibleIf(hasRange)
            .Export("outerCone", &LightComponent::OuterConeDegrees).Range(1.0f, 89.0f).Speed(0.25f).VisibleIf(isSpot)
            .Export("innerCone", &LightComponent::InnerConeDegrees).Range(0.0f, 89.0f).Speed(0.25f).VisibleIf(isSpot)
            .Export("castsShadow", &LightComponent::CastsShadow).Label("Cast Shadows")
            .Constrain([](LightComponent& light) { light.InnerConeDegrees = std::min(light.InnerConeDegrees, light.OuterConeDegrees); })
            .Preset("Light", "Directional", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Directional; })
            .Preset("Light", "Point", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Point; })
            .Preset("Light", "Spot", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Spot; });
    }

    void Describe(ComponentBuilder<CameraComponent>& camera)
    {
        const auto isPerspective = [](const CameraComponent& camera) { return camera.Projection == CameraProjection::Perspective; };
        const auto isOrthographic = [](const CameraComponent& camera) { return camera.Projection == CameraProjection::Orthographic; };

        camera.Named("camera", "Camera")
            .Icon("video")
            .Description("What the player sees through")
            .Export("projection", &CameraComponent::Projection)
            .Export("fov", &CameraComponent::FieldOfViewDegrees).Label("Field of View").Range(1.0f, 179.0f).Speed(0.25f).VisibleIf(isPerspective)
            .Export("orthographicSize", &CameraComponent::OrthographicSize).Label("Size").Range(0.001f, 100000.0f).Speed(0.05f).VisibleIf(isOrthographic)
            .Export("near", &CameraComponent::NearClip).Label("Near Clip").Range(0.001f, 10000.0f).Speed(0.01f)
            .Export("far", &CameraComponent::FarClip).Label("Far Clip").Range(0.01f, 100000.0f).Speed(1.0f)
            .Constrain([](CameraComponent& camera) { camera.FarClip = std::max(camera.FarClip, camera.NearClip + kMinClipGap); })
            .Preset("", "Camera", [](CameraComponent&, const AssetDatabase&) {});
    }

    void Describe(ComponentBuilder<MeshRendererComponent>& renderer)
    {
        renderer.Named("meshRenderer", "Mesh Renderer")
            .Icon("box")
            .Description("Draws a mesh with its materials")
            .Export("mesh", &MeshRendererComponent::MeshAsset).SpawnsFrom()
            .Export("materials", &MeshRendererComponent::MaterialAssets).DropTarget()
            .Export("castsShadows", &MeshRendererComponent::CastsShadows).Label("Cast Shadows");

        for (const BuiltInMesh& mesh : kBuiltInMeshes)
        {
            renderer.Preset("3D Object", mesh.Name, [path = mesh.Path](MeshRendererComponent& component, const AssetDatabase& assets)
            {
                component.MeshAsset = assets.Find<Mesh>(path);
            });
        }
    }
}
