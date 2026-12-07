#pragma once
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/importers/shader_asset.hpp"
#include "crimson/asset_manager/importers/texture_asset.hpp"
#include "crimson/renderer/material_settings.hpp"

namespace crimson
{
    class AssetManager;

    // What a .mat file says. It is separate from the GPU's material, so it can be read, edited and written back.
    struct MaterialData
    {
        ShaderID Shader;
        MaterialSettings Settings;
        std::map<std::string, std::vector<float>> Properties; // 1 to 4 values each
        std::map<std::string, TextureID> Textures;

        bool operator==(const MaterialData&) const = default;
    };

    namespace material_data
    {
        // Missing references leave those fields empty, and only invalid JSON gives nothing. The name is what errors report.
        [[nodiscard]] std::optional<MaterialData> Parse(std::string_view text, const AssetManager& assets, std::string_view name);

        // References are written with both id and path, so they survive either one changing
        [[nodiscard]] std::string Write(const MaterialData& data, const AssetManager& assets);

        // Points a .mat file's references to assets that moved (old path to id) at where they are now, and leaves the rest
        // of it as it is. Gives the new text, or nothing if no reference moved.
        [[nodiscard]] std::optional<std::string> UpdateReferences(std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const AssetManager& assets);

        // The text with the guid written into each reference that finds its asset by path alone, or by a guid that is
        // unreadable or stale. Nothing if the text isn't a material object, or no reference needed one. The name is what warnings report.
        [[nodiscard]] std::optional<std::string> AddMissingGuids(std::string_view text, const AssetManager& assets, std::string_view name);
    }
}
