#pragma once
#include <algorithm>
#include <cassert>
#include <concepts>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <glm/glm.hpp>

#include "crimson/types/field_builder.hpp"

namespace crimson
{
    // What every kind of builder has: an icon, a colour and fields, which the member's type picks the kind of (the
    // FieldBuilder's). The builders of the facets that libraries add to a type are made on it, and have what is theirs.
    //
    //   void TypeDescription<LightComponent>::Describe(TypeBuilder<LightComponent>& type)
    //   {
    //       type.Facet<ComponentBuilder<LightComponent>>()
    //           .Icon("sun")
    //           .Field("intensity", "Intensity", &LightComponent::Intensity, { .Range = std::pair(0.0f, 1000.0f) });
    //   }
    template <typename T, typename Self>
    class FacetBuilder
    {
    public:
        using Options = FieldOptions<T>;

        // The name of a Lucide icon, one for all of them or by the target's values
        Self& Icon(std::string lucideName)
        {
            m_type.Icon = [lucideName = std::move(lucideName)](ConstAnyPtr) -> std::string_view { return lucideName; };
            return Derived();
        }

        Self& Icon(std::function<std::string_view(const T&)> lucideName)
        {
            // Without a target, which is asking for the type's own icon, there is none to give
            m_type.Icon = [lucideName = std::move(lucideName)](ConstAnyPtr target)
            {
                const T* object = target.TryAs<T>();
                return object ? lucideName(*object) : std::string_view();
            };
            return Derived();
        }

        // In sRGB, for what shows the type in lists
        Self& Color(glm::vec3 color)
        {
            m_type.Color = color;
            return Derived();
        }

        template <typename V>
        Self& Field(std::string key, std::string label, V T::* member, HintsFor<T, V> hints = {}, Options options = {})
        {
            m_fields.Field(std::move(key), std::move(label), member, std::move(hints), std::move(options));
            Derived().FieldAdded(member);
            return Derived();
        }

        // A field that isn't a member but is reached by a function, as FieldBuilder::FieldAt has it
        template <typename V, typename Access, typename Defaults>
        Self& FieldAt(std::string key, std::string label, Access access, Defaults defaults, HintsFor<T, V> hints = {}, Options options = {})
        {
            m_fields.template FieldAt<V>(std::move(key), std::move(label), std::move(access), std::move(defaults), std::move(hints), std::move(options));
            return Derived();
        }

        // The fields of a member struct, declared with a builder of its own, as fields of this one
        template <typename S, typename Declare>
        Self& In(S T::* member, Declare&& declare)
        {
            m_fields.In(member, std::forward<Declare>(declare));
            return Derived();
        }
    protected:
        explicit FacetBuilder(TypeInfo& type) : m_type(type), m_fields(type) {}

        // For a builder whose facet cares what member a field is of
        template <typename V>
        void FieldAdded(V T::*) {}

        TypeInfo& m_type;
    private:
        Self& Derived() { return static_cast<Self&>(*this); }

        FieldBuilder<T> m_fields;
    };

    // What a described type is given to say what it is
    template <typename T>
    class TypeBuilder : public FacetBuilder<T, TypeBuilder<T>>
    {
    public:
        explicit TypeBuilder(TypeInfo& type) : FacetBuilder<T, TypeBuilder<T>>(type) {}

        // The builder of a facet that a library adds to the type, which is made from the type's info and the arguments, like
        // an asset's extensions
        template <typename B, typename... Args>
        B Facet(Args&&... args)
        {
            return B(this->m_type, std::forward<Args>(args)...);
        }
    };

    namespace detail
    {
        template <typename T>
        void DescribeType(TypeInfo& info)
        {
            info.Id = std::string(TypeDescription<T>::kId);
            info.Name = std::string(TypeDescription<T>::kName);

            // Whatever can be made and copied as a whole can be edited and undone as one. It is compared by the type's own ==, or
            // else by each field, which is read when it is compared, as the fields are added after this.
            if constexpr (std::default_initializable<T> && std::copyable<T>)
            {
                info.Value = ValueHooks{
                    .Construct = [] { return AnyValue::Of(T()); },
                    .Copy = [](ConstAnyPtr target)
                    {
                        const T* object = target.TryAs<T>();
                        if (!object)
                        {
                            LogTypeMismatch(target.Type(), TypeOf<T>());
                            return AnyValue();
                        }

                        return AnyValue::Of(T(*object));
                    },
                    .Equal = [](ConstAnyPtr a, ConstAnyPtr b)
                    {
                        const T* x = a.TryAs<T>();
                        const T* y = b.TryAs<T>();
                        if (!x || !y)
                        {
                            LogTypeMismatch(x ? b.Type() : a.Type(), TypeOf<T>());
                            return false;
                        }

                        if constexpr (std::equality_comparable<T>)
                            return *x == *y;
                        else
                            return FieldsEqual(*a.Type(), a, b); // which is this type, as TryAs found it
                    },
                    .Assign = [](MutAnyPtr target, ConstAnyPtr from)
                    {
                        T* to = target.TryAs<T>();
                        const T* source = from.TryAs<T>();
                        if (!to || !source)
                        {
                            LogTypeMismatch(to ? from.Type() : target.Type(), TypeOf<T>());
                            return;
                        }

                        *to = *source;
                    } };
            }

            if constexpr (requires(TypeBuilder<T>& builder) { TypeDescription<T>::Describe(builder); })
            {
                TypeBuilder<T> builder(info);
                TypeDescription<T>::Describe(builder);
            }

            // A type compared by its fields has to be able to compare each of them, or a change in one would be missed
            if constexpr (std::default_initializable<T> && std::copyable<T> && !std::equality_comparable<T>)
            {
                assert(std::ranges::all_of(info.Fields, [](const FieldInfo& field) { return field.Equal != nullptr; })
                       && "A field has a type that can't be compared: give the type or the field's type an operator==");
            }
        }
    }
}
