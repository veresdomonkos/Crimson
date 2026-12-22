#include <stb_image/stb_image.h>

#include "crimson/assets/texture.hpp"

#include <cstring>

#include "crimson/assets/import_source.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_builder.hpp"

#include "crimson/assets/import/texture_decoding.hpp"
#include "crimson/assets/asset_builder.hpp"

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

    bool TextureImporter::Import(ImportSource& source, ImportOutputs& outputs) const
    {
        const std::optional<std::string> file = source.Read();
        if (!file)
            return false;

        std::optional<Texture> texture = DecodeCached(source, *file, FlipY);
        if (!texture)
            return false;

        texture->Srgb = Srgb;
        texture->Mips = GenerateMips;

        outputs.Main(std::move(*texture));
        return true;
    }

    void Describe(AssetBuilder<Texture>& texture)
    {
        texture.Named("Texture", "Texture")
            .Icon("image")
            .Color({ 0.40f, 0.62f, 0.48f });
    }

    void Describe(ImporterBuilder<TextureImporter>& importer)
    {
        importer.Named("TextureImporter", "Texture Importer")
            .Files({ ".png", ".jpg", ".jpeg", ".tga", ".bmp" })
            .Produces<Texture>()
            .Field("srgb", &TextureImporter::Srgb).Label("sRGB").Tooltip("On for colors. Off for data, like normal, roughness and occlusion maps.")
            .Field("generateMips", &TextureImporter::GenerateMips)
            .Field("flipY", &TextureImporter::FlipY);
    }
}
