#include "crimson/scene/entity_object.hpp"

#include <utility>

namespace crimson
{
    void AssignExported(MutAnyPtr to, ConstAnyPtr from)
    {
        for (const FieldInfo& field : from.Type()->Fields)
            field.Type->Object.Assign(field.In(to), field.In(from));
    }

    void EntityObjectInfo::Setup(entt::id_type pool, std::function<OwnedObject()> make)
    {
        Make = std::move(make);
        Pool = pool;

        Add = [this](entt::registry& registry, entt::entity entity) { registry.storage<OwnedObject>(Pool).emplace(entity, Make()); };
        Remove = [this](entt::registry& registry, entt::entity entity) { registry.storage<OwnedObject>(Pool).remove(entity); };

        Find = [this](const entt::registry& registry, entt::entity entity) -> ConstAnyPtr
        {
            const OwnedObject* object = On(registry, entity);
            return object ? ConstAnyPtr(object->Object) : ConstAnyPtr();
        };

        Patch = [this](entt::registry& registry, entt::entity entity, const std::function<void(MutAnyPtr)>& change)
        {
            registry.storage<OwnedObject>(Pool).patch(entity, [&](OwnedObject& object) { change(object.Object); });
        };

        MarkRemoving = [this](entt::registry& registry, entt::entity entity, bool removing)
        {
            registry.storage<OwnedObject>(Pool).get(entity).IsRemoving = removing;
        };

        Copy = [this](const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)
        {
            const OwnedObject* object = On(from, source);
            if (!object)
                return;

            // Found before the target gets one, which can move it when both are in the same registry
            const ConstAnyPtr values = object->Object;
            auto& pool = to.storage<OwnedObject>(Pool);
            if (!pool.contains(target))
                pool.emplace(target, Make());

            AssignExported(pool.get(target).Object, values);
        };
    }

    const OwnedObject* EntityObjectInfo::On(const entt::registry& registry, entt::entity entity) const
    {
        const auto* pool = registry.storage<OwnedObject>(Pool);
        return pool && pool->contains(entity) ? &pool->get(entity) : nullptr;
    }
}
