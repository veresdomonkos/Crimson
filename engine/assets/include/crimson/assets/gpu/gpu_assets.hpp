#pragma once
#include "crimson/assets/asset_manager.hpp"
#include "crimson/assets/gpu/gpu_traits.hpp"
#include "crimson/renderer/gpu_cache.hpp"
#include "crimson/renderer/gpu_mesh.hpp"
#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    // The GPU copies of the assets that are drawn: shaders, textures, materials and meshes, found by the id of the asset
    // they are made from. It is the only code that makes or destroys the GPU resources of assets, through a GpuCache of each
    // kind. The assets themselves are plain data in the AssetManager, which doesn't know the GPU exists.
    //
    // Sync takes what changed in the assets, and has to run once a frame before recording, between frames, as it can
    // destroy resources. Get only reads, and gives a fallback for what isn't there, so drawing needs no check: an
    // invalid handle for a shader or texture (the backend's white one for a texture), the missing material for a
    // material, and nothing to draw for a mesh. What an asset gave is valid until the next Sync.
    //
    // The AssetManager has to outlive it, and it has to be destroyed while the resource manager is.
    class GpuAssets
    {
    public:
        GpuAssets(AssetManager& assets, GpuResourceManager& gpu);

        GpuAssets(const GpuAssets&) = delete;
        GpuAssets& operator=(const GpuAssets&) = delete;

        // Makes the GPU copy of each asset that was added, makes it again when it changed (in place when it can be, as
        // for a material that is only edited), and destroys it when the asset is gone. In the order the assets are made
        // from each other: shaders, textures, materials, then meshes. The materials that use what was replaced are made
        // again or point to the new texture, before the old one is destroyed. What a material couldn't be made for, as
        // its shader wasn't there, is tried again when the shader is.
        void Sync();

        [[nodiscard]] ShaderHandle Get(ShaderID id) const;
        [[nodiscard]] TextureHandle Get(TextureID id) const;
        [[nodiscard]] MaterialHandle Get(MaterialID id) const;
        [[nodiscard]] const GpuMesh& Get(MeshID id) const;

        // Whether the handle is what Get gives for a material that isn't there, which isn't one to draw with
        [[nodiscard]] bool IsMissing(MaterialHandle handle) const;
    private:
        AssetManager& m_assets;
        GpuResourceManager& m_gpu;

        MaterialWarnings m_materialWarnings;
        MaterialID m_missingMaterial; // what Get gives for a material that isn't there
        GpuMesh m_emptyMesh;

        // In the order they are destroyed in, backwards: a material uses the shaders and textures, and goes first
        GpuCache<GpuTraits<Shader>> m_shaders;
        GpuCache<GpuTraits<Texture>> m_textures;
        GpuCache<GpuTraits<Mesh>> m_meshes;
        GpuCache<GpuTraits<Material>> m_materials;
    };
}
