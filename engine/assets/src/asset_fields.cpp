#include "crimson/assets/asset_fields.hpp"

#include "crimson/assets/asset_manager.hpp"

namespace crimson
{
    const AssetDatabase& DatabaseOf(const AssetManager& assets)
    {
        return assets.Database();
    }

    DocumentContext ContextOf(const AssetManager& assets)
    {
        return assets.Context();
    }
}
