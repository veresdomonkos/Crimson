#pragma once
#include <algorithm>
#include <cassert>
#include <concepts>
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <glm/glm.hpp>

#include "crimson/types/type_info.hpp"

namespace crimson
{
    template <typename T>
    class TypeBuilder;

    // A value that a field can be, and a list or a map of them: a type whose Describe takes a TypeBuilder. A component, an
    // asset or an importer isn't one.
    template <typename T>
    concept Serializable = std::semiregular<T> && requires(TypeBuilder<T>& type) { Describe(type); };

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
    concept FieldAccess = ReferenceInto<Access, T> && Serializable<detail::FieldValueOf<T, Access>>;

    // What every builder has: a name, fields, and how the editor shows them. What follows a Field is about that field.
    //
    //   void Describe(ComponentBuilder<LightComponent>& light)
    //   {
    //       light.Named("light", "Light")
    //           .Icon("sun")
    //           .Field("range", &LightComponent::Range).Range(0.01f, 10000.0f).VisibleIf(hasRange);
    //   }
    template <typename T, typename Self>
    class FieldsBuilder
    {
    public:
        // The id is what files call it, so it never changes once something was saved with it. The name is for the editor and logs.
        Self& Named(std::string_view id, std::string_view name)
        {
            m_type.Id = id;
            m_type.Name = name;
            return Derived();
        }

        // The key is what files call it. The editor's label is made from it, so "innerCone" is shown as "Inner Cone".
        template <FieldAccess<T> Access>
        Self& Field(std::string_view key, Access access)
        {
            using V = detail::FieldValueOf<T, Access>;

            m_type.Fields.emplace_back(std::string(key), m_type, TypeOf<V>(), [access = std::move(access)](void* owner) -> void*
            {
                return const_cast<V*>(&std::invoke(access, *static_cast<const T*>(owner)));
            });

            return Derived();
        }

        // For a field that its key doesn't name well
        Self& Label(std::string_view label)
        {
            return ForEditor(LastField(), [&](auto& field) { field.Hints.Label = label; });
        }

        // Shown after the field's row in the Inspector
        Self& Tooltip(std::string_view tooltip)
        {
            return ForEditor(LastField(), [&](auto& field) { field.Hints.Tooltip = tooltip; });
        }

        // The least and the most a number can be, or each number of a vector4
        Self& Range(float min, float max)
        {
            assert(LastHolds({ ValueKind::Int, ValueKind::Float, ValueKind::Vec4 }) && "Only an int, a float and a vec4 are drawn with a range");
            return ForEditor(LastField(), [&](auto& field) { field.Hints.Range = std::pair(min, max); });
        }

        // How fast a number changes when it is dragged
        Self& Speed(float speed)
        {
            assert(LastHolds({ ValueKind::Int, ValueKind::Float, ValueKind::Vec3, ValueKind::Vec4 }) && "Only a number and a vector are dragged");
            return ForEditor(LastField(), [&](auto& field) { field.Hints.Speed = speed; });
        }

        // Offers to change all axes together, like a scale
        Self& Uniform()
        {
            assert(LastHolds({ ValueKind::Vec3 }) && "Only a vec3 has axes to change together");
            return ForEditor(LastField(), [](auto& field) { field.Hints.Uniform = true; });
        }

        // The field doesn't offer to reset
        Self& NotResettable()
        {
            return ForEditor(LastField(), [](auto& field) { field.Hints.Resettable = false; });
        }

        // Whether the field means anything with the target's other values, like a light's range with a directional one
        Self& VisibleIf(std::function<bool(const T&)> visible)
        {
            return ForEditor(LastField(), [&](auto& field)
            {
                field.Hints.VisibleIf = [visible = std::move(visible)](ConstAnyPtr target) { return visible(target.As<T>()); };
            });
        }

        // The name of a Lucide icon, one for all of them or by the target's values
        Self& Icon(std::string_view lucideName)
        {
            return ForEditor(m_type, [&](auto& type) { type.Hints.Icon = [name = std::string(lucideName)](ConstAnyPtr) -> std::string_view { return name; }; });
        }

