#pragma once
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <crimson/renderer/renderer.hpp>
#include <crimson/renderer/resource_manager.hpp>

#include "crimson/renderer/draw_material.hpp"
#include "crimson/renderer/shader_reflection.hpp"

namespace crimson::tests
{
    // Hands out handles and remembers what it was asked to do, so code above the graphics backends runs without a GPU
    class FakeGpuResourceManager final : public GpuResourceManager
    {
    public:
        // What a material has, as the backends keep it: its block and textures made by the shared helpers
        struct MaterialRecord
        {
            ShaderHandle Shader;
            MaterialSettings Settings;
            MaterialProperties Values;
            std::vector<std::byte> Block;
            MaterialTextures Textures;
            int Updates = 0;
            const ShaderInterface* Interface = nullptr;

            // The bytes of a property in the block, empty for a name the shader doesn't have
            [[nodiscard]] std::span<const std::byte> Property(std::string_view name) const
            {
                const auto found = Interface->Properties.find(PropertyId(name));
                if (found == Interface->Properties.end())
                    return {};

                const ShaderPropertyInfo& info = found->second;
                const std::size_t size = shader_data::IsMatrix(info.Type) ? info.Size : shader_data::Size(info.Type);
                return std::span<const std::byte>(Block).subspan(info.Offset, size);
            }

            // Invalid for a slot with no texture
            [[nodiscard]] TextureHandle Texture(std::string_view name) const
            {
                const auto found = Textures.find(PropertyId(name));
                return found != Textures.end() ? found->second : TextureHandle{};
            }
        };

        VertexBufferHandle CreateVertexBuffer(const VertexBufferInfo&, const void*) override { ++LiveVertexBuffers; return VertexBufferHandle{ m_nextId++, 1 }; }
        void UpdateVertexBuffer(VertexBufferHandle, std::span<const std::byte>) override { ++BufferUpdates; }
        void DestroyVertexBuffer(VertexBufferHandle) override { --LiveVertexBuffers; }

        IndexBufferHandle CreateIndexBuffer(const IndexBufferInfo&, const void*) override { ++LiveIndexBuffers; return IndexBufferHandle{ m_nextId++, 1 }; }
        void UpdateIndexBuffer(IndexBufferHandle, std::span<const std::byte>) override { ++BufferUpdates; }
        void DestroyIndexBuffer(IndexBufferHandle) override { --LiveIndexBuffers; }

        ShaderHandle CreateShader(const ShaderBinary& binary) override
        {
            ++ShadersCreated;
            ++LiveShaders;

            const ShaderHandle handle{ m_nextId++, 1 };
            m_shaderInterfaces[handle.GetRaw()] = ReflectShaderInterface(binary).value_or(ShaderInterface{});
            return handle;
        }

        [[nodiscard]] const ShaderInterface& GetShaderInterface(ShaderHandle handle) const override
        {
            return m_shaderInterfaces.at(handle.GetRaw());
        }

        void DestroyShader(ShaderHandle shader) override
        {
            --LiveShaders;
            DestroyOrder.emplace_back("shader");
            m_propertyWarnings.Forget(shader);

            for (const auto& [raw, material] : Materials)
            {
                if (!m_destroyedMaterials.contains(raw) && material.Shader.GetRaw() == shader.GetRaw())
                    ++ShadersFreedWhileUsed;
            }
        }

        MaterialHandle CreateMaterial(ShaderHandle shader, const MaterialSettings& settings, const MaterialProperties& values) override
        {
            const MaterialHandle handle{ m_nextId++, 1 };
            const ShaderInterface& interface = GetShaderInterface(shader);

            WarnMistypedValues(values.Entries(), shader, interface, m_propertyWarnings);
            Materials[handle.GetRaw()] = { .Shader = shader, .Settings = settings, .Values = values, .Block = MaterialBlock(interface, values),
                                           .Textures = MaterialTexturesOf(interface, values), .Interface = &interface };
            ++LiveMaterials;
            return handle;
        }

