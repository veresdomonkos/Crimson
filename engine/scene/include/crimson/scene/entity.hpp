#pragma once
#include <cassert>
#include <string_view>
#include <type_traits>
#include <utility>

#include "crimson/scene/components.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // A cheap handle to compare and copy around. It doesn't own the entity and turns invalid when it is destroyed.
    class Entity
    {
    public:
        Entity() = default;
        Entity(entt::entity handle, SceneEntities* entities) : m_handle(handle), m_entities(entities) {}

        // The component, or nothing for a tag, which has no value to give
        template <typename T, typename... Args>
        decltype(auto) AddComponent(Args&&... args) const
        {
            assert(!HasComponent<T>());
            return m_entities->GetRegistry().emplace<T>(m_handle, std::forward<Args>(args)...);
        }

        template <typename T>
        [[nodiscard]] T& GetComponent() const
        {
            static_assert(!std::is_empty_v<T>, "A tag has no value: ask HasComponent");
            assert(HasComponent<T>());
            return m_entities->GetRegistry().get<T>(m_handle);
        }

        template <typename T>
        [[nodiscard]] T* TryGetComponent() const
        {
            static_assert(!std::is_empty_v<T>, "A tag has no value: ask HasComponent");
            return m_entities->GetRegistry().try_get<T>(m_handle);
        }

        template <typename T>
        [[nodiscard]] bool HasComponent() const
        {
            return m_entities->GetRegistry().all_of<T>(m_handle);
        }

        template <typename T>
        void RemoveComponent() const
        {
            m_entities->GetRegistry().remove<T>(m_handle);
        }

        [[nodiscard]] entt::entity GetRaw() const { return m_handle; }

        // The entities it is in, for making a handle to another of them
        [[nodiscard]] SceneEntities* GetEntities() const { return m_entities; }

        // The registry of the entities it is in, which a component of a type that only exists as data is stored in
        [[nodiscard]] entt::registry& GetRegistry() const { return m_entities->GetRegistry(); }

        explicit operator bool() const { return m_entities && m_entities->GetRegistry().valid(m_handle); }
        bool operator==(const Entity& other) const { return m_handle == other.m_handle && m_entities == other.m_entities; }
    private:
        entt::entity m_handle = entt::null;
        SceneEntities* m_entities = nullptr;
    };

    // What shows the entity: its name, or "Unnamed" for one without, like an entity a runtime spawned
    [[nodiscard]] inline std::string_view DisplayName(Entity entity)
    {
        const NameComponent* name = entity.TryGetComponent<NameComponent>();
        return name ? std::string_view(name->Name) : std::string_view("Unnamed");
    }
}
