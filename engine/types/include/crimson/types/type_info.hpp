#pragma once
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "crimson/core/enum_names.hpp"
#include "crimson/types/any_value.hpp"
#include "crimson/types/asset_id.hpp"
#include "crimson/types/facet_table.hpp"

namespace crimson
{
    class AssetDatabase;

    // What a value is. Everything that is done with one (read, written, compared, searched, drawn) is a switch over these.
    enum class ValueKind : uint8_t
    {
        Bool,
        Int,
        Float,
        Vec3,
        Vec4,
        Color,
        String,
        Enum,
        Asset,  // the id of an asset of one type
        Entity, // the id of an entity
        List,
        Map,
        Struct
    };

    // How the values are reached that no one C++ type stands for, each for the kind of its name

    // An enum, whose value is its index among the names
    struct EnumAccess
    {
        std::span<const EnumName> Names;
        size_t (*Get)(ConstAnyPtr value) = nullptr;
        void (*Set)(MutAnyPtr value, size_t index) = nullptr;
    };

    struct AssetIdAccess
    {
        const TypeInfo* Refers = nullptr; // the type of asset it holds the id of
        AssetID (*Get)(ConstAnyPtr value) = nullptr;

        // An empty id empties it. False, and nothing set, for an asset of another type.
        bool (*Set)(MutAnyPtr value, AssetID asset, const AssetDatabase& assets) = nullptr;
    };

    struct ListAccess
    {
        const TypeInfo* Element = nullptr;
        size_t (*Size)(ConstAnyPtr list) = nullptr;
        ConstAnyPtr (*At)(ConstAnyPtr list, size_t index) = nullptr;
        MutAnyPtr (*MutableAt)(MutAnyPtr list, size_t index) = nullptr;
        void (*Resize)(MutAnyPtr list, size_t size) = nullptr;
    };

    // Values by name
    struct MapAccess
    {
        const TypeInfo* Element = nullptr;
        std::vector<std::string> (*Keys)(ConstAnyPtr map) = nullptr;                // sorted, for a file to be written the same every time
        ConstAnyPtr (*Find)(ConstAnyPtr map, const std::string& key) = nullptr;     // empty for a key that isn't there
        MutAnyPtr (*Insert)(MutAnyPtr map, const std::string& key) = nullptr;       // the element there is, or a new one
        void (*Erase)(MutAnyPtr map, const std::string& key) = nullptr;
    };

    // How an object of the type is made, copied and assigned as a whole, which is how the edit history and the import settings
    // keep one. New and Clone are empty for a type that can't be, like a scene.
    struct ObjectOps
    {
        std::function<AnyValue()> New; // with its fields' defaults
        std::function<AnyValue(ConstAnyPtr object)> Clone;
        std::function<void(MutAnyPtr to, ConstAnyPtr from)> Assign;
    };

    // One field of a struct: its key, where its value is and which type the value has. Everything else there is to know
    // about the value is its type's. What a library adds to the field itself is a facet.
    struct FieldInfo
    {
        // Where the value is in an object of the owner's type. Only In calls it, which gives what it finds in a const owner as const.
        using FindValue = std::function<void*(void* owner)>;

        FieldInfo(std::string key, const TypeInfo& owner, const TypeInfo& type, FindValue find)
            : Key(std::move(key)), Owner(&owner), Type(&type), m_find(std::move(find))
        {
        }

        std::string Key;                 // in files, like "innerCone"
        const TypeInfo* Owner = nullptr; // the type it is a field of
        const TypeInfo* Type = nullptr;  // what its value is

        // The value in the target, or empty (and logged) if the target isn't of the owner's type
        [[nodiscard]] MutAnyPtr In(MutAnyPtr target) const;
        [[nodiscard]] ConstAnyPtr In(ConstAnyPtr target) const;

        FacetTable Facets;
    private:
        FindValue m_find;
    };

    // Everything about one type, written once: the editor draws any of its kinds from it. What only some kinds have, like a
    // component's or an asset's, is a facet that the library of that kind attached. There is one for each described C++ type
    // (TypeOf), for the whole program and never freed, and a registry only lists which of them its project knows.
    struct TypeInfo
    {
        std::string Id;   // in files, never to change once something was saved with it
        std::string Name; // in the editor, and in logs
        ValueKind Kind = ValueKind::Struct;

        std::vector<FieldInfo> Fields; // of a struct
        EnumAccess Enum;               // and each of these for its kind only
        AssetIdAccess AssetId;
        ListAccess List;
        MapAccess Map;
        ObjectOps Object;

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

        FacetTable Facets;

        // The field with that key, or null
        [[nodiscard]] const FieldInfo* FindField(std::string_view key) const;
    };

    // Whether two values are of the same type and equal, a struct by each of its fields. Nothing equals an empty pointer.
    [[nodiscard]] bool Equal(ConstAnyPtr a, ConstAnyPtr b);

    // Visits each value that isn't a struct, a list or a map: the ones that are in the value, however deep, or itself
    void ForEachSingle(ConstAnyPtr value, const std::function<void(ConstAnyPtr single)>& visit);
    void ForEachSingle(MutAnyPtr value, const std::function<void(MutAnyPtr single)>& visit); // to change them

    // A type that says which kind of value it is, which is what a field can be of. A component or an asset doesn't.
    template <typename T>
    concept FieldValue = Described<T> && std::semiregular<T> && requires
    {
        { TypeDescription<T>::kKind } -> std::convertible_to<ValueKind>;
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

        // Fills in the type's TypeInfo from its TypeDescription. Defined in type_builder.hpp.
        template <typename T>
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
