#include "crimson/assets/gpu/gpu_assets.hpp"

#include <algorithm>
#include <array>

#include <glm/glm.hpp>

#include "crimson/core/log.hpp"
#include "crimson/assets/gpu/texture_upload.hpp"

namespace crimson
{
    // What the asset is called in the log
    static std::string NameOf(const AssetManager& assets, AssetID id)
    {
        const AssetInfo* info = assets.Database().GetInfo(id);
        return info ? info->Path : id.ToString();
    }

    GpuAssets::GpuAssets(AssetManager& assets, GpuResourceManager& gpu)
        : m_assets(assets), m_gpu(gpu), m_missingMaterial(engine_materials::Missing(assets.Database()))
    {
    }

    GpuAssets::~GpuAssets()
    {
        // The materials use the textures and the shaders, so they go first
        for (const auto& [id, uploaded] : m_materials)
            m_gpu.DestroyMaterial(uploaded.Handle);

        for (const auto& [id, mesh] : m_meshes)
        {
            m_gpu.DestroyVertexBuffer(mesh.VertexBuffer);
            m_gpu.DestroyIndexBuffer(mesh.IndexBuffer);
        }

        for (const auto& [id, texture] : m_textures)
            m_gpu.DestroyTexture(texture);

        for (const auto& [id, shader] : m_shaders)
            m_gpu.DestroyShader(shader);

        if (m_flatNormal)
            m_gpu.DestroyTexture(m_flatNormal);
    }

    // Where an asset is, or where what replaced it is when it isn't there, like an engine asset that was renamed
    template <typename A, typename Map>
    static typename Map::const_iterator FindReplaced(const AssetManager& assets, const Map& map, TypedAssetID<A> id)
    {
        const auto found = map.find(id);
        if (found != map.end())
            return found;

        const AssetDatabase& database = assets.Database();
        return map.find(database.As<A>(database.Redirect(id)));
    }

    ShaderHandle GpuAssets::Get(ShaderID id) const
    {
        const auto found = m_shaders.find(id);
        return found != m_shaders.end() ? found->second : ShaderHandle::Invalid();
    }

    TextureHandle GpuAssets::Get(TextureID id) const
    {
        const auto found = FindReplaced(m_assets, m_textures, id);
        return found != m_textures.end() ? found->second : TextureHandle::Invalid();
    }

    MaterialHandle GpuAssets::Get(MaterialID id) const
    {
        auto found = FindReplaced(m_assets, m_materials, id);
        if (found == m_materials.end())
            found = m_materials.find(m_missingMaterial);

        return found != m_materials.end() ? found->second.Handle : MaterialHandle::Invalid();
    }

    const GpuMesh& GpuAssets::Get(MeshID id) const
    {
        const auto found = FindReplaced(m_assets, m_meshes, id);
        return found != m_meshes.end() ? found->second : m_emptyMesh;
    }

    ShaderHandle GpuAssets::Upload(const Shader& shader, std::string_view name)
    {
        const ShaderHandle handle = m_gpu.CreateShader(shader.Binary);
        if (!handle)
            LOG_ERROR("[GpuAssets] CreateShader failed for '{}'", name);

        return handle;
    }

    TextureHandle GpuAssets::Upload(const Texture& texture, std::string_view name)
    {
        const TextureHandle handle = gpu_textures::Create(m_gpu, texture);
        if (!handle)
            LOG_ERROR("[GpuAssets] CreateTexture failed for '{}'", name);

        return handle;
    }

    std::optional<GpuMesh> GpuAssets::Upload(const Mesh& mesh, std::string_view name)
    {
        VertexBufferInfo vertexInfo{
            .Layout = { ShaderDataType::Float3, ShaderDataType::Float3, ShaderDataType::Float2, ShaderDataType::Float4 },
            .Size   = mesh.Vertices.size() * sizeof(MeshVertex),
            .Usage  = BufferUsage::Static
        };
        IndexBufferInfo indexInfo{
            .Size  = mesh.Indices.size() * sizeof(uint32_t),
            .Usage = BufferUsage::Static,
            .Type  = IndexType::UInt32
        };

        GpuMesh uploaded;
        uploaded.VertexBuffer = m_gpu.CreateVertexBuffer(vertexInfo, mesh.Vertices.data());
        uploaded.IndexBuffer = m_gpu.CreateIndexBuffer(indexInfo, mesh.Indices.data());

        if (!uploaded.VertexBuffer || !uploaded.IndexBuffer)
        {
            LOG_ERROR("[GpuAssets] GPU buffer creation failed for '{}'", name);

            if (uploaded.VertexBuffer)
                m_gpu.DestroyVertexBuffer(uploaded.VertexBuffer);

            if (uploaded.IndexBuffer)
                m_gpu.DestroyIndexBuffer(uploaded.IndexBuffer);

            return std::nullopt;
        }

        uploaded.SubMeshes = mesh.SubMeshes;
        uploaded.MaterialSlots = mesh.MaterialSlots;
        uploaded.Bounds = mesh.Bounds;
        return uploaded;
    }

