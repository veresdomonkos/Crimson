#include "crimson/scene/component_types.hpp"

#include "crimson/assets/asset_manager.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    bool CanAddTo(ConstEntity entity)
    {
        return !entity.Has<InstancedComponent>() && !entity.Has<SceneInstanceComponent>();
    }

    bool IsOwn(ConstEntity entity, const TypeInfo& component)
    {
        return CanAddTo(entity) || (component.InlineInFile && !entity.Has<InstancedComponent>());
    }

    void LoadComponentAssets(AssetManager& assets, ConstEntity entity)
    {
        for (const TypeInfo& type : Components(assets.Types()))
            assets.LoadReferences(entity.Find(type));
    }
}
