#pragma once
#include <utility>
#include <vector>

#include <crimson/assets/asset_manager.hpp>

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

    // Makes the asset what it is given, saves it to its file, and imports it again
    template <typename T>
    bool SaveAsset(AssetManager& assets, TypedAssetID<T> id, T asset)
    {
        // An asset that can't be patched can't be saved either, which Save says
        assets.Patch(id, [&](T& stored) { stored = std::move(asset); });
        return assets.Save(id);
    }

    // Makes the settings the source's, writes them to its meta, and imports it again with them, as applying an asset's import
    // settings does
    template <typename I>
    bool SaveImportSettings(AssetManager& assets, AssetID id, I settings)
    {
        return assets.PatchSettings<I>(id, [&](I& stored) { stored = std::move(settings); });
    }
}
