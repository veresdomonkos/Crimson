#pragma once
#include <unordered_map>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/renderer/gpu_cache.hpp>
#include <crimson/renderer/resource_manager.hpp>

namespace crimson::editor
{
    // What a preview is made with
    struct TexturePreviewContext
    {
        GpuResourceManager& Gpu;
        const AssetManager& Assets;
    };

    // A separate copy of a texture for showing as it is stored, as UI that isn't sRGB encoded would show an sRGB texture
    // too dark, for a GpuCache of previews. It is made for the textures that are asked for, and follows the changes of the
    // texture assets.
    struct TexturePreviewTraits
    {
        using Key = TextureID;
        using Resource = TextureHandle;
        using Context = TexturePreviewContext;
        using ChangeSource = AssetChangeReader<Texture>;

        static constexpr bool kOnRequest = true;

        // Nothing if the texture can't be loaded. An image that a model made has no file, so it is shown once it is loaded,
        // which is a change to its asset, and it isn't an error before.
        static std::optional<Resource> Upload(const Context& context, const Key& id);
        static void Destroy(GpuResourceManager& gpu, const Resource& texture);
    };

    // The previews of texture assets, made when one is first drawn. Get only reads, and Sync makes and retires them, between
    // frames, as nothing that draws them is recorded then, so a texture that is replaced or removed has no UI texture id to
    // release first.
    class AssetThumbnails
    {
    public:
        AssetThumbnails(AssetManager& assets, GpuResourceManager& gpu);

        AssetThumbnails(const AssetThumbnails&) = delete;
        AssetThumbnails& operator=(const AssetThumbnails&) = delete;

        // The preview, which is the invalid handle until the Sync after it was asked for, and if the texture can't be loaded.
        // A preview is made again when its texture is imported again, with the settings it has now, which is also what an
        // undone Apply of the settings is.
        [[nodiscard]] TextureHandle Get(TextureID id);

        // Whether the preview couldn't be made at the last Sync, as opposed to not being made yet
        [[nodiscard]] bool Failed(TextureID id) const { return m_previews.Failed(id); }

        // Makes the previews that were asked for, follows the changes of the textures and destroys the ones that are gone.
        // It has to run between frames.
        void Sync();

        // Drops the preview of an asset that was deleted, which a texture that was never loaded tells nothing about. The
        // asset is gone, so it can't be told to be a texture, and the ones that were asked for are what it is looked up in.
        void Forget(AssetID id);
    private:
        GpuCache<TexturePreviewTraits> m_previews;
        std::unordered_map<AssetID, TextureID> m_asked;
    };
}
