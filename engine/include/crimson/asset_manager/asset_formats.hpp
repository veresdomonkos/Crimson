#pragma once
#include <cassert>
#include <concepts>
#include <memory>
#include <utility>
#include <vector>

#include "crimson/asset_manager/asset_format.hpp"
#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/formats/file_format.hpp"

namespace crimson
{
    // The format of each registered type of asset, which the facade owns. Nothing here depends on loading.
    class AssetFormats
    {
    public:
        void Add(AssetType type, std::unique_ptr<AssetFormat> format);

        // Null for a type that isn't registered
        [[nodiscard]] const AssetFormat* Find(AssetType type) const;

        // The format of a type that has data. A type registers its format with FormatFor checking that it is one, so this
        // knows what it holds.
        template <HasAssetData T>
        [[nodiscard]] const DataFormat<AssetData<T>>& Of() const
        {
            const AssetFormat* format = Find(AssetType::Of<T>());
            assert(format && "the type isn't registered");
            return static_cast<const DataFormat<AssetData<T>>&>(*format);
        }
    private:
        std::vector<std::pair<AssetType, std::unique_ptr<AssetFormat>>> m_formats;
    };

    // Whether a format can be registered for a type: a description for one that has no data, or a format class, which for
    // a type with data is a format of that data, which is what Of gives
    template <typename Format, typename T>
    concept FormatFor = (std::same_as<Format, FileFormat> && !HasAssetData<T>)
        || (std::derived_from<Format, AssetFormat> && (!HasAssetData<T> || std::derived_from<Format, DataFormat<AssetData<T>>>));

    // What registering owns for a format class, as MakeAssetFormat(FileFormat) does for a description
    template <std::derived_from<AssetFormat> Format>
    [[nodiscard]] std::unique_ptr<AssetFormat> MakeAssetFormat(Format format)
    {
        return std::make_unique<Format>(std::move(format));
    }
}