        void UpdateMaterial(MaterialHandle material, const MaterialSettings& settings, const MaterialProperties& values) override
        {
            MaterialRecord& record = Materials.at(material.GetRaw());

            WarnMistypedValues(values.Entries(), record.Shader, *record.Interface, m_propertyWarnings);
            record.Settings = settings;
            record.Values = values;
            record.Block = MaterialBlock(*record.Interface, values);
            record.Textures = MaterialTexturesOf(*record.Interface, values);
            ++record.Updates;
        }

        void DestroyMaterial(MaterialHandle material) override
        {
            --LiveMaterials;
            DestroyOrder.emplace_back("material");
            m_destroyedMaterials.insert(material.GetRaw());
        }

        TextureHandle CreateTexture(const TextureInfo& info, const void*) override
        {
            LastTextureInfo = info;
            ++LiveTextures;
            return TextureHandle{ m_nextId++, 1 };
        }

        void UpdateTexture(TextureHandle, const TextureRegion&, const void*) override {}
        void DestroyTexture(TextureHandle texture) override
        {
            --LiveTextures;
            DestroyOrder.emplace_back("texture");

            for (const auto& [raw, material] : Materials)
            {
                if (m_destroyedMaterials.contains(raw))
                    continue;

                for (const auto& [slot, used] : material.Textures)
                {
                    if (used.GetRaw() == texture.GetRaw())
                        ++TexturesFreedWhileUsed;
                }
            }
        }

        std::vector<std::byte> ReadColorPixels(TextureHandle) override { return {}; }

        RenderTargetHandle CreateRenderTarget(const RenderTargetInfo&) override { ++LiveRenderTargets; return RenderTargetHandle{ m_nextId++, 1 }; }
        void DestroyRenderTarget(RenderTargetHandle) override { --LiveRenderTargets; }

        [[nodiscard]] TextureHandle GetColorAttachment(RenderTargetHandle target, uint32_t) const override { return TextureHandle{ target.GetIndex(), 1 }; }
        [[nodiscard]] std::optional<TextureHandle> GetDepthAttachment(RenderTargetHandle target) const override { return TextureHandle{ target.GetIndex(), 1 }; }

        [[nodiscard]] bool NothingAlive() const
        {
            return LiveVertexBuffers == 0 && LiveIndexBuffers == 0 && LiveShaders == 0 && LiveMaterials == 0 && LiveTextures == 0 && LiveRenderTargets == 0;
        }

        int LiveVertexBuffers = 0;
        int LiveIndexBuffers = 0;
        int BufferUpdates = 0;
        int LiveShaders = 0;
        int LiveMaterials = 0;
        int LiveTextures = 0;
        int LiveRenderTargets = 0;

        int ShadersCreated = 0;
        int TexturesFreedWhileUsed = 0; // freed while a live material still has it
        int ShadersFreedWhileUsed = 0;
        std::vector<std::string> DestroyOrder;
        std::map<uint64_t, MaterialRecord> Materials;
        TextureInfo LastTextureInfo{};
    private:
        uint32_t m_nextId = 1;
        std::map<uint64_t, ShaderInterface> m_shaderInterfaces;
        std::set<uint64_t> m_destroyedMaterials;
        ShaderPropertyWarnings m_propertyWarnings;
    };

    // A renderer that renders nothing and only keeps the last submitted frame, to look at what was recorded
    class FakeRenderer final : public Renderer
    {
    public:
        [[nodiscard]] bool CanRender() const override { return true; }

        bool Submit(FrameRecorder frame) override
        {
            Submitted = &frame.GetPacket();
            return true;
        }

        void SetShadowAtlas(TextureHandle shadowAtlas) override { ShadowAtlas = shadowAtlas; }

        // Stays valid until another frame is recorded into the same packet
        const FramePacket* Submitted = nullptr;
        TextureHandle ShadowAtlas;
    };
}
