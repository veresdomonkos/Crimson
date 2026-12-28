#pragma once
#include <concepts>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

#include <entt/core/type_info.hpp>
#include <entt/core/type_traits.hpp>
#include <entt/entity/registry.hpp>

#include "crimson/runtime/next/container.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson::next
{
    // In a Query, a component that its entities don't have
    template <typename T>
    struct Without {};

    template <typename T>
    inline constexpr bool kIsWithout = false;

    template <typename T>
    inline constexpr bool kIsWithout<Without<T>> = true;

    // One that is written to, as it is named without const
    template <typename T>
    concept WrittenPart = !std::is_const_v<T> && !std::is_empty_v<T> && AuthoredComponent<T>;

    // What a Query can name. What the scene writes itself, like the world transform, is only read, and a tag has nothing to write.
    template <typename T>
    concept QueryPart = kIsWithout<T> || WrittenPart<T> || (std::is_empty_v<T> && AuthoredComponent<std::remove_const_t<T>>)
        || (std::is_const_v<T> && (AuthoredComponent<std::remove_const_t<T>> || DerivedComponent<T> || std::same_as<T, const IdComponent>));

    // The entities of a scope that have all the components, for going through thousands of them in one loop. It is added to the scope
    // and injected:
    //
    //   Query<const Bullet, TransformComponent, Without<Frozen>>* m_bullets = nullptr;
    //
    //   m_bullets->Each([&](Entity entity, const Bullet& bullet, TransformComponent& transform)
    //   {
    //       transform.Position += bullet.Speed * m_time->Delta;
    //   });
    //
    // A component that isn't const is announced as written for every entity that is gone through, so name it const and use
    // Entity::Patch where only a few are written.
    //
    // It leaves out what is switched off, and what is destroyed or loses one of the components at the end of the round, also when that
    // happens in the loop. An entity that is made in there isn't gone through.
    template <typename... Ts> requires (sizeof...(Ts) > 0 && (QueryPart<Ts> && ...))
    class Query final : public Scoped
    {
    public:
        void Attach(Container& scope) override
        {
            m_entities = scope.Top().GetEntities();
            m_members = scope.Members();
        }

        // Calls it with the entity and a reference to each component but the tags, in the order they are named
        template <typename F>
        void Each(F&& call) { EachOf(Present(), Absent(), call); }
    private:
        template <typename T>
        struct AsAbsent { using Type = entt::type_list<>; };

        template <typename T>
        struct AsAbsent<Without<T>> { using Type = entt::type_list<T>; };

        using Present = entt::type_list_cat_t<std::conditional_t<kIsWithout<Ts>, entt::type_list<>, entt::type_list<Ts>>...>;
        using Absent = entt::type_list_cat_t<typename AsAbsent<Ts>::Type...>;

        template <typename... Ps, typename... As, typename F>
        void EachOf(entt::type_list<Ps...>, entt::type_list<As...>, F& call)
        {
            const auto view = m_entities->template WriteView<Ps...>(
                entt::exclude<InactiveInHierarchyComponent, LeavingComponent, Removing<std::remove_const_t<Ps>>..., As...>);

            const auto go = [&](const auto& found)
            {
                for (auto&& entry : found.each())
                {
                    std::apply([&](entt::entity handle, auto&... components) { call(Entity(handle, m_entities), components...); }, entry);
                    (Announce<Ps>(std::get<0>(entry)), ...);
                }
            };

            if (m_members)
                go(view | entt::basic_view{ *m_members });
            else
                go(view);
        }

        template <typename P>
        void Announce(entt::entity handle)
        {
            if constexpr (WrittenPart<P>)
                m_entities->template Announce<P>(handle);
        }
    private:
        SceneEntities* m_entities = nullptr;
        const entt::storage<InScope>* m_members = nullptr; // null for the whole scene
    };

    template <typename... Ts>
    void Describe(TypeBuilder<Query<Ts...>>& query) { query.Named(entt::type_name<Query<Ts...>>::value()); }
}
