#pragma once
#include <filesystem>
#include <optional>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_types.hpp"

namespace crimson
{
    class TypeRegistry;
}

namespace crimson::meta
{
    std::filesystem::path PathFor(const std::filesystem::path& absoluteSource);

    // What a meta file holds. The settings are as written, as reading them as their importer's type needs every asset to
    // be known, which they aren't while the files are being found.
    struct MetaFile
    {
        AssetInfo Info;
        nlohmann::json Settings = nlohmann::json::object();
    };

    // The type its importer makes is the file's type, whatever the meta says. An output of a type that isn't registered is
    // skipped, as the next import writes it again. Nothing if it can't be read.
    std::optional<MetaFile> Read(const std::filesystem::path& metaPath, const TypeInfo& type, const TypeRegistry& types);

    // Writes the asset's meta with the settings, which are the importer's type written as its fields
    bool Write(const std::filesystem::path& metaPath, const AssetInfo& info, const nlohmann::json& settings);
}
