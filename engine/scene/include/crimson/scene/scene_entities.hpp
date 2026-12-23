#pragma once
#include <cassert>
#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/types/entity_id.hpp"

namespace crimson
{
    class ConstEntity;
    class Entity;
    struct TransformComponent;

    // The entities of a scene: their components and the hierarchy they are in. It is what a scene file's entities read into
    // and are written from, and has nothing else, so entities can be made and compared without a whole Scene. It can't be
    // copied, and an Entity points to it, so it has to stay where it is while there are any.
    //
    // Components are read through const and written only through Patch, Emplace and Remove, and the hierarchy only through
    // SetParent, SetSiblingIndex and Move. The registry is private, so no write goes around them. Call Patch only for a real
    // change, as it announces one every time. What came from an instance is written through SceneInternal, which only the
    // scene library can include.
    //
    // World transforms and what is inactive because of its parents (derived_components.hpp) are worked out when they are
    // read. A change only notes its entity, and the first read after it works out what was noted and what is under it, on
    // the thread that made the entities. Other threads can read once that is done. After a move, what was moved from can
    // only be destroyed or assigned to.
    class SceneEntities
    {
    public:
        SceneEntities();

        // Every entity has an id, a transform and a relationship, and is active. It has no name, like one a runtime spawns. An
        // invalid parent makes it a root.
        Entity Create(EntityID id, ConstEntity parent);

        // The same with a name, which is what the editor gives the entities it makes
        Entity Create(std::string name, EntityID id, ConstEntity parent);

        // Also destroys the children
        void Destroy(ConstEntity entity);

        // Destroys every entity
        void Clear();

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

        // The entity with that id, not counting those that came from an instance, whose ids are their scene's. Invalid if there is none.
        [[nodiscard]] Entity FindEntity(EntityID id);
        [[nodiscard]] ConstEntity FindEntity(EntityID id) const;

        [[nodiscard]] Entity GetEntity(entt::entity handle);
        [[nodiscard]] ConstEntity GetEntity(entt::entity handle) const;
        [[nodiscard]] std::span<const entt::entity> GetRoots() const { return m_roots; }

        // The transform that puts the entity at the world matrix, under the parent it has now. Shear can't be stored, so it
        // is lost, and a matrix without scale keeps the entity's rotation.
        [[nodiscard]] TransformComponent ToLocal(ConstEntity entity, const glm::mat4& world) const;

        // Whether the handle is of an entity that is alive here
        [[nodiscard]] bool Valid(entt::entity handle) const { return m_registry.valid(handle); }

        // The entities that have all the components, without the ones that have an excluded one, as they are, to be read:
        //
        //   for (const auto [handle, light, world] : entities.View<LightComponent, WorldTransformComponent>().each())
        //
        // What is worked out is current when the view is made, so make it where it is looped over. A loop may patch components,
        // and after that reads world transforms with Get, as the ones the view hands out can be old. One over
        // InactiveInHierarchyComponent itself may not.
        template <typename... Ts, typename... Ex>
        [[nodiscard]] auto View(entt::exclude_t<Ex...> = entt::exclude_t<Ex...>{}) const
        {
            WorkOutFor<Ts..., Ex...>();
            return m_registry.template view<const Ts...>(entt::exclude<Ex...>);
        }

        template <typename T>
        [[nodiscard]] bool Has(entt::entity handle) const
        {
            WorkOutFor<T>();
            return m_registry.all_of<T>(handle);
        }

        // The component, which the entity has to have. A tag has no value to give, so it can only be asked with Has.
        template <typename T> requires (!std::is_empty_v<T>)
        [[nodiscard]] const T& Get(entt::entity handle) const
        {
            assert(Has<T>(handle));
            WorkOutFor<T>();
            return m_registry.get<T>(handle);
        }

        template <typename T> requires (!std::is_empty_v<T>)
        [[nodiscard]] const T* TryGet(entt::entity handle) const
        {
            WorkOutFor<T>();
            return m_registry.try_get<T>(handle);
        }

        // The same for a component that is only known by its type's TypeInfo, like a script's
        [[nodiscard]] bool Has(entt::entity handle, const TypeInfo& component) const;
        [[nodiscard]] ConstAnyPtr Find(entt::entity handle, const TypeInfo& component) const;

        // Changes the entity's component, which it has to have, and announces it. A tag has nothing in it to change: it
        // is added and removed.
        template <AuthoredComponent T, typename F> requires (!std::is_empty_v<T>)
        void Patch(entt::entity handle, F&& change)
        {
            assert(Has<T>(handle));
            m_registry.patch<T>(handle, std::forward<F>(change));
        }

        // The entity must not have it yet
        template <AuthoredComponent T, typename... Args>
        void Emplace(entt::entity handle, Args&&... args)
        {
            assert(!Has<T>(handle));
            m_registry.emplace<T>(handle, std::forward<Args>(args)...);
        }

        template <AuthoredComponent T>
        void Remove(entt::entity handle)
        {
            m_registry.remove<T>(handle);
        }

        // The same for a component by its type's TypeInfo, which the entity has to have to be patched, and has not to be emplaced
        void Patch(entt::entity handle, const TypeInfo& component, const std::function<void(MutAnyPtr)>& change);

        // With its fields' defaults
        void Emplace(entt::entity handle, const TypeInfo& component);
        void Remove(entt::entity handle, const TypeInfo& component);

        // Gives the target the source's component, or replaces its own. Nothing if the source has none.
        void CopyComponent(const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target);
    private:
        friend struct SceneInternal;

        // Makes the derived components current if one of the types is one
        template <typename... Ts>
        void WorkOutFor() const
        {
            if constexpr ((DerivedComponent<Ts> || ...))
            {
                if (!m_changed->empty())
                    WorkOutChanged();
            }
        }

        // Works out the derived components of the entities that changed, and of what is under them
        void WorkOutChanged() const;

        // The same for one entity and what is under it. Those of its parent have to be current.
        void WorkOutFrom(entt::entity handle) const;

        // Whether an entity above it is noted as changed
        [[nodiscard]] bool HasChangedAncestor(entt::entity handle) const;

        // Whether the entity can go under the parent, or to the top for one that isn't given
        [[nodiscard]] bool CanBeUnder(ConstEntity entity, ConstEntity parent) const;

        std::vector<entt::entity>& SiblingsOf(entt::entity handle);
        const std::vector<entt::entity>& SiblingsOf(entt::entity handle) const;
        void Detach(entt::entity handle);
        void Attach(entt::entity handle, entt::entity parent);

        // Changes which parent the entity has, and announces it
        void SetParentHandle(entt::entity handle, entt::entity parent);
    private:
        entt::registry m_registry;
        std::vector<entt::entity> m_roots;

        // Pools of the registry that a read writes to, so they are pointers. They stay where they are when the registry is moved.
        //
        // The entities that changed since the last read. It is made first, as the registry empties the pools of an entity
        // that is destroyed from the last made to the first: losing its InactiveComponent notes the entity, and this has to
        // forget it after that. (Destroying a range of entities at once goes the other way, so nothing may do that.)
        entt::registry::storage_for_type<entt::reactive>* m_changed;
        entt::registry::storage_for_type<WorldTransformComponent>* m_worlds;
        entt::registry::storage_for_type<InactiveInHierarchyComponent>* m_inactive;

        std::thread::id m_thread = std::this_thread::get_id();
    };
}
