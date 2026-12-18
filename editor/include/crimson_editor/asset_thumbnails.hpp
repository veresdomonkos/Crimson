#pragma once
#include <unordered_map>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/assets/texture.hpp>
#include <crimson/renderer/resource_manager.hpp>

namespace crimson::editor
{
    // A separate copy of a texture for showing as it is stored, as UI that isn't sRGB encoded would show an sRGB
    // texture too dark. The caller owns it, and destroys it with GpuResourceManager::DestroyTexture.
    [[nodiscard]] TextureHandle CreateTexturePreview(GpuResourceManager& gpu, const AssetManager& assets, TextureID id);

    // The previews of texture assets, loaded the first time one is drawn. A texture goes when its asset is replaced or
    // removed, which is between frames, as nothing that draws it is recorded then. There is no UI texture id to release first.
    class AssetThumbnails
    {
    public:
        AssetThumbnails(const AssetManager& assets, GpuResourceManager& gpu) : m_assets(assets), m_gpu(gpu) {}
        ~AssetThumbnails();

        AssetThumbnails(const AssetThumbnails&) = delete;
        AssetThumbnails& operator=(const AssetThumbnails&) = delete;

        // Gives the invalid handle if the texture can't be loaded. An image that a model made has no file, so it is shown once
        // it is loaded, and asked for again until then.
        [[nodiscard]] TextureHandle Get(TextureID id);
        // Drops the preview of the asset and of what it makes, for them to be loaded again as they are now
        void Release(AssetID id);
    private:
        const AssetManager& m_assets;
        GpuResourceManager& m_gpu;
        std::unordered_map<AssetID, TextureHandle> m_thumbnails;
    };
}
