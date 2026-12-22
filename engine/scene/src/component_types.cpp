#include "crimson/scene/component_types.hpp"

#include <cassert>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/assets/value_json.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    void CopyComponent(const TypeInfo& type, ConstEntity from, Entity to)
    {
        to.GetEntities()->CopyComponent(type, *from.GetEntities(), from.GetRaw(), to.GetRaw());
    }

    bool PatchIfChanged(Entity entity, const TypeInfo& component, const std::function<void(MutAnyPtr)>& edit)
    {
        const ConstAnyPtr current = entity.Find(component);
        assert(current && component.Object.Clone && "Only a component the entity has, which can be copied, is edited as a copy");

        AnyValue copy = AnyValue::CopyOf(current);
        copy.Patch(edit);

        if (Equal(current, copy.View()))
            return false;

        entity.Patch(component, [&](MutAnyPtr target) { component.Object.Assign(target, copy.View()); });
        return true;
    }

    void LoadReferences(AssetManager& assets, ConstAnyPtr component)
    {
        ForEachReference(component, assets.Types(), [&assets](AssetID id) { assets.Load(id); });
    }

    void LoadComponentAssets(AssetManager& assets, ConstEntity entity)
    {
        for (const TypeInfo& type : Components(assets.Types()))
            LoadReferences(assets, entity.Find(type));
    }
}
