#pragma once
#include <algorithm>
#include <cassert>
#include <concepts>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <glm/glm.hpp>

#include "crimson/types/editor_hints.hpp"
#include "crimson/types/value_types.hpp"

namespace crimson
{
    namespace detail
    {
        // The type of the value the accessor reaches in a T: a member pointer or a function that takes a const T&
        template <typename T, typename Access>
        using FieldValueOf = std::remove_cvref_t<std::invoke_result_t<const Access&, const T&>>;
    }

    // A member pointer, or a function of a const T&, that gives a reference to a value in the object, not a copy
    template <typename Access, typename T>
    concept ReferenceInto = std::invocable<const Access&, const T&>
        && std::is_lvalue_reference_v<std::invoke_result_t<const Access&, const T&>>
        && std::is_const_v<std::remove_reference_t<std::invoke_result_t<const Access&, const T&>>>;

    // How a field is reached in a T: a reference to a value of a type that can be a field's
    template <typename Access, typename T>
    concept FieldAccess = ReferenceInto<Access, T> && FieldValue<detail::FieldValueOf<T, Access>>;

    // What every kind of builder has: an icon, a colour and fields. The builders of the facets that libraries add to a type
    // are made on it, and have what is theirs. A modifier, like VisibleIf, is about the field declared before it.
    //
    //   void TypeDescription<LightComponent>::Describe(TypeBuilder<LightComponent>& type)
    //   {
    //       type.Facet<ComponentBuilder<LightComponent>>()
    //           .Icon("sun")
    //           .Field("range", "Range", &LightComponent::Range, { .Speed = 0.05f }).VisibleIf(hasRange);
    //   }
    template <typename T, typename Self>
    class FacetBuilder
    {
    public:
        // The name of a Lucide icon, one for all of them or by the target's values
        Self& Icon(std::string_view lucideName)
        {
            m_type.Facets.template Add<TypeEditorHints>().Icon = [name = std::string(lucideName)](ConstAnyPtr) -> std::string_view { return name; };
            return Derived();
        }

        Self& Icon(std::function<std::string_view(const T&)> lucideName)
        {
            // Without a target, which is asking for the type's own icon, there is none to give
            m_type.Facets.template Add<TypeEditorHints>().Icon = [lucideName = std::move(lucideName)](ConstAnyPtr target)
            {
                const T* object = target.TryAs<T>();
                return object ? lucideName(*object) : std::string_view();
            };
            return Derived();
        }

        // In sRGB, for what shows the type in lists
        Self& Color(glm::vec3 color)
        {
            m_type.Facets.template Add<TypeEditorHints>().Color = color;
            return Derived();
        }

        // A field, whose value is a member or is reached by a function that takes a const T& and returns a const reference.
        // The value's type picks everything about it, and its hints are the ones that type takes.
        template <FieldAccess<T> Access>
        Self& Field(std::string_view key, std::string_view label, Access access, HintsOf<detail::FieldValueOf<T, Access>> hints = {})
        {
            using V = detail::FieldValueOf<T, Access>;

            FieldInfo& field = m_type.Fields.emplace_back(std::string(key), m_type, TypeOf<V>(), [access = std::move(access)](const void* object) -> const void*
            {
                return &std::invoke(access, *static_cast<const T*>(object));
            });

            field.Facets.template Add<FieldEditorHints>().Label = label;

            if constexpr (!std::is_same_v<HintsOf<V>, NoHints>)
                field.Facets.template Add<HintsOf<V>>() = hints;

            return Derived();
        }

        // Whether the field means anything with the target's other values, like a light's range with a directional one
        Self& VisibleIf(std::function<bool(const T&)> visible)
        {
            const TypeInfo* owner = &m_type;
            FieldHints().VisibleIf = [owner, visible = std::move(visible)](ConstAnyPtr target)
            {
                const T* object = static_cast<const T*>(ErasedAccess::Data(target, *owner));
                return object && visible(*object);
            };
            return Derived();
        }

        // Shown after the field's row in the Inspector
        Self& Tooltip(std::string_view tooltip)
        {
            FieldHints().Tooltip = tooltip;
            return Derived();
        }

        // The field doesn't offer to reset
        Self& NotResettable()
        {
            FieldHints().Resettable = false;
            return Derived();
        }
    protected:
        explicit FacetBuilder(TypeInfo& type) : m_type(type) {}

        // The field a modifier is about
        [[nodiscard]] FieldInfo& LastField()
        {
            assert(!m_type.Fields.empty() && "A modifier follows the field it is about");
            return m_type.Fields.back();
        }

        TypeInfo& m_type;
    private:
        Self& Derived() { return static_cast<Self&>(*this); }

        FieldEditorHints& FieldHints() { return LastField().Facets.template Add<FieldEditorHints>(); }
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

        // A facet that is only data, like a list's
        template <typename F>
        TypeBuilder& With(F facet)
        {
            this->m_type.Facets.template Add<F>() = std::move(facet);
            return *this;
        }
    };

    namespace detail
    {
        template <typename T> requires ComparableValue<T>
        void DescribeType(TypeInfo& info)
        {
            info.Id = std::string(TypeDescription<T>::kId);
            info.Name = std::string(TypeDescription<T>::kName);

            constexpr bool kDescribes = requires(TypeBuilder<T>& builder) { TypeDescription<T>::Describe(builder); };

            if constexpr (FieldValue<T>)
            {
                info.Json = JsonHooks{
                    .Read = [](const nlohmann::ordered_json& json, MutAnyPtr value, const FieldReadContext& context) { return TypeDescription<T>::Read(json, value.As<T>(), context); },
                    .Write = [](ConstAnyPtr value, ConstAnyPtr document) -> std::optional<nlohmann::ordered_json> { return TypeDescription<T>::Write(value.As<T>(), document); } };
            }

            // Whatever can be made and copied as a whole can be edited and undone as one. It is compared by the type's own ==, or
            // else by each field, which is read when it is compared, as the fields are added after this.
            if constexpr (std::semiregular<T>)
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
                            return a.Type()->FieldsEqual(a, b); // which is this type, as TryAs found it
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

            if constexpr (kDescribes)
            {
                TypeBuilder<T> builder(info);
                TypeDescription<T>::Describe(builder);
            }

            // A type compared by its fields has to be able to compare each of them, or a change in one would be missed
            if constexpr (std::semiregular<T> && !std::equality_comparable<T>)
            {
                assert(std::ranges::all_of(info.Fields, [](const FieldInfo& field) { return field.Type->Value.has_value(); })
                       && "A field has a type that can't be compared: give the type or the field's type an operator==");
            }
        }
    }
}