    void GpuAssets::ApplyProperty(MaterialHandle material, const std::string& name, const std::vector<float>& v)
    {
        switch (v.size())
        {
            case 1: m_gpu.SetMaterialPropertyByName(material, name, v[0]); return;
            case 2: m_gpu.SetMaterialPropertyByName(material, name, glm::vec2(v[0], v[1])); return;
            case 3: m_gpu.SetMaterialPropertyByName(material, name, glm::vec3(v[0], v[1], v[2])); return;
            case 4: m_gpu.SetMaterialPropertyByName(material, name, glm::vec4(v[0], v[1], v[2], v[3])); return;
            default:
                LOG_WARN("[GpuAssets] Property '{}': unsupported size {}", name, v.size());
        }
    }

    // Sets the settings, properties and textures the material lists on the one made from it
    void GpuAssets::ApplyValues(const Material& material, MaterialHandle handle)
    {
        m_gpu.SetMaterialSettings(handle, material.Settings);

        for (const auto& [name, values] : material.Properties)
            ApplyProperty(handle, name, values.Numbers);

        for (const auto& [slot, id] : material.Textures)
        {
            const TextureHandle texture = Get(id);

            // A missing one has been warned about when it was read
            if (!texture)
            {
                if (!m_assets.Database().IsMissing(id))
                    LOG_WARN("[GpuAssets] Texture '{}' failed to load", slot);

                continue;
            }

            m_gpu.SetMaterialTexture(handle, slot, texture);
        }

        // Only a cutout material cuts, so the shader's AlphaCutoff is 0 for any other, which nothing is under
        if (material.Settings.RenderMode != MaterialRenderMode::Cutout)
        {
            const Shader* shader = m_assets.Find(material.Shader);
            if (shader && shader->Interface.Properties.contains(PropertyId("AlphaCutoff")))
                m_gpu.SetMaterialPropertyByName(handle, "AlphaCutoff", 0.0f);
        }
    }

    // Sets every property the shader declares a default for
    void GpuAssets::ApplyDefaults(const Shader& shader, MaterialHandle handle)
    {
        for (const auto& [id, property] : shader.Interface.Properties)
        {
            if (!property.Default.empty())
                ApplyProperty(handle, property.Name, property.Default);
        }
    }

    TextureHandle GpuAssets::EmptySlotTexture(const Shader& shader, const std::string& slot)
    {
        const auto& textures = shader.Interface.Textures;
        const auto it = textures.find(PropertyId(slot));

        if (it == textures.end() || it->second.Default != ShaderTextureDefault::Normal)
            return TextureHandle::Invalid();

        if (!m_flatNormal)
        {
            // Pointing straight out of the surface
            constexpr std::array<unsigned char, 4> pixel = { 128, 128, 255, 255 };
            m_flatNormal = m_gpu.CreateTexture({ .Width = 1, .Height = 1, .Format = TextureFormat::RGBA8, .Usage = TextureUsage::Sampled }, pixel.data());
        }

        return m_flatNormal;
    }

    MaterialHandle GpuAssets::Upload(const Material& material, std::string_view name)
    {
        const Shader* shader = m_assets.Find(material.Shader);
        const ShaderHandle shaderHandle = Get(material.Shader);
        if (!shader || !shaderHandle)
        {
            LOG_ERROR("[GpuAssets] '{}': shader not found or failed to load", name);
            return MaterialHandle::Invalid();
        }

        const MaterialHandle handle = m_gpu.CreateMaterial(shaderHandle, material.Settings);
        if (!handle)
        {
            LOG_ERROR("[GpuAssets] CreateMaterial failed for '{}'", name);
            return MaterialHandle::Invalid();
        }

        ApplyDefaults(*shader, handle);

        for (const auto& [id, texture] : shader->Interface.Textures)
        {
            if (const TextureHandle empty = EmptySlotTexture(*shader, texture.Name))
                m_gpu.SetMaterialTexture(handle, texture.Name, empty);
        }

        ApplyValues(material, handle);
        return handle;
    }

