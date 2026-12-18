#pragma once
#include <filesystem>
#include <optional>

#include "crimson/asset_manager/asset_types.hpp"

namespace crimson
{
    class TypeRegistry;
}

namespace crimson::meta
{
    std::filesystem::path PathFor(const std::filesystem::path& absoluteSource);

    // The type its importer makes is the file's type, whatever the meta says. An output of a type that isn't registered is
    // skipped, as the next import writes it again. Nothing if it can't be read.
    std::optional<AssetInfo> Read(const std::filesystem::path& metaPath, AssetType type, const TypeRegistry& types);
    bool Write(const std::filesystem::path& metaPath, const AssetInfo& meta, const TypeRegistry& types);
}
