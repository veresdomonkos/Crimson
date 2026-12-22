#pragma once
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
        // The value's type picks everything about it, besides what the hints say.
        template <FieldAccess<T> Access>
        Self& Field(std::string_view key, std::string_view label, Access access, FieldHints hints = {})
        {
            using V = detail::FieldValueOf<T, Access>;

            FieldInfo& field = m_type.Fields.emplace_back(std::string(key), m_type, TypeOf<V>(), [access = std::move(access)](void* owner) -> void*
            {
                return const_cast<V*>(&std::invoke(access, *static_cast<const T*>(owner)));
            });

            hints.Label = label;
            field.Facets.template Add<FieldHints>() = std::move(hints);
            return Derived();
        }

        // Whether the field means anything with the target's other values, like a light's range with a directional one
        Self& VisibleIf(std::function<bool(const T&)> visible)
        {
            LastHints().VisibleIf = [visible = std::move(visible)](ConstAnyPtr target)
            {
                const T* object = target.TryAs<T>();
                return object && visible(*object);
            };
            return Derived();
        }

        // Shown after the field's row in the Inspector
        Self& Tooltip(std::string_view tooltip)
        {
            LastHints().Tooltip = tooltip;
            return Derived();
        }

        // The field doesn't offer to reset
        Self& NotResettable()
        {
            LastHints().Resettable = false;
            return Derived();
        }

        // The field has no row of its own in the Inspector, as something else draws it
        Self& Hidden()
        {
            LastHints().Hidden = true;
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

        FieldHints& LastHints() { return LastField().Facets.template Add<FieldHints>(); }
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

        // How a value of the type's kind is reached
        TypeBuilder& With(EnumAccess access)
        {
            this->m_type.Enum = access;
            return *this;
        }

        TypeBuilder& With(AssetIdAccess access)
        {
            this->m_type.AssetId = access;
            return *this;
        }

        TypeBuilder& With(ListAccess access)
        {
            this->m_type.List = access;
            return *this;
        }

        TypeBuilder& With(MapAccess access)
        {
            this->m_type.Map = access;
            return *this;
        }
    };

    // Describes a struct that has no C++ type, like a script's: each field with what finds its value in an object. How one is
    // made and copied (TypeInfo::Object) is for whoever makes the type to say.
    class RuntimeStructBuilder
    {
    public:
        explicit RuntimeStructBuilder(TypeInfo& type) : m_type(type) {}

        RuntimeStructBuilder& Field(std::string key, const TypeInfo& type, FieldInfo::FindValue find)
        {
            m_type.Fields.emplace_back(std::move(key), m_type, type, std::move(find));
            return *this;
        }
    private:
        TypeInfo& m_type;
    };

    namespace detail
    {
        template <typename T>
        void DescribeType(TypeInfo& info)
        {
            info.Id = std::string(TypeDescription<T>::kId);
            info.Name = std::string(TypeDescription<T>::kName);

            constexpr bool kDescribes = requires(TypeBuilder<T>& builder) { TypeDescription<T>::Describe(builder); };

            if constexpr (FieldValue<T>)
                info.Kind = TypeDescription<T>::kKind;

            // Whatever can be made and copied as a whole can be edited and undone as one
            if constexpr (std::semiregular<T>)
            {
                info.Object = ObjectOps{
                    .New = [] { return AnyValue::Of(T()); },
                    .Clone = [](ConstAnyPtr object) { return AnyValue::Of(T(object.As<T>())); },
                    .Assign = [](MutAnyPtr to, ConstAnyPtr from)
                    {
                        T* target = to.TryAs<T>();
                        const T* source = from.TryAs<T>();
                        if (!target || !source)
                        {
                            LogTypeMismatch(target ? from.Type() : to.Type(), TypeOf<T>());
                            return;
                        }

                        *target = *source;
                    } };
            }

            if constexpr (kDescribes)
            {
                TypeBuilder<T> builder(info);
                TypeDescription<T>::Describe(builder);
            }
        }
    }
}
