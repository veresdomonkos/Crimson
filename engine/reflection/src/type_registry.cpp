#include "crimson/reflection/type_registry.hpp"

#include <algorithm>
#include <array>

#include "crimson/core/log.hpp"

namespace crimson
{
    bool TypeRegistry::Refuses(const std::string& id, const TypeInfo* except) const
    {
        if (id.empty())
        {
            LOG_ERROR("[Types] A type needs an id to be registered");
            return true;
        }

        if (IsNodeKey(id))
        {
            LOG_ERROR("[Types] '{}' can't be a type's id, as a node of a scene file has a key of that name", id);
            return true;
        }

        const auto taken = std::ranges::find_if(m_entries, [&](const Entry& entry) { return entry.Type != except && entry.Type->Id == id; });
        if (taken != m_entries.end())
        {
            LOG_ERROR("[Types] There already is a type with the id '{}'", id);
            return true;
        }

        return false;
    }

    const TypeInfo* TypeRegistry::Register(const TypeInfo& type)
    {
        const auto own = std::ranges::find(m_entries, &type, &Entry::Type);

        if (own != m_entries.end())
        {
            if (!own->Retired)
            {
                LOG_ERROR("[Types] '{}' ({}) is registered already", type.Name, type.Id);
                return nullptr;
            }

            // Only its own type can have its id back
            own->Retired = false;
            ++m_version;
            return &type;
        }

        if (Refuses(type.Id, &type))
            return nullptr;

        m_entries.push_back({ .Type = &type });
        ++m_version;
        return &type;
    }

    TypeInfo* TypeRegistry::RegisterRuntimeType(std::string id, std::string name)
    {
        const auto found = std::ranges::find_if(m_entries, [&](const Entry& entry) { return entry.Type->Id == id; });

        if (found != m_entries.end() && found->Retired && found->Runtime)
        {
            // The same TypeInfo, as what holds one doesn't know it was retired, with nothing left of what it described
            TypeInfo& type = *std::ranges::find(m_runtime, found->Type, [](TypeInfo& runtime) { return &runtime; });
            type = TypeInfo{ .Id = std::move(id), .Name = std::move(name) };

            found->Retired = false;
            ++m_version;
            return &type;
        }

        if (Refuses(id, nullptr))
            return nullptr;

        TypeInfo& type = m_runtime.emplace_back();
        type.Id = std::move(id);
        type.Name = std::move(name);

        m_entries.push_back({ .Type = &type, .Runtime = true });
        ++m_version;
        return &type;
    }

    bool TypeRegistry::Retire(const TypeInfo& type)
    {
        const auto found = std::ranges::find(m_entries, &type, &Entry::Type);
        if (found == m_entries.end() || found->Retired)
            return false;

        found->Retired = true;
        ++m_version;
        return true;
    }

    const TypeInfo* TypeRegistry::Find(std::string_view id) const
    {
        const auto found = std::ranges::find_if(m_entries, [id](const Entry& entry) { return !entry.Retired && entry.Type->Id == id; });
        return found != m_entries.end() ? found->Type : nullptr;
    }

    bool TypeRegistry::Contains(const TypeInfo& type) const
    {
        const auto found = std::ranges::find(m_entries, &type, &Entry::Type);
        return found != m_entries.end() && !found->Retired;
    }

    bool TypeRegistry::IsNodeKey(std::string_view key) const
    {
        constexpr std::array kNodeKeys = { "id", "instance", "children" };
        if (std::ranges::find(kNodeKeys, key) != kNodeKeys.end())
            return true;

        return std::ranges::any_of(Types(), [key](const TypeInfo& type)
        {
            return type.InlineInFile && (type.FindField(key) || (type.Flag && type.Flag->Key == key));
        });
    }
}
