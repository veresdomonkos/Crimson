#pragma once

#include <cstdint>
#include <tuple>
#include <utility>

#include "crimson/renderer/handle_registry.hpp"
#include "crimson/renderer/resource_manager.hpp"
#include "crimson/renderer/retire_queue.hpp"

namespace crimson
{
    template <typename PlatformResourceTraits>
    class ResourceManagerBase : public GpuResourceManager
    {
    public:
        using RenderSurface = PlatformResourceTraits::RenderSurface;
        using RenderTarget = PlatformResourceTraits::RenderTarget;
        using VertexBuffer = PlatformResourceTraits::VertexBuffer;
        using IndexBuffer = PlatformResourceTraits::IndexBuffer;
        using Shader = PlatformResourceTraits::Shader;
        using Material = PlatformResourceTraits::Material;
        using Texture = PlatformResourceTraits::Texture;
    public:
        RenderTarget& GetRenderTarget(RenderTargetHandle handle) { return m_renderTargets.Get(handle); }
        VertexBuffer& GetVertexBuffer(VertexBufferHandle handle) { return m_vertexBuffers.Get(handle); }
        IndexBuffer& GetIndexBuffer(IndexBufferHandle handle) { return m_indexBuffers.Get(handle); }
        Shader& GetShader(ShaderHandle handle) { return m_shaders.Get(handle); }
        Material& GetMaterial(MaterialHandle handle) { return  m_materials.Get(handle); }
        Texture& GetTexture(TextureHandle handle) { return m_textures.Get(handle); }

        const RenderTarget& GetRenderTarget(RenderTargetHandle handle) const { return m_renderTargets.Get(handle); }
        const VertexBuffer& GetVertexBuffer(VertexBufferHandle handle) const { return m_vertexBuffers.Get(handle); }
        const IndexBuffer& GetIndexBuffer(IndexBufferHandle handle) const { return m_indexBuffers.Get(handle); }
        const Shader& GetShader(ShaderHandle handle) const { return m_shaders.Get(handle); }
        const Material& GetMaterial(MaterialHandle handle) const { return  m_materials.Get(handle); }
        const Texture& GetTexture(TextureHandle handle) const { return m_textures.Get(handle); }

        // The number of the next frame to be submitted. Frames that were dropped have no number.
        [[nodiscard]] std::uint64_t GetFrameNumber() const { return m_frameNumber; }
        void FinishFrame() { ++m_frameNumber; }
    protected:
        // Destroying kills the handle at once and queues the object, stamped with the frame number: an entry stamped R was
        // last usable by frame R-1. Each backend says when entries are freed and how. The base can't, as it can't call
        // backend code, so a derived destructor drains the queue itself, while the pools its objects went back to still exist.
        template <typename H, typename T>
        void Retire(HandleRegistry<H, T>& registry, H handle)
        {
            if (auto object = registry.Take(handle))
                m_retired.Push(m_frameNumber, std::move(*object));
        }

        // For an object no handle names, such as a cached pipeline
        template <typename T>
        void Retire(T&& object) { m_retired.Push(m_frameNumber, std::forward<T>(object)); }

        // For an object that frame `frame` itself uses, so it is last usable by that frame
        template <typename T>
        void RetireAfterFrame(std::uint64_t frame, T&& object) { m_retired.Push(frame + 1, std::forward<T>(object)); }

        template <typename Free>
        void ReleaseRetiredBefore(std::uint64_t frame, Free&& release) { m_retired.ReleaseBefore(frame, std::forward<Free>(release)); }

        template <typename Free>
        void ReleaseAllRetired(Free&& release) { m_retired.ReleaseAll(std::forward<Free>(release)); }

        HandleRegistry<RenderTargetHandle, RenderTarget> m_renderTargets;
        HandleRegistry<VertexBufferHandle, VertexBuffer> m_vertexBuffers;
        HandleRegistry<IndexBufferHandle, IndexBuffer> m_indexBuffers;
        HandleRegistry<ShaderHandle, Shader> m_shaders;
        HandleRegistry<MaterialHandle, Material> m_materials;
        HandleRegistry<TextureHandle, Texture> m_textures;
    private:
        using Retired = RetireQueueFor<
            std::tuple<RenderTarget, VertexBuffer, IndexBuffer, Shader, Material, Texture>,
            typename PlatformResourceTraits::ExtraRetired>;

        Retired m_retired;
        std::uint64_t m_frameNumber = 0;
    };
}