        Self& Icon(std::function<std::string_view(const T&)> lucideName)
        {
            return ForEditor(m_type, [&](auto& type)
            {
                // Without a target, which is asking for the type's own icon, there is none to give
                type.Hints.Icon = [lucideName = std::move(lucideName)](ConstAnyPtr target)
                {
                    const T* object = target.TryAs<T>();
                    return object ? lucideName(*object) : std::string_view();
                };
            });
        }

        // In sRGB, for what shows the type in lists
        Self& Color(glm::vec3 color)
        {
            return ForEditor(m_type, [&](auto& type) { type.Hints.Color = color; });
        }
    protected:
        explicit FieldsBuilder(TypeInfo& type) : m_type(type)
        {
            // Whatever can be made and copied as a whole can be edited and undone as one
            if constexpr (std::semiregular<T>)
            {
                m_type.Object = ObjectOps{
                    .New = [] { return AnyValue::Of(T()); },
                    .Clone = [](ConstAnyPtr object) { return AnyValue::Of(T(object.As<T>())); },
                    .Assign = [](MutAnyPtr to, ConstAnyPtr from) { to.As<T>() = from.As<T>(); } };
            }
        }

        // Changes what only a build with the editor has, and does nothing in one without it
        template <typename Info, typename Change>
        Self& ForEditor([[maybe_unused]] Info& info, [[maybe_unused]] Change&& change)
        {
#ifdef CRIMSON_EDITOR
            change(info);
#endif
            return Derived();
        }

        // The field that what follows it is about
        [[nodiscard]] FieldInfo& LastField()
        {
            assert(!m_type.Fields.empty() && "This follows the field it is about");
            return m_type.Fields.back();
        }

        TypeInfo& m_type;
    private:
        Self& Derived() { return static_cast<Self&>(*this); }

        // Whether that field is one of the kinds, or a list or a map of one, which is drawn by the same hints
        [[nodiscard]] bool LastHolds(std::initializer_list<ValueKind> kinds)
        {
            return std::ranges::contains(kinds, ElementOf(*LastField().Type).Kind);
        }
    };

    // Describes a value that fields can be. One with fields is a struct, which is all most types say:
    //
    //   void Describe(TypeBuilder<WeaponStats>& stats)
    //   {
    //       stats.Field("damage", &WeaponStats::Damage).Field("icon", &WeaponStats::Icon);
    //   }
    template <typename T>
    class TypeBuilder : public FieldsBuilder<T, TypeBuilder<T>>
    {
    public:
        explicit TypeBuilder(TypeInfo& type) : FieldsBuilder<T, TypeBuilder<T>>(type) {}

        // A value that isn't a struct is one of the other kinds, some with how the value is reached
        TypeBuilder& Is(ValueKind kind)
        {
            this->m_type.Kind = kind;
            return *this;
        }

        TypeBuilder& Is(EnumAccess access)
        {
            this->m_type.Enum = access;
            return Is(ValueKind::Enum);
        }

        TypeBuilder& Is(AssetIdAccess access)
        {
            this->m_type.AssetId = access;
            return Is(ValueKind::Asset);
        }

        TypeBuilder& Is(ListAccess access)
        {
            this->m_type.List = access;
            return Is(ValueKind::List);
        }

        TypeBuilder& Is(MapAccess access)
        {
            this->m_type.Map = access;
            return Is(ValueKind::Map);
        }
    };

    template <typename T> requires requires(TypeBuilder<T>& type) { Describe(type); }
    void Fill(TypeInfo& info, std::type_identity<T>)
    {
        TypeBuilder<T> builder(info);
        Describe(builder);
    }

    // Describes a struct that has no C++ type, like a script's: each field with what finds its value in an object. How one is
    // made and copied (TypeInfo::Object) is for whoever makes the type to say.
    class RuntimeStructBuilder
    {
    public:
        explicit RuntimeStructBuilder(TypeInfo& type) : m_type(type) {}

        // Refused, and logged, for a component, an asset or an importer, and a list or a map of one, which a field can't be
        RuntimeStructBuilder& Field(std::string key, const TypeInfo& type, FieldInfo::FindValue find);
    private:
        TypeInfo& m_type;
    };
}

// After the builder they are described with, so that whoever has the builder can have a field of a float or a list
#include "crimson/types/value_types.hpp"
