#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "crimson/assets/asset_builder.hpp"
#include "crimson/assets/asset_id.hpp"

namespace crimson
{
    // An image, decoded to 8 bits per channel
    struct Texture
    {
        uint32_t Width = 0;
        uint32_t Height = 0;
        std::vector<std::byte> Pixels; // RGBA, row by row

        // What it was imported as, which its GPU copy is made as
        bool Srgb = true;
        bool Mips = true;

        bool operator==(const Texture&) const = default;
    };

    void Describe(AssetBuilder<Texture>& texture);

    using TextureID = TypedAssetID<Texture>;

    // Reads an image file into a texture, with what the import is told to do. Its settings are what the Inspector shows.
    struct TextureImporter
    {
        bool Srgb = true; // for colors, data like normal maps has to stay linear
        bool GenerateMips = true;
        bool FlipY = false;

        bool Import(ImportSource& source, ImportOutputs& outputs) const;

        bool operator==(const TextureImporter&) const = default;
    };

    void Describe(ImporterBuilder<TextureImporter>& importer);

    namespace textures
    {
        // The image in a file held in memory, with the default settings. Errors go to the log and give nothing.
        [[nodiscard]] std::optional<Texture> Decode(std::span<const std::byte> file, bool flipY = false);

        // Width and height, without decoding the image
        [[nodiscard]] std::optional<std::pair<int, int>> ReadImageSize(std::span<const std::byte> file);
    }
}
