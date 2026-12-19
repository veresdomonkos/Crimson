#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "crimson/renderer/buffers.hpp"
#include "crimson/renderer/material_settings.hpp"
#include "crimson/renderer/resource_handles.hpp"
#include "crimson/renderer/shader_interface.hpp"
#include "crimson/renderer/shader_property_info.hpp"
#include "crimson/renderer/texture.hpp"

namespace crimson
{
    class GpuResourceManager
    {
    public:
        virtual ~GpuResourceManager() = default;

        virtual VertexBufferHandle CreateVertexBuffer(const VertexBufferInfo& info, const void* data) = 0;
        // Replaces what a Dynamic or Stream buffer holds, from its start. The data has to fit the size of the buffer:
        // more logs an error and changes nothing, as does updating a Static buffer. What the frame being recorded draws is
        // what the buffer holds when that frame is submitted, whatever the frames before it drew. It can be called while
        // recording, and again for the same frame.
        virtual void UpdateVertexBuffer(VertexBufferHandle handle, std::span<const std::byte> data) = 0;
        virtual void DestroyVertexBuffer(VertexBufferHandle handle) = 0;

        virtual IndexBufferHandle CreateIndexBuffer(const IndexBufferInfo& info, const void* data) = 0;
        // The same, for indices
        virtual void UpdateIndexBuffer(IndexBufferHandle handle, std::span<const std::byte> data) = 0;
        virtual void DestroyIndexBuffer(IndexBufferHandle handle) = 0;

        virtual ShaderHandle CreateShader(const ShaderBinary& binary) = 0;
        virtual void DestroyShader(ShaderHandle handle) = 0;

        // What the shader's materials can set
        [[nodiscard]] virtual const ShaderInterface& GetShaderInterface(ShaderHandle handle) const = 0;

        virtual MaterialHandle CreateMaterial(ShaderHandle shaderHandle, const MaterialSettings& settings) = 0;
        virtual void DestroyMaterial(MaterialHandle handle) = 0;
        virtual void SetMaterialSettings(MaterialHandle handle, const MaterialSettings& settings) = 0;

        template<MaterialProperty T>
        void SetMaterialPropertyByName(MaterialHandle handle, std::string_view name, const T& value)
        {
            const auto bytes = std::span(
                reinterpret_cast<const std::byte*>(&value),
                sizeof(T)
            );
            SetMaterialPropertyByNameImpl(handle, name, bytes);
        }
        // An invalid texture goes back to the default white one. Can't be called inside a frame.
        virtual void SetMaterialTexture(MaterialHandle material, std::string_view name, TextureHandle texture) = 0;

        virtual TextureHandle CreateTexture(const TextureInfo& info, const void* data) = 0;

        // Replaces a region of the texture, which has to be a color texture with one mip level that shaders sample. The data
        // is the rows of the region, one after the other with nothing between them, in the format the texture was created
        // with. A region that isn't inside the texture, or a texture that can't be updated, logs an error and changes
        // nothing. It can be called at any time, and the data may go out of scope after the call: what a frame draws is what the
        // texture holds when that frame is submitted, whatever the frames before it drew.
        virtual void UpdateTexture(TextureHandle texture, const TextureRegion& region, const void* data) = 0;

        virtual void DestroyTexture(TextureHandle handle) = 0;

        // The pixels of an RGBA8 color attachment, row by row, with the first row at the bottom of clip space (y = -1).
        // It waits for the GPU, so it is for tests and tools and not for use while rendering. Can't be called inside a frame.
        [[nodiscard]] virtual std::vector<std::byte> ReadColorPixels(TextureHandle texture) = 0;

        virtual RenderTargetHandle CreateRenderTarget(const RenderTargetInfo& info) = 0;
        virtual void DestroyRenderTarget(RenderTargetHandle handle) = 0;

        [[nodiscard]] virtual TextureHandle GetColorAttachment(RenderTargetHandle handle, uint32_t index) const = 0;
        [[nodiscard]] virtual std::optional<TextureHandle> GetDepthAttachment(RenderTargetHandle handle) const = 0;
    protected:
        virtual void SetMaterialPropertyByNameImpl(MaterialHandle handle, std::string_view name, std::span<const std::byte> data) = 0;
    };
}
