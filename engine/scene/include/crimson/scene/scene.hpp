#pragma once
#include <concepts>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/assets/asset_id.hpp"
#include "crimson/core/color.hpp"
#include "crimson/renderer/mesh.hpp"
#include "crimson/scene/component_id.hpp"
#include "crimson/scene/scene_entities.hpp"
#include "crimson/scene/tone_mapper.hpp"
#include "crimson/types/any_ptr.hpp"
#include "crimson/types/entity_id.hpp"
#include "crimson/types/type_builder.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    class AssetManager;
    class ConstEntity;
    class Entity;
    struct CameraComponent;
    struct SceneAsset;
    struct TransformComponent;

    // A scene's id, as scenes contain scene instances
    using SceneID = TypedAssetID<SceneAsset>;

    // The camera of an entity
    using CameraID = ComponentID<CameraComponent>;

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
        CameraID MainCamera; // unset means the first active camera (FindMainCamera)

        bool operator==(const SceneSettings&) const = default;
    };

    // A scene that is open: its settings and entities, with the content of its instances expanded under them. It is made
    // from a SceneAsset, which is what the scene's file holds (Open), and is written back to one (WriteTo). It has no GPU
    // resources, systems or physics, which are for whatever runs it. It can't be copied, and entities point to it, so it
    // stays where it is while any is in use.
    class Scene
    {
    public:
        // Becomes a copy of the asset, with what its instances hold expanded under them, and what it had is gone. The asset
        // is only read. The scenes its instances use have to be loaded (ExpandSceneInstances), and owner is the asset's own id.
        void Open(const SceneAsset& asset, const AssetManager& assets, SceneID owner);

        // Makes the asset what the scene is: its settings, and the entities it has itself, which leaves out what its
        // instances brought. What else the asset has, its version, stays.
        void WriteTo(SceneAsset& asset, const TypeRegistry& types) const;

        // Calls visit with each asset what WriteTo writes refers to, without writing a copy
        void ForEachReference(const AssetManager& assets, const std::function<void(AssetID)>& visit) const;

        Entity CreateEntity(std::string name, ConstEntity parent);

        // Under the root
        Entity CreateEntity(std::string name);

        // Also destroys the children. Not for the root.
        void DestroyEntity(ConstEntity entity);

        // Destroys every entity, and leaves only a new root
        void Clear() { m_entities.Clear(); }

        // The entity stays where it is in the world.
        // Returns false without changing anything if the parent is the entity or one of its children, or if either is gone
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

        // The one entity at the top, which everything is under (see SceneEntities)
        [[nodiscard]] Entity GetRoot();
        [[nodiscard]] ConstEntity GetRoot() const;

        // The entity with that id, also one inside an instance. Invalid if there is none.
        [[nodiscard]] Entity FindEntity(EntityID id);
        [[nodiscard]] ConstEntity FindEntity(EntityID id) const;

        // The entity whose component it names (see SceneEntities)
        template <typename T>
        [[nodiscard]] Entity FindEntity(ComponentID<T> id);

        template <typename T>
        [[nodiscard]] ConstEntity FindEntity(ComponentID<T> id) const;

        // The transform that puts the entity at the world matrix, under the parent it has now (see SceneEntities::ToLocal)
        [[nodiscard]] TransformComponent ToLocal(ConstEntity entity, const glm::mat4& world) const;

        // The nearest active mesh renderer whose bounds the ray hits, or an invalid entity
        [[nodiscard]] Entity Raycast(const glm::vec3& origin, const glm::vec3& direction, const AssetManager& assets);
        [[nodiscard]] ConstEntity Raycast(const glm::vec3& origin, const glm::vec3& direction, const AssetManager& assets) const;

        // The box around the entity's mesh, in the world, or nothing without one
        [[nodiscard]] std::optional<MeshBounds> WorldBounds(ConstEntity entity, const AssetManager& assets) const;

        // The entities that have all the components, as they are, to be read (see SceneEntities::View)
        template <typename... Ts, typename... Ex>
        [[nodiscard]] auto View(entt::exclude_t<Ex...> = entt::exclude_t<Ex...>{}) const
        {
            return m_entities.template View<Ts...>(entt::exclude<Ex...>);
        }

        [[nodiscard]] const SceneSettings& GetSettings() const { return m_settings; }

        void SetSettings(const SceneSettings& settings) { m_settings = settings; }

        // Every write to the entities is public, so they can be handed out
        [[nodiscard]] SceneEntities& Entities() { return m_entities; }
        [[nodiscard]] const SceneEntities& Entities() const { return m_entities; }
    private:
        SceneSettings m_settings;
        SceneEntities m_entities;
    };
}
