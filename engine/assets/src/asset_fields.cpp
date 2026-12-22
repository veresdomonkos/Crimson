#include "crimson/assets/asset_fields.hpp"

namespace crimson
{
    const TypeInfo* DroppedAssetOf(const TypeInfo& type)
    {
        return (type.Kind == ValueKind::List ? *type.List.Element : type).AssetId.Refers;
    }

    bool SetSubAssetRow(MutAnyPtr rows, const std::string& output, AssetID asset, const AssetDatabase& assets)
    {
        const MapAccess& map = rows.Type()->Map;
        const bool added = !map.Find(rows, output);

        if (map.Element->AssetId.Set(map.Insert(rows, output), asset, assets))
            return true;

        if (added)
            map.Erase(rows, output);

        return false;
    }
}
