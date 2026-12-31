#pragma once
#include <concepts>
#include <cstddef>
#include <format>
#include <iterator>

#include <entt/core/type_info.hpp>
#include <entt/entity/registry.hpp>

#include "crimson/game/behaviour.hpp"
#include "crimson/game/running_scope.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/code_component.hpp"
#include "crimson/reflection/type_builder.hpp"

namespace crimson
{
    // The behaviours of one class that run under a scope. It is added to the scope and injected:
    //
    //   for (Turret& turret : *m_turrets)
    //       turret.Fire();
    //
    // One that starts is in it from its OnConnected on, and one that stops until its OnDisconnected, or until it is destroyed.
    template <std::derived_from<Behaviour> T>
    class All final : public Scoped
    {
    public:
        class Iterator
        {
        public:
            using value_type = T;
            using difference_type = std::ptrdiff_t;

            Iterator() = default;
            Iterator(const All& all, std::size_t index) : m_all(&all), m_index(index) { SkipOthers(); }

            T& operator*() const { return *m_all->At(m_index); }
            T* operator->() const { return m_all->At(m_index); }

            Iterator& operator++()
            {
                ++m_index;
                SkipOthers();
                return *this;
            }

            Iterator operator++(int)
            {
                Iterator before = *this;
                ++*this;
                return before;
            }

            bool operator==(std::default_sentinel_t) const { return m_index >= m_count; }
        private:
            void SkipOthers()
            {
                while (m_index < m_count && !m_all->At(m_index))
                    ++m_index;
            }
        private:
            const All* m_all = nullptr;
            std::size_t m_index = 0;
            std::size_t m_count = m_all ? m_all->Count() : 0; // what is added in the loop comes after it, and doesn't run yet
        };

        void Attach(RunningScope& scope) override
        {
            m_entities = scope.Top().GetEntities();
            m_members = scope.Members();
        }

        [[nodiscard]] Iterator begin() const { return Iterator(*this, 0); }
        [[nodiscard]] std::default_sentinel_t end() const { return {}; }
        [[nodiscard]] bool Empty() const { return begin() == end(); }
    private:
        // Of the whole scene, running or not
        [[nodiscard]] std::size_t Count() const
        {
            const entt::sparse_set* pool = m_entities->ObjectsOf(TypeOf<T>());
            return pool ? pool->size() : 0;
        }

        // Null if it isn't one that runs under the scope
        [[nodiscard]] T* At(std::size_t index) const
        {
            const auto& pool = static_cast<const entt::storage_for_t<StoredCodeComponent>&>(*m_entities->ObjectsOf(TypeOf<T>()));
            const entt::entity entity = pool[index];
            if (m_members && !m_members->contains(entity))
                return nullptr;

            const StoredCodeComponent& owned = pool.get(entity);
            T* object = owned.Object.TryAs<T>();
            return !owned.IsRemoving && object->IsConnected() ? object : nullptr;
        }
    private:
        SceneEntities* m_entities = nullptr;
        const entt::storage<InScope>* m_members = nullptr; // null for the whole scene
    };

    template <typename T>
    void Describe(TypeBuilder<All<T>>& all) { all.Named(std::format("All<{}>", entt::type_name<T>::value())); }
}
