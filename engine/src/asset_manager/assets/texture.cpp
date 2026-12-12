#include <stb_image/stb_image.h>

#include "crimson/asset_manager/assets/texture.hpp"

#include <cstring>

#include "crimson/asset_manager/field_builder.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    namespace textures
    {
        std::optional<Texture> Decode(std::span<const std::byte> file, bool flipY)
        {
            int width = 0, height = 0, channels = 0;

            stbi_set_flip_vertically_on_load_thread(flipY ? 1 : 0);
            stbi_uc* pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(file.data()), static_cast<int>(file.size()), &width, &height, &channels, STBI_rgb_alpha);

            if (!pixels)
            {
                LOG_ERROR("[Assets] Failed to decode image: {}", stbi_failure_reason());
                return std::nullopt;
            }

            Texture texture;
            texture.Width = static_cast<uint32_t>(width);
            texture.Height = static_cast<uint32_t>(height);
            texture.Pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
            std::memcpy(texture.Pixels.data(), pixels, texture.Pixels.size());
            texture.Settings.FlipY = flipY;

            stbi_image_free(pixels);
            return texture;
        }

        std::optional<std::pair<int, int>> ReadImageSize(std::span<const std::byte> file)
        {
            int width = 0, height = 0, channels = 0;

            if (!stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(file.data()), static_cast<int>(file.size()), &width, &height, &channels))
                return std::nullopt;

            return std::pair{ width, height };
        }
    }

    void AssetTraits<Texture>::Fields(FieldBuilder<TextureSettings>& fields)
    {
        fields
            .Field("srgb", "sRGB", &TextureSettings::Srgb, {}, { .Tooltip = "On for colors. Off for data, like normal, roughness and occlusion maps." })
            .Field("generateMips", "Generate Mips", &TextureSettings::GenerateMips)
            .Field("flipY", "Flip Y", &TextureSettings::FlipY);
    }

    std::optional<Texture> AssetTraits<Texture>::Import(TextureSettings document, ImportSource& source)
    {
        const std::optional<std::string> file = source.Read();
        if (!file)
            return std::nullopt;

        std::optional<Texture> texture = textures::Decode(std::as_bytes(std::span(*file)), document.FlipY);
        if (texture)
            texture->Settings = document;

        return texture;
    }
}
