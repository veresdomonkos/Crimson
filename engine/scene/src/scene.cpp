#include "crimson/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity_copy.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/scene/scene_file.hpp"
#include "crimson/scene/scene_instances.hpp"

namespace crimson
{
    glm::mat4 TransformComponent::GetLocalMatrix() const
    {
        return glm::translate(glm::mat4(1.0f), Position) * glm::mat4_cast(Rotation) * glm::scale(glm::mat4(1.0f), Scale);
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
        Rotation = glm::normalize(glm::quat_cast(rotationMatrix));
    }

    void Describe(TypeBuilder<SceneEnvironment>& environment)
    {
        environment
            .Export("ambient", &SceneEnvironment::Ambient)
            .Export("exposure", &SceneEnvironment::Exposure)
            .Export("toneMapper", &SceneEnvironment::ToneMapper);
    }

    void Scene::Open(const SceneAsset& asset, const AssetManager& assets, SceneID owner)
    {
        m_settings = { .Environment = asset.Environment, .MainCamera = asset.MainCamera };

        CopyAsRoot(asset.Entities.GetRoot(), m_entities, assets.Types());
        ExpandSceneInstances(m_entities.GetRoot(), assets, owner);
    }

    void Scene::WriteTo(SceneAsset& asset, const TypeRegistry& types) const
    {
        asset.Environment = m_settings.Environment;
        asset.MainCamera = m_settings.MainCamera;

        // What an instance brought is its scene's to say, so a copy leaves it out
        CopyAsRoot(m_entities.GetRoot(), asset.Entities, types);
    }

    void Scene::ForEachReference(const AssetManager& assets, const std::function<void(AssetID)>& visit) const
    {
        crimson::ForEachReference(ConstAnyPtr(&m_settings.Environment), assets.Types(), visit);

        // Leaves out what instances brought, like WriteTo
        scene_entities::VisitValues(m_entities, assets.Types(), [&](ConstAnyPtr value) { crimson::ForEachReference(value, assets.Types(), visit); });
    }

    Entity Scene::CreateEntity(std::string name, ConstEntity parent)
    {
        return m_entities.Create(std::move(name), EntityID::Generate(), parent);
    }

    Entity Scene::CreateEntity(std::string name)
    {
        return CreateEntity(std::move(name), GetRoot());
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

    Entity Scene::GetRoot()
    {
        return m_entities.GetRoot();
    }

    ConstEntity Scene::GetRoot() const
    {
        return m_entities.GetRoot();
    }

    TransformComponent Scene::ToLocal(ConstEntity entity, const glm::mat4& world) const
    {
        return m_entities.ToLocal(entity, world);
    }

    Entity Scene::FindEntity(EntityID id)
    {
        return m_entities.FindEntity(id);
    }

    ConstEntity Scene::FindEntity(EntityID id) const
    {
        return m_entities.FindEntity(id);
    }

    // How far along the ray it enters the box, which is 0 if it starts inside, or nothing if it misses
    static std::optional<float> IntersectBounds(const glm::vec3& origin, const glm::vec3& direction, const MeshBounds& bounds)
    {
        float enter = 0.0f;
        float exit = std::numeric_limits<float>::max();

        for (int axis = 0; axis < 3; ++axis)
        {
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

        return enter;
    }

    // Moller-Trumbore, from either side
    static std::optional<float> IntersectTriangle(const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
    {
        const glm::vec3 ab = b - a;
        const glm::vec3 ac = c - a;
        const glm::vec3 p = glm::cross(direction, ac);
        const float determinant = glm::dot(ab, p);

        // The ray runs along it, or it has no area
        if (determinant == 0.0f)
            return std::nullopt;

        const float inverse = 1.0f / determinant;
        const glm::vec3 fromA = origin - a;
        const float u = glm::dot(fromA, p) * inverse;
        if (u < 0.0f || u > 1.0f)
            return std::nullopt;

        const glm::vec3 q = glm::cross(fromA, ab);
        const float v = glm::dot(direction, q) * inverse;
        if (v < 0.0f || u + v > 1.0f)
            return std::nullopt;

        const float distance = glm::dot(ac, q) * inverse;
        return distance >= 0.0f ? std::optional(distance) : std::nullopt;
    }

    std::optional<RaycastHit> Scene::Raycast(const glm::vec3& origin, const glm::vec3& direction, const AssetManager& assets) const
    {
        entt::entity closest = entt::null;
        float closestDistance = std::numeric_limits<float>::max();

        for (const auto [handle, renderer, world] : View<MeshRendererComponent, WorldTransformComponent>(entt::exclude<InactiveInHierarchyComponent>).each())
        {
            const Mesh* mesh = assets.Find(renderer.MeshAsset);
            if (!mesh || mesh->SubMeshes.empty())
                continue;

            // The direction isn't normalized afterwards, so distances stay comparable between entities
            const glm::mat4 toLocal = glm::inverse(world.Matrix);
            const glm::vec3 localOrigin(toLocal * glm::vec4(origin, 1.0f));
            const glm::vec3 localDirection(toLocal * glm::vec4(direction, 0.0f));

            const std::optional<float> box = IntersectBounds(localOrigin, localDirection, mesh->Bounds);
            if (!box || *box >= closestDistance)
                continue;

            for (size_t index = 0; index + 2 < mesh->Indices.size(); index += 3)
            {
                const std::optional<float> distance = IntersectTriangle(localOrigin, localDirection, mesh->Vertices[mesh->Indices[index]].Position,
                    mesh->Vertices[mesh->Indices[index + 1]].Position, mesh->Vertices[mesh->Indices[index + 2]].Position);

                if (distance && *distance < closestDistance)
                {
                    closest = handle;
                    closestDistance = *distance;
                }
            }
        }

        if (closest == entt::null)
            return std::nullopt;

        return RaycastHit{ GetEntity(closest), closestDistance };
    }

    std::optional<MeshBounds> Scene::WorldBounds(ConstEntity entity, const AssetManager& assets) const
    {
        const auto* renderer = entity.TryGet<MeshRendererComponent>();
        const Mesh* mesh = renderer ? assets.Find(renderer->MeshAsset) : nullptr;
        if (!mesh || mesh->SubMeshes.empty())
            return std::nullopt;

        const glm::mat4& toWorld = entity.Get<WorldTransformComponent>().Matrix;

        const MeshBounds& local = mesh->Bounds;
        MeshBounds bounds{ glm::vec3(std::numeric_limits<float>::max()), glm::vec3(std::numeric_limits<float>::lowest()) };

        // The box turns with the entity, so it is the one around all of its corners
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::vec3 point((corner & 1) ? local.Max.x : local.Min.x, (corner & 2) ? local.Max.y : local.Min.y, (corner & 4) ? local.Max.z : local.Min.z);
            const glm::vec3 world(toWorld * glm::vec4(point, 1.0f));

            bounds.Min = glm::min(bounds.Min, world);
            bounds.Max = glm::max(bounds.Max, world);
        }

        return bounds;
    }
}
