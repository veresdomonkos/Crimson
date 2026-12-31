#pragma once
#include <cassert>
#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/component_id.hpp"
#include "crimson/scene/derived_component_updater.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/reflection/entity_id.hpp"

namespace crimson
{
    class ConstEntity;
    class Entity;
    struct StoredCodeComponent;
    struct TransformComponent;

    // What keeps something of its own in step with a component. It is told while the scene is being written, so it may not
    // change the scene in there, or read a derived component.
    template <typename F>
    concept ComponentFollower = requires(F& follower, entt::entity entity)
    {
        follower.OnAdded(entity);   // right after it got the component
        follower.OnChanged(entity); // right after it was written
        follower.OnRemoved(entity); // right before it loses it, also when it is destroyed
    };

    // What runs the scene, and so has a say in when what it runs goes. An edited scene has none, and there all of it is at once.
    class SceneRunner
    {
    public:
        // Whether the entity can go now, with what is under it, which is all leaving by then. If not, the runner destroys it later.
        virtual bool OnDestroy(Entity entity) = 0;

        // The runner takes the components away (SceneEntities::TakeAway), now or later. Nothing else on the entity requires them.
        virtual void OnRemove(Entity entity, std::span<const TypeInfo* const> components) = 0;

        // For a CodeComponent that is marked as going: whether it still waits, and then it stays. Not once it is told that it goes.
        virtual bool OnKeep(Entity entity, const TypeInfo& component) = 0;

        // Right after the entity got a CodeComponent
        virtual void OnAdd(Entity entity, const TypeInfo& object) = 0;
    protected:
        ~SceneRunner() = default;
    };

    // The entities of a scene: their components and the hierarchy they are in. It is what a scene file's entities read into
    // and are written from, and has nothing else, so entities can be made and compared without a whole Scene. It can't be
    // copied, and an Entity points to it, so it has to stay where it is while there are any.
    //
    // There is always exactly one entity at the top, the root, and everything else is under it. It is made with this and can't
    // be destroyed, moved or have another next to it. Otherwise it is an entity like any other.
    //
    // Components are read through const and written only through Patch, Emplace and Remove, and the hierarchy only through
    // SetParent, SetSiblingIndex and Move. The registry is private, so no write goes around them. Call Patch only for a real
    // change, as it announces one every time. What came from an instance is written through SceneInternal, which only the
    // scene library can include.
    //
    // The derived components (derived_components.hpp) are always current when they are read. Only the thread that made the
    // entities may be the first to read one after a change, and others may read them after that.
    //
    // After a move, what was moved from can only be destroyed or assigned to.
    class SceneEntities
    {
    public:
        // Has its root, with a new id and no name
        SceneEntities();

        // Every entity has an id, a transform and a relationship, and is active. It has no name, like one a runtime spawns. The
        // parent has to be one of these entities.
        Entity Create(EntityID id, ConstEntity parent);

        // The same with a name, which is what the editor gives the entities it makes
        Entity Create(std::string name, EntityID id, ConstEntity parent);

        // Also destroys the children. Not for the root. In a running scene, what is called at that moment goes on, and they are gone at
        // the end of its round (LeavingComponent).
        void Destroy(ConstEntity entity);

        // Null for none again. It has to outlive the time it is set.
        void SetRunner(SceneRunner* runner) { m_runner = runner; }

        // Destroys every entity, and leaves only a new root with the id
        void Clear(EntityID root = EntityID::Generate());

        // The entity stays where it is in the world.
        // Returns false without changing anything if the parent is the entity or one of its children, as everything is of the
        // root, or if either is gone or leaving.
        bool SetParent(ConstEntity entity, ConstEntity parent);

        // Whether the entity is the other one or under it, at any depth. False if either is gone.
        [[nodiscard]] bool IsWithin(ConstEntity entity, ConstEntity other) const;

