#include "crimson/scene/component_types.hpp"

#include <cassert>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/assets/asset_references.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    void CopyComponent(const TypeInfo& type, Entity from, Entity to)
    {
        to.GetEntities()->CopyComponent(type, *from.GetEntities(), from.GetRaw(), to.GetRaw());
    }

    bool PatchIfChanged(Entity entity, const TypeInfo& component, const std::function<void(MutAnyPtr)>& edit)
    {
        const ConstAnyPtr current = entity.Find(component);
        assert(current && component.Value && "Only a component the entity has, which can be copied and compared, is edited as a copy");

        AnyValue copy = component.Value->Copy(current);
        copy.Patch(edit);

        if (component.Value->Equal(current, copy.View()))
            return false;

        entity.Patch(component, [&](MutAnyPtr target) { component.Value->Assign(target, copy.View()); });
        return true;
    }

    void LoadReferences(AssetManager& assets, ConstAnyPtr component)
    {
        if (!component)
            return;

        documents::ForEachReference(component.Type()->Fields, component, assets.Context(), [&assets](AssetID id) { assets.Load(id); });
    }

    void LoadComponentAssets(AssetManager& assets, Entity entity)
    {
        for (const TypeInfo& type : Components(assets.Types()))
            LoadReferences(assets, entity.Find(type));
    }
}
