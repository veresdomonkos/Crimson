#include "crimson/assets/gpu/gpu_assets.hpp"

#include <vector>

namespace crimson
{
    GpuAssets::GpuAssets(AssetManager& assets, GpuResourceManager& gpu)
        : m_assets(assets), m_gpu(gpu), m_missingMaterial(engine_materials::Missing(assets.Database())),
          m_shaders(gpu, GpuAssetContext{ gpu, assets, *this, m_materialWarnings }, assets.ReadChanges<Shader>()),
          m_textures(gpu, GpuAssetContext{ gpu, assets, *this, m_materialWarnings }, assets.ReadChanges<Texture>()),
          m_meshes(gpu, GpuAssetContext{ gpu, assets, *this, m_materialWarnings }, assets.ReadChanges<Mesh>()),
          m_materials(gpu, GpuAssetContext{ gpu, assets, *this, m_materialWarnings }, assets.ReadChanges<Material>())
    {
    }

    // Where an asset is, or where what replaced it is when it isn't there, like an engine asset that was renamed
    template <typename A, typename Cache>
    static const typename Cache::Resource* FindReplaced(const AssetManager& assets, const Cache& cache, TypedAssetID<A> id)
    {
        if (const auto* found = cache.Find(id))
            return found;

        const AssetDatabase& database = assets.Database();
        return cache.Find(database.As<A>(database.Redirect(id)));
    }

    ShaderHandle GpuAssets::Get(ShaderID id) const
    {
        const ShaderHandle* found = m_shaders.Find(id);
        return found ? *found : ShaderHandle::Invalid();
    }

    TextureHandle GpuAssets::Get(TextureID id) const
    {
        const TextureHandle* found = FindReplaced(m_assets, m_textures, id);
        return found ? *found : TextureHandle::Invalid();
    }

    MaterialHandle GpuAssets::Get(MaterialID id) const
    {
        const auto* found = FindReplaced(m_assets, m_materials, id);
        if (!found)
            found = m_materials.Find(m_missingMaterial);

        return found ? found->Handle : MaterialHandle::Invalid();
    }

    const GpuMesh& GpuAssets::Get(MeshID id) const
    {
        const GpuMesh* found = FindReplaced(m_assets, m_meshes, id);
        return found ? *found : m_emptyMesh;
    }

    bool GpuAssets::IsMissing(MaterialHandle handle) const
    {
        const auto* missing = m_materials.Find(m_missingMaterial);
        return missing && handle == missing->Handle;
    }

    void GpuAssets::Sync()
    {
        // In the order the assets are made from each other
        m_shaders.Sync();
        m_textures.Sync();

        std::vector<AssetID> replaced;
        for (const ShaderID id : m_shaders.Replaced())
            replaced.push_back(id);

        for (const TextureID id : m_textures.Replaced())
            replaced.push_back(id);

        m_materials.Sync(replaced);
        m_meshes.Sync();

        // Last, as what replaced them may have needed them until now, and they use each other in this order
        m_materials.DestroyRetired();
        m_meshes.DestroyRetired();
        m_textures.DestroyRetired();
        m_shaders.DestroyRetired();
    }
}
