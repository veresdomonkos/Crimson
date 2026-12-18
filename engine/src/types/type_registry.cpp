#include "crimson/types/type_registry.hpp"

#include <algorithm>
#include <array>

#include <entt/core/hashed_string.hpp>

#include "crimson/core/log.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    std::optional<size_t> TypeRegistration::FindField(std::string_view key) const
    {
        const auto found = std::ranges::find(Fields, key, &FieldInfo::Key);
        return found != Fields.end() ? std::optional(static_cast<size_t>(found - Fields.begin())) : std::nullopt;
    }

    TypeRegistration* TypeRegistry::Add(AssetType key, std::string id, std::string name)
    {
        if (IsNodeKey(id))
        {
            LOG_ERROR("[Types] '{}' can't be a type's id, as a node of a scene file has a key of that name", id);
            return nullptr;
        }

        if (Find(id))
        {
            LOG_ERROR("[Types] There already is a type with the id '{}'", id);
            return nullptr;
        }

        if (Find(key))
        {
            LOG_ERROR("[Types] '{}' ({}) is registered already, as {}", name, id, NameOf(key));
            return nullptr;
        }

        TypeRegistration& type = m_types.emplace_back();
        type.Key = key;
        type.Id = std::move(id);
        type.Name = std::move(name);

        m_byKey.emplace(key, &type);
        ++m_version;
        return &type;
    }

    TypeRegistration& TypeRegistry::Refused()
    {
        return m_refused.emplace_back();
    }

    RuntimeComponentBuilder TypeRegistry::RegisterRuntimeComponent(std::string id, std::string name)
    {
        // Its key is its id's, as there is no C++ type to be it
        const entt::id_type pool = entt::hashed_string::value(id.c_str());
        TypeRegistration* type = Add(AssetType::FromKey(pool), std::move(id), std::move(name));
        RuntimeComponentBuilder builder(type);

        if (!type)
            return builder;

        // Each runtime type has its own pool, named after its id
        ComponentFacet& facet = type->Component.emplace();
        const auto storage = [pool](Entity entity) -> auto& { return entity.GetRegistry().storage<RuntimeComponent>(pool); };

        facet.Has = [storage](Entity entity) { return storage(entity).contains(entity.GetHandle()); };
        facet.Get = [storage](Entity entity) -> void*
        {
            auto& values = storage(entity);
            return values.contains(entity.GetHandle()) ? &values.get(entity.GetHandle()) : nullptr;
        };
        facet.Add = [storage, defaults = builder.m_defaults](Entity entity) { storage(entity).emplace(entity.GetHandle(), RuntimeComponent{ *defaults }); };
        facet.Remove = [storage](Entity entity) { storage(entity).remove(entity.GetHandle()); };

        facet.Peek = [pool](const entt::registry& registry, entt::entity entity) -> const void*
        {
            const auto* values = registry.storage<RuntimeComponent>(pool);
            return values && values->contains(entity) ? &values->get(entity) : nullptr;
        };

        facet.Copy = [pool](const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)
        {
            const auto* values = from.storage<RuntimeComponent>(pool);
            if (!values || !values->contains(source))
                return;

            auto& targets = to.storage<RuntimeComponent>(pool);

            if (targets.contains(target))
                targets.get(target) = values->get(source);
            else
                targets.emplace(target, values->get(source));
        };

        facet.Equal = [pool, type](const entt::registry& a, entt::entity first, const entt::registry& b, entt::entity second)
        {
            const auto* x = a.storage<RuntimeComponent>(pool);
            const auto* y = b.storage<RuntimeComponent>(pool);
            const bool hasX = x && x->contains(first);
            const bool hasY = y && y->contains(second);

            if (!hasX || !hasY)
                return !hasX && !hasY;

            return std::ranges::all_of(type->Fields, [&](const FieldInfo& field) { return !field.Equal || field.Equal(&x->get(first), &y->get(second)); });
        };

        return builder;
    }

    bool TypeRegistry::Unregister(AssetType type)
    {
        const auto found = m_byKey.find(type);
        if (found == m_byKey.end())
            return false;

        found->second->Retired = true;
        m_byKey.erase(found);
        ++m_version;
        return true;
    }

    const TypeRegistration* TypeRegistry::Find(AssetType type) const
    {
        const auto found = m_byKey.find(type);
        return found != m_byKey.end() ? found->second : nullptr;
    }

    const TypeRegistration* TypeRegistry::Find(std::string_view id) const
    {
        const auto found = std::ranges::find_if(m_types, [id](const TypeRegistration& type) { return !type.Retired && type.Id == id; });
        return found != m_types.end() ? &*found : nullptr;
    }

    std::string_view TypeRegistry::NameOf(AssetType type) const
    {
        const TypeRegistration* found = Find(type);
        return found ? std::string_view(found->Name) : std::string_view("Unknown");
    }

    bool TypeRegistry::IsNodeKey(std::string_view key) const
    {
        constexpr std::array kNodeKeys = { "id", "name", "active", "instance", "children" };
        if (std::ranges::find(kNodeKeys, key) != kNodeKeys.end())
            return true;

        return std::ranges::any_of(m_types, [key](const TypeRegistration& type)
        {
            return !type.Retired && type.Component && type.Component->InlineInFile && type.FindField(key);
        });
    }
}
