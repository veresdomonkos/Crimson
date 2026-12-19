#pragma once
#include <optional>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/assets/gpu/material_upload.hpp"
#include "crimson/renderer/gpu_mesh.hpp"
#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    class GpuAssets;

    // What the GPU copy of an asset is made from and with, which every kind of asset is given: the GPU, the assets, the
    // copies there are of the assets the asset is made from, and what a material warned about
    struct GpuAssetContext
    {
        GpuResourceManager& Gpu;
        const AssetManager& Assets;
        const GpuAssets& Uploaded;
        MaterialWarnings& Warnings;
    };

    // How each kind of asset is made on the GPU, for a GpuCache of it (see GpuCacheTraits). Each follows the changes of its
    // assets through a reader of the manager's.
    template <typename T>
    struct GpuTraits;

    template <>
    struct GpuTraits<Shader>
    {
        using Key = ShaderID;
        using Resource = ShaderHandle;
        using Context = GpuAssetContext;
        using ChangeSource = AssetChangeReader<Shader>;

        static std::optional<Resource> Upload(const Context& context, const Key& id);
        static void Destroy(GpuResourceManager& gpu, const Resource& shader);
    };

    template <>
    struct GpuTraits<Texture>
    {
        using Key = TextureID;
        using Resource = TextureHandle;
        using Context = GpuAssetContext;
        using ChangeSource = AssetChangeReader<Texture>;

        static std::optional<Resource> Upload(const Context& context, const Key& id);
        static void Destroy(GpuResourceManager& gpu, const Resource& texture);
    };

    template <>
    struct GpuTraits<Mesh>
    {
        using Key = MeshID;
        using Resource = GpuMesh;
        using Context = GpuAssetContext;
        using ChangeSource = AssetChangeReader<Mesh>;

        static std::optional<Resource> Upload(const Context& context, const Key& id);
        static void Destroy(GpuResourceManager& gpu, const Resource& mesh);
    };

    // A material is laid out for its shader, so it is made again for another, and updated in place for anything else, such as
    // a slider moving or a texture being replaced. It depends on its shader and its textures.
    template <>
    struct GpuTraits<Material>
    {
        // A material, and the shader it was made for. Nothing of what it says is kept: the asset is.
        struct Uploaded
        {
            MaterialHandle Handle;
            ShaderID Shader;
        };

        using Key = MaterialID;
        using Resource = Uploaded;
        using Context = GpuAssetContext;
        using ChangeSource = AssetChangeReader<Material>;
        using Dependency = AssetID;

        static std::optional<Resource> Upload(const Context& context, const Key& id);
        static void Destroy(GpuResourceManager& gpu, const Resource& material);

        // Gives the GPU material what the asset is now. False means it has to be made again, as it is for another shader.
        static bool Update(const Context& context, Resource& material, const Key& id);

        template <typename F>
        static void ForEachDependency(const Context& context, const Key& id, F&& each)
        {
            const Material* material = context.Assets.Find(id);
            if (!material)
                return;

            // The shader first, as a material that has to be made again needs nothing else done
            each(AssetID(material->Shader));

            for (const auto& [slot, texture] : material->Textures)
                each(AssetID(texture));
        }

        // A texture is changed in the GPU material, which is made again for a shader
        static bool DependencyReplaced(const Context& context, Resource& material, const Key& id, const Dependency& dependency);

        // What it warned about is forgotten, for it to warn again if it is made again
        static void Dropped(const Context& context, const Key& id);
    };
}
