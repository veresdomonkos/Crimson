#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "crimson/core/log.hpp"
#include "crimson/renderer/draw_material.hpp"
#include "crimson/renderer/frame_validation.hpp"
#include "crimson/renderer/handle_registry.hpp"
#include "crimson/renderer/resource_manager.hpp"
#include "crimson/renderer/retire_queue.hpp"
#include "crimson/renderer/update_validation.hpp"

namespace crimson
{
    template <typename PlatformResourceTraits>
    class ResourceManagerBase : public GpuResourceManager
    {
    public:
        using VertexBuffer = PlatformResourceTraits::VertexBuffer;
        using IndexBuffer = PlatformResourceTraits::IndexBuffer;
        using Shader = PlatformResourceTraits::Shader;
        using Material = PlatformResourceTraits::Material;
        using Texture = PlatformResourceTraits::Texture;
    public:
        VertexBuffer& GetVertexBuffer(VertexBufferHandle handle) { return m_vertexBuffers.Get(handle); }
        IndexBuffer& GetIndexBuffer(IndexBufferHandle handle) { return m_indexBuffers.Get(handle); }
        Shader& GetShader(ShaderHandle handle) { return m_shaders.Get(handle); }
        Material& GetMaterial(MaterialHandle handle) { return  m_materials.Get(handle); }
        Texture& GetTexture(TextureHandle handle) { return m_textures.Get(handle); }

        const VertexBuffer& GetVertexBuffer(VertexBufferHandle handle) const { return m_vertexBuffers.Get(handle); }
        const IndexBuffer& GetIndexBuffer(IndexBufferHandle handle) const { return m_indexBuffers.Get(handle); }
        const Shader& GetShader(ShaderHandle handle) const { return m_shaders.Get(handle); }
        const Material& GetMaterial(MaterialHandle handle) const { return  m_materials.Get(handle); }
        const Texture& GetTexture(TextureHandle handle) const { return m_textures.Get(handle); }

        // The texture as a pass may draw to it, or nothing for a dead handle
        [[nodiscard]] std::optional<PassTexture> FindPassTexture(TextureHandle handle) const
        {
            const Texture* texture = m_textures.Find(handle);
            return texture ? std::optional(PassTexture{ texture->Info, IsBackBuffer(handle) }) : std::nullopt;
        }

        // A window's back buffer is a texture that is only drawn to, and that nobody but its window's owner destroys. Its handle
        // stays the same for as long as the window is open.
        TextureHandle RegisterBackBuffer(Texture texture)
        {
            return m_backBuffers.emplace_back(m_textures.Register(std::move(texture)));
        }

        void RemoveBackBuffer(TextureHandle handle)
        {
            std::erase(m_backBuffers, handle);
            Retire(m_textures, handle);
        }

        [[nodiscard]] bool IsBackBuffer(TextureHandle handle) const { return std::ranges::contains(m_backBuffers, handle); }

        // Gives the handle another texture, and retires the one it had
        virtual void ReplaceTexture(TextureHandle handle, Texture texture)
        {
            Retire(std::exchange(m_textures.Get(handle), std::move(texture)));
        }

        // The texture if shaders can sample it. Any other, such as a back buffer, is none, which is said once for each slot of a
        // shader, and the slot shows its default.
        [[nodiscard]] TextureHandle SampledOrNone(TextureHandle texture, PropertyId slot, ShaderHandle shader, ShaderPropertyWarnings& warnings) const
        {
            const Texture* found = m_textures.Find(texture);
            const std::optional<std::string_view> error = found ? ValidateSampled(found->Info) : std::nullopt;

            if (!error)
                return texture;

            if (warnings.First(shader, slot))
                LOG_ERROR("[Material] '{}' can't show its texture: {}", GetShaderInterface(shader).Textures.at(slot).Name, *error);

            return {};
        }

        // The number of the next frame to be submitted. Frames that were dropped have no number.
        [[nodiscard]] std::uint64_t GetFrameNumber() const { return m_frameNumber; }
        void FinishFrame() { ++m_frameNumber; }
    protected:
        // The textures a material keeps of its values: those of the shader's slots that can be sampled
        [[nodiscard]] MaterialTextures SampledTexturesOf(ShaderHandle shader, const MaterialProperties& values, ShaderPropertyWarnings& warnings) const
        {
            MaterialTextures textures = MaterialTexturesOf(GetShaderInterface(shader), values);
            std::erase_if(textures, [&](const auto& entry) { return !SampledOrNone(entry.second, entry.first, shader, warnings); });
            return textures;
        }

        // Destroying kills the handle at once and queues the object under the frame number: the next frame to be submitted,
        // which is the last that may use it. Each backend says when a frame is finished and how an object is freed. The base
        // can't, as it can't call backend code, so a derived destructor drains the queue itself, while the pools its objects
        // went back to still exist.
        template <typename H, typename T>
        void Retire(HandleRegistry<H, T>& registry, H handle)
        {
            if (auto object = registry.Take(handle))
                m_retired.Push(m_frameNumber, std::move(*object));
        }

        // For an object no handle names, such as a cached pipeline
        template <typename T>
        void Retire(T&& object) { m_retired.Push(m_frameNumber, std::forward<T>(object)); }

        // Frees what was retired for the frames up to and including `finished`
        template <typename Free>
        void FreeRetired(std::uint64_t finished, Free&& free) { m_retired.FreeThrough(finished, std::forward<Free>(free)); }

        HandleRegistry<VertexBufferHandle, VertexBuffer> m_vertexBuffers;
        HandleRegistry<IndexBufferHandle, IndexBuffer> m_indexBuffers;
        HandleRegistry<ShaderHandle, Shader> m_shaders;
        HandleRegistry<MaterialHandle, Material> m_materials;
        HandleRegistry<TextureHandle, Texture> m_textures;
    private:
        std::vector<TextureHandle> m_backBuffers;
        RetireQueue<typename PlatformResourceTraits::RetiredObject> m_retired;
        std::uint64_t m_frameNumber = 0;
    };
}
