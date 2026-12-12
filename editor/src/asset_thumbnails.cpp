#include "crimson_editor/asset_thumbnails.hpp"

#include <span>

#include <crimson/core/file_read.hpp>
#include <crimson/gpu_assets/texture_upload.hpp>

namespace crimson::editor
{
    TextureHandle CreateTexturePreview(GpuResourceManager& gpu, const AssetManager& assets, TextureID id)
    {
        const AssetDatabase& database = assets.Database();
        if (!database.GetInfo(id))
            return TextureHandle::Invalid();

        // A texture has no references to fill in, so its bytes are its file, or the executable's copy of it
        std::string file;

        if (const EmbeddedFile* embedded = database.GetEmbedded(id))
        {
            file = std::string(embedded->Text());
        }
        else
        {
            const std::optional<std::string> contents = ReadFile(database.GetFilePath(id));
            if (!contents)
                return TextureHandle::Invalid();

            file = *contents;
        }

        // As it is stored, which can differ from what it was imported as until its settings are applied
        std::optional<Texture> texture = textures::Decode(std::as_bytes(std::span(file)), assets.StoredDocument(id).FlipY);
        if (!texture)
            return TextureHandle::Invalid();

        // As stored, so not decoded from sRGB
        texture->Settings.Srgb = false;
        texture->Settings.GenerateMips = true;
        return gpu_textures::Create(gpu, *texture);
    }

    AssetThumbnails::~AssetThumbnails()
    {
        for (const auto& [id, texture] : m_thumbnails)
        {
            if (texture)
                m_gpu.DestroyTexture(texture);
        }
    }

    TextureHandle AssetThumbnails::Get(TextureID id)
    {
        if (const auto it = m_thumbnails.find(id); it != m_thumbnails.end())
            return it->second;

        // A file that can't be read is remembered too, so that it isn't decoded again every frame
        const TextureHandle texture = CreateTexturePreview(m_gpu, m_assets, id);

        m_thumbnails.emplace(id, texture);
        return texture;
    }

    void AssetThumbnails::Release(AssetID id)
    {
        if (const auto it = m_thumbnails.find(id); it != m_thumbnails.end())
        {
            if (it->second)
                m_gpu.DestroyTexture(it->second);

            m_thumbnails.erase(it);
        }
    }
}
