#pragma once
#include <utility>
#include <vector>

#include <entt/core/any.hpp>

namespace crimson
{
    // What a library adds to what another one describes: a type's components, assets and importers, a list's elements, the
    // editor's hints of a field, each a struct of its own that is found by its type. Everything a facet has is the library's
    // that made it, so the type system knows none of them.
    class FacetTable
    {
    public:
        // The facet of that type, or null if there isn't one
        template <typename F>
        [[nodiscard]] const F* Find() const
        {
            for (const entt::any& facet : m_facets)
            {
                if (const F* found = entt::any_cast<F>(&facet))
                    return found;
            }

            return nullptr;
        }

        // The facet of that type, or its defaults if there isn't one
        template <typename F>
        [[nodiscard]] const F& GetOrDefault() const
        {
            static const F kDefault{};
            const F* found = Find<F>();
            return found ? *found : kDefault;
        }

        // The facet of that type, which is made with its defaults if there isn't one. For the builders of the library that owns it.
        template <typename F>
        F& Add()
        {
            for (entt::any& facet : m_facets)
            {
                if (F* found = entt::any_cast<F>(&facet))
                    return *found;
            }

            return *entt::any_cast<F>(&m_facets.emplace_back(std::in_place_type<F>));
        }
    private:
        std::vector<entt::any> m_facets;
    };
}
