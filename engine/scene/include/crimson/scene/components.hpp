#pragma once
#include <array>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/material.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/assets/physics_material.hpp"
#include "crimson/core/color.hpp"
#include "crimson/core/enum_names.hpp"
#include "crimson/renderer/light.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/project/physics_settings.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/reflection/collision_layer_id.hpp"
#include "crimson/reflection/entity_id.hpp"

namespace crimson
{
    // Every entity has an id, a transform and a relationship, which can't be added or removed. The name and the inactive tag
    // are optional, and the editor gives every entity it makes a name.

    // Which entity it is in its scene, given when the entity is made and only changed for a copy (SceneEntities::RenewIds). It
    // stays the same through saving and loading, and isn't a registered component, as it is identity and not something to
    // author. An entity of an instance has one of its own in every scene the instance is in (InstancedEntityId).
    struct IdComponent
    {
        EntityID Id;
    };

    // The entity and everything under it are off while it has this. InactiveInHierarchyComponent is what follows from it.
    struct InactiveComponent
    {
        bool operator==(const InactiveComponent&) const = default;
    };

    void Describe(ComponentBuilder<InactiveComponent>& inactive);

    struct NameComponent
    {
        std::string Name;

        bool operator==(const NameComponent&) const = default;
    };

    void Describe(ComponentBuilder<NameComponent>& name);

    // Relative to the parent. WorldTransformComponent is what follows from it.
    struct TransformComponent
    {
        glm::vec3 Position{0.0f};
        glm::quat Rotation = glm::identity<glm::quat>();
        glm::vec3 Scale{1.0f};

        bool operator==(const TransformComponent&) const = default;

        [[nodiscard]] glm::mat4 GetLocalMatrix() const;

        // Overwrites position, rotation and scale from a matrix. Shear can't be stored, so it is lost, and one that is flat
        // along an axis doesn't say its rotation, which stays as it was.
        void SetFromMatrix(const glm::mat4& matrix);
    };

    void Describe(ComponentBuilder<TransformComponent>& transform);

    struct RelationshipComponent
    {
        entt::entity Parent = entt::null;
        std::vector<entt::entity> Children;
    };

    // Position and direction come from the transform, a light points along its -Z axis
    struct LightComponent
    {
        LightType Type = LightType::Point;
        crimson::Color Color;
        float Intensity = 1.0f;
        float Range = 10.0f;
        float InnerConeDegrees = 20.0f;
        float OuterConeDegrees = 35.0f;
        bool CastsShadow = false;

        bool operator==(const LightComponent&) const = default;
    };

    void Describe(ComponentBuilder<LightComponent>& light);

    enum class CameraProjection { Perspective, Orthographic };

    template <>
    struct EnumNames<CameraProjection>
    {
        static constexpr std::array<EnumName, 2> Values = { { { "perspective", "Perspective" }, { "orthographic", "Orthographic" } } };
    };

    // Position and orientation come from the transform, it looks along its -Z axis like a light
    struct CameraComponent
    {
        CameraProjection Projection = CameraProjection::Perspective;
        float FieldOfViewDegrees = 60.0f; // vertical, for a perspective one
        float OrthographicSize = 5.0f;    // half the view's height in world units, for an orthographic one, like Unity's
        float NearClip = 0.1f;
        float FarClip = 1000.0f;

        bool operator==(const CameraComponent&) const = default;
    };

    void Describe(ComponentBuilder<CameraComponent>& camera);

    // One component for what Unity splits into a mesh filter and a mesh renderer.
    struct MeshRendererComponent
    {
        MeshID MeshAsset;
        // The material chosen for each of the mesh's slots, by index. An empty or absent entry draws the default material.
        // Assigning a mesh fills them with the materials its import made, or what replaces them.
        std::vector<MaterialID> MaterialAssets;
        bool CastsShadows = true;
    };

    void Describe(ComponentBuilder<MeshRendererComponent>& renderer);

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

    // This entity is the root of another scene, which is placed here: it has its name, transform and active flag itself, and
    // what else it has and what is under it come from that scene's file, and are made when this is loaded
    struct SceneInstanceComponent
    {
        SceneID Scene;
    };

    // This entity came from the scene of the nearest instance above it, or the one that scene's root is an instance of, so it
    // can't be changed here and isn't saved here
    struct InstancedComponent
    {
    };
}
