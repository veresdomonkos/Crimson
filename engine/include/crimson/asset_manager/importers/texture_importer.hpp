#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>

#include "crimson/asset_manager/asset_importer.hpp"
#include "crimson/asset_manager/formats/file_format.hpp"
#include "crimson/asset_manager/importers/texture_asset.hpp"

namespace crimson
{
    // Image files, which start with sRGB and mips
    extern const FileFormat kTextureFormat;

    struct TextureLoadOptions
    {
        bool GenerateMips = false;
        bool FlipY = false;
        bool Srgb = false; // for colors, data like normal maps has to stay linear
    };

    // Decodes an image file held in memory, for images that don't come from an asset folder.
    // Errors go to the log and give an invalid handle.
    [[nodiscard]] TextureHandle CreateTextureFromMemory(GpuResourceManager& gpu, std::span<const std::byte> file, const TextureLoadOptions& options = {});

    // Width and height, without decoding the image
    [[nodiscard]] std::optional<std::pair<int, int>> ReadImageSize(std::span<const std::byte> file);

    class TextureImporter final : public AssetImporter<TextureAsset>
    {
    public:
        std::optional<TextureHandle> Load(const AssetSource&, ImportContext&) override;
        void Unload(TextureHandle&, GpuResourceManager&) override;
    };
}
