#pragma once
#include <cstddef>
#include <iterator>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    class Scope;
    class ScopeTree;

    // What ScenePart::Each goes through: each entity that was there when the loop began, unless it is gone or lost a component
    // by its turn, with its components
    template <typename Entities, typename View>
    class PartRange
    {
    public:
        PartRange(Entities& entities, View view, std::vector<entt::entity> handles)
            : m_entities(entities), m_view(std::move(view)), m_handles(std::move(handles)) {}

        class Iterator
        {
        public:
            using value_type = decltype(std::tuple_cat(std::tuple(std::declval<Entities&>().GetEntity(entt::null)), std::declval<const View&>().get(entt::null)));
            using difference_type = std::ptrdiff_t;

            explicit Iterator(const PartRange& range) : m_range(&range) { SkipMissing(); }

            [[nodiscard]] value_type operator*() const
            {
                const entt::entity handle = m_range->m_handles[m_index];
                return std::tuple_cat(std::tuple(m_range->m_entities.GetEntity(handle)), m_range->m_view.get(handle));
            }

            Iterator& operator++()
            {
                ++m_index;
                SkipMissing();
                return *this;
            }

            void operator++(int) { ++*this; }

            [[nodiscard]] bool operator==(std::default_sentinel_t) const { return m_index == m_range->m_handles.size(); }
        private:
            void SkipMissing()
            {
                while (m_index < m_range->m_handles.size() && !m_range->m_view.contains(m_range->m_handles[m_index]))
                    ++m_index;
            }

            const PartRange* m_range;
            size_t m_index = 0;
        };

        [[nodiscard]] Iterator begin() const { return Iterator(*this); }
        [[nodiscard]] std::default_sentinel_t end() const { return {}; }
    private:
        Entities& m_entities;
        View m_view;
        std::vector<entt::entity> m_handles;
    };

    // What a system can reach of the scene: what is at and under the top of its scope, also in the scopes further down. Nothing
    // any more once the top is destroyed.
    class ScenePart
    {
    public:
        ScenePart(SceneEntities& entities, ScopeTree& scopes, const Scope& scope) : m_entities(entities), m_scopes(scopes), m_scope(scope) {}

        // Its entities that have all the components, without the ones that have an excluded one, with the components to be read:
        //
        //   for (const auto [bullet, flight, transform] : scene.Each<BulletComponent, TransformComponent>())
        //
        // The loop may create entities, which it doesn't visit, and destroy any of the part, at once. After it destroyed one or
        // took a component away, it may not use the component references it was given any more, not even another entity's, as
        // EnTT moves a component into the gap. A tag has no value, so it is only asked for and not given.
        template <typename... Ts, typename... Ex>
        [[nodiscard]] auto Each(entt::exclude_t<Ex...> = entt::exclude_t<Ex...>{}) { return EachOf<Ts...>(m_entities, entt::exclude<Ex...>); }

        template <typename... Ts, typename... Ex>
        [[nodiscard]] auto Each(entt::exclude_t<Ex...> = entt::exclude_t<Ex...>{}) const { return EachOf<Ts...>(std::as_const(m_entities), entt::exclude<Ex...>); }

        // Of its scope, which is the scene's root for the engine's
        [[nodiscard]] Entity Top();
        [[nodiscard]] ConstEntity Top() const;

        [[nodiscard]] bool Contains(ConstEntity entity) const;

        // The parent has to be in the part
        Entity CreateEntity(std::string name, ConstEntity parent);

        // At once, with what is under it. It has to be in the part, and nothing happens if it is gone already. No component
        // reference from before may be used after it (see Each).
        void DestroyEntity(ConstEntity entity);

        // The transform that puts the entity at the world matrix (see SceneEntities::ToLocal)
        [[nodiscard]] TransformComponent ToLocal(ConstEntity entity, const glm::mat4& world) const;
    private:
        template <typename... Ts, typename Entities, typename... Ex>
        [[nodiscard]] auto EachOf(Entities& entities, entt::exclude_t<Ex...> excluded) const
        {
            const auto view = std::as_const(entities).template View<Ts...>(excluded);
            return PartRange(entities, view, List(view.handle()));
        }

        // The entities of the part to look for a component in, which is null if none has it
        [[nodiscard]] std::vector<entt::entity> List(const entt::sparse_set* component) const;
    private:
        SceneEntities& m_entities;
        ScopeTree& m_scopes;
        const Scope& m_scope;
    };
}
