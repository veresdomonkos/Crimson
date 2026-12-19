#pragma once
#include <utility>
#include <vector>

#include "crimson/types/any_value.hpp"

namespace crimson
{
    // What a library adds to what another one describes: a type's components, assets and importers, a field's references and
    // its widgets, each a struct of its own that is found by its type. Everything a facet has is the library's that made it,
    // so the type system knows none of them.
    class FacetTable
    {
    public:
        // The facet of that type, or null if there isn't one
        template <typename F>
        [[nodiscard]] const F* Find() const
        {
            for (const auto& [type, facet] : m_facets)
            {
                if (type == &TypeOf<F>())
                    return facet.template TryAs<F>();
            }

            return nullptr;
        }

        // The facet of that type, which is made with its defaults if there isn't one. For the builders of the library that owns it.
        template <typename F>
        F& Add()
        {
            for (auto& [type, facet] : m_facets)
            {
                if (type == &TypeOf<F>())
                    return *facet.template TryAs<F>();
            }

            m_facets.emplace_back(&TypeOf<F>(), AnyValue::Of(F{}));
            return *m_facets.back().second.template TryAs<F>();
        }

        [[nodiscard]] bool empty() const { return m_facets.empty(); }
    private:
        std::vector<std::pair<const TypeInfo*, AnyValue>> m_facets;
    };
}

#include "crimson/types/field_info.hpp"
