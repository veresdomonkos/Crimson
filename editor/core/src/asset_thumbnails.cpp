#include "crimson/editor/asset_thumbnails.hpp"

#include <span>

#include <crimson/core/file_read.hpp>
#include <crimson/assets/gpu/texture_upload.hpp>

namespace crimson::editor
{
    TextureHandle CreateTexturePreview(GpuResourceManager& gpu, const AssetManager& assets, TextureID id)
    {
        const AssetDatabase& database = assets.Database();
        const AssetInfo* info = database.GetInfo(id);
        if (!info)
            return TextureHandle::Invalid();

        // What a model made has no file, so it is the image it was imported as, which is there once it is loaded
        if (info->IsSubAsset())
        {
            const Texture* imported = assets.Find(id);
            if (!imported)
                return TextureHandle::Invalid();

            Texture texture = *imported;
            texture.Srgb = false;
            texture.Mips = true;
            return gpu_textures::Create(gpu, texture);
        }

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
        std::optional<Texture> texture = textures::Decode(std::as_bytes(std::span(file)), assets.SavedImportSettings<TextureImporter>(id).FlipY);
        if (!texture)
            return TextureHandle::Invalid();

        // As stored, so not decoded from sRGB
        texture->Srgb = false;
        texture->Mips = true;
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

        // An image of a model that isn't loaded yet is only not there for now
        if (!texture)
        {
            const AssetInfo* info = m_assets.Database().GetInfo(id);
            if (info && info->IsSubAsset())
                return texture;
        }

        m_thumbnails.emplace(id, texture);
        return texture;
    }

    void AssetThumbnails::Release(AssetID id)
    {
        // The images a model holds are imported again with it, so theirs go too, as do those it no longer makes
        std::erase_if(m_thumbnails, [&](const auto& entry)
        {
            const AssetInfo* info = m_assets.Database().GetInfo(entry.first);
            if (entry.first != id && info && info->Source != id)
                return false;

            if (entry.second)
                m_gpu.DestroyTexture(entry.second);

            return true;
        });
    }
}
