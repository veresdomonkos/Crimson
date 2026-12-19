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

        facet.Equal = [find = facet.Find, type](const entt::registry& a, entt::entity first, const entt::registry& b, entt::entity second)
        {
            return detail::ComponentsEqual(*type, find(a, first), find(b, second));
        };

        // Its values have the type that was made for it, whose identity is not RuntimeComponent's, so the hooks are made by hand
        type->Value = ValueHooks{
            .Construct = [type, defaults = builder.m_defaults] { return detail::ErasedAccess::MakeValue(*type, RuntimeComponent{ *defaults }); },
            .Copy = [type](ConstAnyPtr target)
            {
                const auto* component = static_cast<const RuntimeComponent*>(detail::ErasedAccess::Data(target, *type));
                return component ? detail::ErasedAccess::MakeValue(*type, RuntimeComponent(*component)) : AnyValue();
            },
            .Equal = [type](ConstAnyPtr a, ConstAnyPtr b) { return detail::FieldsEqual(*type, a, b); },
            .Assign = [type](MutAnyPtr target, ConstAnyPtr from)
            {
                auto* to = static_cast<RuntimeComponent*>(detail::ErasedAccess::Data(target, *type));
                const auto* source = static_cast<const RuntimeComponent*>(detail::ErasedAccess::Data(from, *type));

                if (to && source)
                    *to = *source;
            } };

        return builder;
    }
}
