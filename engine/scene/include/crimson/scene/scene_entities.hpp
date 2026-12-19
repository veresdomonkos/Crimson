#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/scene/entity_id.hpp"

namespace crimson
{
    class Entity;

    // The entities of a scene: their components and the hierarchy they are in. It is what a scene file's entities read into
    // and are written from, and has nothing else, so entities can be made and compared without a whole Scene. It can't be
    // copied, and an Entity points to it, so it has to stay where it is while there are any.
    class SceneEntities
    {
    public:
        // Every entity has an id, a transform and a relationship, and is active. It has no name, like one a runtime spawns. An
        // invalid parent makes it a root.
        Entity Create(EntityID id, Entity parent);

        // The same with a name, which is what the editor gives the entities it makes
        Entity Create(std::string name, EntityID id, Entity parent);

        // Also destroys the children
        void Destroy(Entity entity);

        // Destroys every entity
        void Clear();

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

        // The entity with that id, not counting those that came from an instance, whose ids are their scene's. Invalid if there is none.
        [[nodiscard]] Entity FindEntity(EntityID id);

        [[nodiscard]] Entity GetEntity(entt::entity handle);
        [[nodiscard]] std::span<const entt::entity> GetRoots() const { return m_roots; }

        // Always current, unlike TransformComponent::World. An invalid entity gives the identity.
        [[nodiscard]] glm::mat4 ComputeWorldMatrix(Entity entity);

        [[nodiscard]] entt::registry& GetRegistry() { return m_registry; }
        [[nodiscard]] const entt::registry& GetRegistry() const { return m_registry; }
    private:
        std::vector<entt::entity>& SiblingsOf(entt::entity handle);
        void Detach(entt::entity handle);
        void Attach(entt::entity handle, entt::entity parent);
    private:
        entt::registry m_registry;
        std::vector<entt::entity> m_roots;
    };
}
