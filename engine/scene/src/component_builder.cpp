#include "crimson/scene/component_builder.hpp"

#include <entt/core/hashed_string.hpp>

namespace crimson
{
    RuntimeComponentBuilder RegisterRuntimeComponent(TypeRegistry& types, std::string id, std::string name)
    {
        TypeInfo* type = types.RegisterRuntimeType(std::move(id), std::move(name));
        RuntimeComponentBuilder builder(type);

        if (!type)
            return builder;

        // Each runtime type has its own pool, named after its id
        const entt::id_type pool = entt::hashed_string::value(type->Id.c_str());
        const auto storage = [pool](Entity entity) -> auto& { return entity.GetRegistry().storage<RuntimeComponent>(pool); };

        ComponentFacet& facet = type->Facets.Add<ComponentFacet>();
        facet = ComponentFacet{};

        facet.Has = [storage](Entity entity) { return storage(entity).contains(entity.GetRaw()); };
        facet.Add = [storage, defaults = builder.m_defaults](Entity entity) { storage(entity).emplace(entity.GetRaw(), RuntimeComponent{ *defaults }); };
        facet.Remove = [storage](Entity entity) { storage(entity).remove(entity.GetRaw()); };

        facet.Find = [pool, type](const entt::registry& registry, entt::entity entity) -> ConstAnyPtr
        {
            const auto* values = registry.storage<RuntimeComponent>(pool);
            return values && values->contains(entity) ? detail::ErasedAccess::Make(*type, &values->get(entity)) : ConstAnyPtr();
        };

        facet.Patch = [storage, type](Entity entity, const std::function<bool(MutAnyPtr)>& change)
        {
            auto& values = storage(entity);
            if (!values.contains(entity.GetRaw()))
                return false;

            if (change(detail::ErasedAccess::Make(*type, &values.get(entity.GetRaw()))))
                values.patch(entity.GetRaw());

            return true;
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

            const ConstAnyPtr left = detail::ErasedAccess::Make(*type, &x->get(first));
            const ConstAnyPtr right = detail::ErasedAccess::Make(*type, &y->get(second));

            return std::ranges::all_of(type->Fields, [&](const FieldInfo& field) { return !field.Equal || field.Equal(left, right); });
        };

        return builder;
    }
}
