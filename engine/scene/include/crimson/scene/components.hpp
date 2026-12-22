#pragma once
#include <array>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>

#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/material.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/core/color.hpp"
#include "crimson/core/enum_names.hpp"
#include "crimson/renderer/light.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/types/any_ptr.hpp"
#include "crimson/types/entity_id.hpp"

namespace crimson
{
    // Every entity has an id, a transform and a relationship, which can't be added or removed. The name and the inactive tag
    // are optional, and the editor gives every entity it makes a name.

    // Which entity it is, written only when the entity is made. It stays the same through saving and loading, and isn't a
    // registered component, as it is identity and not something to author.
    struct IdComponent
    {
        EntityID Id;
    };

    // The entity and everything under it are off while it has this. TransformComponent::ActiveInHierarchy is what follows
    // from it.
    struct InactiveComponent
    {
        bool operator==(const InactiveComponent&) const = default;
    };

    struct NameComponent
    {
        std::string Name;

        bool operator==(const NameComponent&) const = default;
    };

    struct TransformComponent
    {
        glm::vec3 Position{0.0f};
        glm::vec3 RotationDegrees{0.0f};
        glm::vec3 Scale{1.0f};

        // Set by Scene::UpdateWorldTransforms
        glm::mat4 World{1.0f};
        bool ActiveInHierarchy = true;

        [[nodiscard]] glm::mat4 GetLocalMatrix() const;

        // Overwrites position, rotation and scale from a matrix. Shear can't be stored, so it is lost.
        // The stored angles only change if the rotation really did, because converting a rotation
        // back to angles can give different values for the same rotation and make them jump.
        void SetFromMatrix(const glm::mat4& matrix);
    };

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

    // One component for what Unity splits into a mesh filter and a mesh renderer.
    struct MeshRendererComponent
    {
        MeshID MeshAsset;
        // The material chosen for each of the mesh's slots, by index. An empty or absent entry draws the default material.
        // Assigning a mesh fills them with the materials its import made, or what replaces them.
        std::vector<MaterialID> MaterialAssets;
        bool CastsShadows = true;
    };

    // Everything below this entity comes from a scene's file, and is created when this is loaded
    struct SceneInstanceComponent
    {
        SceneID Scene;
    };

    // This entity came from an instance's scene, so it can't be changed here and isn't saved here
    struct InstancedComponent {};

    template <>
    struct TypeDescription<NameComponent>
    {
        // Not "name", which is the key of its field in a node
        static constexpr std::string_view kId = "entityName";
        static constexpr std::string_view kName = "Name";

        static void Describe(TypeBuilder<NameComponent>& type);
    };

    template <>
    struct TypeDescription<InactiveComponent>
    {
        // Not "active", which is the key of its flag in a node
        static constexpr std::string_view kId = "entityInactive";
        static constexpr std::string_view kName = "Inactive";

        static void Describe(TypeBuilder<InactiveComponent>& type);
    };

    template <>
    struct TypeDescription<TransformComponent>
    {
        static constexpr std::string_view kId = "transform";
        static constexpr std::string_view kName = "Transform";

        static void Describe(TypeBuilder<TransformComponent>& type);
    };

    template <>
    struct TypeDescription<LightComponent>
    {
        static constexpr std::string_view kId = "light";
        static constexpr std::string_view kName = "Light";

        static void Describe(TypeBuilder<LightComponent>& type);
    };

    template <>
    struct TypeDescription<CameraComponent>
    {
        static constexpr std::string_view kId = "camera";
        static constexpr std::string_view kName = "Camera";

        static void Describe(TypeBuilder<CameraComponent>& type);
    };

    template <>
    struct TypeDescription<MeshRendererComponent>
    {
        static constexpr std::string_view kId = "meshRenderer";
        static constexpr std::string_view kName = "Mesh Renderer";

        static void Describe(TypeBuilder<MeshRendererComponent>& type);
    };
}
