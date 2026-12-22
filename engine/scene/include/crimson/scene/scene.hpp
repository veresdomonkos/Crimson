#pragma once
#include <concepts>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/assets/asset_id.hpp"
#include "crimson/core/color.hpp"
#include "crimson/renderer/mesh.hpp"
#include "crimson/scene/scene_entities.hpp"
#include "crimson/scene/tone_mapper.hpp"
#include "crimson/types/any_ptr.hpp"
#include "crimson/types/entity_id.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class AssetManager;
    class ConstEntity;
    class Entity;
    class SceneObserver;
    class TypeRegistry;
    struct SceneAsset;

    // A scene's id, as scenes contain scene instances
    using SceneID = TypedAssetID<SceneAsset>;

    // The light that is everywhere in a scene, and how what its cameras see is shown
    struct SceneEnvironment
    {
        Color Ambient{ glm::vec3(0.05f) };
        float Exposure = 2.5f; // GT7 takes 1.0 as 100 nits of SDR white's 250, so this brings 1.0 about to where the old ACES curve had it
        crimson::ToneMapper ToneMapper = crimson::ToneMapper::Gt7;

        bool operator==(const SceneEnvironment&) const = default;
    };

    void Describe(TypeBuilder<SceneEnvironment>& environment);

    // What a scene saves apart from its entities
    struct SceneSettings
    {
        SceneEnvironment Environment;
        EntityID MainCamera; // unset means the first active camera (FindMainCamera)

        bool operator==(const SceneSettings&) const = default;
    };

    // A scene that is open: its settings and entities, with the content of its instances expanded under them. It is made
    // from a SceneAsset, which is what the scene's file holds (Open), and is written back to one (WriteTo). It has no GPU
    // resources, systems or physics, which are for whatever runs it. It can't be copied, and entities point to it, so it
    // stays where it is while any is in use.
    class Scene
    {
    public:
        // Becomes a copy of the asset, with what its instances hold expanded under them, and what it had is gone. This is
        // how the engine puts content in a scene, so no observer is told of any of it. The asset is only read. The scenes
        // its instances use have to be loaded (ExpandSceneInstances), and owner is the asset's own id.
        void Open(const SceneAsset& asset, const AssetManager& assets, SceneID owner);

        // Makes the asset what the scene is: its settings, and the entities it has itself, which leaves out what its
        // instances brought. What else the asset has, its version, stays.
        void WriteTo(SceneAsset& asset, const TypeRegistry& types) const;

        // Calls visit with each asset what WriteTo writes refers to, without writing a copy
        void ForEachReference(const AssetManager& assets, const std::function<void(AssetID)>& visit) const;

        Entity CreateEntity(std::string name, ConstEntity parent);
        Entity CreateEntity(std::string name);

        // Also destroys the children
        void DestroyEntity(ConstEntity entity);

        // Destroys every entity
        void Clear() { m_entities.Clear(); }

        // An invalid parent makes the entity a root. It stays where it is in the world.
        // Returns false without changing anything if the parent is the entity or one of its children, or if the entity,
        // or the parent it was given, is gone.
        bool SetParent(ConstEntity entity, ConstEntity parent);

        // Moves it among its siblings, to the end if the index is past it
        void SetSiblingIndex(ConstEntity entity, size_t index);

        // Where it is among its siblings
        [[nodiscard]] size_t GetSiblingIndex(ConstEntity entity) const;

        // SetParent, and then at the index among the new parent's children, counted without the entity itself. Returns
        // false, and moves nothing, where SetParent does.
        bool Move(ConstEntity entity, ConstEntity parent, size_t index);

        [[nodiscard]] Entity GetEntity(entt::entity handle);
        [[nodiscard]] ConstEntity GetEntity(entt::entity handle) const;
        [[nodiscard]] std::span<const entt::entity> GetRoots() const { return m_entities.GetRoots(); }

        // The entity with that id, not counting those inside instances, whose ids are their scene's. Invalid if there is none.
        [[nodiscard]] Entity FindEntity(EntityID id);
        [[nodiscard]] ConstEntity FindEntity(EntityID id) const;

        // Always current, unlike TransformComponent::World. An invalid entity gives the identity.
        [[nodiscard]] glm::mat4 ComputeWorldMatrix(ConstEntity entity) const;

        // The nearest active mesh renderer whose bounds the ray hits, or an invalid entity.
        // Uses the world transforms of the last UpdateWorldTransforms.
        [[nodiscard]] Entity Raycast(const glm::vec3& origin, const glm::vec3& direction, const AssetManager& assets);
        [[nodiscard]] ConstEntity Raycast(const glm::vec3& origin, const glm::vec3& direction, const AssetManager& assets) const;

        // The box around the entity's mesh, in the world, or nothing without one.
        // Uses the world transforms of the last UpdateWorldTransforms.
        [[nodiscard]] std::optional<MeshBounds> WorldBounds(ConstEntity entity, const AssetManager& assets) const;

        // Call once a frame before reading TransformComponent::World or ActiveInHierarchy
        void UpdateWorldTransforms();

        // The entities that have all the components, as they are, to be read (see SceneEntities::View)
        template <typename... Ts, typename... Ex>
        [[nodiscard]] auto View(entt::exclude_t<Ex...> = entt::exclude_t<Ex...>{}) const
        {
            return m_entities.template View<Ts...>(entt::exclude<Ex...>);
        }

        [[nodiscard]] const SceneSettings& GetSettings() const { return m_settings; }

        // Changes the settings, which the observer is told of first. Call it only for a real change.
        template <std::invocable<SceneSettings&> F>
        void PatchSettings(F&& change)
        {
            NotifySettingsWrite();
            std::forward<F>(change)(m_settings);
        }

        // The observer is told of each write to the settings and the entities from now on, with none for null
        void SetObserver(SceneObserver* observer) { m_entities.SetObserver(observer); }

        // Every write to the entities is public, so they can be handed out. Undo and the fragments copy into it.
        [[nodiscard]] SceneEntities& Entities() { return m_entities; }
        [[nodiscard]] const SceneEntities& Entities() const { return m_entities; }
    private:
        void UpdateWorldTransform(entt::entity handle, const glm::mat4& parentWorld, bool parentActive);
        void NotifySettingsWrite();
    private:
        SceneSettings m_settings;
        SceneEntities m_entities;
    };
}
