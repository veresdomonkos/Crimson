#include "crimson/asset_manager/asset_formats.hpp"

#include <algorithm>

namespace crimson
{
    void AssetFormats::Add(AssetType type, std::unique_ptr<AssetFormat> format)
    {
        m_formats.emplace_back(type, std::move(format));
    }

    const AssetFormat* AssetFormats::Find(AssetType type) const
    {
        const auto found = std::ranges::find(m_formats, type, &std::pair<AssetType, std::unique_ptr<AssetFormat>>::first);
        return found != m_formats.end() ? found->second.get() : nullptr;
    }
}