    bool GpuAssets::Update(UploadedMaterial& uploaded, const Material& to)
    {
        const Material& from = uploaded.From;

        // A material's GPU resources are laid out for its shader, so another shader needs a new material
        if (from.Shader != to.Shader)
            return false;

        const Shader* shader = m_assets.Find(to.Shader);
        if (!shader)
            return false;

        // Only what changed: replacing a texture has to wait for the GPU, and a dragged color slider gets here every frame
        // The defaults first, for a property that is no longer in the material to go back to its default
        ApplyDefaults(*shader, uploaded.Handle);

        Material values = to;
        values.Textures.clear();
        ApplyValues(values, uploaded.Handle);

        for (const auto& [name, texture] : to.Textures)
        {
            const auto previous = from.Textures.find(name);
            if (previous != from.Textures.end() && previous->second == texture)
                continue;

            if (const TextureHandle handle = Get(texture))
                m_gpu.SetMaterialTexture(uploaded.Handle, name, handle);
        }

        for (const auto& [name, texture] : from.Textures)
        {
            if (!to.Textures.contains(name))
                m_gpu.SetMaterialTexture(uploaded.Handle, name, EmptySlotTexture(*shader, name));
        }

        uploaded.From = to;
        return true;
    }

    void GpuAssets::UpdateUse(UploadedMaterial& uploaded, TextureID texture)
    {
        const Shader* shader = m_assets.Find(uploaded.From.Shader);

        for (const auto& [slot, used] : uploaded.From.Textures)
        {
            if (used != texture)
                continue;

            // Invalid when the texture was removed, which leaves it as a missing one in the material, for it to work again
            // if the file comes back
            TextureHandle handle = Get(texture);
            if (!handle && shader)
                handle = EmptySlotTexture(*shader, slot);

            m_gpu.SetMaterialTexture(uploaded.Handle, slot, handle);
        }
    }

    void GpuAssets::Recreate(MaterialID id, std::vector<MaterialHandle>& retired)
    {
        if (const auto existing = m_materials.find(id); existing != m_materials.end())
        {
            retired.push_back(existing->second.Handle);
            m_materials.erase(existing);
        }

        m_notUploaded.erase(id);

        const Material* material = m_assets.Find(id);
        if (!material)
            return;

        const MaterialHandle handle = Upload(*material, NameOf(m_assets, id));
        if (!handle)
        {
            m_notUploaded.insert(id);
            return;
        }

        m_materials.emplace(id, UploadedMaterial{ handle, *material });
    }

    void GpuAssets::SyncShaders(std::vector<ShaderHandle>& retired, std::unordered_set<ShaderID>& replaced)
    {
        const AssetChanges<Shader> changes = m_assets.TakeChanges<Shader>();

        for (const ShaderID id : changes.Removed)
        {
            if (const auto found = m_shaders.find(id); found != m_shaders.end())
            {
                retired.push_back(found->second);
                m_shaders.erase(found);
            }

            replaced.insert(id);
        }

        for (const std::vector<ShaderID>* ids : { &changes.Added, &changes.Changed })
        {
            for (const ShaderID id : *ids)
            {
                const Shader* shader = m_assets.Find(id);
                if (!shader)
                    continue;

                const ShaderHandle handle = Upload(*shader, NameOf(m_assets, id));

                if (const auto found = m_shaders.find(id); found != m_shaders.end())
                {
                    retired.push_back(found->second);
                    m_shaders.erase(found);
                }

                if (handle)
                    m_shaders.emplace(id, handle);

                replaced.insert(id);
            }
        }
    }

    void GpuAssets::SyncTextures(std::vector<TextureHandle>& retired, std::unordered_set<TextureID>& replaced)
    {
        const AssetChanges<Texture> changes = m_assets.TakeChanges<Texture>();

        for (const TextureID id : changes.Removed)
        {
            if (const auto found = m_textures.find(id); found != m_textures.end())
            {
                retired.push_back(found->second);
                m_textures.erase(found);
            }

            replaced.insert(id);
        }

        for (const std::vector<TextureID>* ids : { &changes.Added, &changes.Changed })
        {
            for (const TextureID id : *ids)
            {
                const Texture* texture = m_assets.Find(id);
                if (!texture)
                    continue;

                const TextureHandle handle = Upload(*texture, NameOf(m_assets, id));

                if (const auto found = m_textures.find(id); found != m_textures.end())
                {
                    retired.push_back(found->second);
                    m_textures.erase(found);
                }

                if (handle)
                    m_textures.emplace(id, handle);

                replaced.insert(id);
            }
        }
    }

