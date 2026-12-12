#pragma once
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/renderer/gpu_mesh.hpp"
#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    // The GPU copies of the assets that are drawn: shaders, textures, materials and meshes, found by the id of the asset
    // they are made from. It is the only code that makes or destroys the GPU resources of assets. The assets themselves
    // are plain data in the AssetManager, which doesn't know the GPU exists.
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
        ~GpuAssets();


        GpuAssets(const GpuAssets&) = delete;
        GpuAssets& operator=(const GpuAssets&) = delete;

        // Makes the GPU copy of each asset that was added, makes it again when it changed (in place when it can be, as
        // for a material that is only edited), and destroys it when the asset is gone. In the order the assets are made
        // from each other: shaders, textures, materials, then meshes. The materials that use what was replaced are made
        // again or point to the new texture, before the old one is destroyed.
        void Sync();

        [[nodiscard]] ShaderHandle Get(ShaderID id) const;
        [[nodiscard]] TextureHandle Get(TextureID id) const;
        [[nodiscard]] MaterialHandle Get(MaterialID id) const;
        [[nodiscard]] const GpuMesh& Get(MeshID id) const;
    private:
        // A material and what it was made from, to tell what an edit changed
        struct UploadedMaterial
        {
            MaterialHandle Handle;
            Material From;
        };

        // What each Upload gives is invalid or empty if it failed, which is logged
        [[nodiscard]] ShaderHandle Upload(const Shader& shader, std::string_view name);
        [[nodiscard]] TextureHandle Upload(const Texture& texture, std::string_view name);
        [[nodiscard]] MaterialHandle Upload(const Material& material, std::string_view name);
        [[nodiscard]] std::optional<GpuMesh> Upload(const Mesh& mesh, std::string_view name);

        void SyncShaders(std::vector<ShaderHandle>& retired, std::unordered_set<ShaderID>& replaced);
        void SyncTextures(std::vector<TextureHandle>& retired, std::unordered_set<TextureID>& replaced);
        void SyncMaterials(const std::unordered_set<ShaderID>& shaders, const std::unordered_set<TextureID>& textures, std::vector<MaterialHandle>& retired);
        void SyncMeshes(std::vector<GpuMesh>& retired);

        // Makes the material again, for one whose shader was made again, or that can't be edited in place. The old
        // handle is retired. Keeps nothing for one that doesn't upload.
        void Recreate(MaterialID id, std::vector<MaterialHandle>& retired);

        // Shows what the material is now on the one made from what it was. False means it has to be made again.
        [[nodiscard]] bool Update(UploadedMaterial& uploaded, const Material& to);

        // Points the slots that hold the texture at what it is now, or at the empty one if it is gone
        void UpdateUse(UploadedMaterial& uploaded, TextureID texture);

        void ApplyValues(const Material& material, MaterialHandle handle);
        void ApplyDefaults(const Shader& shader, MaterialHandle handle);
        void ApplyProperty(MaterialHandle material, const std::string& name, const std::vector<float>& values);

        // What a material's texture slot uses when nothing is assigned to it. Invalid means the backend's white texture.
        [[nodiscard]] TextureHandle EmptySlotTexture(const Shader& shader, const std::string& slot);

        AssetManager& m_assets;
        GpuResourceManager& m_gpu;

        std::unordered_map<ShaderID, ShaderHandle> m_shaders;
        std::unordered_map<TextureID, TextureHandle> m_textures;
        std::unordered_map<MaterialID, UploadedMaterial> m_materials;
        std::unordered_map<MeshID, GpuMesh> m_meshes;

        // Materials that didn't upload, for another try when the shader they are waiting for shows up
        std::unordered_set<MaterialID> m_notUploaded;

        TextureHandle m_flatNormal; // made when a shader first needs it
        MaterialID m_missingMaterial; // what Get gives for a material that isn't there
        GpuMesh m_emptyMesh;
    };
}
