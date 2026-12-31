#pragma once
#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>

#include "crimson/reflection/any_value.hpp"
#include "crimson/reflection/asset_id.hpp"
#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    class TypeRegistry;

    // Lists the assets and importers of this library, which are described next to each one
    void RegisterAssetTypes(TypeRegistry& types);

    // What an import of a source made besides its main asset, by the name the importer gives it
    struct ImportedOutput
    {
        std::string Name;
        const TypeInfo* Type = nullptr;

        bool operator==(const ImportedOutput&) const = default;
    };

    struct AssetInfo
    {
        AssetID Id;
        const TypeInfo* Type = nullptr;
        const TypeInfo* Importer = nullptr; // the importer the file is read by, null for a file that is the asset itself
        std::string Path; // relative to the asset folder, with forward slashes. "<source path>#<name>" for a sub-asset.
        bool ReadOnly = false; // one of the engine's own, built into the executable
        uint32_t ImporterVersion = 1;

        // On a source that is imported: what it is imported with, as its importer's type, which is what its meta holds. Empty
        // for an asset that is its own file, and for one whose meta can't be read as the importer's type.
        AnyValue Settings;

        // On a source that is imported: every output its last import made besides the asset, replaced or not, in the order
        // it made them
        std::vector<ImportedOutput> Outputs;

        // On a sub-asset: the asset it is part of, and the name its import gives it
        AssetID Source;
        std::string SubName;

        [[nodiscard]] bool IsSubAsset() const { return static_cast<bool>(Source); }
    };

    // One of the engine's assets that only the renderer can use, like the tone mapping shader or the scene a new one is copied from, which pickers leave out
    [[nodiscard]] inline bool IsInternal(const AssetInfo& info)
    {
        return info.ReadOnly && info.Path.find("/internal/") != std::string::npos;
    }
}