        // Moves it among its siblings, to the end if the index is past it
        void SetSiblingIndex(ConstEntity entity, size_t index);

        // Where it is among its siblings
        [[nodiscard]] size_t GetSiblingIndex(ConstEntity entity) const;

        // SetParent, and then at the index among the new parent's children, counted without the entity itself. Returns
        // false, and moves nothing, where SetParent does.
        bool Move(ConstEntity entity, ConstEntity parent, size_t index);

        // Gives every entity a new id, for a copy of entities to have its own, and returns the new id of each old one. No
        // instance among them may be expanded, as the ids of what is in one follow from its own.
        [[nodiscard]] std::unordered_map<EntityID, EntityID> RenewIds();

        // The entity with that id, also one that came from an instance. Invalid if there is none.
        [[nodiscard]] Entity FindEntity(EntityID id);
        [[nodiscard]] ConstEntity FindEntity(EntityID id) const;

        // The entity whose component it names. Invalid too while the entity doesn't have it. In entity.hpp, as Entity is.
        template <typename T>
        [[nodiscard]] Entity FindEntity(ComponentID<T> id);

        template <typename T>
        [[nodiscard]] ConstEntity FindEntity(ComponentID<T> id) const;

        [[nodiscard]] Entity GetEntity(entt::entity handle);
        [[nodiscard]] ConstEntity GetEntity(entt::entity handle) const;
        [[nodiscard]] Entity GetRoot();
        [[nodiscard]] ConstEntity GetRoot() const;

        // The transform that puts the entity at the world matrix, under the parent it has now, if any. Shear can't be stored, so it
        // is lost, and a matrix without scale keeps the entity's rotation.
        [[nodiscard]] TransformComponent ToLocal(ConstEntity entity, const glm::mat4& world) const;

        // Whether the handle is of an entity that is alive here
        [[nodiscard]] bool Valid(entt::entity handle) const { return m_registry.valid(handle); }

        // The entities that have all the components, without the ones that have an excluded one, as they are, to be read:
        //
        //   for (const auto [handle, light, world] : entities.View<LightComponent, WorldTransformComponent>().each())
        //
        // Make it where it is looped over, as derived components are current when it is made. A loop that patches components
        // reads world transforms with Get after that, and one over InactiveInHierarchyComponent may not patch.
        template <typename... Ts, typename... Ex>
        [[nodiscard]] auto View(entt::exclude_t<Ex...> = entt::exclude_t<Ex...>{}) const
        {
            UpdateDerived<Ts..., Ex...>();
            return m_registry.template view<const Ts...>(entt::exclude<Ex...>);
        }

        // The same, and it also sees a component that nobody had yet when the view was made, as a loop that writes can need
        template <typename... Ts, typename... Ex>
        [[nodiscard]] auto View(entt::exclude_t<Ex...> = entt::exclude_t<Ex...>{})
        {
            UpdateDerived<Ts..., Ex...>();
            return m_registry.template view<const Ts...>(entt::exclude<const Ex...>);
        }

        // The same for a query that writes through the references it gets, which it announces for each entity
        template <typename... Ts, typename... Ex>
        [[nodiscard]] auto WriteView(entt::exclude_t<Ex...> = entt::exclude_t<Ex...>{})
        {
            UpdateDerived<Ts..., Ex...>();
            return m_registry.template view<Ts...>(entt::exclude<const Ex...>);
        }

        template <AuthoredComponent T>
        void Announce(entt::entity handle) { m_registry.patch<T>(handle); }

        template <typename T>
        [[nodiscard]] bool Has(entt::entity handle) const
        {
            if constexpr (CodeComponentType<T>)
            {
                return Has(handle, TypeOf<T>());
            }
            else
            {
                UpdateDerived<T>();
                return m_registry.all_of<T>(handle);
            }
        }

