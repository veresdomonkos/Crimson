#include "crimson/editor/asset_thumbnails.hpp"

#include <span>

#include <crimson/core/file_read.hpp>
#include <crimson/assets/gpu/texture_upload.hpp>

namespace crimson::editor
{
    // A texture shown as it is stored, without being decoded from sRGB, and with mips for it to be shown small
    static std::optional<TextureHandle> CreatePreview(GpuResourceManager& gpu, Texture texture)
    {
        texture.Srgb = false;
        texture.Mips = true;

        const TextureHandle handle = gpu_textures::Create(gpu, texture);
        if (!handle)
            return std::nullopt;

        return handle;
    }

    std::optional<TextureHandle> TexturePreviewTraits::Upload(const Context& context, const Key& id)
    {
        const AssetDatabase& database = context.Assets.Database();
        const AssetInfo* info = database.GetInfo(id);
        if (!info)
            return std::nullopt;

        // What a model made has no file, so it is the image it was imported as, which is there once it is loaded
        if (info->IsSubAsset())
        {
            const Texture* imported = context.Assets.Find(id);
            return imported ? CreatePreview(context.Gpu, *imported) : std::nullopt;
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
                return std::nullopt;

            file = *contents;
        }

        const TextureImporter* settings = context.Assets.FindSettings<TextureImporter>(id);
        std::optional<Texture> texture = textures::Decode(std::as_bytes(std::span(file)), (settings ? *settings : TextureImporter{}).FlipY);
        if (!texture)
            return std::nullopt;

        return CreatePreview(context.Gpu, std::move(*texture));
    }

    void TexturePreviewTraits::Destroy(GpuResourceManager& gpu, const Resource& texture)
    {
        gpu.DestroyTexture(texture);
    }

    AssetThumbnails::AssetThumbnails(AssetManager& assets, GpuResourceManager& gpu)
        : m_previews(gpu, TexturePreviewContext{ gpu, assets }, assets.ReadChanges<Texture>())
    {
    }

    TextureHandle AssetThumbnails::Get(TextureID id)
    {
        m_asked.emplace(id, id);
        m_previews.Request(id);

        const TextureHandle* found = m_previews.Find(id);
        return found ? *found : TextureHandle::Invalid();
    }

    void AssetThumbnails::Sync()
    {
        m_previews.Sync();

        // Nothing is made from a preview, so what was replaced can go now
        m_previews.DestroyRetired();
    }

    void AssetThumbnails::Forget(AssetID id)
    {
        if (const auto asked = m_asked.find(id); asked != m_asked.end())
        {
            m_previews.Forget(asked->second);
            m_asked.erase(asked);
        }
    }
}
