#pragma once
#include <atomic>
#include <concepts>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include "crimson/types/field_info.hpp"

namespace crimson
{
    // What a value of the type can do as a whole, which a type that can be copied and compared has. The edit history and
    // the import settings are kept this way.
    struct ValueHooks
    {
        std::function<AnyValue()> Construct; // with its fields' defaults
        std::function<AnyValue(ConstAnyPtr target)> Copy;
        std::function<bool(ConstAnyPtr a, ConstAnyPtr b)> Equal;
        std::function<void(MutAnyPtr target, ConstAnyPtr from)> Assign;
    };

    // Everything about one type, written once: the editor draws any of its kinds from it. What only some kinds have, like a
    // component's or an asset's, is a facet that the library of that kind attached. There is one for each described C++ type
    // (TypeOf), for the whole program and never freed, and a registry only lists which of them its project knows.
    struct TypeInfo
    {
        std::string Id;   // in files, never to change once something was saved with it
        std::string Name; // in the editor

        // The Lucide name of its icon, which can depend on its values. An empty target asks for the type's own, and null is none.
        std::function<std::string_view(ConstAnyPtr target)> Icon;
        std::optional<glm::vec3> Color; // in sRGB

        // Its fields are written in the object of the node that has it in a file, which no type's id can then be the key of
        bool InlineInFile = false;

        // A node key that stands for the type itself, for an inline type without fields: the key holds WhenPresent while the
        // entity has it, and the other value or no key while it doesn't
        struct NodeFlag
        {
            std::string Key;
            bool WhenPresent = true;
        };

        std::optional<NodeFlag> Flag;

        std::vector<FieldInfo> Fields;
        std::optional<ValueHooks> Value;
        FacetTable Facets;

        // The field with that key, or null
        [[nodiscard]] const FieldInfo* FindField(std::string_view key) const;
    };

    namespace detail
    {
        // Where a type's TypeInfo is. It is made the first time the type is asked for, and not freed.
        struct TypeSlot
        {
            TypeInfo* Info = nullptr;
            std::atomic<bool> Described{ false };
        };

        // The slot's TypeInfo, which is described once by describe, under a lock that the type being described may take again.
        // A type that asks for its own while it is described gets it as it is, which is what lets a type refer to itself.
        const TypeInfo& Resolve(TypeSlot& slot, void (*describe)(TypeInfo& info));

        // Whether two objects of the type are equal by each field, for a type that has no operator== of its own. A field that
        // can't be compared counts as different, never as equal, so a change is never missed.
        [[nodiscard]] bool FieldsEqual(const TypeInfo& type, ConstAnyPtr a, ConstAnyPtr b);

        // Fills in the type's TypeInfo from its TypeDescription. Defined in type_builder.hpp.
        template <typename T>
        void DescribeType(TypeInfo& info);
    }

    // A type that can be made, copied and compared as a whole, which is what its value hooks are made from
    template <typename T>
    concept HasValueHooks = Described<T> && std::default_initializable<T> && std::copyable<T>;

    template <Described T>
    const TypeInfo& TypeOf()
    {
        static detail::TypeSlot slot;
        return detail::Resolve(slot, &detail::DescribeType<T>);
    }
}

#include "crimson/types/field_traits.hpp"