    void GpuAssets::SyncMaterials(const std::unordered_set<ShaderID>& shaders, const std::unordered_set<TextureID>& textures, std::vector<MaterialHandle>& retired)
    {
        const AssetChanges<Material> changes = m_assets.TakeChanges<Material>();

        for (const MaterialID id : changes.Removed)
        {
            if (const auto found = m_materials.find(id); found != m_materials.end())
            {
                retired.push_back(found->second.Handle);
                m_materials.erase(found);
            }

            m_notUploaded.erase(id);
        }

        // Made again with the new shader, as a material is laid out for its shader. One whose shader is gone has nothing
        // to be made on, and draws as the missing one.
        std::unordered_set<MaterialID> remade;

        if (!shaders.empty())
        {
            std::vector<MaterialID> affected;
            for (const auto& [id, uploaded] : m_materials)
            {
                if (shaders.contains(uploaded.From.Shader))
                    affected.push_back(id);
            }

            for (const MaterialID id : affected)
            {
                remade.insert(id);

                if (m_assets.Find(m_materials.at(id).From.Shader))
                {
                    Recreate(id, retired);
                }
                else
                {
                    retired.push_back(m_materials.at(id).Handle);
                    m_materials.erase(id);
                    m_notUploaded.insert(id);
                }
            }
        }

        // Pointed at the new texture, or the empty one when it is gone
        if (!textures.empty())
        {
            for (auto& [id, uploaded] : m_materials)
            {
                if (remade.contains(id))
                    continue;

                for (const auto& [slot, used] : uploaded.From.Textures)
                {
                    if (textures.contains(used))
                        UpdateUse(uploaded, used);
                }
            }
        }

        for (const std::vector<MaterialID>* ids : { &changes.Added, &changes.Changed })
        {
            for (const MaterialID id : *ids)
            {
                const Material* material = m_assets.Find(id);
                if (!material)
                    continue;

                const auto found = m_materials.find(id);
                if (found != m_materials.end() && Update(found->second, *material))
                    continue;

                Recreate(id, retired);
            }
        }

        // What waited for its shader may have it now
        if (!shaders.empty())
        {
            const std::vector<MaterialID> waiting(m_notUploaded.begin(), m_notUploaded.end());

            for (const MaterialID id : waiting)
            {
                const Material* material = m_assets.Find(id);
                if (material && !remade.contains(id) && Get(material->Shader))
                    Recreate(id, retired);
            }
        }
    }

    void GpuAssets::SyncMeshes(std::vector<GpuMesh>& retired)
    {
        const AssetChanges<Mesh> changes = m_assets.TakeChanges<Mesh>();

        for (const MeshID id : changes.Removed)
        {
            if (const auto found = m_meshes.find(id); found != m_meshes.end())
            {
                retired.push_back(std::move(found->second));
                m_meshes.erase(found);
            }
        }

        for (const std::vector<MeshID>* ids : { &changes.Added, &changes.Changed })
        {
            for (const MeshID id : *ids)
            {
                const Mesh* mesh = m_assets.Find(id);
                if (!mesh)
                    continue;

                std::optional<GpuMesh> uploaded = Upload(*mesh, NameOf(m_assets, id));

                if (const auto found = m_meshes.find(id); found != m_meshes.end())
                {
                    retired.push_back(std::move(found->second));
                    m_meshes.erase(found);
                }

                if (uploaded)
                    m_meshes.emplace(id, std::move(*uploaded));
            }
        }
    }

    void GpuAssets::Sync()
    {
        std::vector<ShaderHandle> retiredShaders;
        std::vector<TextureHandle> retiredTextures;
        std::vector<MaterialHandle> retiredMaterials;
        std::vector<GpuMesh> retiredMeshes;

        std::unordered_set<ShaderID> shaders;
        std::unordered_set<TextureID> textures;

        SyncShaders(retiredShaders, shaders);
        SyncTextures(retiredTextures, textures);
        SyncMaterials(shaders, textures, retiredMaterials);
        SyncMeshes(retiredMeshes);

        // Last, as what replaced them may have needed them until now, and they use each other in this order
        for (const MaterialHandle material : retiredMaterials)
            m_gpu.DestroyMaterial(material);

        for (const GpuMesh& mesh : retiredMeshes)
        {
            m_gpu.DestroyVertexBuffer(mesh.VertexBuffer);
            m_gpu.DestroyIndexBuffer(mesh.IndexBuffer);
        }

        for (const TextureHandle texture : retiredTextures)
            m_gpu.DestroyTexture(texture);

        for (const ShaderHandle shader : retiredShaders)
            m_gpu.DestroyShader(shader);
    }
}
