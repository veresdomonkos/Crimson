#include "crimson/assets/asset_fields.hpp"

namespace crimson
{
    const TypeInfo* DroppedAssetOf(const TypeInfo& type)
    {
        return (type.Kind == ValueKind::List ? *type.List.Element : type).AssetId.Refers;
    }
}
