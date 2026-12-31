#pragma once
#include <cstdint>
#include <deque>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    // The types that one project knows, by the ids its files call them. It lists the C++ types it is given, and owns the ones
    // that only exist as data, like a script's. A type that is retired isn't found any more, but its TypeInfo stays, so a
    // pointer to one is good for as long as the registry is.
    class TypeRegistry
    {
    public:
        TypeRegistry() = default;

        TypeRegistry(const TypeRegistry&) = delete;

        // Only so a registry can be returned from where it is made: the types it owns stay where they are, as a deque
        // keeps its elements when it is moved, which what refers to them relies on
        TypeRegistry(TypeRegistry&&) = default;
        TypeRegistry& operator=(TypeRegistry&&) = delete;

        // A described C++ type. Logged and refused, giving null, if it is listed and not retired, if another type has its id,
        // retired or not, or if the id is a node key or empty. A retired one is listed again where it was, as the same TypeInfo.
        template <Described T>
        const TypeInfo* Register() { return Register(TypeOf<T>()); }

        // A type that only exists as data, like a script's, which the registry owns. Its id is checked as a C++ type's is,
        // and a retired one of that id is made again in place, with nothing of what it had, for the caller to describe it
        // again. Null if the id is refused. What else it is (a component) is for whoever makes it to say.
        [[nodiscard]] TypeInfo* RegisterRuntimeType(std::string id, std::string name);

        // Takes the type back, as when a script that registered it is reloaded. Nothing is freed, so what points to it stays
        // valid. Everything that looks types up goes by what is registered when it does, and notices by Version. Returns
        // whether it was listed and not retired already.
        bool Retire(const TypeInfo& type);

        // The listed type with that id, or null
        [[nodiscard]] const TypeInfo* Find(std::string_view id) const;

        // Whether the type is listed and not retired
        [[nodiscard]] bool Contains(const TypeInfo& type) const;

        // The type if it is listed and not retired, and null for that and for no type, for what keeps a pointer to a type that
        // can be retired since
        [[nodiscard]] const TypeInfo* Listed(const TypeInfo* type) const { return type && Contains(*type) ? type : nullptr; }

        // Changes when a type is registered, retired or revived, for what keeps something worked out from the types. A script
        // type gets its fields after that, so read fields when they are needed, not when this changes.
        [[nodiscard]] uint64_t Version() const { return m_version; }

        // The types that are not retired, in the order they were registered, which is the order an entity's components are
        // saved and shown in
        [[nodiscard]] auto Types() const
        {
            return m_entries
                | std::views::filter([](const Entry& entry) { return !entry.Retired; })
                | std::views::transform([](const Entry& entry) -> const TypeInfo& { return *entry.Type; });
        }

        // What a node of a scene file has for itself, which a type's id can't be: its id, instance and children,
        // and the fields and flags of the types that are inline, like its name and whether it is active
        [[nodiscard]] bool IsNodeKey(std::string_view key) const;
    private:
        struct Entry
        {
            const TypeInfo* Type = nullptr;
            bool Retired = false;
            bool Runtime = false; // owned here
        };

        const TypeInfo* Register(const TypeInfo& type);

        // Whether the id can't be used, which is logged: it is empty, a node key, or that of an entry other than except's
        [[nodiscard]] bool Refuses(const std::string& id, const TypeInfo* except) const;

        std::vector<Entry> m_entries;
        std::deque<TypeInfo> m_runtime; // a deque, for the types to stay where they are as more are added
        uint64_t m_version = 0;
    };
}
