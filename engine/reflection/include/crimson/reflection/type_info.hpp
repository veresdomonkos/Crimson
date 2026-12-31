#pragma once
#include <atomic>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "crimson/core/enum_names.hpp"
#include "crimson/reflection/action_id.hpp"
#include "crimson/reflection/any_value.hpp"
#include "crimson/reflection/asset_id.hpp"
#include "crimson/reflection/entity_id.hpp"
#include "crimson/reflection/hints.hpp"

namespace crimson
{
    // What a value is. Everything that is done with one (read, written, compared, searched, drawn) is a switch over these.
    enum class ValueKind : uint8_t
    {
        Bool,
        Int,
        Float,
        Vec3,
        Vec4,
        Rotation,
        Color,
        String,
        Enum,
        Asset,  // the id of an asset of one type
        Entity, // the id of an entity, any or one that has a component
        Action, // the id of one of the project's input actions, of one kind
        Layer,  // the id of one of the project's collision layers
        List,
        Map,
        Struct
    };

    // An enum, the id of an asset, an entity or an action, a list and a map are each many C++ types, so what works on any of
    // them goes through these functions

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

        // Told the asset's type, as an id doesn't say it, which has to be Refers for an empty id too. False, and nothing set, for
        // another one.
        bool (*Set)(MutAnyPtr value, AssetID asset, const TypeInfo& assetType) = nullptr;
    };

    struct EntityIdAccess
    {
        const TypeInfo* Refers = nullptr; // the component the entity has to have, or null for any entity
        EntityID (*Get)(ConstAnyPtr value) = nullptr;
        void (*Set)(MutAnyPtr value, EntityID entity) = nullptr;
    };

    struct ActionIdAccess
    {
        ActionKind Kind = ActionKind::Button; // of the actions it can hold the id of
        ActionID (*Get)(ConstAnyPtr value) = nullptr;
        void (*Set)(MutAnyPtr value, ActionID action) = nullptr;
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
    // keep one. All three are empty for a type that can't be copied, like a scene.
    struct ObjectOps
    {
        std::function<AnyValue()> New; // with its fields' defaults
        std::function<AnyValue(ConstAnyPtr object)> Clone;
        std::function<void(MutAnyPtr to, ConstAnyPtr from)> Assign;
    };

    // One field of a struct: its key, where its value is and which type the value has. Everything else there is to know
    // about the value is its type's.
    struct FieldInfo
    {
        // Where the value is in an object of the owner's type. Only In calls it, which gives what it finds in a const owner as const.
        using FindValue = std::function<void*(void* owner)>;

        FieldInfo(std::string key, const TypeInfo& owner, const TypeInfo& type, FindValue find);

        std::string Key;                 // in files, like "innerCone"
        const TypeInfo* Owner = nullptr; // the type it is a field of
        const TypeInfo* Type = nullptr;  // what its value is

        // The value in the target, or empty (and logged) if the target isn't of the owner's type
        [[nodiscard]] MutAnyPtr In(MutAnyPtr target) const;
        [[nodiscard]] ConstAnyPtr In(ConstAnyPtr target) const;

#ifdef CRIMSON_EDITOR
        FieldHints Hints;
#endif
    private:
        FindValue m_find;
    };

    // Where what an object needs comes from
    enum class NeedFrom : uint8_t
    {
        Scope, // the nearest scope of a running scene that has it
        Entity // the entity the object is on, which has to have it
    };

    // One member of an object that the running scene fills in, by its type
    struct NeedInfo
    {
        const TypeInfo* Type = nullptr; // what it needs
        NeedFrom From = NeedFrom::Scope;

        // Gives the object what was found, or null to take it away: a pointer to an object of the type, or to the EntityID of the
        // entity for a component that is plain data
        std::function<void(void* object, void* value)> Set;
    };

    // What a type is in the engine, if it is more than a value. The library that has such types derives what only they have
    // from it, and gives it back from a TypeInfo, so nothing here knows which there are.
    struct TypeRole
    {
        virtual ~TypeRole() = default;
    };

    // Everything about one type, written once: it is read, saved, compared and drawn from this. There is one for each
    // described C++ type (TypeOf), for the whole program and never freed, and a registry only lists which of them its project
    // knows.
    struct TypeInfo
    {
        // A component, an asset and an importer have both. A value like a float has only a name, as no file says which type a
        // value is, and a struct that is only a field needs neither.
        std::string Id;   // in files, never to change once something was saved with it
        std::string Name; // in the editor, and in logs

        ValueKind Kind = ValueKind::Struct;

        std::vector<FieldInfo> Fields; // of a struct
        std::vector<NeedInfo> Needs;   // of a class whose objects a running scene has
        EnumAccess Enum;               // and each of these for its kind only
        AssetIdAccess AssetId;
        EntityIdAccess EntityId;
        ActionIdAccess ActionId;
        ListAccess List;
        MapAccess Map;
        ObjectOps Object;

        // In a scene file, its fields are keys of the entity's node, next to "id" and "children", instead of in an object under
        // the type's id. No type can then have one of those keys as its id.
        bool InlineInFile = false;

        // A node key that stands for the type itself, for an inline type without fields: the key holds WhenPresent while the
        // entity has it, and the other value or no key while it doesn't
        struct NodeFlag
        {
            std::string Key;
            bool WhenPresent = true;
        };

        std::optional<NodeFlag> Flag;

        std::unique_ptr<const TypeRole> Role; // null for a value

#ifdef CRIMSON_EDITOR
        TypeHints Hints;
#endif

        // Gives the type its role, for whoever describes the type to fill in
        template <std::derived_from<TypeRole> R>
        R& MakeRole()
        {
            assert(!Role && "A type has one role");

            auto made = std::make_unique<R>();
            R& role = *made;
            Role = std::move(made);
            return role;
        }

        // The field with that key, or null
        [[nodiscard]] const FieldInfo* FindField(std::string_view key) const;
    };

    // What a list or a map holds, however deep, or the type itself if it is neither
    [[nodiscard]] const TypeInfo& ElementOf(const TypeInfo& type);

    // Whether two values are of the same type and equal, a struct by each of its fields. Nothing equals an empty pointer.
    [[nodiscard]] bool Equal(ConstAnyPtr a, ConstAnyPtr b);

    // Visits each value that isn't a struct, a list or a map: the ones that are in the value, however deep, or itself
    void ForEachSingle(ConstAnyPtr value, const std::function<void(ConstAnyPtr single)>& visit);
    void ForEachSingle(MutAnyPtr value, const std::function<void(MutAnyPtr single)>& visit); // to change them

    namespace detail
    {
        // Where a type's TypeInfo is. It is made the first time the type is asked for, and not freed.
        struct TypeSlot
        {
            TypeInfo* Info = nullptr;
            std::atomic<bool> Described{ false };
        };

        // The slot's TypeInfo, which fill describes once, under a lock that the type being described may take again. A type
        // that asks for its own while it is described gets it as it is, which is what lets a type refer to itself.
        const TypeInfo& Resolve(TypeSlot& slot, void (*fill)(TypeInfo& info));
    }

    template <Described T>
    const TypeInfo& TypeOf()
    {
        static detail::TypeSlot slot;
        return detail::Resolve(slot, [](TypeInfo& info) { Fill(info, std::type_identity<T>{}); });
    }
}
