#include "crimson/assets/asset_fields.hpp"

#include "crimson/assets/asset_database.hpp"

namespace crimson
{
    const TypeInfo* DroppedAssetOf(const TypeInfo& type)
    {
        return (type.Kind == ValueKind::List ? *type.List.Element : type).AssetId.Refers;
    }

    bool SetAsset(MutAnyPtr value, AssetID asset, const AssetDatabase& assets)
    {
        const AssetIdAccess& access = value.Type()->AssetId;

        // An empty id is of no type, so it goes in as one of the type that is held
        const TypeInfo* type = asset ? assets.GetType(asset) : access.Refers;
        return type && access.Set(value, asset, *type);
    }

    bool SetSubAssetRow(MutAnyPtr rows, const std::string& output, AssetID asset, const AssetDatabase& assets)
    {
        const MapAccess& map = rows.Type()->Map;
        const bool added = !map.Find(rows, output);

        if (SetAsset(map.Insert(rows, output), asset, assets))
            return true;

        if (added)
            map.Erase(rows, output);

        return false;
    }
}
