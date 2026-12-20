#pragma once
#include <cassert>
#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/scene/entity_id.hpp"
#include "crimson/types/any_ptr.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    class Entity;
    class SceneObserver;

    // A component that is written through the public API, which is every one that is described. What the scene keeps for
    // itself isn't: the id (written when the entity is made), the hierarchy and the links of instances.
    template <typename T>
    concept AuthoredComponent = Described<T>;

    // The entities of a scene: their components and the hierarchy they are in. It is what a scene file's entities read into
    // and are written from, and has nothing else, so entities can be made and compared without a whole Scene. It can't be
    // copied, and an Entity points to it, so it has to stay where it is while there are any.
    //
    // Components are read through const and written only through Patch, Emplace and Remove, and the hierarchy only through
    // SetParent, SetSiblingIndex and Move. The registry is private, so no write goes around them. Call Patch only for a real
    // change, as it announces one every time. What the engine works out itself (instance content, world transforms) is
    // written through SceneInternal, which only the scene library can include.
    //
    // An observer, if there is one, is told of each public write before it is made (SceneObserver). Moving entities in
    // keeps the observer of the ones they replace, as it is of the object and not of what it holds.
    class SceneEntities
    {
    public:
        SceneEntities() = default;
        SceneEntities(SceneEntities&& other) noexcept;
        SceneEntities& operator=(SceneEntities&& other) noexcept;

        // The observer is told of each write from now on. Not owned, and null for none.
        void SetObserver(SceneObserver* observer) { m_observer = observer; }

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

        // Whether the handle is of an entity that is alive here
        [[nodiscard]] bool Valid(entt::entity handle) const { return m_registry.valid(handle); }

        // The entities that have all the components, without the ones that have an excluded one, as they are, to be read:
        //
        //   for (const auto [handle, light, transform] : entities.View<LightComponent, TransformComponent>().each())
        template <typename... Ts, typename... Ex>
        [[nodiscard]] auto View(entt::exclude_t<Ex...> = entt::exclude_t<Ex...>{}) const
        {
            return m_registry.template view<const Ts...>(entt::exclude<Ex...>);
        }

        template <typename T>
        [[nodiscard]] bool Has(entt::entity handle) const
        {
            return m_registry.all_of<T>(handle);
        }

        // The component, which the entity has to have. A tag has no value to give, so it can only be asked with Has.
        template <typename T> requires (!std::is_empty_v<T>)
        [[nodiscard]] const T& Get(entt::entity handle) const
        {
            assert(Has<T>(handle));
            return m_registry.get<T>(handle);
        }

        template <typename T> requires (!std::is_empty_v<T>)
        [[nodiscard]] const T* TryGet(entt::entity handle) const
        {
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
            NotifyComponentWrite(handle, TypeOf<T>());
            m_registry.patch<T>(handle, std::forward<F>(change));
        }

        // The entity must not have it yet
        template <AuthoredComponent T, typename... Args>
        void Emplace(entt::entity handle, Args&&... args)
        {
            assert(!Has<T>(handle));
            NotifyComponentWrite(handle, TypeOf<T>());
            m_registry.emplace<T>(handle, std::forward<Args>(args)...);
        }

        template <AuthoredComponent T>
        void Remove(entt::entity handle)
        {
            NotifyComponentWrite(handle, TypeOf<T>());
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

        // What the public writes do, which SceneInternal can make without anyone being told
        Entity DoCreate(EntityID id, Entity parent);
        Entity DoCreate(std::string name, EntityID id, Entity parent);
        void DoDestroy(Entity entity);
        void DoClear();
        bool DoSetParent(Entity entity, Entity parent);
        void DoSetSiblingIndex(Entity entity, size_t index);
        bool DoMove(Entity entity, Entity parent, size_t index);
        void DoPatch(entt::entity handle, const TypeInfo& component, const std::function<void(MutAnyPtr)>& change);
        void DoEmplace(entt::entity handle, const TypeInfo& component);
        void DoRemove(entt::entity handle, const TypeInfo& component);
        void DoCopyComponent(const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target);

        // Whether a SetParent would refuse, change nothing because the parent is already it, or move the entity
        enum class Reparent { Refused, Unchanged, Moves };
        [[nodiscard]] Reparent CheckParent(Entity entity, Entity parent) const;

        // Whether SetSiblingIndex would put the entity at another place
        [[nodiscard]] bool MovesWithin(Entity entity, size_t index) const;

        void NotifyComponentWrite(entt::entity handle, const TypeInfo& component);
        void NotifyPlaceWrite(entt::entity handle);

        std::vector<entt::entity>& SiblingsOf(entt::entity handle);
        const std::vector<entt::entity>& SiblingsOf(entt::entity handle) const;
        void Detach(entt::entity handle);
        void Attach(entt::entity handle, entt::entity parent);
    private:
        entt::registry m_registry;
        std::vector<entt::entity> m_roots;
        SceneObserver* m_observer = nullptr;
    };
}
