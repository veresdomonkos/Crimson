#include "crimson/gpu_assets/texture_upload.hpp"

#include <algorithm>
#include <bit>

namespace crimson::gpu_textures
{
    TextureHandle Create(GpuResourceManager& gpu, const Texture& texture)
    {
        if (texture.Pixels.empty())
            return TextureHandle::Invalid();

        TextureInfo info{};
        info.Width     = texture.Width;
        info.Height    = texture.Height;
        info.Format    = texture.Settings.Srgb ? TextureFormat::RGBA8Srgb : TextureFormat::RGBA8;
        info.Usage     = TextureUsage::Sampled;
        info.MipLevels = texture.Settings.GenerateMips ? static_cast<uint32_t>(std::bit_width(std::max(texture.Width, texture.Height))) : 1;

        return gpu.CreateTexture(info, texture.Pixels.data());
    }
}
