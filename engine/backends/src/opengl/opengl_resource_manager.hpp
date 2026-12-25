#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include "framebuffer_cache.hpp"
#include "opengl_device.hpp"
#include "opengl_resources.hpp"
#include "vertex_array_cache.hpp"
#include "crimson/renderer/draw_material.hpp"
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

        MaterialHandle CreateMaterial(ShaderHandle shaderHandle, const MaterialSettings& settings, const MaterialProperties& values) override;
        void UpdateMaterial(MaterialHandle handle, const MaterialSettings& settings, const MaterialProperties& values) override;
        void DestroyMaterial(MaterialHandle handle) override;

        TextureHandle CreateTexture(const TextureInfo& info, const void* data) override;
        void UpdateTexture(TextureHandle texture, const TextureRegion& region, const void* data) override;
        void DestroyTexture(TextureHandle handle) override;
        std::vector<std::byte> ReadColorPixels(TextureHandle texture) override;

        // For a window, with the context on it, or nothing for one that is never shown
        crimson::Surface CreateSurface(OpenGLSurface surface, glm::uvec2 size);
        void DestroySurface(SurfaceHandle handle) { RemoveSurface(handle); }

        // The back buffer follows the size of its window
        void ResizeBackBuffer(const OpenGLSurface& surface, glm::uvec2 size);

        // 0 when the driver can't draw to these textures together, which is logged once
        GLuint GetOrCreateFramebuffer(const FramebufferKey& key);

        [[nodiscard]] GLuint GetDefaultTexture(ShaderTextureDefault texture) const { return m_textures.Get(m_defaultTextures[static_cast<size_t>(texture)]).GLHandle; }
    private:
        // The cached framebuffers go with their textures, so none names one that is gone
        void ForgetTexture(TextureHandle texture) override;

        [[nodiscard]] static OpenGLTexture MakeTexture(const TextureInfo& info, const void* data);
        [[nodiscard]] static OpenGLTexture MakeBackBuffer(const OpenGLSurface& surface, glm::uvec2 size);

        static GLuint CompileShader(GLenum type, std::string_view source);
        [[nodiscard]] std::optional<OpenGLProgram> LinkProgram(std::span<const uint32_t> vertexSpirv, std::span<const uint32_t> pixelSpirv) const;
        [[nodiscard]] GLuint GetSharedSampler(std::string_view name) const;
    private:
        VertexArrayCache m_vertexArrays;
        FramebufferCache m_framebuffers;
        std::array<TextureHandle, kShaderTextureDefaultCount> m_defaultTextures; // what a material's textures show until they are set

        GLuint m_linearWrapSampler = 0;
        GLuint m_linearClampSampler = 0;
        GLuint m_pointClampSampler = 0;
        GLuint m_shadowCompareSampler = 0;
        ShaderPropertyWarnings m_propertyWarnings; // of CreateMaterial and UpdateMaterial, apart from the renderer's
    };
}
