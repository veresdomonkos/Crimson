#pragma once
#include <concepts>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "crimson/types/field_traits.hpp"

namespace crimson
{
    // What every field can have besides its value's own hints, all of it optional
    template <typename T>
    struct FieldOptions
    {
        // Whether it means anything with the target's other values, like a light's range with a directional one
        std::function<bool(const T&)> VisibleIf;

        // Shown after its row in the Inspector
        std::string Tooltip;
    };

    // Describes the fields of a struct of type T, a call for each one, and adds them to the type's. The member's type picks
    // everything about the field, through FieldTraits, and its hints are the ones that type takes. A member of a type with
    // no FieldTraits doesn't compile. Every described type declares its fields with it, through the builder of its facet
    // (type_builder.hpp). S is the struct the members are in, which is T itself or one nested in it (In).
    //
    //   builder.Field("intensity", "Intensity", &LightComponent::Intensity, { .Range = std::pair(0.0f, 1000.0f) });
    template <typename T, typename S = T>
    class FieldBuilder
    {
    public:
        // The fields go to the end of the type's
        explicit FieldBuilder(TypeInfo& type) requires std::same_as<S, T>
            : m_type(type)
            , m_access([](T& target) -> S& { return target; })
            , m_accessConst([](const T& target) -> const S& { return target; })
        {
        }

        template <typename V>
        FieldBuilder& Field(std::string key, std::string label, V S::* member, HintsFor<T, V> hints = {}, FieldOptions<T> options = {})
        {
            Add<V>(
                std::move(key), std::move(label),
                [access = m_access, member](T& target) -> V& { return access(target).*member; },
                [access = m_accessConst, member](const T& target) -> const V& { return access(target).*member; },
                [] { return T{}; },
                std::move(hints), std::move(options));
            return *this;
        }

        // A field whose value isn't a member but is reached by a function, which takes the struct, const or not, and gives
        // the value. The defaults are the struct a reset goes back to, made when it is drawn.
        template <typename V, typename Access, typename Defaults>
        FieldBuilder& FieldAt(std::string key, std::string label, Access access, Defaults defaults, HintsFor<T, V> hints = {}, FieldOptions<T> options = {})
        {
            Add<V>(
                std::move(key), std::move(label),
                [outer = m_access, access](T& target) -> V& { return access(outer(target)); },
                [outer = m_accessConst, access](const T& target) -> const V& { return access(outer(target)); },
                std::move(defaults), std::move(hints), std::move(options));
            return *this;
        }

        // The fields of a member struct, declared with a builder of its own, as fields of this one. Their keys are still
        // the ones they are given, and a dot in one is how files nest it, like "environment.ambient".
        template <typename N, typename Declare>
        FieldBuilder& In(N S::* member, Declare&& declare)
        {
            FieldBuilder<T, N> inner(
                m_type,
                [access = m_access, member](T& target) -> N& { return access(target).*member; },
                [access = m_accessConst, member](const T& target) -> const N& { return access(target).*member; });

            declare(inner);
            return *this;
        }
    private:
        template <typename, typename>
        friend class FieldBuilder;

        FieldBuilder(TypeInfo& type, std::function<S&(T&)> access, std::function<const S&(const T&)> accessConst)
            : m_type(type), m_access(std::move(access)), m_accessConst(std::move(accessConst))
        {
        }

        template <typename V, typename Defaults>
        void Add(std::string key, std::string label, std::function<V&(T&)> access, std::function<const V&(const T&)> accessConst, Defaults defaults, HintsFor<T, V> hints, FieldOptions<T> options)
        {
            // The closures check that what they are given is of the type that owns the field, which is T's, or a script type's
            const TypeInfo* owner = &m_type;

            FieldInfo info;
            info.Key = std::move(key);
            info.Label = label;
            info.Tooltip = std::move(options.Tooltip);
            info.Owner = owner;

            if (options.VisibleIf)
            {
                info.Visible = [owner, visible = std::move(options.VisibleIf)](ConstAnyPtr target)
                {
                    const T* object = static_cast<const T*>(detail::ErasedAccess::Data(target, *owner));
                    return object && visible(*object);
                };
            }

            info.Read = [owner, access](const nlohmann::ordered_json& j, MutAnyPtr target, const FieldReadContext& context)
            {
                T* object = static_cast<T*>(detail::ErasedAccess::Data(target, *owner));
                return object && FieldTraits<V>::Read(j, access(*object), context);
            };

            info.Write = [owner, accessConst](ConstAnyPtr target, ConstAnyPtr document) -> std::optional<nlohmann::ordered_json>
            {
                const T* object = static_cast<const T*>(detail::ErasedAccess::Data(target, *owner));
                if (!object)
                    return std::nullopt;

                return FieldTraits<V>::Write(accessConst(*object), document);
            };

            // The reset value is the member of a struct made with its defaults, which only a field that is drawn needs, so
            // a value doesn't have to be copyable
            info.Draw = [owner, access, accessConst, defaults = std::move(defaults), label = std::move(label), hints](MutAnyPtr target, const FieldWidgets& widgets)
            {
                T* object = static_cast<T*>(detail::ErasedAccess::Data(target, *owner));
                if (!object)
                    return false;

                const T reset = defaults();
                return FieldTraits<V>::template Draw<T>(label, access(*object), hints, *object, accessConst(reset), widgets);
            };

            if constexpr (std::equality_comparable<V>)
            {
                info.Equal = [owner, accessConst](ConstAnyPtr a, ConstAnyPtr b)
                {
                    const T* x = static_cast<const T*>(detail::ErasedAccess::Data(a, *owner));
                    const T* y = static_cast<const T*>(detail::ErasedAccess::Data(b, *owner));
                    return x && y && accessConst(*x) == accessConst(*y);
                };
            }
            else if constexpr (HasValueHooks<V>)
            {
                // A described struct without ==, compared through its own hooks, which are there for every one that can be copied
                info.Equal = [owner, accessConst](ConstAnyPtr a, ConstAnyPtr b)
                {
                    const T* x = static_cast<const T*>(detail::ErasedAccess::Data(a, *owner));
                    const T* y = static_cast<const T*>(detail::ErasedAccess::Data(b, *owner));
                    return x && y && TypeOf<V>().Value->Equal(ConstAnyPtr(&accessConst(*x)), ConstAnyPtr(&accessConst(*y)));
                };
            }

            if constexpr (AttachesToField<V, T>)
                FieldTraits<V>::template Attach<T>(info, FieldPath<T, V>(m_type, access, accessConst), hints);

            m_type.Fields.push_back(std::move(info));
        }

        TypeInfo& m_type;
        std::function<S&(T&)> m_access;
        std::function<const S&(const T&)> m_accessConst;
    };
}

#include "crimson/types/type_builder.hpp"
