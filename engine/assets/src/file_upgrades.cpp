#include "file_upgrades.hpp"

#include <cassert>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <utility>

#include "crimson/assets/asset_builder.hpp"

namespace crimson
{
    // At the top, where a file that is saved has it too
    static void SetVersion(Json& file, int version)
    {
        if (file.contains(kFileVersionKey))
        {
            file[kFileVersionKey] = version;
            return;
        }

        Json versioned = { { kFileVersionKey, version } };
        versioned.update(file);
        file = std::move(versioned);
    }

    int NewestFileVersion(const TypeInfo& type)
    {
        const AssetTypeInfo* asset = AssetOf(type);
        return asset ? static_cast<int>(asset->Upgrades.size()) + 1 : 1;
    }

    int UpgradeFile(const TypeInfo& type, Json& file)
    {
        assert(!type.FindField(kFileVersionKey) && "The version of the file is under this key");

        const int newest = NewestFileVersion(type);
        const auto written = file.find(kFileVersionKey);

        // One that isn't a whole number is no version either
        const int64_t version = written == file.end() ? 1 : written->is_number_integer() ? written->get<int64_t>() : 0;
        if (version < 1 || version > newest)
            throw std::runtime_error(std::format("it has version {}, and this editor reads up to {}", written->dump(), newest));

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
