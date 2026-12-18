#include "asset_manager/importers/texture_decoding.hpp"

#include <cstring>
#include <span>
#include <string>

#include "crimson/asset_manager/import_source.hpp"

#include "asset_manager/binary_io.hpp"

namespace crimson
{
    namespace
    {
        // The subfolder of the import cache
        constexpr std::string_view kTextureCacheKind = "textures";

        // The decoded image. What the settings make of it besides is set again on every import.
        std::string WriteDecoded(const Texture& texture)
        {
            std::string bytes;
            Append<uint32_t>(bytes, texture.Width);
            Append<uint32_t>(bytes, texture.Height);
            AppendString(bytes, std::string_view(reinterpret_cast<const char*>(texture.Pixels.data()), texture.Pixels.size()));
            return bytes;
        }

        // Nothing if the bytes aren't what WriteDecoded made
        std::optional<Texture> ReadDecoded(std::string_view bytes)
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
    }

    std::optional<Texture> DecodeCached(ImportSource& source, std::string_view bytes, bool flipY)
    {
        // Decoding is what takes the time, so the image is kept as it was decoded
        if (const std::optional<std::string> hit = source.FindCached(kTextureCacheKind, bytes))
        {
            if (std::optional<Texture> texture = ReadDecoded(*hit))
                return texture;
        }

        std::optional<Texture> texture = textures::Decode(std::as_bytes(std::span(bytes)), flipY);
        if (texture)
            source.StoreCached(kTextureCacheKind, bytes, {}, WriteDecoded(*texture));

        return texture;
    }
}
