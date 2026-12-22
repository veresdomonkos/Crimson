#pragma once
#include <string>
#include <string_view>

#include "crimson/assets/asset_id.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class AssetDatabase;

    // The type of asset that can be dropped on a value of the type: the one it holds, or the first element of a list does.
    // Null if that is no asset, and for a map, which has no first one.
    [[nodiscard]] const TypeInfo* DroppedAssetOf(const TypeInfo& type);

    // Sets a value that holds an asset, which an empty id empties. False, and nothing set, for an asset of another type and an
    // id the database doesn't know. A missing asset is known, by the type it was read as.
    bool SetAsset(MutAnyPtr value, AssetID asset, const AssetDatabase& assets);

    // Sets the row of an import's output in a map of assets by output (SubAssetKind). Returns false for an asset of another
    // type, which leaves the rows as they are, as an empty one would mean none.
    bool SetSubAssetRow(MutAnyPtr rows, const std::string& output, AssetID asset, const AssetDatabase& assets);

    namespace detail
    {
        // Makes a typed id where the type is only known at runtime, once it is seen to be the right one
        template <typename A>
        struct AssetIdSetter
        {
            static bool Set(MutAnyPtr value, AssetID asset, const TypeInfo& assetType)
            {
                if (asset && &assetType != &TypeOf<A>())
                    return false;

                value.As<TypedAssetID<A>>() = TypedAssetID<A>(asset);
                return true;
            }
        };
    }

    // A value that holds an asset, like a MaterialID
    template <typename A>
    void Describe(TypeBuilder<TypedAssetID<A>>& type)
    {
        type.Named("Asset reference").Is(AssetIdAccess{
            .Refers = &TypeOf<A>(),
            .Get = [](ConstAnyPtr value) { return AssetID(value.As<TypedAssetID<A>>()); },
            .Set = &detail::AssetIdSetter<A>::Set });
    }
}
