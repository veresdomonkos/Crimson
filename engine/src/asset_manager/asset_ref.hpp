#pragma once
#include <string>
#include <string_view>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_database.hpp"

namespace crimson
{
    // How the JSON asset formats point to other assets: { "guid": ..., "path": ... }, or only a path when written by hand.
    // The id goes first, and the path is what's left if the id went away. One whose asset isn't there keeps its id
    // (made up from the path if it had none), and AssetDatabase remembers how it was written and as what type, for
    // WriteAssetRef. One to an asset of another type is dropped, with a warning.
    [[nodiscard]] AssetID ReadAssetRef(const AssetDatabase& assets, const nlohmann::json& ref, AssetType expected, std::string_view context);

    template <typename T>
    [[nodiscard]] TypedAssetID<T> ReadAssetRef(const AssetDatabase& assets, const nlohmann::json& ref, std::string_view context)
    {
        return assets.As<T>(ReadAssetRef(assets, ref, AssetType::Of<T>(), context));
    }

    [[nodiscard]] nlohmann::ordered_json WriteAssetRef(const AssetDatabase& assets, AssetID id);

    // Writes the guid of the asset a reference finds by its path into it, when its own guid is absent, can't be read or
    // names an asset that no longer exists. One whose path finds nothing, or an asset of another type, is left as it is,
    // for reading to handle. Returns whether it changed.
    bool AddMissingGuid(nlohmann::ordered_json& ref, const AssetDatabase& assets, AssetType expected, std::string_view context);

    // Points a reference to an asset that moved (old path to id) at where it is now. Returns whether it changed.
    bool UpdateAssetRef(nlohmann::ordered_json& ref, const std::unordered_map<std::string, AssetID>& moved, const AssetDatabase& assets);
}
