#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include "opengl_device.hpp"
#include "opengl_resources.hpp"
#include "vertex_array_cache.hpp"
#include "crimson/renderer/resource_handles.hpp"
#include "crimson/renderer/handle_registry.hpp"
#include "crimson/renderer/resource_manager.hpp"
#include "crimson/renderer/resource_manager_base.hpp"

namespace crimson::opengl
{
    class OpenGLResourceManager : public ResourceManagerBase<OpenglResourceTraits>
    {
    public:
        OpenGLResourceManager();
        ~OpenGLResourceManager() override;

        // Frees what was destroyed since the last call. GL orders the frees after the commands already issued, so it is
        // safe between frames, which is where the renderer calls it.
        void ReleaseRetired();

        VertexBufferHandle CreateVertexBuffer(const VertexBufferInfo& info, const void* data) override;
        void UpdateVertexBuffer(VertexBufferHandle handle, std::span<const std::byte> data) override;
        void DestroyVertexBuffer(VertexBufferHandle handle) override;

        IndexBufferHandle CreateIndexBuffer(const IndexBufferInfo& info, const void* data) override;
        void UpdateIndexBuffer(IndexBufferHandle handle, std::span<const std::byte> data) override;
        void DestroyIndexBuffer(IndexBufferHandle handle) override;

        GLuint GetOrCreateVertexArray(VertexBufferHandle vertexBuffer, IndexBufferHandle indexBuffer);

        ShaderHandle CreateShader(const ShaderBinary& binary) override;
        void DestroyShader(ShaderHandle handle) override;
        [[nodiscard]] const ShaderInterface& GetShaderInterface(ShaderHandle handle) const override { return m_shaders.Get(handle).Interface; }

        MaterialHandle CreateMaterial(ShaderHandle shaderHandle, const MaterialSettings& settings) override;
        void DestroyMaterial(MaterialHandle handle) override;
        void SetMaterialSettings(MaterialHandle handle, const MaterialSettings& settings) override { m_materials.Get(handle).Settings = settings; }
        void SetMaterialTexture(MaterialHandle material, std::string_view name, TextureHandle texture) override;

        TextureHandle CreateTexture(const TextureInfo& info, const void* data) override;
        void UpdateTexture(TextureHandle texture, const TextureRegion& region, const void* data) override;
        void DestroyTexture(TextureHandle handle) override;
        std::vector<std::byte> ReadColorPixels(TextureHandle texture) override;

        RenderTargetHandle CreateRenderTarget(const RenderTargetInfo& info) override;
        void DestroyRenderTarget(RenderTargetHandle handle) override;

        [[nodiscard]] TextureHandle GetColorAttachment(RenderTargetHandle handle, uint32_t index) const override;
        [[nodiscard]] std::optional<TextureHandle> GetDepthAttachment(RenderTargetHandle handle) const override;

        [[nodiscard]] GLuint GetDefaultTexture() const { return m_textures.Get(m_defaultTexture).GLHandle; }
    protected:
        void SetMaterialPropertyByNameImpl(MaterialHandle handle, std::string_view name, std::span<const std::byte> data) override;
    private:
        static GLuint CompileShader(GLenum type, std::string_view source);
        [[nodiscard]] std::optional<OpenGLProgram> LinkProgram(std::span<const uint32_t> vertexSpirv, std::span<const uint32_t> pixelSpirv) const;
        [[nodiscard]] GLuint GetSharedSampler(std::string_view name) const;
    private:
        VertexArrayCache m_vertexArrays;
        TextureHandle m_defaultTexture; // what a material's textures show until they are set

        GLuint m_linearWrapSampler = 0;
        GLuint m_linearClampSampler = 0;
        GLuint m_pointClampSampler = 0;
        GLuint m_shadowCompareSampler = 0;
    };
}
