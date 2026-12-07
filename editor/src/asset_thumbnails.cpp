#include "crimson_editor/asset_thumbnails.hpp"

#include <span>

#include <crimson/asset_manager/importers/texture_importer.hpp>

namespace crimson::editor
{
    TextureHandle CreateTexturePreview(GpuResourceManager& gpu, const AssetDatabase& database, TextureID id)
    {
        const std::optional<AssetSource> source = database.Source(id);
        if (!source)
            return TextureHandle::Invalid();

        // A texture has no references to fill in, so its bytes are its file
        const std::optional<std::string> file = source->Read();
        if (!file)
            return TextureHandle::Invalid();

        const TextureLoadOptions options{ .GenerateMips = true, .FlipY = source->Info.Settings.value("flipY", false) };
        return CreateTextureFromMemory(gpu, std::as_bytes(std::span(*file)), options);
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
        const TextureHandle texture = CreateTexturePreview(m_gpu, m_database, id);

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
