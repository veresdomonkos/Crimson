#pragma once
#include <atomic>
#include <concepts>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "crimson/types/any_value.hpp"
#include "crimson/types/facet_table.hpp"

namespace crimson
{
    // What reading one value needs besides the JSON: the document it is part of, which is whatever its kind of file needs
    // (the assets and types its references and entities name, for the engine's), and the file and the place in it that
    // warnings report (the key a value is under, or a map's slot)
    struct FieldReadContext
    {
        ConstAnyPtr Document;
        std::string_view File;
        std::string_view Place;
    };

    // How a value of the type is read and written, which its TypeDescription says. It takes a value of this type only.
    struct JsonHooks
    {
        bool (*Read)(const nlohmann::ordered_json& json, MutAnyPtr value, const FieldReadContext& context) = nullptr;
        std::optional<nlohmann::ordered_json> (*Write)(ConstAnyPtr value, ConstAnyPtr document) = nullptr;
    };

    // What a value of the type can do as a whole, which a type that can be copied and compared has. Fields are compared,
    // and the edit history and the import settings are kept, this way.
    struct ValueHooks
    {
        std::function<AnyValue()> Construct; // with its fields' defaults
        std::function<AnyValue(ConstAnyPtr target)> Copy;
        std::function<bool(ConstAnyPtr a, ConstAnyPtr b)> Equal;
        std::function<void(MutAnyPtr target, ConstAnyPtr from)> Assign;
    };

    // One field of a struct: its key, where its value is and which type the value has. Everything else there is to know
    // about the value is its type's. What a library adds to the field itself is a facet.
    struct FieldInfo
    {
        // Gives the field's value in an object of the owner's type
        using Locate = std::function<const void*(const void* object)>;

        FieldInfo(std::string key, const TypeInfo& owner, const TypeInfo& type, Locate locate)
            : Key(std::move(key)), Owner(&owner), Type(&type), m_locate(std::move(locate))
        {
        }

        std::string Key;                 // in files, like "innerCone"
        const TypeInfo* Owner = nullptr; // the type it is a field of
        const TypeInfo* Type = nullptr;  // what its value is

        // The value in the target, or empty (and logged) if the target isn't of the owner's type
        [[nodiscard]] MutAnyPtr In(MutAnyPtr target) const;
        [[nodiscard]] ConstAnyPtr In(ConstAnyPtr target) const;

        // Reads the value into the target. Throws on a value of the wrong JSON type. Returns false for one to leave out,
        // which keeps what the value was, and for a target that isn't of the owner's type.
        bool Read(const nlohmann::ordered_json& json, MutAnyPtr target, const FieldReadContext& context) const;

        // Nothing for a value that is left out of a file: an unset entity id, and a map with nothing in it
        [[nodiscard]] std::optional<nlohmann::ordered_json> Write(ConstAnyPtr target, ConstAnyPtr document) const;

        // Whether the field is the same in two targets. A value that can't be compared counts as different, never as equal,
        // so a change is never missed.
        [[nodiscard]] bool Equal(ConstAnyPtr a, ConstAnyPtr b) const;

        FacetTable Facets;
    private:
        Locate m_locate;
    };

    // Everything about one type, written once: the editor draws any of its kinds from it. What only some kinds have, like a
    // component's or an asset's, is a facet that the library of that kind attached. There is one for each described C++ type
    // (TypeOf), for the whole program and never freed, and a registry only lists which of them its project knows.
    struct TypeInfo
    {
        std::string Id;   // in files, never to change once something was saved with it
        std::string Name; // in the editor, and in logs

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
        std::optional<JsonHooks> Json; // for a type that can be a field's value
        std::optional<ValueHooks> Value;
        FacetTable Facets;

        // The field with that key, or null
        [[nodiscard]] const FieldInfo* FindField(std::string_view key) const;

        // Whether two objects of the type are equal by each field, for a type that has no operator== of its own
        [[nodiscard]] bool FieldsEqual(ConstAnyPtr a, ConstAnyPtr b) const;
    };

    // A type that reads and writes JSON of its own, which is what can be a field's value
    template <typename T>
    concept FieldValue = Described<T> && requires
    {
        &TypeDescription<T>::Read;
        &TypeDescription<T>::Write;
    };

    // A value type is compared by its ==, or by the fields its description adds. One with neither would always compare
    // as equal, and a change to it would be missed.
    template <typename T>
    concept ComparableValue = !FieldValue<T> || !std::copyable<T> || std::equality_comparable<T>
        || requires(TypeBuilder<T>& builder) { TypeDescription<T>::Describe(builder); };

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

        // Fills in the type's TypeInfo from its TypeDescription. Defined in type_builder.hpp.
        template <typename T> requires ComparableValue<T>
        void DescribeType(TypeInfo& info);
    }

    template <Described T>
    const TypeInfo& TypeOf()
    {
        static detail::TypeSlot slot;
        return detail::Resolve(slot, &detail::DescribeType<T>);
    }
}

#include "crimson/types/value_types.hpp"
