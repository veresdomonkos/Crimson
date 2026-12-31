#include "crimson/physics/physics_components.hpp"

#include <algorithm>

#include "crimson/assets/asset_database.hpp"

namespace crimson
{
    // Of a collider's shape, as a flat one has no inside to push out of
    constexpr float kMinShapeSize = 0.001f;
    constexpr float kMaxShapeSize = 100000.0f;

    void Describe(TypeBuilder<CollisionShape>& shape)
    {
        const auto isBox = [](const CollisionShape& shape) { return shape.Type == ColliderShape::Box; };
        const auto isCapsule = [](const CollisionShape& shape) { return shape.Type == ColliderShape::Capsule; };
        const auto isRound = [](const CollisionShape& shape) { return shape.Type == ColliderShape::Sphere || shape.Type == ColliderShape::Capsule; };
        const auto isMesh = [](const CollisionShape& shape) { return shape.Type == ColliderShape::Mesh; };
        const auto isNoMesh = [](const CollisionShape& shape) { return shape.Type != ColliderShape::Mesh; };

        shape.Named("Collision Shape");
        shape.Export("type", &CollisionShape::Type).Label("Shape")
            .Export("size", &CollisionShape::Size).Speed(0.01f).VisibleIf(isBox)
            .Export("radius", &CollisionShape::Radius).Range(kMinShapeSize, kMaxShapeSize).Speed(0.01f).VisibleIf(isRound)
            .Export("height", &CollisionShape::Height).Range(kMinShapeSize, kMaxShapeSize).Speed(0.01f).VisibleIf(isCapsule)
            .Export("mesh", &CollisionShape::Mesh).VisibleIf(isMesh)
            .Export("center", &CollisionShape::Center).Speed(0.01f).VisibleIf(isNoMesh);
    }

    static void ConstrainShape(CollisionShape& shape)
    {
        shape.Size = glm::max(shape.Size, glm::vec3(kMinShapeSize));

        if (shape.Type == ColliderShape::Capsule)
            shape.Height = std::max(shape.Height, 2.0f * shape.Radius);
    }

    void Describe(ComponentBuilder<ColliderComponent>& collider)
    {
        collider.Named("collider", "Collider")
            .Icon("box-select")
            .Description("The shape other things bump into");

        collider
            .Export("shape", &ColliderComponent::Shape).Inline()
            .Export("material", &ColliderComponent::Material)
            .Export("layer", &ColliderComponent::Layer)
            .Constrain([](ColliderComponent& collider) { ConstrainShape(collider.Shape); })
            .Preset("Physics", "Box Collider", [](ColliderComponent& collider, const AssetDatabase&) { collider.Shape.Type = ColliderShape::Box; })
            .Preset("Physics", "Sphere Collider", [](ColliderComponent& collider, const AssetDatabase&) { collider.Shape.Type = ColliderShape::Sphere; })
            .Preset("Physics", "Capsule Collider", [](ColliderComponent& collider, const AssetDatabase&) { collider.Shape.Type = ColliderShape::Capsule; })
            .Preset("Physics", "Mesh Collider", [](ColliderComponent& collider, const AssetDatabase&) { collider.Shape.Type = ColliderShape::Mesh; });
    }

    void Describe(ComponentBuilder<TriggerComponent>& trigger)
    {
        trigger.Named("trigger", "Trigger")
            .Icon("scan")
            .Description("A zone that tells what enters and leaves it");

        trigger
            .Export("shape", &TriggerComponent::Shape).Inline()
            .Export("layer", &TriggerComponent::Layer)
            .Constrain([](TriggerComponent& trigger) { ConstrainShape(trigger.Shape); })
            .Preset("Physics", "Box Trigger", [](TriggerComponent& trigger, const AssetDatabase&) { trigger.Shape.Type = ColliderShape::Box; })
            .Preset("Physics", "Sphere Trigger", [](TriggerComponent& trigger, const AssetDatabase&) { trigger.Shape.Type = ColliderShape::Sphere; })
            .Preset("Physics", "Capsule Trigger", [](TriggerComponent& trigger, const AssetDatabase&) { trigger.Shape.Type = ColliderShape::Capsule; })
            .Preset("Physics", "Mesh Trigger", [](TriggerComponent& trigger, const AssetDatabase&) { trigger.Shape.Type = ColliderShape::Mesh; });
    }

    glm::vec3 CenterOf(const CollisionShape& shape)
    {
        return shape.Type == ColliderShape::Mesh ? glm::vec3(0.0f) : shape.Center;
    }

    ColliderDimensions DimensionsOf(const CollisionShape& shape, const glm::vec3& scale)
    {
        const glm::vec3 size = glm::abs(scale);
        ColliderDimensions dimensions;

        switch (shape.Type)
        {
            case ColliderShape::Box:
                dimensions.HalfExtents = 0.5f * shape.Size * size;
                break;
            case ColliderShape::Sphere:
                dimensions.Radius = shape.Radius * std::max({ size.x, size.y, size.z });
                break;
            case ColliderShape::Capsule:
                dimensions.Radius = shape.Radius * std::max(size.x, size.z);
                // Which is a sphere without a cylinder (CapsuleShapeSettings::Create)
                dimensions.HalfCylinder = std::max(0.5f * shape.Height * size.y - dimensions.Radius, 0.0f);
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
            .Export("mass", &RigidBodyComponent::Mass).Label("Mass (kg)").Range(0.001f, 1000000.0f).Speed(0.1f).VisibleIf(isMovedByPhysics)
            .Export("kinematic", &RigidBodyComponent::Kinematic).Tooltip("Moved by the game before each step and not by physics, and pushes what is in its way")
            .Export("fast", &RigidBodyComponent::Fast).Tooltip("Keeps something small and fast, like a bullet, from passing through thin walls. It costs more, so leave it off for the rest.").VisibleIf(isMovedByPhysics);
    }
}