        // The component, which the entity has to have. A tag has no value to give, so it can only be asked with Has.
        template <typename T> requires (!std::is_empty_v<T>)
        [[nodiscard]] const T& Get(entt::entity handle) const
        {
            UpdateDerived<T>();
            assert(m_registry.all_of<T>(handle));
            return m_registry.get<T>(handle);
        }

        template <typename T> requires (!std::is_empty_v<T>)
        [[nodiscard]] const T* TryGet(entt::entity handle) const
        {
            UpdateDerived<T>();
            return m_registry.try_get<T>(handle);
        }

        // Whether it was removed in a running scene and is still there
        [[nodiscard]] bool IsRemoving(entt::entity handle, const TypeInfo& component) const;

        // The same for a component that is only known by its type's TypeInfo, like a script's
        [[nodiscard]] bool Has(entt::entity handle, const TypeInfo& component) const;
        [[nodiscard]] ConstAnyPtr Find(entt::entity handle, const TypeInfo& component) const;

        // A CodeComponent, which is used through its pointer. Empty if the entity doesn't have it.
        [[nodiscard]] MutAnyPtr FindObject(entt::entity handle, const TypeInfo& object);

        // The same as its base, and null if the entity doesn't have it
        [[nodiscard]] CodeComponent* FindObjectBase(entt::entity handle, const TypeInfo& object);

        // The entities with a CodeComponent of one class, as the pool of its StoredCodeComponents. Null if none ever had one.
        [[nodiscard]] const entt::sparse_set* ObjectsOf(const TypeInfo& object) const;

        // Every CodeComponent there is, those of one class in the order they came
        void ForEachObject(const std::function<void(Entity entity, MutAnyPtr object)>& visit);

        // The CodeComponent on the entity that can't do without the component (BehaviourBuilder::Require), or null. One that goes
        // itself doesn't count.
        [[nodiscard]] const TypeInfo* RequiredBy(entt::entity handle, const TypeInfo& component) const;

        // What adding the component would add first: what it requires on its entity and isn't there, and what that requires,
        // in the order to add them
        [[nodiscard]] std::vector<const TypeInfo*> MissingRequired(entt::entity handle, const TypeInfo& component) const;

        // Changes the entity's component, which it has to have, and announces it. A tag has nothing in it to change: it
        // is added and removed. Read world transforms before it, as in the callback they can be old.
        template <AuthoredComponent T, typename F> requires (!std::is_empty_v<T>)
        void Patch(entt::entity handle, F&& change)
        {
            assert(Has<T>(handle));
            m_registry.patch<T>(handle, std::forward<F>(change));
        }

        // The entity must not have it yet, or be about to lose it, which it then keeps with the new value
        template <AuthoredComponent T, typename... Args>
        void Emplace(entt::entity handle, Args&&... args)
        {
            if (m_runner && Has<T>(handle) && Keep(handle, TypeOf<T>()))
            {
                m_registry.emplace_or_replace<T>(handle, std::forward<Args>(args)...);
                return;
            }

            if (RefusesAsRequired(handle, TypeOf<T>()))
                return;

            assert(!Has<T>(handle));
            AddRequired(handle, TypeOf<T>());
            m_registry.emplace<T>(handle, std::forward<Args>(args)...);
        }

        template <typename T> requires AuthoredComponent<T> || CodeComponentType<T>
        void Remove(entt::entity handle) { Remove(handle, TypeOf<T>()); }

        // The same for a component by its type's TypeInfo, which the entity has to have to be patched, and has not to be emplaced
        void Patch(entt::entity handle, const TypeInfo& component, const std::function<void(MutAnyPtr)>& change);

        // With its fields' defaults. Refused, with an error, for a CodeComponent that is told right now that it is removed.
        void Emplace(entt::entity handle, const TypeInfo& component);

        // Nothing if the entity doesn't have it, or is to lose it already. Refused, with an error, while something else on the entity requires it. In a running
        // scene, what is called at that moment still has it, and it is gone at the end of its round.
        void Remove(entt::entity handle, const TypeInfo& component);

