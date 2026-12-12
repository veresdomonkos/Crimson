#pragma once
#include "crimson/asset_manager/assets/texture.hpp"
#include "crimson/renderer/resource_manager.hpp"

namespace crimson::gpu_textures
{
    // A texture's pixels on the GPU, with the mips and the sRGB decoding its settings say. Errors go to the log and give
    // an invalid handle.
    [[nodiscard]] TextureHandle Create(GpuResourceManager& gpu, const Texture& texture);
}
