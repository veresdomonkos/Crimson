#include "crimson/scene/component_types.hpp"

#include "crimson/assets/asset_manager.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    bool CanAddTo(ConstEntity entity)
    {
        return !entity.Has<InstancedComponent>() && !entity.Has<SceneInstanceComponent>();
    }

    bool IsFromItsScene(ConstEntity entity, const TypeInfo& component)
    {
        return entity.Has<SceneInstanceComponent>() && !component.InlineInFile;
    }

    bool IsOwn(ConstEntity entity, const TypeInfo& component)
    {
        return !entity.Has<InstancedComponent>() && !IsFromItsScene(entity, component);
    }

    void LoadComponentAssets(AssetManager& assets, ConstEntity entity)
    {
        for (const TypeInfo& type : Components(assets.Types()))
            assets.LoadReferences(entity.Find(type));
    }
}
