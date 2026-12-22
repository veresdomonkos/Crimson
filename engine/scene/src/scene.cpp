#include "crimson/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/scene/entity_copy.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/scene/scene_file.hpp"
#include "crimson/scene/scene_instances.hpp"
#include "crimson/scene/scene_observer.hpp"
#include "scene_internal.hpp"

namespace crimson
{
    glm::mat4 TransformComponent::GetLocalMatrix() const
    {
        const glm::quat rotation(glm::radians(RotationDegrees));
        return glm::translate(glm::mat4(1.0f), Position) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), Scale);
    }

    void TransformComponent::SetFromMatrix(const glm::mat4& matrix)
    {
        glm::vec3 axisX(matrix[0]);
        const glm::vec3 axisY(matrix[1]);
        const glm::vec3 axisZ(matrix[2]);

        Position = glm::vec3(matrix[3]);
        Scale = glm::vec3(glm::length(axisX), glm::length(axisY), glm::length(axisZ));

        // A mirrored matrix has a negative determinant, which a rotation can't express
        if (glm::determinant(glm::mat3(matrix)) < 0.0f)
        {
            Scale.x = -Scale.x;
            axisX = -axisX;
        }

        constexpr float kMinScale = 0.000001f;
        if (std::abs(Scale.x) < kMinScale || std::abs(Scale.y) < kMinScale || std::abs(Scale.z) < kMinScale)
            return;

        const glm::mat3 rotationMatrix(glm::normalize(axisX), glm::normalize(axisY), glm::normalize(axisZ));
        const glm::quat rotation = glm::normalize(glm::quat_cast(rotationMatrix));
        const glm::quat current(glm::radians(RotationDegrees));

        constexpr float kSameRotation = 0.9999999f;
        if (std::abs(glm::dot(current, rotation)) < kSameRotation)
            RotationDegrees = glm::degrees(glm::eulerAngles(rotation));
    }

    void Describe(TypeBuilder<SceneEnvironment>& environment)
    {
        environment
            .Field("ambient", &SceneEnvironment::Ambient)
            .Field("exposure", &SceneEnvironment::Exposure)
            .Field("toneMapper", &SceneEnvironment::ToneMapper);
    }

    void Scene::Open(const SceneAsset& asset, const AssetManager& assets, SceneID owner)
    {
        // The content comes from the asset and is not an edit, so the observer is told of none of it
        SceneInternal::Clear(m_entities);
        m_settings = { .Environment = asset.Environment, .MainCamera = asset.MainCamera };

        for (const entt::entity root : asset.Entities.GetRoots())
            SceneInternal::CopyEntityDerived(asset.Entities, root, m_entities, Entity{}, assets.Types(), true);

        ExpandSceneInstances(*this, assets, owner);
    }

    void Scene::WriteTo(SceneAsset& asset, const TypeRegistry& types) const
    {
        asset.Environment = m_settings.Environment;
        asset.MainCamera = m_settings.MainCamera;
        asset.Entities.Clear();

        // What an instance brought is its scene's to say, so a copy leaves it out
        for (const entt::entity root : m_entities.GetRoots())
            CopyEntity(m_entities, root, asset.Entities, Entity{}, types, true);
    }

    void Scene::ForEachReference(const AssetManager& assets, const std::function<void(AssetID)>& visit) const
    {
        crimson::ForEachReference(ConstAnyPtr(&m_settings.Environment), assets.Types(), visit);

        // Leaves out what instances brought, like WriteTo
        scene_entities::VisitValues(m_entities, assets.Types(), [&](ConstAnyPtr value) { crimson::ForEachReference(value, assets.Types(), visit); });
    }

    void Scene::NotifySettingsWrite()
    {
        if (SceneObserver* observer = SceneInternal::Observer(m_entities))
            observer->BeforeSettingsWrite();
    }

    Entity Scene::CreateEntity(std::string name, ConstEntity parent)
    {
        return m_entities.Create(std::move(name), EntityID::Generate(), parent);
    }

    Entity Scene::CreateEntity(std::string name)
    {
        return CreateEntity(std::move(name), Entity{});
    }

    void Scene::DestroyEntity(ConstEntity entity)
    {
        m_entities.Destroy(entity);
    }

    bool Scene::SetParent(ConstEntity entity, ConstEntity parent)
    {
        return m_entities.SetParent(entity, parent);
    }

    void Scene::SetSiblingIndex(ConstEntity entity, size_t index)
    {
        m_entities.SetSiblingIndex(entity, index);
    }

    size_t Scene::GetSiblingIndex(ConstEntity entity) const
    {
        return m_entities.GetSiblingIndex(entity);
    }

    bool Scene::Move(ConstEntity entity, ConstEntity parent, size_t index)
    {
        return m_entities.Move(entity, parent, index);
    }

    Entity Scene::GetEntity(entt::entity handle)
    {
        return m_entities.GetEntity(handle);
    }

    ConstEntity Scene::GetEntity(entt::entity handle) const
    {
        return m_entities.GetEntity(handle);
    }

    glm::mat4 Scene::ComputeWorldMatrix(ConstEntity entity) const
    {
        return m_entities.ComputeWorldMatrix(entity);
    }

    Entity Scene::FindEntity(EntityID id)
    {
        return m_entities.FindEntity(id);
    }

    ConstEntity Scene::FindEntity(EntityID id) const
    {
        return m_entities.FindEntity(id);
    }

    // Returns how far along the ray it enters the box, or how far it leaves if it starts inside.
    // That way something in front of the camera wins over a box the camera is standing in.
    static std::optional<float> IntersectBounds(const glm::vec3& origin, const glm::vec3& direction, const MeshBounds& bounds)
    {
        float enter = 0.0f;
        float exit = std::numeric_limits<float>::max();
        bool startsInside = true;

        for (int axis = 0; axis < 3; ++axis)
        {
            if (origin[axis] < bounds.Min[axis] || origin[axis] > bounds.Max[axis])
                startsInside = false;

            if (direction[axis] == 0.0f)
            {
                if (origin[axis] < bounds.Min[axis] || origin[axis] > bounds.Max[axis])
                    return std::nullopt;

                continue;
            }

            const float toMin = (bounds.Min[axis] - origin[axis]) / direction[axis];
            const float toMax = (bounds.Max[axis] - origin[axis]) / direction[axis];

            enter = std::max(enter, std::min(toMin, toMax));
            exit = std::min(exit, std::max(toMin, toMax));

            if (enter > exit)
                return std::nullopt;
        }

        return startsInside ? exit : enter;
    }

    ConstEntity Scene::Raycast(const glm::vec3& origin, const glm::vec3& direction, const AssetManager& assets) const
    {
        entt::entity closest = entt::null;
        float closestDistance = std::numeric_limits<float>::max();

        for (const auto [handle, renderer, transform] : View<MeshRendererComponent, TransformComponent>().each())
        {
            const Mesh* mesh = transform.ActiveInHierarchy ? assets.Find(renderer.MeshAsset) : nullptr;
            if (!mesh || mesh->SubMeshes.empty())
                continue;

            // The direction isn't normalized afterwards, so distances stay comparable between entities
            const glm::mat4 toLocal = glm::inverse(transform.World);
            const glm::vec3 localOrigin(toLocal * glm::vec4(origin, 1.0f));
            const glm::vec3 localDirection(toLocal * glm::vec4(direction, 0.0f));

            const std::optional<float> distance = IntersectBounds(localOrigin, localDirection, mesh->Bounds);

            if (distance && *distance < closestDistance)
            {
                closest = handle;
                closestDistance = *distance;
            }
        }

        return closest == entt::null ? ConstEntity{} : GetEntity(closest);
    }

    Entity Scene::Raycast(const glm::vec3& origin, const glm::vec3& direction, const AssetManager& assets)
    {
        const ConstEntity hit = std::as_const(*this).Raycast(origin, direction, assets);
        return hit ? GetEntity(hit.GetRaw()) : Entity{};
    }

    std::optional<MeshBounds> Scene::WorldBounds(ConstEntity entity, const AssetManager& assets) const
    {
        const auto* renderer = entity.TryGet<MeshRendererComponent>();
        const auto* transform = entity.TryGet<TransformComponent>();
        const Mesh* mesh = renderer ? assets.Find(renderer->MeshAsset) : nullptr;
        if (!mesh || !transform || mesh->SubMeshes.empty())
            return std::nullopt;

        const MeshBounds& local = mesh->Bounds;
        MeshBounds bounds{ glm::vec3(std::numeric_limits<float>::max()), glm::vec3(std::numeric_limits<float>::lowest()) };

        // The box turns with the entity, so it is the one around all of its corners
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::vec3 point((corner & 1) ? local.Max.x : local.Min.x, (corner & 2) ? local.Max.y : local.Min.y, (corner & 4) ? local.Max.z : local.Min.z);
            const glm::vec3 world(transform->World * glm::vec4(point, 1.0f));

            bounds.Min = glm::min(bounds.Min, world);
            bounds.Max = glm::max(bounds.Max, world);
        }

        return bounds;
    }

    void Scene::UpdateWorldTransforms()
    {
        for (const entt::entity root : GetRoots())
            UpdateWorldTransform(root, glm::mat4(1.0f), true);
    }

    void Scene::UpdateWorldTransform(entt::entity handle, const glm::mat4& parentWorld, bool parentActive)
    {
        // What is worked out from the authored values, so no one is told
        entt::registry& registry = SceneInternal::Registry(m_entities);
        TransformComponent& transform = registry.get<TransformComponent>(handle);

        transform.World = parentWorld * transform.GetLocalMatrix();
        transform.ActiveInHierarchy = parentActive && !m_entities.Has<InactiveComponent>(handle);

        for (const entt::entity child : m_entities.Get<RelationshipComponent>(handle).Children)
            UpdateWorldTransform(child, transform.World, transform.ActiveInHierarchy);
    }
}
