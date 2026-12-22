#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_id.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    // The type of asset that can be dropped on a value of the type: the one it holds, or the first element of a list does.
    // Null if that is no asset, and for a map, which has no first one.
    [[nodiscard]] const TypeInfo* DroppedAssetOf(const TypeInfo& type);

    // Sets the row of an import's output in a map of assets by output (SubAssetKind). Returns false for an asset of another
    // type, which leaves the rows as they are, as an empty one would mean none.
    bool SetSubAssetRow(MutAnyPtr rows, const std::string& output, AssetID asset, const AssetDatabase& assets);

    // A value that holds an asset, like a MaterialID
    template <typename A>
    struct TypeDescription<TypedAssetID<A>>
    {
        static constexpr std::string_view kId = "asset_ref";
        static constexpr std::string_view kName = "Asset reference";
        static constexpr ValueKind kKind = ValueKind::Asset;

        static void Describe(TypeBuilder<TypedAssetID<A>>& type)
        {
            type.With(AssetIdAccess{
                .Refers = &TypeOf<A>(),
                .Get = [](ConstAnyPtr value) { return AssetID(value.As<TypedAssetID<A>>()); },
                .Set = [](MutAnyPtr value, AssetID asset, const AssetDatabase& assets)
                {
                    const std::optional<TypedAssetID<A>> typed = asset ? assets.TryAs<A>(asset) : TypedAssetID<A>{};
                    if (!typed)
                        return false;

                    value.As<TypedAssetID<A>>() = *typed;
                    return true;
                } });
        }
    };
}
