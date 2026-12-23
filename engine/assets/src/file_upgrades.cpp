#include "file_upgrades.hpp"

#include <cassert>
#include <cstdint>
#include <utility>

#include "crimson/assets/asset_builder.hpp"

namespace crimson::file_upgrades
{
    // At the top, where a file that is saved has it too
    static void SetVersion(Json& file, int version)
    {
        if (file.contains(kVersionKey))
        {
            file[kVersionKey] = version;
            return;
        }

        Json versioned = { { kVersionKey, version } };
        versioned.update(file);
        file = std::move(versioned);
    }

    int NewestVersion(const TypeInfo& type)
    {
        const AssetTypeInfo* asset = AssetOf(type);
        return asset ? static_cast<int>(asset->Upgrades.size()) + 1 : 1;
    }

    std::optional<int> Upgrade(const TypeInfo& type, Json& file)
    {
        assert(!type.FindField(kVersionKey) && "The version of the file is under this key");

        const int newest = NewestVersion(type);
        const auto written = file.find(kVersionKey);

        if (written != file.end() && !written->is_number_integer())
            return std::nullopt;

        const int64_t version = written != file.end() ? written->get<int64_t>() : 1;
        if (version < 1 || version > newest)
            return std::nullopt;

        const int had = static_cast<int>(version);
        if (had == newest)
            return had;

        const AssetTypeInfo& asset = *AssetOf(type);
        for (int from = had; from < newest; ++from)
            asset.Upgrades[from - 1](file);

        SetVersion(file, newest);
        return had;
    }
}
