#pragma once
#include <utility>
#include <vector>

#include <crimson/asset_manager/asset_manager.hpp>

namespace crimson::tests
{
    // Loads every asset there is, for a test that looks at what a project's files import as without caring which of them
    // anything uses. A manager loads only what is used, so a test that doesn't use them has to load them.
    inline void LoadAll(AssetManager& assets)
    {
        std::vector<AssetID> ids;

        for (const AssetInfo* info : assets.Database().ListAll())
            ids.push_back(info->Id);

        for (const AssetID id : ids)
            assets.Load(id);
    }

    // Makes the document the asset's, saves it, and imports it again if it is the settings of what is imported, as applying
    // an asset's import settings does
    template <typename T>
    bool SaveDocument(AssetManager& assets, TypedAssetID<T> id, typename AssetTraits<T>::Document document)
    {
        AssetTraits<T>::DocumentOf(assets.Edit(id)) = std::move(document);
        return assets.Save(id);
    }
}
