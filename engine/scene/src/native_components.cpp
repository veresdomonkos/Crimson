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

        // Of a collider's shape, as a flat one has no inside to push out of
        constexpr float kMinShapeSize = 0.001f;
        constexpr float kMaxShapeSize = 100000.0f;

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
            .Field("name", &NameComponent::Name);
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
            .Field("position", &TransformComponent::Position).Speed(0.05f)
            .Field("rotation", &TransformComponent::Rotation).Speed(0.5f)
            .Field("scale", &TransformComponent::Scale).Uniform();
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
            .Field("type", &LightComponent::Type)
            .Field("color", &LightComponent::Color)
            .Field("intensity", &LightComponent::Intensity).Range(0.0f, 1000.0f)
            .Field("range", &LightComponent::Range).Range(0.01f, 10000.0f).Speed(0.05f).VisibleIf(hasRange)
            .Field("outerCone", &LightComponent::OuterConeDegrees).Range(1.0f, 89.0f).Speed(0.25f).VisibleIf(isSpot)
            .Field("innerCone", &LightComponent::InnerConeDegrees).Range(0.0f, 89.0f).Speed(0.25f).VisibleIf(isSpot)
            .Field("castsShadow", &LightComponent::CastsShadow).Label("Cast Shadows")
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
            .Field("projection", &CameraComponent::Projection)
            .Field("fov", &CameraComponent::FieldOfViewDegrees).Label("Field of View").Range(1.0f, 179.0f).Speed(0.25f).VisibleIf(isPerspective)
            .Field("orthographicSize", &CameraComponent::OrthographicSize).Label("Size").Range(0.001f, 100000.0f).Speed(0.05f).VisibleIf(isOrthographic)
            .Field("near", &CameraComponent::NearClip).Label("Near Clip").Range(0.001f, 10000.0f).Speed(0.01f)
            .Field("far", &CameraComponent::FarClip).Label("Far Clip").Range(0.01f, 100000.0f).Speed(1.0f)
            .Constrain([](CameraComponent& camera) { camera.FarClip = std::max(camera.FarClip, camera.NearClip + kMinClipGap); })
            .Preset("", "Camera", [](CameraComponent&, const AssetDatabase&) {});
    }

    void Describe(ComponentBuilder<MeshRendererComponent>& renderer)
    {
        renderer.Named("meshRenderer", "Mesh Renderer")
            .Icon("box")
            .Description("Draws a mesh with its materials")
            .Field("mesh", &MeshRendererComponent::MeshAsset).SpawnsFrom()
            .Field("materials", &MeshRendererComponent::MaterialAssets).DropTarget()
            .Field("castsShadows", &MeshRendererComponent::CastsShadows).Label("Cast Shadows");

        for (const BuiltInMesh& mesh : kBuiltInMeshes)
        {
            renderer.Preset("3D Object", mesh.Name, [path = mesh.Path](MeshRendererComponent& component, const AssetDatabase& assets)
            {
                component.MeshAsset = assets.Find<Mesh>(path);
            });
        }
    }

    void Describe(ComponentBuilder<ColliderComponent>& collider)
    {
        const auto isBox = [](const ColliderComponent& collider) { return collider.Shape == ColliderShape::Box; };
        const auto isCapsule = [](const ColliderComponent& collider) { return collider.Shape == ColliderShape::Capsule; };
        const auto isRound = [](const ColliderComponent& collider) { return collider.Shape == ColliderShape::Sphere || collider.Shape == ColliderShape::Capsule; };
        const auto isMesh = [](const ColliderComponent& collider) { return collider.Shape == ColliderShape::Mesh; };
        const auto isNoMesh = [](const ColliderComponent& collider) { return collider.Shape != ColliderShape::Mesh; };

        collider.Named("collider", "Collider")
            .Icon("box-select")
            .Description("The shape other things bump into")
            .Field("shape", &ColliderComponent::Shape)
            .Field("size", &ColliderComponent::Size).Speed(0.01f).VisibleIf(isBox)
            .Field("radius", &ColliderComponent::Radius).Range(kMinShapeSize, kMaxShapeSize).Speed(0.01f).VisibleIf(isRound)
            .Field("height", &ColliderComponent::Height).Range(kMinShapeSize, kMaxShapeSize).Speed(0.01f).VisibleIf(isCapsule)
            .Field("mesh", &ColliderComponent::Mesh).VisibleIf(isMesh)
            .Field("center", &ColliderComponent::Center).Speed(0.01f).VisibleIf(isNoMesh)
            .Field("material", &ColliderComponent::Material)
            .Field("layer", &ColliderComponent::Layer)
            .Constrain([](ColliderComponent& collider)
            {
                collider.Size = glm::max(collider.Size, glm::vec3(kMinShapeSize));

                if (collider.Shape == ColliderShape::Capsule)
                    collider.Height = std::max(collider.Height, 2.0f * collider.Radius);
            })
            .Preset("Physics", "Box Collider", [](ColliderComponent& collider, const AssetDatabase&) { collider.Shape = ColliderShape::Box; })
            .Preset("Physics", "Sphere Collider", [](ColliderComponent& collider, const AssetDatabase&) { collider.Shape = ColliderShape::Sphere; })
            .Preset("Physics", "Capsule Collider", [](ColliderComponent& collider, const AssetDatabase&) { collider.Shape = ColliderShape::Capsule; })
            .Preset("Physics", "Mesh Collider", [](ColliderComponent& collider, const AssetDatabase&) { collider.Shape = ColliderShape::Mesh; });
    }

    glm::vec3 CenterOf(const ColliderComponent& collider)
    {
        return collider.Shape == ColliderShape::Mesh ? glm::vec3(0.0f) : collider.Center;
    }

    ColliderDimensions DimensionsOf(const ColliderComponent& collider, const glm::vec3& scale)
    {
        const glm::vec3 size = glm::abs(scale);
        ColliderDimensions dimensions;

        switch (collider.Shape)
        {
            case ColliderShape::Box:
                dimensions.HalfExtents = 0.5f * collider.Size * size;
                break;
            case ColliderShape::Sphere:
                dimensions.Radius = collider.Radius * std::max({ size.x, size.y, size.z });
                break;
            case ColliderShape::Capsule:
                dimensions.Radius = collider.Radius * std::max(size.x, size.z);
                // Which is a sphere without a cylinder (CapsuleShapeSettings::Create)
                dimensions.HalfCylinder = std::max(0.5f * collider.Height * size.y - dimensions.Radius, 0.0f);
                break;
            case ColliderShape::Mesh:
                break;
        }

        return dimensions;
    }

    void Describe(ComponentBuilder<RigidBodyComponent>& body)
    {
        const auto isMovedByPhysics = [](const RigidBodyComponent& body) { return !body.Kinematic; };

        body.Named("rigidBody", "Rigid Body")
            .Icon("weight")
            .Description("Falls, gets pushed and rolls")
            .Field("mass", &RigidBodyComponent::Mass).Label("Mass (kg)").Range(0.001f, 1000000.0f).Speed(0.1f).VisibleIf(isMovedByPhysics)
            .Field("kinematic", &RigidBodyComponent::Kinematic).Tooltip("Moved by the game in the fixed stages and not by physics, and pushes what is in its way")
            .Field("fast", &RigidBodyComponent::Fast).Tooltip("Keeps something small and fast, like a bullet, from passing through thin walls. It costs more, so leave it off for the rest.").VisibleIf(isMovedByPhysics);
    }
}
