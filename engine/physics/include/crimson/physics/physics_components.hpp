#pragma once
#include <array>

#include <glm/glm.hpp>

#include "crimson/assets/mesh.hpp"
#include "crimson/core/enum_names.hpp"
#include "crimson/physics/physics_material.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/project/physics_settings.hpp"
#include "crimson/reflection/collision_layer_id.hpp"
#include "crimson/reflection/type_builder.hpp"

namespace crimson
{
    enum class ColliderShape { Box, Sphere, Capsule, Mesh };

    template <>
    struct EnumNames<ColliderShape>
    {
        static constexpr std::array Values = {
            EnumName{ "box", "Box" }, EnumName{ "sphere", "Sphere" }, EnumName{ "capsule", "Capsule" }, EnumName{ "mesh", "Mesh" }
        };
    };

    // What a collider's shape is, which others share. It scales with the entity, where a sphere takes the largest axis.
    struct CollisionShape
    {
        ColliderShape Type = ColliderShape::Box;
        glm::vec3 Size{1.0f};
        float Radius = 0.5f;
        float Height = 2.0f; // of a whole capsule, which stands along Y
        MeshID Mesh;         // exact without a rigid body that moves by physics, and else its convex hull
        glm::vec3 Center{0.0f}; // use CenterOf, as a mesh has none

        bool operator==(const CollisionShape&) const = default;
    };

    void Describe(TypeBuilder<CollisionShape>& shape);

    // A shape that others can't pass through. It is a part of the nearest rigid body, on its own entity or above it, and stands
    // still without one. Several shapes are several entities.
    struct ColliderComponent
    {
        CollisionShape Shape;
        PhysicsMaterialID Material;
        CollisionLayerID Layer = default_layers::kDefault;

        bool operator==(const ColliderComponent&) const = default;
    };

    void Describe(ComponentBuilder<ColliderComponent>& collider);

    // A zone that says what enters and leaves it (Trigger events), and blocks nothing. It is a part of the nearest rigid body, on
    // its own entity or above it, and stands still without one. A mesh is its convex hull, so that it has an inside.
    struct TriggerComponent
    {
        CollisionShape Shape;
        CollisionLayerID Layer = default_layers::kDefault;

        bool operator==(const TriggerComponent&) const = default;
    };

    void Describe(ComponentBuilder<TriggerComponent>& trigger);

    // Where the middle of the shape is, in the entity's own space. A mesh is where its vertices are, whatever was set for
    // another shape before.
    [[nodiscard]] glm::vec3 CenterOf(const CollisionShape& shape);

    // How big a box, sphere or capsule is once its entity's scale is in it, which is what physics and the editor's gizmos go
    // by. Each shape has only its own set, and a mesh has none.
    struct ColliderDimensions
    {
        glm::vec3 HalfExtents{0.0f}; // of a box
        float Radius = 0.0f;         // of a sphere or capsule
        float HalfCylinder = 0.0f;   // of a capsule: half of what is between the middles of its two ends
    };

    // A sphere takes the largest axis of the scale, and a capsule the larger of X and Z for its radius and Y for its height
    [[nodiscard]] ColliderDimensions DimensionsOf(const CollisionShape& shape, const glm::vec3& scale);

    // A dynamic one is moved by physics, and not by its parent, while the game runs. A kinematic one is moved by the game in
    // BeforePhysics, through its transform or its parent, and pushes what is in its way.
    struct RigidBodyComponent
    {
        float Mass = 1.0f; // in kg
        bool Kinematic = false;
        bool Fast = false; // doesn't pass through thin things, which costs more

        bool operator==(const RigidBodyComponent&) const = default;
    };

    void Describe(ComponentBuilder<RigidBodyComponent>& body);
}
