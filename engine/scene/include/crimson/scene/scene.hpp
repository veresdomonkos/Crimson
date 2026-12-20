#pragma once
#include <concepts>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/core/color.hpp"
#include "crimson/renderer/mesh.hpp"
#include "crimson/scene/entity_id.hpp"
#include "crimson/scene/scene_entities.hpp"
#include "crimson/scene/tone_mapper.hpp"
#include "crimson/types/any_ptr.hpp"

namespace crimson
{
    class AssetManager;
    class Entity;
    class SceneObserver;
    class TypeRegistry;

    // Post-processing of what the scene's cameras see
    struct PostProcessSettings
    {
        float Exposure = 2.5f; // GT7 takes 1.0 as 100 nits of SDR white's 250, so this brings 1.0 about to where the old ACES curve had it
        ToneMapper Mapper = ToneMapper::Gt7;

        bool operator==(const PostProcessSettings&) const = default;
    };

    // What a scene saves apart from its entities
    struct SceneSettings
    {
        Color Ambient{ glm::vec3(0.05f) };
        EntityID MainCamera; // unset means the first active camera (FindMainCamera)
        PostProcessSettings PostProcessing;

        bool operator==(const SceneSettings&) const = default;
    };

    namespace scene_files
    {
        // The newest file version this reads
        inline constexpr int32_t kVersion = 1;
    }

    // What a .scene file says, and the asset a scene is: its settings and its entities, with their hierarchy and components.
    // It has no GPU resources, systems or physics, which are for whatever runs it. It can't be copied, and entities point
    // to it, so it stays where it is while any is in use.
    class Scene
    {
    public:
        int32_t Version = scene_files::kVersion; // of the file it was read from

        Entity CreateEntity(std::string name, Entity parent);
        Entity CreateEntity(std::string name);

        // Also destroys the children
        void DestroyEntity(Entity entity);

        // Destroys every entity
        void Clear() { m_entities.Clear(); }

        // An invalid parent makes the entity a root. It stays where it is in the world.
        // Returns false without changing anything if the parent is the entity or one of its children, or if the entity,
        // or the parent it was given, is gone.
        bool SetParent(Entity entity, Entity parent);

        // Moves it among its siblings, to the end if the index is past it
        void SetSiblingIndex(Entity entity, size_t index);

        // Where it is among its siblings
        [[nodiscard]] size_t GetSiblingIndex(Entity entity);

        // SetParent, and then at the index among the new parent's children, counted without the entity itself. Returns
        // false, and moves nothing, where SetParent does.
        bool Move(Entity entity, Entity parent, size_t index);

        [[nodiscard]] Entity GetEntity(entt::entity handle);
        [[nodiscard]] std::span<const entt::entity> GetRoots() const { return m_entities.GetRoots(); }

        // The entity with that id, not counting those inside instances, whose ids are their scene's. Invalid if there is none.
        [[nodiscard]] Entity FindEntity(EntityID id);

        // Always current, unlike TransformComponent::World. An invalid entity gives the identity.
        [[nodiscard]] glm::mat4 ComputeWorldMatrix(Entity entity);

        // The nearest active mesh renderer whose bounds the ray hits, or an invalid entity.
        // Uses the world transforms of the last UpdateWorldTransforms.
        [[nodiscard]] Entity Raycast(const glm::vec3& origin, const glm::vec3& direction, const AssetManager& assets);

        // The box around the entity's mesh, in the world, or nothing without one.
        // Uses the world transforms of the last UpdateWorldTransforms.
        [[nodiscard]] std::optional<MeshBounds> WorldBounds(Entity entity, const AssetManager& assets) const;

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
        friend struct TypeDescription<Scene>;

        void UpdateWorldTransform(entt::entity handle, const glm::mat4& parentWorld, bool parentActive);
        void NotifySettingsWrite();
    private:
        SceneSettings m_settings;
        SceneEntities m_entities;
    };

    template <>
    struct TypeDescription<Scene>
    {
        static constexpr std::string_view kId = "Scene";
        static constexpr std::string_view kName = "Scene";

        static void Describe(TypeBuilder<Scene>& type);
    };
}
