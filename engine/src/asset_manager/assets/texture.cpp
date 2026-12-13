#include <stb_image/stb_image.h>

#include "crimson/asset_manager/assets/texture.hpp"

#include <cstring>

#include "crimson/asset_manager/import_source.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_builder.hpp"

#include "asset_manager/binary_io.hpp"
#include "types/native_types.hpp"

namespace crimson
{
    // The subfolder of the import cache
    constexpr std::string_view kTextureCacheKind = "textures";

    // The decoded image. What the settings make of it besides is set again on every import.
    static std::string WriteDecoded(const Texture& texture)
    {
        std::string bytes;
        Append<uint32_t>(bytes, texture.Width);
        Append<uint32_t>(bytes, texture.Height);
        AppendString(bytes, std::string_view(reinterpret_cast<const char*>(texture.Pixels.data()), texture.Pixels.size()));
        return bytes;
    }

    // Nothing if the bytes aren't what WriteDecoded made
    static std::optional<Texture> ReadDecoded(std::string_view bytes)
    {
        Reader reader(bytes);
        Texture texture;
        std::string pixels;

        if (!reader.Read(texture.Width) || !reader.Read(texture.Height) || !reader.ReadString(pixels) || !reader.AtEnd())
            return std::nullopt;

        if (pixels.size() != static_cast<size_t>(texture.Width) * texture.Height * 4)
            return std::nullopt;

        texture.Pixels.resize(pixels.size());
        std::memcpy(texture.Pixels.data(), pixels.data(), pixels.size());
        return texture;
    }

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

        // Decoding is what takes the time, so the image is kept as it was decoded
        const uint64_t key = source.CacheKey(*file);
        std::optional<Texture> texture;

        if (const std::optional<ImportCacheHit> hit = source.FindCached(kTextureCacheKind, key))
            texture = ReadDecoded(hit->Bytes);

        if (!texture)
        {
            texture = textures::Decode(std::as_bytes(std::span(*file)), FlipY);
            if (!texture)
                return false;

            source.StoreCached(kTextureCacheKind, key, {}, WriteDecoded(*texture));
        }

        texture->Srgb = Srgb;
        texture->Mips = GenerateMips;

        outputs.Main(std::move(*texture));
        return true;
    }

    void RegisterTextureTypes(TypeRegistry& types)
    {
        types.Register<Texture>("Texture", "Texture")
            .Asset()
            .Icon("image")
            .Color({ 0.40f, 0.62f, 0.48f });

        types.Register<TextureImporter>("TextureImporter", "Texture Importer")
            .Importer({ ".png", ".jpg", ".jpeg", ".tga", ".bmp" })
            .Produces<Texture>()
            .Field("srgb", "sRGB", &TextureImporter::Srgb, {}, { .Tooltip = "On for colors. Off for data, like normal, roughness and occlusion maps." })
            .Field("generateMips", "Generate Mips", &TextureImporter::GenerateMips)
            .Field("flipY", "Flip Y", &TextureImporter::FlipY);
    }
}
