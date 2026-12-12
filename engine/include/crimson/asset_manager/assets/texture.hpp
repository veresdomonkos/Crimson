#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/asset_traits.hpp"

namespace crimson
{
    // What an image is imported with
    struct TextureSettings
    {
        bool Srgb = true; // for colors, data like normal maps has to stay linear
        bool GenerateMips = true;
        bool FlipY = false;

        bool operator==(const TextureSettings&) const = default;
    };

    // An image, decoded to 8 bits per channel
    struct Texture
    {
        uint32_t Width = 0;
        uint32_t Height = 0;
        std::vector<std::byte> Pixels; // RGBA, row by row
        TextureSettings Settings; // what it was imported with, which its GPU copy is made as

        bool operator==(const Texture&) const = default;
    };

    using TextureID = TypedAssetID<Texture>;

    template <>
    struct AssetTraits<Texture>
    {
        static constexpr std::string_view Name = "Texture"; // as files have it
        static constexpr std::array<std::string_view, 5> Extensions = { ".png", ".jpg", ".jpeg", ".tga", ".bmp" };

        using Document = TextureSettings;
        static constexpr DocumentFile Stored = DocumentFile::Meta;

        static void Fields(FieldBuilder<TextureSettings>& fields);
        static std::optional<Texture> Import(TextureSettings document, ImportSource& source);

        static const TextureSettings& DocumentOf(const Texture& texture) { return texture.Settings; }
        static TextureSettings& DocumentOf(Texture& texture) { return texture.Settings; }
        static std::vector<CompanionFile> Companions(const Texture&, const AssetInfo&, AssetManager&) { return {}; }
    };

    namespace textures
    {
        // The image in a file held in memory, with the default settings. Errors go to the log and give nothing.
        [[nodiscard]] std::optional<Texture> Decode(std::span<const std::byte> file, bool flipY = false);

        // Width and height, without decoding the image
        [[nodiscard]] std::optional<std::pair<int, int>> ReadImageSize(std::span<const std::byte> file);
    }
}
