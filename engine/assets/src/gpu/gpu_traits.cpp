#include "crimson/assets/gpu/gpu_traits.hpp"

#include "crimson/assets/gpu/gpu_assets.hpp"
#include "crimson/assets/gpu/texture_upload.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    // What the asset is called in the log
    static std::string NameOf(const AssetManager& assets, AssetID id)
    {
        const AssetInfo* info = assets.Database().GetInfo(id);
        return info ? info->Path : id.ToString();
    }

    std::optional<ShaderHandle> GpuTraits<Shader>::Upload(const Context& context, const Key& id)
    {
        const Shader* shader = context.Assets.Find(id);
        if (!shader)
            return std::nullopt;

        const ShaderHandle handle = context.Gpu.CreateShader(shader->Binary);
        if (!handle)
        {
            LOG_ERROR("[GpuAssets] CreateShader failed for '{}'", NameOf(context.Assets, id));
            return std::nullopt;
        }

        return handle;
    }

    void GpuTraits<Shader>::Destroy(GpuResourceManager& gpu, const Resource& shader)
    {
        gpu.DestroyShader(shader);
    }

    std::optional<TextureHandle> GpuTraits<Texture>::Upload(const Context& context, const Key& id)
    {
        const Texture* texture = context.Assets.Find(id);
        if (!texture)
            return std::nullopt;

        const TextureHandle handle = gpu_textures::Create(context.Gpu, *texture);
        if (!handle)
        {
            LOG_ERROR("[GpuAssets] CreateTexture failed for '{}'", NameOf(context.Assets, id));
            return std::nullopt;
        }

        return handle;
    }

    void GpuTraits<Texture>::Destroy(GpuResourceManager& gpu, const Resource& texture)
    {
        gpu.DestroyTexture(texture);
    }

    std::optional<GpuMesh> GpuTraits<Mesh>::Upload(const Context& context, const Key& id)
    {
        const Mesh* mesh = context.Assets.Find(id);
        if (!mesh)
            return std::nullopt;

        VertexBufferInfo vertexInfo{
            .Layout = { ShaderDataType::Float3, ShaderDataType::Float3, ShaderDataType::Float2, ShaderDataType::Float4 },
            .Size   = mesh->Vertices.size() * sizeof(MeshVertex),
            .Usage  = BufferUsage::Static
        };
        IndexBufferInfo indexInfo{
            .Size  = mesh->Indices.size() * sizeof(uint32_t),
            .Usage = BufferUsage::Static,
            .Type  = IndexType::UInt32
        };

        GpuMesh uploaded;
        uploaded.VertexBuffer = context.Gpu.CreateVertexBuffer(vertexInfo, mesh->Vertices.data());
        uploaded.IndexBuffer = context.Gpu.CreateIndexBuffer(indexInfo, mesh->Indices.data());

        if (!uploaded.VertexBuffer || !uploaded.IndexBuffer)
        {
            LOG_ERROR("[GpuAssets] GPU buffer creation failed for '{}'", NameOf(context.Assets, id));

            if (uploaded.VertexBuffer)
                context.Gpu.DestroyVertexBuffer(uploaded.VertexBuffer);

            if (uploaded.IndexBuffer)
                context.Gpu.DestroyIndexBuffer(uploaded.IndexBuffer);

            return std::nullopt;
        }

        uploaded.SubMeshes = mesh->SubMeshes;
        uploaded.MaterialSlots = mesh->MaterialSlots;
        uploaded.Bounds = mesh->Bounds;
        return uploaded;
    }

    void GpuTraits<Mesh>::Destroy(GpuResourceManager& gpu, const Resource& mesh)
    {
        gpu.DestroyVertexBuffer(mesh.VertexBuffer);
        gpu.DestroyIndexBuffer(mesh.IndexBuffer);
    }

    static MaterialSettings SettingsOf(const Material& material)
    {
        return { .RenderMode = material.RenderMode, .Cull = material.Cull };
    }

    // The values the GPU material takes for the asset
    static MaterialProperties ValuesOf(const GpuAssetContext& context, const Material& material, MaterialID id, const Shader& shader)
    {
        return gpu_materials::Values(material, id, NameOf(context.Assets, id), shader.Interface, context.Assets.Database(),
                                     [&context](TextureID texture) { return context.Uploaded.Get(texture); }, context.Warnings);
    }

    std::optional<GpuTraits<Material>::Uploaded> GpuTraits<Material>::Upload(const Context& context, const Key& id)
    {
        const Material* material = context.Assets.Find(id);
        if (!material)
            return std::nullopt;

        const std::string name = NameOf(context.Assets, id);
        const Shader* shader = context.Assets.Find(material->Shader);
        const ShaderHandle shaderHandle = context.Uploaded.Get(material->Shader);

        if (!shader || !shaderHandle)
        {
            LOG_ERROR("[GpuAssets] '{}': shader not found or failed to load", name);
            return std::nullopt;
        }

        const MaterialHandle handle = context.Gpu.CreateMaterial(shaderHandle, SettingsOf(*material), ValuesOf(context, *material, id, *shader));
        if (!handle)
        {
            LOG_ERROR("[GpuAssets] CreateMaterial failed for '{}'", name);
            return std::nullopt;
        }

        return Uploaded{ handle, material->Shader };
    }

    void GpuTraits<Material>::Destroy(GpuResourceManager& gpu, const Resource& material)
    {
        gpu.DestroyMaterial(material.Handle);
    }

    bool GpuTraits<Material>::Update(const Context& context, Resource& material, const Key& id)
    {
        const Material* to = context.Assets.Find(id);
        if (!to)
            return false;

        // A material's GPU resources are laid out for its shader, so another shader needs a new material
        if (material.Shader != to->Shader)
            return false;

        const Shader* shader = context.Assets.Find(to->Shader);
        if (!shader)
            return false;

        context.Gpu.UpdateMaterial(material.Handle, SettingsOf(*to), ValuesOf(context, *to, id, *shader));
        return true;
    }

    bool GpuTraits<Material>::DependencyReplaced(const Context& context, Resource& material, const Key& id, const Dependency& dependency)
    {
        // The layout is the shader's, so a new one needs a new material
        if (dependency == AssetID(material.Shader))
            return false;

        return Update(context, material, id);
    }

    void GpuTraits<Material>::Dropped(const Context& context, const Key& id)
    {
        context.Warnings.Forget(id);
    }
}