        // Several at once, which can require each other
        void Remove(entt::entity handle, std::span<const TypeInfo* const> components);

        // For what runs the scene: the components are gone at once, and nothing is asked. Those of them that the entity doesn't have
        // are skipped. Returns the CodeComponents among them, which work until they are let go of.
        std::vector<StoredCodeComponent> TakeAway(entt::entity handle, std::span<const TypeInfo* const> components);

        // Gives the target the source's component, or replaces its own. Nothing if the source has none.
        void CopyComponent(const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target);

        // Tells the follower of every write to the component from now on, until Unfollow. An entity has its
        // RelationshipComponent from its start to its end, before and after every other component, and it is written when the
        // entity is moved to another parent.
        template <typename T, ComponentFollower F>
        void Follow(F& follower)
        {
            m_registry.on_construct<T>().template connect<[](F& told, const entt::registry&, entt::entity entity) { told.OnAdded(entity); }>(follower);
            m_registry.on_update<T>().template connect<[](F& told, const entt::registry&, entt::entity entity) { told.OnChanged(entity); }>(follower);
            m_registry.on_destroy<T>().template connect<[](F& told, const entt::registry&, entt::entity entity) { told.OnRemoved(entity); }>(follower);
        }

        template <typename T, ComponentFollower F>
        void Unfollow(F& follower)
        {
            m_registry.on_construct<T>().disconnect(&follower);
            m_registry.on_update<T>().disconnect(&follower);
            m_registry.on_destroy<T>().disconnect(&follower);
        }
    private:
        friend struct SceneInternal;

        // Every read of a type T calls this first. It does nothing unless one is derived, so reading a name costs no more. The
        // reads by TypeInfo don't need it, as derived components have none.
        template <typename... Ts>
        void UpdateDerived() const
        {
            if constexpr ((DerivedComponent<Ts> || ...))
                m_derived.Update();
        }

        // Makes an entity that is the parent's last child, or the root for null
        entt::entity Make(EntityID id, entt::entity parent);

        // The entity, which is out of its parent's list already, and what is under it
        void DestroySubtree(entt::entity handle);

        [[nodiscard]] bool CanBeUnder(ConstEntity entity, ConstEntity parent) const;

        // The object on the entity that isn't among the components and requires one of them, as the two types, or nulls
        [[nodiscard]] std::pair<const TypeInfo*, const TypeInfo*> FindRequirement(entt::entity handle, std::span<const TypeInfo* const> components) const;

        void MarkLeaving(entt::entity handle);

        // Whether the component was about to be removed, which it then isn't, and neither is what it requires
        bool Keep(entt::entity handle, const TypeInfo& component);
        void KeepRequired(entt::entity handle, const TypeInfo& component);

        // Whether the entity has it already because something on it requires it, which is logged: whoever adds it has a value
        // for it, and would lose it without a word
        [[nodiscard]] bool RefusesAsRequired(entt::entity handle, const TypeInfo& component) const;

        // Whether the entity's own one is going and can't be kept any more, which is logged
        [[nodiscard]] bool RefusesAsRemoving(entt::entity handle, const TypeInfo& component) const;

        // Adds what is in MissingRequired, with its defaults, and keeps what was about to go
        void AddRequired(entt::entity handle, const TypeInfo& component);

        // For an object that the entity just got: tells it, and what runs the scene
        void OnAdded(entt::entity handle, const TypeInfo& component);

        std::vector<entt::entity>& SiblingsOf(entt::entity handle);
        const std::vector<entt::entity>& SiblingsOf(entt::entity handle) const;
    private:
        entt::registry m_registry;
        DerivedComponentUpdater m_derived{ m_registry };
        SceneRunner* m_runner = nullptr;
        std::unordered_map<EntityID, entt::entity> m_byId; // the first one, should two have the same id
        entt::entity m_root;
    };
}
