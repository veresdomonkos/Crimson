#pragma once
#include <cassert>
#include <functional>
#include <string_view>
#include <type_traits>
#include <utility>

#include "crimson/scene/component_id.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/scene.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // A cheap handle to an entity, to read it and to say which one is meant. It doesn't own the entity and turns invalid when
    // it is destroyed. A const scene gives only these.
    class ConstEntity
    {
    public:
        ConstEntity() = default;
        ConstEntity(entt::entity handle, const SceneEntities* entities) : m_handle(handle), m_entities(entities) {}

        template <typename T> requires (!std::is_empty_v<T> && !CodeComponentType<T>)
        [[nodiscard]] const T& Get() const { return m_entities->Get<T>(m_handle); }

        template <typename T> requires (!std::is_empty_v<T> && !CodeComponentType<T>)
        [[nodiscard]] const T* TryGet() const { return m_entities->TryGet<T>(m_handle); }

        template <CodeComponentType T>
        [[nodiscard]] const T& Get() const { return m_entities->Find(m_handle, TypeOf<T>()).template As<T>(); }

        template <CodeComponentType T>
        [[nodiscard]] const T* TryGet() const { return m_entities->Find(m_handle, TypeOf<T>()).template TryAs<T>(); }

        template <typename T>
        [[nodiscard]] bool Has() const { return m_entities->Has<T>(m_handle); }

        // The same for a component that is only known by its type's TypeInfo, like a script's
        [[nodiscard]] bool Has(const TypeInfo& component) const { return m_entities->Has(m_handle, component); }
        [[nodiscard]] ConstAnyPtr Find(const TypeInfo& component) const { return m_entities->Find(m_handle, component); }

        [[nodiscard]] entt::entity GetRaw() const { return m_handle; }

        // The entities it is in, for making a handle to another of them
        [[nodiscard]] const SceneEntities* GetEntities() const { return m_entities; }

        explicit operator bool() const { return m_entities && m_entities->Valid(m_handle); }
    private:
        entt::entity m_handle = entt::null;
        const SceneEntities* m_entities = nullptr;
    };

    // What a ray hit (Scene::Raycast)
    struct RaycastHit
    {
        ConstEntity Entity;
        float Distance = 0.0f; // in lengths of the ray's direction, from its origin
    };

    // The same to change the entity. A mutable one turns into a const one, and not the other way, as with MutAnyPtr.
    class Entity
    {
    public:
        Entity() = default;
        Entity(entt::entity handle, SceneEntities* entities) : m_handle(handle), m_entities(entities) {}

        operator ConstEntity() const { return ConstEntity(m_handle, m_entities); }

        template <typename T> requires (!std::is_empty_v<T> && !CodeComponentType<T>)
        [[nodiscard]] const T& Get() const { return m_entities->Get<T>(m_handle); }

        template <typename T> requires (!std::is_empty_v<T> && !CodeComponentType<T>)
        [[nodiscard]] const T* TryGet() const { return m_entities->TryGet<T>(m_handle); }

        // An object like a behaviour is used through a pointer, and not patched
        template <CodeComponentType T>
        [[nodiscard]] T& Get() const { return m_entities->FindObject(m_handle, TypeOf<T>()).template As<T>(); }

        template <CodeComponentType T>
        [[nodiscard]] T* TryGet() const { return m_entities->FindObject(m_handle, TypeOf<T>()).template TryAs<T>(); }

        template <typename T>
        [[nodiscard]] bool Has() const { return m_entities->Has<T>(m_handle); }

        [[nodiscard]] bool Has(const TypeInfo& component) const { return m_entities->Has(m_handle, component); }
        [[nodiscard]] ConstAnyPtr Find(const TypeInfo& component) const { return m_entities->Find(m_handle, component); }

        // Writes, which are SceneEntities' (see there)
        template <AuthoredComponent T, typename F> requires (!std::is_empty_v<T>)
        void Patch(F&& change) const { m_entities->Patch<T>(m_handle, std::forward<F>(change)); }

        template <AuthoredComponent T, typename... Args>
        void Emplace(Args&&... args) const { m_entities->Emplace<T>(m_handle, std::forward<Args>(args)...); }

        template <typename T> requires AuthoredComponent<T> || CodeComponentType<T>
        void Remove() const { m_entities->Remove(m_handle, TypeOf<T>()); }

        // With the defaults of its fields. In a running scene, it is called from the end of the round on. While the entity's own one is
        // told that it is removed, this is an error and gives that one.
        template <CodeComponentType T>
        T& Emplace() const
        {
            m_entities->Emplace(m_handle, TypeOf<T>());
            return Get<T>();
        }

        // With what is under it (SceneEntities::Destroy)
        void Destroy() const { m_entities->Destroy(*this); }

        void Patch(const TypeInfo& component, const std::function<void(MutAnyPtr)>& change) const { m_entities->Patch(m_handle, component, change); }
        void Emplace(const TypeInfo& component) const { m_entities->Emplace(m_handle, component); }
        void Remove(const TypeInfo& component) const { m_entities->Remove(m_handle, component); }

        [[nodiscard]] entt::entity GetRaw() const { return m_handle; }
        [[nodiscard]] SceneEntities* GetEntities() const { return m_entities; }

        explicit operator bool() const { return m_entities && m_entities->Valid(m_handle); }
    private:
        entt::entity m_handle = entt::null;
        SceneEntities* m_entities = nullptr;
    };

    // Whether both name the same entity, whichever kind of handle each is
    [[nodiscard]] inline bool operator==(ConstEntity a, ConstEntity b)
    {
        return a.GetRaw() == b.GetRaw() && a.GetEntities() == b.GetEntities();
    }

    template <typename T>
    Entity SceneEntities::FindEntity(ComponentID<T> id)
    {
        const Entity entity = FindEntity(EntityID(id));
        return entity && entity.Has<T>() ? entity : Entity{};
    }

    template <typename T>
    ConstEntity SceneEntities::FindEntity(ComponentID<T> id) const
    {
        const ConstEntity entity = FindEntity(EntityID(id));
        return entity && entity.Has<T>() ? entity : ConstEntity{};
    }

    template <typename T>
    Entity Scene::FindEntity(ComponentID<T> id) { return m_entities.FindEntity(id); }

    template <typename T>
    ConstEntity Scene::FindEntity(ComponentID<T> id) const { return m_entities.FindEntity(id); }
}
