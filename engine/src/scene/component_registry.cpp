#include "crimson/scene/component_registry.hpp"

#include <algorithm>
#include <array>

#include <entt/core/hashed_string.hpp>

#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/core/log.hpp"
#include "crimson/scene/component_builder.hpp"

namespace crimson
{
    std::optional<size_t> ComponentType::FindField(std::string_view key) const
    {
        const auto found = std::ranges::find(Fields, key, &FieldInfo::Key);
        return found != Fields.end() ? std::optional(static_cast<size_t>(found - Fields.begin())) : std::nullopt;
    }

    ComponentType* ComponentRegistry::Add(std::string id, std::string name)
    {
        if (IsNodeKey(id))
        {
            LOG_ERROR("[Components] '{}' can't be a component's id, as a node of a scene file has a key of that name", id);
            return nullptr;
        }

        if (Find(id))
        {
            LOG_ERROR("[Components] There already is a component with the id '{}'", id);
            return nullptr;
        }

        ComponentType& type = m_types.emplace_back();
        type.Id = std::move(id);
        type.Name = std::move(name);
        return &type;
    }

    RuntimeComponentBuilder ComponentRegistry::RegisterRuntime(std::string id, std::string name)
    {
        ComponentType* type = Add(std::move(id), std::move(name));
        RuntimeComponentBuilder builder(type);

        if (!type)
            return builder;

        // Each runtime type has its own pool, named after its id
        const entt::id_type pool = entt::hashed_string::value(type->Id.c_str());
        const auto storage = [pool](Entity entity) -> auto& { return entity.GetRegistry().storage<RuntimeComponent>(pool); };

        type->Has = [storage](Entity entity) { return storage(entity).contains(entity.GetHandle()); };
        type->Get = [storage](Entity entity) -> void*
        {
            auto& values = storage(entity);
            return values.contains(entity.GetHandle()) ? &values.get(entity.GetHandle()) : nullptr;
        };
        type->Add = [storage, defaults = builder.m_defaults](Entity entity) { storage(entity).emplace(entity.GetHandle(), RuntimeComponent{ *defaults }); };
        type->Remove = [storage](Entity entity) { storage(entity).remove(entity.GetHandle()); };

        type->Peek = [pool](const entt::registry& registry, entt::entity entity) -> const void*
        {
            const auto* values = registry.storage<RuntimeComponent>(pool);
            return values && values->contains(entity) ? &values->get(entity) : nullptr;
        };

        type->Copy = [pool](const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)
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

        type->Equal = [pool, type](const entt::registry& a, entt::entity first, const entt::registry& b, entt::entity second)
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

    const ComponentType* ComponentRegistry::Find(std::string_view id) const
    {
        const auto found = std::ranges::find(m_types, id, &ComponentType::Id);
        return found != m_types.end() ? &*found : nullptr;
    }

    bool ComponentRegistry::IsNodeKey(std::string_view key) const
    {
        constexpr std::array kNodeKeys = { "id", "name", "active", "instance", "children" };
        if (std::ranges::find(kNodeKeys, key) != kNodeKeys.end())
            return true;

        return std::ranges::any_of(m_types, [key](const ComponentType& type)
        {
            return type.InlineInFile && type.FindField(key);
        });
    }

    void CopyComponent(const ComponentType& type, Entity from, Entity to)
    {
        if (type.Has(from))
            type.Copy(from.GetRegistry(), from.GetHandle(), to.GetRegistry(), to.GetHandle());
    }

    void ApplyPreset(const ComponentType& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets)
    {
        type.Add(entity);
        preset.Apply(type.Get(entity), assets);
    }

    FieldRef FindSpawnField(const ComponentRegistry& registry, AssetType asset)
    {
        for (const ComponentType& type : registry.Types())
        {
            for (size_t index = 0; index < type.Fields.size(); ++index)
            {
                const std::optional<AssetDrop>& drop = type.Fields[index].Drop;

                if (drop && drop->SpawnsFrom && drop->Type == asset)
                    return { &type, index };
            }
        }

        return {};
    }

    FieldRef FindDropField(const ComponentRegistry& registry, Entity entity, AssetType asset)
    {
        for (const ComponentType& type : registry.Types())
        {
            if (!type.Has(entity))
                continue;

            for (size_t index = 0; index < type.Fields.size(); ++index)
            {
                const std::optional<AssetDrop>& drop = type.Fields[index].Drop;

                if (drop && drop->DropTarget && drop->Type == asset)
                    return { &type, index };
            }
        }

        return {};
    }

    void LoadComponentAssets(AssetManager& assets, Entity entity)
    {
        for (const ComponentType& type : assets.Components().Types())
        {
            const void* component = type.Has(entity) ? type.Get(entity) : nullptr;
            if (!component)
                continue;

            for (const FieldInfo& field : type.Fields)
                field.ForEachReference(component, assets.Context(), [&assets](AssetID id) { assets.Load(id); });
        }
    }

    void AssignField(const ComponentType& type, size_t field, Entity entity, AssetManager& assets)
    {
        void* component = type.Get(entity);
        if (!component)
            return;

        // The hooks look at what the field refers to, and set fields that refer to more
        LoadComponentAssets(assets, entity);

        for (const AssignedHook& hook : type.Assigned)
        {
            if (hook.Field == field)
                hook.Run(component, assets);
        }

        LoadComponentAssets(assets, entity);

        if (type.Constrain)
            type.Constrain(component);
    }

    bool AssignAsset(const ComponentType& type, size_t field, Entity entity, AssetID asset, AssetManager& assets)
    {
        void* component = type.Get(entity);
        const std::optional<AssetDrop>& drop = type.Fields[field].Drop;

        if (!component || !drop)
            return false;

        assets.Load(asset);

        if (!drop->Assign(component, asset, assets))
            return false;

        AssignField(type, field, entity, assets);
        return true;
    }
}
