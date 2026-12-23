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
#include "crimson/core/color.hpp"
#include "crimson/core/enum_names.hpp"
#include "crimson/renderer/light.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/types/entity_id.hpp"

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
        EntityID Source; // the id it has in the file it is written in
    };
}
