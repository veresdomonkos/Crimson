#pragma once
#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/core/embedded_resource.hpp"

namespace crimson
{
    // A file an import of this asset made, by what the source calls it
    struct AssetCompanion
    {
        std::string Name;
        AssetID Id;
    };

    struct AssetInfo
    {
        AssetID Id;
        AssetType Type;
        std::string Path; // relative to the asset folder, with forward slashes
        bool ReadOnly = false; // one of the engine's own, built into the executable
        uint32_t ImporterVersion = 1;
        nlohmann::json Settings = nlohmann::json::object();
        std::vector<AssetCompanion> Companions; // in the order they were made

        // The companion the source calls this, or empty if there is none
        [[nodiscard]] AssetID Companion(std::string_view name) const
        {
            const auto found = std::ranges::find(Companions, name, &AssetCompanion::Name);
            return found != Companions.end() ? found->Id : AssetID{};
        }
    };

    // Where an asset's bytes are: a file, or for an engine resource the executable. Importers get them from here instead
    // of opening the file themselves.
    struct AssetSource
    {
        const AssetInfo& Info;
        std::filesystem::path File; // empty for an engine resource
        const EmbeddedFile* Embedded = nullptr;

        // Logs when it fails
        [[nodiscard]] std::optional<std::string> Read() const;
    };

    // One of the engine's assets that only the renderer can use, like the tone mapping shader or the scene a new one is copied from, which pickers leave out
    [[nodiscard]] inline bool IsInternal(const AssetInfo& info)
    {
        return info.ReadOnly && info.Path.find("/internal/") != std::string::npos;
    }
}
