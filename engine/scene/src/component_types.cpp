#include "crimson/scene/component_types.hpp"

#include "crimson/assets/asset_manager.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    void LoadComponentAssets(AssetManager& assets, ConstEntity entity)
    {
        for (const TypeInfo& type : Components(assets.Types()))
            assets.LoadReferences(entity.Find(type));
    }
}
